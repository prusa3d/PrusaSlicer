#include "Slic3r/Biz/Preset/IO/PresetSelectionState.hpp"

#include "Slic3r/Log.hpp"
#include "Slic3r/Biz/Config/HwConfigJson.hpp"

#include <boost/filesystem/path.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/system/error_code.hpp>
#include <fmt/format.h>
#include <nlohmann/json.hpp>

namespace Slic3r::Biz::Preset::IO {

namespace fs = boost::filesystem;
using nlohmann::ordered_json;

namespace {

template <typename T>
tl::expected<void, std::string> read_member(const ordered_json& root, const char* key, T& dest)
{
    const auto it = root.find(key);
    if (it == root.end()) {
        return tl::unexpected{fmt::format("'{}' not present", key)};
    }
    try {
        it->get_to(dest);
    } catch (const ordered_json::exception& e) {
        return tl::unexpected{fmt::format("Invalid '{}': {}", key, e.what())};
    }
    return {};
}

tl::expected<void, std::string> read_hw_config(
    const ordered_json& root,
    Domain::Preset::HwPrinterConfig& dest
)
{
    const auto it = root.find("hw_config");
    if (it == root.end()) {
        return tl::unexpected{std::string{"'hw_config' not present"}};
    }
    try {
        auto hw_config = Config::load_hw_config(*it);
        if (!hw_config) {
            return tl::unexpected{"Invalid 'hw_config': " + hw_config.error()};
        }
        dest = std::move(*hw_config);
    } catch (const std::exception& e) {
        // Whatever is stored must end as an error here, never as an exception of the caller.
        return tl::unexpected{fmt::format("Invalid 'hw_config': {}", e.what())};
    }
    return {};
}

tl::expected<PresetSelectionState, std::string> selection_state_from_json(const ordered_json& root)
{
    if (!root.is_object()) {
        return tl::unexpected{std::string{"Not an object"}};
    }

    PresetSelectionState ret;

    if (auto res = read_hw_config(root, ret.hw_config); !res) {
        return tl::unexpected{res.error()};
    }
    if (auto res = read_member(root, "printer_id", ret.printer_id); !res) {
        return tl::unexpected{res.error()};
    }
    if (auto res = read_member(root, "print_id", ret.print_id); !res) {
        return tl::unexpected{res.error()};
    }
    if (auto res = read_member(root, "tool_ids", ret.tool_ids); !res) {
        return tl::unexpected{res.error()};
    }
    if (auto res = read_member(root, "material_ids", ret.material_ids); !res) {
        return tl::unexpected{res.error()};
    }
    // Not present in the selections stored before it was introduced.
    if (root.contains("enabled_extruders")) {
        if (auto res = read_member(root, "enabled_extruders", ret.enabled_extruders); !res) {
            return tl::unexpected{res.error()};
        }
    }

    return ret;
}

} // namespace

tl::expected<std::optional<PresetSelectionState>, std::string> load_last_selection_state(
    const BundlePaths& bundle_paths
)
{
    const fs::path path{bundle_paths.last_selection_path};

    boost::system::error_code ec;
    if (fs::status(path, ec).type() == fs::file_not_found) {
        return std::nullopt;
    }

    boost::nowide::ifstream file{path.string()};
    if (!file.is_open()) {
        return tl::unexpected{fmt::format("Failed to open '{}'", path.string())};
    }

    ordered_json root;
    try {
        root = ordered_json::parse(file);
    } catch (const ordered_json::exception& e) {
        return tl::unexpected{fmt::format("Failed to parse '{}': {}", path.string(), e.what())};
    }

    auto state = selection_state_from_json(root);
    if (!state) {
        return tl::unexpected{
            fmt::format("Invalid content of '{}': {}", path.string(), state.error())
        };
    }

    return std::move(*state);
}

void save_last_selection_state(const BundlePaths& bundle_paths, const PresetSelectionState& state)
{
    std::string content;
    try {
        ordered_json root;
        root["hw_config"]    = state.hw_config;
        root["printer_id"]   = state.printer_id;
        root["print_id"]     = state.print_id;
        root["tool_ids"]     = state.tool_ids;
        root["material_ids"] = state.material_ids;
        root["enabled_extruders"] = state.enabled_extruders;
        content              = root.dump(2);
    } catch (const std::exception& e) {
        SPDLOG_ERROR("Failed to serialize the last preset selection: {}", e.what());
        return;
    }

    const fs::path path{bundle_paths.last_selection_path};

    boost::system::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) {
        SPDLOG_ERROR(
            "Failed to create directory {}: {}",
            path.parent_path().string(),
            ec.message()
        );
        return;
    }

    // Written aside and renamed, so that a failed write never damages the stored selection.
    fs::path tmp_path = path;
    tmp_path += ".tmp";

    {
        boost::nowide::ofstream file{tmp_path.string()};
        if (!file.is_open()) {
            SPDLOG_ERROR("Failed to open file for writing: {}", tmp_path.string());
            return;
        }
        file << content;
        file.close();
        if (file.fail()) {
            SPDLOG_ERROR("Failed to write the last preset selection to {}", tmp_path.string());
            fs::remove(tmp_path, ec);
            return;
        }
    }

    fs::rename(tmp_path, path, ec);
    if (ec) {
        SPDLOG_ERROR(
            "Failed to store the last preset selection to {}: {}",
            path.string(),
            ec.message()
        );
        fs::remove(tmp_path, ec);
    }
}

} // namespace Slic3r::Biz::Preset::IO
