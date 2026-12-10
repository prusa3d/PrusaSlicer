#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"

#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionConfig.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionNames.hpp"
#include "Slic3r/Biz/Preset/IPresetDialogManager.hpp"
#include "Slic3r/Biz/I18N.hpp"

#include "Slic3r/Domain/Preset/EvaluatedPreset.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/FullConfigSLA.hpp"

#include <algorithm>
#include <iterator>
#include <ranges>
#include <span>

namespace Slic3r::Biz::Preset::PresetSelectionCheck {

using PresetsSwitchStates = IPresetDialogManager::PresetsSwitchStates;

/** @brief Get initial (without modifications) presets for selected_preset.
 *
 * @param ignore_printer        If true, then modifications in printer will be ignored
 * @param ignore_print          If true, then modifications in print will be ignored
 * @param ignore_tool_print     If true, then modifications in tool_print will be ignored
 * @param ignore_tool_material  If true, then modifications in tool_print will be ignored
 * @param indices               Indices of the intended tools/materials for which the preset is
 *                              checked. Check all tool/materials, when indices are empty
 */
static SelectedPresetPtrs original_presets(
    const PresetInteractor& preset_interactor,
    bool ignore_printer         = false,
    bool ignore_print           = false,
    bool ignore_tool_print      = false,
    bool ignore_tool_material   = false,
    std::span<const size_t> indices = {}
)
{
    auto& selected_preset = preset_interactor.selected_printer_preset();

    const auto& [printer_preset_ref, printer_is_runtime] = preset_interactor.get_printer_preset(
        selected_preset.hw_config.id,
        selected_preset.printer.id
    );
    const auto& [print_preset_ref, print_is_runtime] = preset_interactor.get_print_preset(
        selected_preset.hw_config.id,
        selected_preset.printer.id,
        selected_preset.print.id
    );

    std::vector<const Domain::Preset::EvaluatedToolPrintPreset::Preset*> tools;
    if (ignore_tool_print) {
        for (const auto& tool : selected_preset.tools)
            tools.emplace_back(&tool);
    } else {
        for (size_t i = 0, n = selected_preset.tools.size(); i < n; i++) {
            if ((!indices.empty() && std::ranges::find(indices, i) == indices.end())
                || !selected_preset.is_tool_enabled(i)
                || !selected_preset.has_tool_print_preset(i))
            {
                tools.emplace_back(&selected_preset.tools[i]);
                continue;
            }
            const auto& [ref, is_runtime] = preset_interactor.get_tool_print_preset(
                selected_preset.hw_config.id,
                selected_preset.printer.id,
                selected_preset.print.id,
                i,
                selected_preset.tools[i].id
            );
            tools.emplace_back(&ref.get());
        }
    }

    std::vector<const Domain::Preset::EvaluatedMaterialPreset::Preset*> materials;
    if (ignore_tool_material) {
        for (const auto& material : selected_preset.materials)
            materials.emplace_back(&material);
    } else {
        for (size_t i = 0, n = selected_preset.materials.size(); i < n; i++) {
            if (!indices.empty() && std::ranges::find(indices, i) == indices.end()) {
                materials.emplace_back(&selected_preset.materials[i]);
                continue;
            }
            const auto& [ref, is_runtime] = preset_interactor.get_material_preset(
                selected_preset.hw_config.id,
                selected_preset.printer.id,
                selected_preset.print.id,
                i,
                selected_preset.materials[i].id
            );
            materials.emplace_back(&ref.get());
        }
    }

    return SelectedPresetPtrs{
        .printer   = ignore_printer ? &selected_preset.printer : &printer_preset_ref.get(),
        .print     = ignore_print ? &selected_preset.print : &print_preset_ref.get(),
        .tools     = std::move(tools),
        .materials = std::move(materials)
    };
}

/**
 * @brief Get initial (without modifications) configuration for selected_preset, the parameters
 * are those of original_presets().
 */
static Domain::ConfigPack original_config(
    const PresetInteractor& preset_interactor,
    bool ignore_printer         = false,
    bool ignore_print           = false,
    bool ignore_tool_print      = false,
    bool ignore_tool_material   = false,
    std::span<const size_t> indices = {}
)
{
    const SelectedPresetPtrs presets = original_presets(
        preset_interactor,
        ignore_printer,
        ignore_print,
        ignore_tool_print,
        ignore_tool_material,
        indices
    );
    return presets.config();
}

/** @brief return list of keys of dirty options in selected_preset.
 *
 * @param ignore_printer        If true, then modifications in printer will be ignored
 * @param ignore_print          If true, then modifications in print will be ignored
 * @param ignore_tool_print     If true, then modifications in tool_print will be ignored
 * @param ignore_tool_material  If true, then modifications in tool_print will be ignored
 * @param indices               Indices of the intended tools/materials for which the preset is
 *                              checked. Check all tool/materials, when indices are empty
 */
static std::vector<std::string> dirty_options_in_selected_preset(
    const PresetInteractor& preset_interactor,
    bool ignore_printer         = false,
    bool ignore_print           = false,
    bool ignore_tool_print      = false,
    bool ignore_tool_material   = false,
    std::span<const size_t> indices = {}
)
{
    return dirty_options(
        original_config(
            preset_interactor,
            ignore_printer,
            ignore_print,
            ignore_tool_print
                || preset_interactor.selected_printer_preset().technology()
                    == Domain::PrinterTechnology::SLA,
            ignore_tool_material,
            indices
        ),
        preset_interactor.selected_printer_preset().config()
    );
}

/** @brief Detect if selected_preset is dirty.
 *
 * @param ignore_printer        If true, then modifications in printer will be ignored
 * @param ignore_print          If true, then modifications in print will be ignored
 * @param ignore_tool_print     If true, then modifications in tool_print will be ignored
 * @param ignore_tool_material  If true, then modifications in tool_print will be ignored
 * @param indices               Indices of the intended tools/materials for which the preset is
 *                              checked. Check all tool/materials, when indices are empty
 */
static bool is_dirty_selected_preset(
    const PresetInteractor& preset_interactor,
    bool ignore_printer         = false,
    bool ignore_print           = false,
    bool ignore_tool_print      = false,
    bool ignore_tool_material   = false,
    std::span<const size_t> indices = {}
)
{
    std::vector<std::string> diff_keys{dirty_options_in_selected_preset(
        preset_interactor,
        ignore_printer,
        ignore_print,
        ignore_tool_print,
        ignore_tool_material,
        indices
    )};
    SPDLOG_INFO("Diffs count: {} ", diff_keys.size());
    return !diff_keys.empty();
}

bool is_selected_printer_dirty(const PresetInteractor& preset_interactor)
{
    return is_dirty_selected_preset(preset_interactor, false, true, true, true);
}

// kust a wrappers for is_dirty_selected_preset()
bool is_selected_print_dirty(const PresetInteractor& preset_interactor)
{
    return is_dirty_selected_preset(preset_interactor, true, false, false, false);
}

bool is_selected_tool_print_dirty(const PresetInteractor& preset_interactor, size_t index)
{
    return is_dirty_selected_preset(preset_interactor, true, true, false, true, {&index, 1});
}

bool is_selected_material_dirty(const PresetInteractor& preset_interactor, size_t index)
{
    return is_dirty_selected_preset(preset_interactor, true, true, true, false, {&index, 1});
}

/** @brief Returns presets of the selected project given by @p ids. */
static SelectedPresetPtrs
get_presets_by_ids(const PresetInteractor& preset_interactor, const SelectedPresetIds& ids)
{
    return Preset::get_presets_by_ids(
        preset_interactor.evaluated_presets(),
        preset_interactor.selected_runtime_presets(),
        ids
    );
}

static PresetSelectionNames selected_preset_names(const PresetInteractor& preset_interactor)
{
    return get_presets_by_ids(preset_interactor, preset_interactor.selected_preset_ids()).names();
}

/** @brief Returns configuration and names of @p presets. */
static std::pair<Domain::ConfigPack, PresetSelectionNames>
config_and_names(const SelectedPresetPtrs& presets)
{
    return {presets.config(), presets.names()};
}

static std::string dialog_name()
{
    return Biz::_u8L("Switching presets: unsaved changes");
}

/**
 * @brief Shows unsaved changes dialog for switching to @p presets_new
 * and stores the user's decision in @p preset_interactor.
 *
 * @param config_original   Initial configuration of the presets which are going to be switched.
 * @param presets_new       Presets which are going to be selected. When nullptr (e.g. printer
 *                          technology is changed), new configuration isn't shown in the dialog.
 * @param mode              What the dialog offers.
 * @return False if the user canceled the switch.
 */
static bool resolve_unsaved_changes(
    PresetInteractor& preset_interactor,
    const Domain::ConfigPack& config_original,
    const SelectedPresetPtrs* presets_new,
    bool new_printer_has_multiple_extruders = false,
    UnsavedChangesDialogMode mode           = UnsavedChangesDialogMode::Full
)
{
    std::optional<std::pair<Domain::ConfigPack, PresetSelectionNames>> config_and_names_new;
    if (presets_new != nullptr)
        config_and_names_new = config_and_names(*presets_new);

    PresetsSwitchStates exit_states =
        preset_interactor.dialog_manager()->show_unsaved_changes_dialog(
            dialog_name(),
            config_original,
            preset_interactor.selected_printer_preset().config(),
            config_and_names_new ? &config_and_names_new->first : nullptr,
            selected_preset_names(preset_interactor),
            config_and_names_new ? config_and_names_new->second : PresetSelectionNames(),
            preset_interactor,
            new_printer_has_multiple_extruders,
            mode
        );

    const bool ret = !exit_states.empty();
    preset_interactor.set_unsaved_changes(std::move(exit_states));
    return ret;
}

static bool has_multiple_extruders(const Domain::Preset::HwPrinterConfig& hw_config)
{
    return Domain::Preset::get_feature<bool>(hw_config.features, "multi_extruder").value_or(false);
}

/**
 * @brief Shows unsaved changes dialog for switching to a printer with @p hw_config.
 * @param get_presets_new  Returns presets which are going to be selected. It isn't called
 *                         if printer technology is changed (new configuration isn't shown then).
 * @param mode             What the dialog offers.
 */
template <typename GetPresetsFn>
static bool resolve_printer_switch(
    PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& hw_config,
    GetPresetsFn&& get_presets_new,
    UnsavedChangesDialogMode mode = UnsavedChangesDialogMode::Full
)
{
    const bool multi_extruder = has_multiple_extruders(hw_config);

    // if printer technology is changed, there is no need to get new selected configuration
    // and show it in dialog
    if (preset_interactor.selected_printer_preset().technology() != hw_config.technology) {
        return resolve_unsaved_changes(
            preset_interactor,
            original_config(preset_interactor),
            nullptr,
            multi_extruder,
            mode
        );
    }

    const SelectedPresetPtrs presets_new = get_presets_new();
    return resolve_unsaved_changes(
        preset_interactor,
        original_config(preset_interactor),
        &presets_new,
        multi_extruder,
        mode
    );
}

/** @brief Same as can_select_printer_preset(), but without the check of the dirty state. */
static bool resolve_printer_preset_switch(
    PresetInteractor& preset_interactor,
    const std::string& printer_hw_config_id,
    const std::string& printer_preset_id,
    const PreferredMaterialTypes& material_types = {},
    UnsavedChangesDialogMode mode                = UnsavedChangesDialogMode::Full
)
{
    return resolve_printer_switch(
        preset_interactor,
        preset_interactor.get_printer_config(printer_hw_config_id).first.get(),
        [&]
        {
            return get_presets_by_ids(
                preset_interactor,
                preset_interactor.get_preset_ids_after_selection(
                    printer_hw_config_id,
                    printer_preset_id,
                    {},
                    material_types
                )
            );
        },
        mode
    );
}

bool can_select_printer_preset(
    PresetInteractor& preset_interactor,
    const std::string& printer_hw_config_id,
    const std::string& printer_preset_id,
    UnsavedChangesDialogMode mode
)
{
    if (!is_dirty_selected_preset(preset_interactor))
        return true;

    return resolve_printer_preset_switch(
        preset_interactor,
        printer_hw_config_id,
        printer_preset_id,
        {},
        mode
    );
}

/** @brief Same as can_select_printer_config(), but without the check of the dirty state. */
static bool resolve_printer_config_switch(
    PresetInteractor& preset_interactor,
    const std::string& hw_config_id,
    const PreferredMaterialTypes& material_types
)
{
    // Presets are refilled even when the same hw config is selected,
    // so the unsaved changes have to be resolved too.
    return resolve_printer_preset_switch(
        preset_interactor,
        hw_config_id,
        preset_interactor.printer_preset_id_for_hw_config(hw_config_id),
        material_types
    );
}

bool can_select_printer_config(
    PresetInteractor& preset_interactor,
    const std::string& hw_config_id,
    const PreferredMaterialTypes& material_types
)
{
    if (!is_dirty_selected_preset(preset_interactor))
        return true;

    return resolve_printer_config_switch(preset_interactor, hw_config_id, material_types);
}

bool can_select_external_printer_config(
    PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer,
    const PreferredMaterialTypes& material_types
)
{
    if (!is_dirty_selected_preset(preset_interactor))
        return true;

    if (const std::optional<std::string> hw_config_id =
            preset_interactor.find_external_printer_config(printer))
    {
        return resolve_printer_config_switch(preset_interactor, *hw_config_id, material_types);
    }

    // A new hw config is created on selection. Its presets are evaluated without storing them
    // to get the new presets for the dialog.
    const tl::expected<Domain::Preset::HwPrinterConfig, std::string> hw_config =
        preset_interactor.evaluate_external_printer_config(printer);
    if (!hw_config.has_value())
        return true; // The selection fails, so presets aren't switched.

    const std::optional<NewHwConfigPresets> new_presets =
        preset_interactor.evaluate_new_hw_config(*hw_config);
    if (!new_presets.has_value())
        return true; // The selection fails, so presets aren't switched.

    return resolve_printer_switch(
        preset_interactor,
        new_presets->hw_config,
        [&]
        {
            // a new hw config has no runtime presets
            const std::string printer_preset_id = preset_interactor.printer_preset_id_for_hw_config(
                PrinterPresetProjectView{
                    new_presets->evaluated_presets,
                    no_runtime_presets(),
                    new_presets->hw_config.id
                }
            );
            // returned presets point into new_presets, which outlives the dialog
            return get_presets_by_ids(
                new_presets->evaluated_presets,
                no_runtime_presets(),
                preset_interactor.get_preset_ids_after_selection(
                    *new_presets,
                    printer_preset_id,
                    {},
                    material_types
                )
            );
        }
    );
}

bool can_select_print_preset(
    PresetInteractor& preset_interactor,
    const std::string& print_id,
    UnsavedChangesDialogMode mode
)
{
    if (!is_selected_print_dirty(preset_interactor))
        return true;

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    const SelectedPresetPtrs presets_new = get_presets_by_ids(
        preset_interactor,
        preset_interactor.get_preset_ids_after_selection(
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            print_id
        )
    );
    return resolve_unsaved_changes(
        preset_interactor,
        original_config(preset_interactor, true),
        &presets_new,
        false,
        mode
    );
}

bool can_select_tool_print_preset(
    PresetInteractor& preset_interactor,
    size_t tool_index,
    const std::string& tool_print_id
)
{
    if (!is_selected_tool_print_dirty(preset_interactor, tool_index))
        return true;

    // only the tool print preset is switched, other presets stay selected
    SelectedPresetIds ids_new        = preset_interactor.selected_preset_ids();
    ids_new.tool_ids.at(tool_index) = tool_print_id;
    const SelectedPresetPtrs presets_new = get_presets_by_ids(preset_interactor, ids_new);
    return resolve_unsaved_changes(
        preset_interactor,
        original_config(preset_interactor, true, true, false, true, {&tool_index, 1}),
        &presets_new
    );
}

bool can_select_material_preset(
    PresetInteractor& preset_interactor,
    size_t material_index,
    const std::string& material_id,
    UnsavedChangesDialogMode mode
)
{
    return can_select_material_presets(
        preset_interactor,
        {{material_index, material_id}},
        mode
    );
}

bool can_select_material_presets(
    PresetInteractor& preset_interactor,
    const std::map<size_t, std::string>& material_ids,
    UnsavedChangesDialogMode mode
)
{
    std::vector<size_t> indices;
    indices.reserve(material_ids.size());
    std::ranges::copy(material_ids | std::views::keys, std::back_inserter(indices));

    if (!is_dirty_selected_preset(preset_interactor, true, true, true, false, indices))
        return true;

    // only the material presets are switched, other presets stay selected
    SelectedPresetIds ids_new = preset_interactor.selected_preset_ids();
    for (const auto& [material_index, material_id] : material_ids)
        ids_new.material_ids.at(material_index) = material_id;
    const SelectedPresetPtrs presets_new = get_presets_by_ids(preset_interactor, ids_new);
    return resolve_unsaved_changes(
        preset_interactor,
        original_config(preset_interactor, true, true, true, false, indices),
        &presets_new,
        false,
        mode
    );
}

bool can_remove_user_preset(PresetInteractor& preset_interactor, const UserPresetRemovalPlan& plan)
{
    if (!preset_interactor.is_user_preset_removal_plan_valid(plan))
        return false;

    // Saving is not offered: changes saved under the name of the removed preset would be removed
    // together with it.
    constexpr auto mode = UnsavedChangesDialogMode::NoSave;
    if (Domain::Preset::is_printer(plan.kind)) {
        return can_select_printer_preset(
            preset_interactor,
            preset_interactor.selected_printer_preset().hw_config.id,
            plan.ids_to_select.begin()->second,
            mode
        );
    }
    if (Domain::Preset::is_print(plan.kind)) {
        return can_select_print_preset(
            preset_interactor,
            plan.ids_to_select.begin()->second,
            mode
        );
    }
    // The removed material is switched in all the slots it is selected in.
    return can_select_material_presets(preset_interactor, plan.ids_to_select, mode);
}

const Domain::ConfigBox&
original_box(const PresetInteractor& preset_interactor, const PresetSwitchKindId& preset)
{
    const SelectedPresetPtrs presets_original = original_presets(preset_interactor);
    const std::size_t index                   = preset.id.value_or(0);
    if (Domain::Preset::is_printer(preset.kind)) {
        return presets_original.printer->config_box();
    }

    if (Domain::Preset::is_print(preset.kind)) {
        return presets_original.print->config_box();
    }

    if (Domain::Preset::is_tool_print(preset.kind)) {
        return presets_original.tools.at(index)->config_box();
    }

    ASSERT(Domain::Preset::is_material(preset.kind));
    return presets_original.materials.at(index)->config_box();
}

} // namespace Slic3r::Biz::Preset::PresetSelectionCheck
