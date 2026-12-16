#pragma once
#include "Slic3r/Domain/ConfigDef.hpp"
#include "Slic3r/Domain/Preset/Types.hpp"
#include "Slic3r/Biz/Preset/IPresetDialogManager.hpp"
#include "Slic3r/Biz/Preset/PreferredMaterialTypes.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionConfig.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace Slic3r::Domain::Preset {
struct HwPrinterConfig;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::Biz::Preset {

class PresetInteractor;
struct UserPresetRemovalPlan;

namespace PresetSelectionCheck {

using Preset::filter_diff_keys;

/**
 * @param mode  What the unsaved changes dialog offers, e.g. NoSave when the selected preset
 *              is going to be removed.
 * @return False if the user canceled the switch.
 */
bool can_select_printer_preset(
    PresetInteractor& preset_interactor,
    const std::string& printer_hw_config_id,
    const std::string& printer_preset_id,
    UnsavedChangesDialogMode mode = UnsavedChangesDialogMode::Full
);

/**
 * @brief Checks unsaved changes before PresetInteractor::select_printer_config().
 * @param material_types  The same as passed to PresetInteractor::select_printer_config().
 * @return False if the user canceled the switch.
 */
bool can_select_printer_config(
    PresetInteractor& preset_interactor,
    const std::string& hw_config_id,
    const PreferredMaterialTypes& material_types = {}
);

/**
 * @brief Checks unsaved changes before PresetInteractor::select_external_printer_config().
 * If a new hw config is going to be created, new configuration is evaluated without storing it.
 * @param material_types  The same as passed to PresetInteractor::select_external_printer_config().
 * @return False if the user canceled the switch.
 */
bool can_select_external_printer_config(
    PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer,
    const PreferredMaterialTypes& material_types = {}
);

/** @param mode  The same as for can_select_printer_preset(). */
bool can_select_print_preset(
    PresetInteractor& preset_interactor,
    const std::string& id,
    UnsavedChangesDialogMode mode = UnsavedChangesDialogMode::Full
);

bool can_select_tool_print_preset(
    PresetInteractor& preset_interactor,
    size_t tool_index,
    const std::string& id
);

/** @param mode  The same as for can_select_printer_preset(). */
bool can_select_material_preset(
    PresetInteractor& preset_interactor,
    size_t material_index,
    const std::string& id,
    UnsavedChangesDialogMode mode = UnsavedChangesDialogMode::Full
);

/**
 * @brief Checks unsaved changes before material presets of several slots are switched at once.
 * A single unsaved changes dialog is shown for all of them.
 * @param material_ids  New material preset id per material slot index.
 * @param mode          The same as for can_select_printer_preset().
 * @return False if the user canceled the switch.
 */
bool can_select_material_presets(
    PresetInteractor& preset_interactor,
    const std::map<size_t, std::string>& material_ids,
    UnsavedChangesDialogMode mode = UnsavedChangesDialogMode::Full
);

/**
 * @brief Checks unsaved changes before PresetInteractor::remove_user_preset() of @p plan.
 * Saving of the changes isn't offered, as changes saved under the name of the removed preset
 * would be removed together with it. For a material, all the slots the removed one is selected
 * in are checked.
 * @return False if the user canceled the removal or the plan isn't valid, see
 * PresetInteractor::is_user_preset_removal_plan_valid(). The user isn't asked then.
 */
bool can_remove_user_preset(
    PresetInteractor& preset_interactor,
    const UserPresetRemovalPlan& plan
);

/**
 * @brief Gives the values of the preset that a selected preset was selected from, without the
 * changes made in the selected preset.
 *
 * @param preset The kind of the selected preset and the index of its tool or material slot,
 * which must exist in the selected presets.
 */
const Domain::ConfigBox&
original_box(const PresetInteractor& preset_interactor, const PresetSwitchKindId& preset);

} // namespace PresetSelectionCheck

} // namespace Slic3r::Biz::Preset
