#include "Slic3r/App/Lua/Plugin.hpp"

#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"
#include "Slic3r/Biz/Expr/Parser.hpp"
#include "Slic3r/Log.hpp"

#include <fmt/format.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>
#include <boost/filesystem/path.hpp>
#include <boost/filesystem/operations.hpp>

namespace Slic3r::App::Lua {

namespace fs = boost::filesystem;

namespace {
const std::unordered_map<PluginType, std::string> PLUGIN_TYPE_NAMES = {
    {PluginType::ProjectPlugin, "project.plugin"},
    {PluginType::PrintMode, "print.print_mode"}
};

tl::expected<std::optional<double>, std::string>
parse_number(const sol::table& entry, const char* key)
{
    const sol::object value = entry[key];
    if (!value.valid()) {
        return std::optional<double>{};
    }
    if (!value.is<double>()) {
        return tl::unexpected{fmt::format("{} must be a number", key)};
    }
    return value.as<double>();
}

/// Values are written with six decimals at most.
constexpr double MIN_STEP = 1e-6;

bool is_whole(double value)
{
    return std::abs(value - std::round(value)) < 1e-6;
}

tl::expected<std::optional<PluginParamRange>, std::string>
parse_range(const sol::table& entry, const std::string& type)
{
    const auto min = parse_number(entry, "min");
    const auto max = parse_number(entry, "max");
    const auto step = parse_number(entry, "step");
    for (const auto* number : {&min, &max, &step}) {
        if (!number->has_value()) {
            return tl::unexpected{number->error()};
        }
    }

    const bool is_int = type == "int";
    const bool has_range = min->has_value() && max->has_value();
    for (const char* key : {"min", "max", "step", "unit", "show_range"}) {
        if (!entry[key].valid()) {
            continue;
        }
        if (!is_int && type != "float") {
            return tl::unexpected{fmt::format("{} needs the type int or float", key)};
        }
        if (!has_range) {
            return tl::unexpected{fmt::format("{} needs both min and max", key)};
        }
    }
    if (!has_range) {
        return std::optional<PluginParamRange>{};
    }

    PluginParamRange range{.min = **min, .max = **max, .step = step->value_or(1.)};
    if (!std::isfinite(range.min) || !std::isfinite(range.max) || !(range.min < range.max)) {
        return tl::unexpected{"min must be below max"};
    }
    if (!is_int && !step->has_value()) {
        return tl::unexpected{"a float with min and max needs a step"};
    }
    if (!std::isfinite(range.step) || !(range.step >= MIN_STEP)) {
        return tl::unexpected{"step must be at least 0.000001"};
    }
    if (is_int && !(is_whole(range.min) && is_whole(range.max) && is_whole(range.step))) {
        return tl::unexpected{"min, max and step of an int must be whole numbers"};
    }
    constexpr double max_int = std::numeric_limits<int>::max();
    if (is_int && (range.min < -max_int || range.max > max_int)) {
        return tl::unexpected{"min and max of an int must be within 2147483647"};
    }
    const double steps = (range.max - range.min) / range.step;
    if (steps > max_int) {
        return tl::unexpected{"step is too small for the distance from min to max"};
    }
    if (!is_whole(steps)) {
        return tl::unexpected{"max must be a whole number of steps from min"};
    }

    if (const sol::object unit = entry["unit"]; unit.valid()) {
        if (!unit.is<std::string>()) {
            return tl::unexpected{"unit must be a string"};
        }
        range.unit = unit.as<std::string>();
    }
    if (const sol::object show_range = entry["show_range"]; show_range.valid()) {
        if (!show_range.is<bool>()) {
            return tl::unexpected{"show_range must be true or false"};
        }
        range.show_range = show_range.as<bool>();
    }

    if (entry["default"].valid()) {
        const auto value = parse_number(entry, "default");
        if (!value.has_value()) {
            return tl::unexpected{value.error()};
        }
        if (**value < range.min || **value > range.max) {
            return tl::unexpected{"default must be between min and max"};
        }
    }
    return range;
}
}

tl::expected<PluginType, std::string> parse_plugin_type(std::string_view s)
{
    auto r = PLUGIN_TYPE_NAMES | std::views::values;
    const auto it = std::ranges::find(r, s);
    if (it == r.end()) {
        return tl::unexpected{fmt::format("Unknown plugin type: {}", s)};
    }
    return it.base()->first;
}

bool is_path_in_sandbox(
    const boost::filesystem::path& sandbox_path,
    const boost::filesystem::path& tested_path
)
{
    boost::system::error_code ec;

    // 1. Canonicalize the root
    fs::path canonical_root = fs::weakly_canonical(sandbox_path, ec);
    if (ec) {
        return false; // Root directory must exist and be accessible
    }

    // 2. Canonicalize the user-provided path
    // Use weakly_canonical to support paths to files that don't exist yet
    fs::path canonical_user = fs::weakly_canonical(tested_path, ec);
    if (ec) {
        return false;
    }

    // 3. Calculate relative path lexically
    // Note: lexically_relative does not touch the disk, so it doesn't take error_code
    fs::path relative = canonical_user.lexically_relative(canonical_root);

    // 4. Validate the result
    // An empty path or one starting with ".." indicates an escape
    if (relative.empty() || *relative.begin() == "..") {
        return false;
    }

    return true;
}

struct SafeFileResolver
{
    fs::path plugin_path;
    std::string operator()(const std::string& path) const
    {
        auto p = plugin_path.parent_path() / path;
        if (!is_secure_path(p)) {
            throw Biz::Lua::LuaException{
                fmt::format(
                    "Plugin '{}' uses insecure path {}",
                    plugin_path.string(),
                    path.c_str()
                ),
                plugin_path.string()
            };
        }
        return p.string();
    }

private:
    bool is_secure_path(const fs::path& user_path) const {
        const fs::path root = plugin_path.parent_path();
        return is_path_in_sandbox(root, user_path);
    }
};

Plugin::ParseResult
Plugin::parse(Biz::Lua::LuaEngine& lua, const std::string& bundle_id, const std::string& path)
{
    auto& state = lua.state();
    if (!state["info"].is<sol::table>()) {
        return tl::unexpected{"Missing info table"};
    }

    sol::table info = state["info"];
    PluginMeta meta;
    meta.id = bundle_id + "." + info["id"].get<std::string>();
    auto type_result = parse_plugin_type(info["type"].get<std::string>());
    if (!type_result.has_value()) {
        return tl::unexpected{type_result.error()};
    }
    meta.type = type_result.value();
    meta.title = info.get<std::optional<std::string>>("title");

    if (info["menu"].valid()) {
        std::vector<std::string> menu_items;
        std::string menu = info["menu"];
        for (const auto menu_item : std::views::split(menu, '/')) {
            menu_items.emplace_back(menu_item.begin(), menu_item.end());
        }
        meta.menu = std::move(menu_items);
    }

    if (info["params"].valid()) {
        sol::table args = info["params"];
        std::string error;
        args.for_each([&meta, &error](const sol::object&, const sol::table& p)
        {
            auto name = p.get<std::string>("name");
            auto label = p.get_or<std::string>("label", name);
            auto type = p.get<std::string>("type");
            std::optional<PluginParamValue> value;
            if (p["default"].valid()) {
                value = p.get<PluginParamValue>("default");
            }
            std::vector<std::string> allowed_values;
            if (auto in_vals = p["allowed_values"]; in_vals.valid()) {
                allowed_values = in_vals.get<std::vector<std::string>>();
            }
            const auto range = parse_range(p, type);
            if (!range.has_value()) {
                error = fmt::format("Param '{}': {}", name, range.error());
                return;
            }
            meta.params.emplace_back(name, label, type, value, allowed_values, *range);
        });
        if (!error.empty()) {
            return tl::unexpected{error};
        }
    }

    if (info["condition"].valid()) {
        if (!info["condition"].is<std::string>()) {
            return tl::unexpected{"The condition must be a string"};
        }
        try {
            meta.condition = Biz::Expr::Parser().parse(info["condition"].get<std::string>());
        } catch (const Biz::Expr::ParseError& e) {
            return tl::unexpected{fmt::format("Invalid condition: {}", e.what())};
        }
    }

    if (!state["execute"].is<sol::function>()) {
        return tl::unexpected{"Missing execute() function"};
    }

    return Plugin{path, bundle_id, meta};
}

Plugin::Plugin(std::string path, std::string bundle_id, PluginMeta meta) :
    m_path(std::move(path)),
    m_bundle_id(std::move(bundle_id)),
    m_meta(std::move(meta))
{}

sol::object Plugin::execute(Biz::Lua::LuaEngine& lua, const PluginParamValueMap& params) const
{
    SafeFileResolver resolver{m_path};
    lua.set_path_resolver(resolver);

    try {
        lua.run_file(m_path);
    } catch (Biz::Lua::LuaException& e) {
        throw;
    } catch (std::exception& e) {
        throw Biz::Lua::LuaException{e.what(), m_path};
    }

    sol::table opts = lua.state().create_table();
    for (const auto& [name, value] : params) {
        opts[name] = value;
    }
    sol::protected_function fn = lua.state()["execute"];
    sol::object result;
    const sol::protected_function_result ret = fn(opts);
    lua.set_path_resolver(nullptr);
    if (!ret.valid()) {
        const sol::error err = ret;
        throw Biz::Lua::LuaException{err.what(), m_path};
    }
    result = ret;

    Biz::Platform::PlatformServices::instance().render_request_handler().request_render();

    return result;
}

}
