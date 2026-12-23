#pragma once

#include <optional>
#include <string>
#include <vector>

#include <tl/expected.hpp>

#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

namespace Slic3r::Biz::Preset::IO {

/** @brief The printer configuration and the preset selection kept between application runs. */
struct PresetSelectionState
{
    Domain::Preset::HwPrinterConfig hw_config;
    std::string printer_id;
    std::string print_id;
    std::vector<std::string> tool_ids;
    std::vector<std::string> material_ids;
    /// As SelectedPreset::enabled_extruders: empty means the default, only the first one.
    std::vector<bool> enabled_extruders;
};

/**
 * @brief Loads the selection stored by save_last_selection_state() from
 * BundlePaths::last_selection_path.
 *
 * @return The stored selection, an empty optional when nothing has been stored yet, or a
 * description of the problem when the stored selection cannot be read or is not valid.
 */
tl::expected<std::optional<PresetSelectionState>, std::string> load_last_selection_state(
    const BundlePaths& bundle_paths
);

/**
 * @brief Stores the selection to BundlePaths::last_selection_path, replacing the one stored
 * before. The folder of the file is created when it does not exist.
 *
 * A failure is logged and leaves the selection stored before untouched.
 */
void save_last_selection_state(const BundlePaths& bundle_paths, const PresetSelectionState& state);

} // namespace Slic3r::Biz::Preset::IO
