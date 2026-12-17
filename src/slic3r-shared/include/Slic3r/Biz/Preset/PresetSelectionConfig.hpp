#pragma once

#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Preset/EvaluatedPreset.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionNames.hpp"

#include <string>
#include <vector>

namespace Slic3r::Domain {
struct ConfigBox;
} // namespace Slic3r::Domain

namespace Slic3r::Biz::Preset {

struct RuntimePresets;

/** @brief Ids of presets selected in a config container. */
struct SelectedPresetIds
{
    std::string hw_config_id;
    std::string repo_id;
    std::string vendor_id;
    std::string printer_id;
    std::string print_id;
    std::vector<std::string> tool_ids;
    std::vector<std::string> material_ids;
};

/** @brief Presets (without modifications) of a preset selection. Non-owning. */
struct SelectedPresetPtrs
{
    const Domain::Preset::EvaluatedPrinterPreset::Preset* printer{nullptr};
    const Domain::Preset::EvaluatedPrintPreset::Preset* print{nullptr};
    std::vector<const Domain::Preset::EvaluatedToolPrintPreset::Preset*> tools;
    std::vector<const Domain::Preset::EvaluatedMaterialPreset::Preset*> materials;

    /** @brief Returns configuration of the presets (copied, so it outlives the presets). */
    Domain::ConfigPack config() const;
    /** @brief Returns names of the presets. */
    PresetSelectionNames names() const;
};

/** @brief Returns presets from @p evaluated_presets and @p runtime given by @p ids. */
SelectedPresetPtrs get_presets_by_ids(
    const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets,
    const RuntimePresets& runtime,
    const SelectedPresetIds& ids
);

/** @brief Removes keys of hidden options from @p diff_keys. */
void filter_diff_keys(const Domain::ConfigBox& cbox, std::vector<std::string>& diff_keys);

/**
 * @brief Returns keys of options which differ between @p config_original and @p config_selected.
 * Hidden options and macro overrides are ignored.
 */
std::vector<std::string> dirty_options(
    const Domain::ConfigPack& config_original,
    const Domain::ConfigPack& config_selected
);

} // namespace Slic3r::Biz::Preset
