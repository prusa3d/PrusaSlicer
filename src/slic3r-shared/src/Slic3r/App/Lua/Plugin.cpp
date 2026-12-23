#include "Slic3r/App/Lua/Plugin.hpp"

#include "Slic3r/App/Lua/PluginVisibility.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"
#include "Slic3r/Biz/Expr/Parser.hpp"
#include "Slic3r/Log.hpp"

#include <fmt/format.h>
#include <algorithm>
#include <ranges>
#include <regex>
#include <boost/filesystem/path.hpp>
#include <boost/filesystem/operations.hpp>

namespace Slic3r::App::Lua {

namespace fs = boost::filesystem;

namespace {
const std::unordered_map<PluginType, std::string> PLUGIN_TYPE_NAMES = {
    {PluginType::ProjectPlugin, "project.plugin"},
    {PluginType::PrintMode, "print.print_mode"}
};

using Condition = std::optional<Domain::Expr::ExprAst>;

tl::expected<Condition, std::string> parse_visible_if(const sol::table& entry)
{
    const sol::object source = entry["visible_if"];
    if (!source.valid()) {
        return Condition{};
    }
    if (!source.is<std::string>()) {
        return tl::unexpected{"visible_if must be a string"};
    }
    try {
        return Biz::Expr::Parser().parse(source.as<std::string>());
    } catch (const Biz::Expr::ParseError& e) {
        return tl::unexpected{fmt::format("Invalid visible_if: {}", e.what())};
    } catch (const std::regex_error& e) {
        return tl::unexpected{fmt::format("Invalid visible_if: {}", e.what())};
    }
}

tl::expected<void, std::string>
parse_param(const sol::table& entry, std::optional<std::size_t> section, PluginMeta& meta)
{
    auto name = entry.get<std::string>("name");
    if (std::ranges::find(meta.params, name, &PluginParamDef::name) != meta.params.end()) {
        return tl::unexpected{fmt::format("Param '{}': the name is already used", name)};
    }
    auto label = entry.get_or<std::string>("label", name);
    auto type = entry.get<std::string>("type");
    std::optional<PluginParamValue> value;
    if (entry["default"].valid()) {
        value = entry.get<PluginParamValue>("default");
    }
    std::vector<std::string> allowed_values;
    if (auto in_vals = entry["allowed_values"]; in_vals.valid()) {
        allowed_values = in_vals.get<std::vector<std::string>>();
    }
    auto visible_if = parse_visible_if(entry);
    if (!visible_if.has_value()) {
        return tl::unexpected{fmt::format("Param '{}': {}", name, visible_if.error())};
    }
    meta.params.emplace_back(name, label, type, value, allowed_values, section, *visible_if);
    return {};
}

tl::expected<void, std::string>
parse_params(const sol::table& entries, std::optional<std::size_t> section, PluginMeta& meta);

tl::expected<void, std::string>
parse_section(const sol::table& entry, bool nested, PluginMeta& meta)
{
    const sol::object label = entry["label"];
    if (!label.is<std::string>()) {
        return tl::unexpected{"A section needs a label"};
    }
    PluginSectionDef section{.label = label.as<std::string>()};

    const auto error = [label = section.label](const std::string& message)
    { return tl::unexpected{fmt::format("Section '{}': {}", label, message)}; };

    if (nested) {
        return error("a section cannot be inside another section");
    }
    if (!entry["params"].is<sol::table>()) {
        return error("params are missing");
    }
    auto visible_if = parse_visible_if(entry);
    if (!visible_if.has_value()) {
        return error(visible_if.error());
    }
    section.visible_if = std::move(*visible_if);

    meta.sections.push_back(std::move(section));
    return parse_params(entry["params"], meta.sections.size() - 1, meta);
}

tl::expected<void, std::string>
parse_params(const sol::table& entries, std::optional<std::size_t> section, PluginMeta& meta)
{
    tl::expected<void, std::string> result;
    entries.for_each(
        [&](const sol::object&, const sol::table& entry)
        {
            if (!result.has_value()) {
                return;
            }
            result = entry.get<sol::optional<std::string>>("type") == "section" ?
                parse_section(entry, section.has_value(), meta) :
                parse_param(entry, section, meta);
        }
    );
    return result;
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
        if (auto result = parse_params(info["params"], std::nullopt, meta); !result.has_value()) {
            return tl::unexpected{result.error()};
        }
        if (auto result = check_conditions(meta); !result.has_value()) {
            return tl::unexpected{result.error()};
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
