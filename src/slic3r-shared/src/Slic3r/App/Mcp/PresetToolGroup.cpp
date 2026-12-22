#include "Slic3r/App/Mcp/PresetToolGroup.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <boost/algorithm/string/predicate.hpp>
#include <fmt/format.h>
#include <magic_enum/magic_enum.hpp>

#include "PrinterUtils.hpp"
#include "ToolJsonUtils.hpp"
#include "Slic3r/Assert.hpp"
#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/Preset/IPresetDialogManager.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;
using Biz::Preset::PresetDiffOperation;
using Biz::Preset::PresetInteractor;
using Biz::Preset::PresetsSwitchStates;
using Biz::Preset::PresetSwitchKindId;
using Biz::Preset::PresetSwitchState;
using Biz::Preset::PresetSelectionCheck::filter_diff_keys;
using Domain::Preset::PresetKind;
using Domain::Preset::SelectedPreset;

namespace {

constexpr std::size_t preset_kind_count = 4;

/**
 * @brief The name of a kind of presets, which stands for the kind of either printer technology.
 */
struct PresetKindName
{
    std::string_view name;
    /// Gives the kind of this name for the technology of the printer.
    PresetKind (*kind_of_technology)(Domain::PrinterTechnology technology);
    /// Tells whether a kind of either technology has this name.
    bool (*has_name)(PresetKind kind);
};

constexpr std::array<PresetKindName, preset_kind_count> preset_kind_names{{
    {"printer", &Domain::Preset::printer_kind, &Domain::Preset::is_printer},
    {"print", &Domain::Preset::print_kind, &Domain::Preset::is_print},
    {"tool_print", &Domain::Preset::tool_print_kind, &Domain::Preset::is_tool_print},
    {"material", &Domain::Preset::material_kind, &Domain::Preset::is_material},
}};

constexpr const char* refuse_changed_values   = "refuse";
constexpr const char* discard_changed_values  = "discard";
constexpr const char* transfer_changed_values = "transfer";

constexpr const char* changed_values_description =
    "What happens with the values that were changed in the presets that the call replaces. "
    "With refuse the call ends with their list, with discard they are thrown away.";

constexpr const char* preset_changed_values_description =
    "What happens with the values that were changed in the presets that the call replaces. "
    "With refuse the call ends with their list, with discard they are thrown away, with "
    "transfer they are written to the presets that the call selects.";

constexpr const char* kind_description =
    "The kind of the presets. A printer preset holds the settings of the printer, a print preset "
    "the settings of the print, a tool_print preset the print settings of one tool of a printer "
    "with several tools, a material preset the settings of the filament in one material slot. "
    "An SLA printer has one material slot for the resin and no tool_print presets.";

constexpr const char* index_description =
    "The tool for the kind tool_print and the material slot for the kind material. "
    "The first one is 0. Not used for the other kinds.";

/**
 * @brief Reads the kind from an argument that passed the validation against the list of kinds.
 *
 * @param technology The technology of the printer whose presets the kind is for.
 */
PresetKind
preset_kind_from_json(const nlohmann::json& kind_name, const Domain::PrinterTechnology technology)
{
    const std::string& name = kind_name.get_ref<const std::string&>();
    return std::ranges::find(preset_kind_names, name, &PresetKindName::name)
        ->kind_of_technology(technology);
}

/**
 * @brief Finds why the kind and the index can not be used with the selected presets.
 */
std::optional<std::string> find_preset_kind_error(
    const SelectedPreset& selected_presets,
    const PresetKind kind,
    const std::size_t index
)
{
    if (Domain::Preset::is_tool_print(kind)) {
        if (!has_print_settings_per_tool(selected_presets.hw_config)) {
            return "The selected printer has no presets of the kind tool_print.";
        }

        if (index >= selected_presets.tools.size()) {
            return fmt::format("The printer has only {} tools.", selected_presets.tools.size());
        }
    }

    if (Domain::Preset::is_material(kind) && index >= selected_presets.materials.size()) {
        return fmt::
            format("The printer has only {} material slots.", selected_presets.materials.size());
    }

    return std::nullopt;
}

template <typename Preset>
nlohmann::json selected_preset_to_json(const Preset& preset)
{
    nlohmann::json selected_preset = nlohmann::json::object();
    selected_preset["id"]          = preset.id;
    selected_preset["name"]        = preset.name;
    return selected_preset;
}

template <typename Preset>
nlohmann::json selected_presets_to_json(const std::vector<Preset>& presets)
{
    nlohmann::json selected_presets = nlohmann::json::array();
    for (const Preset& preset : presets) {
        selected_presets.push_back(selected_preset_to_json(preset));
    }

    return selected_presets;
}

nlohmann::json selected_presets_to_json(const SelectedPreset& selected_presets)
{
    nlohmann::json presets      = nlohmann::json::object();
    presets["printer_preset"]   = selected_preset_to_json(selected_presets.printer);
    presets["print_preset"]     = selected_preset_to_json(selected_presets.print);
    presets["material_presets"] = selected_presets_to_json(selected_presets.materials);
    if (has_print_settings_per_tool(selected_presets.hw_config)) {
        presets["tool_print_presets"] = selected_presets_to_json(selected_presets.tools);
    }

    return presets;
}

/**
 * @brief Lists the presets of a range whose name contains the searched text.
 */
template <typename PresetRange>
nlohmann::json presets_to_json(
    PresetRange&& presets,
    const std::string& selected_preset_id,
    const std::string& searched_text
)
{
    nlohmann::json listed_presets = nlohmann::json::array();
    for (const auto& [preset_reference, is_from_project] : presets) {
        const auto& preset = preset_reference.get();
        if (!boost::icontains(preset.name, searched_text)) {
            continue;
        }

        nlohmann::json listed_preset = nlohmann::json::object();
        listed_preset["id"]          = preset.id;
        listed_preset["name"]        = preset.name;
        listed_preset["origin"]      = magic_enum::enum_name(preset.origin);
        listed_preset["is_selected"] = preset.id == selected_preset_id;
        listed_presets.push_back(std::move(listed_preset));
    }

    return listed_presets;
}

template <typename PresetRange>
bool is_empty(PresetRange&& presets)
{
    return presets.begin() == presets.end();
}

/**
 * @brief Tells whether a print preset offers a preset for every tool and every material slot,
 * because the selection of a printer model or a printer or print preset selects them again.
 */
bool has_presets_for_all_tools_and_slots(
    const PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer_config,
    const std::string& printer_preset_id,
    const std::string& print_preset_id
)
{
    // The interactor gives the tools of an SLA printer no presets.
    const std::size_t tool_count =
        printer_config.technology == Domain::PrinterTechnology::SLA ? 0 : printer_config.tool_count;
    for (std::size_t tool_index = 0; tool_index < tool_count; ++tool_index) {
        if (is_empty(preset_interactor.get_tool_print_presets(
                printer_config.id,
                printer_preset_id,
                print_preset_id,
                tool_index
            )))
        {
            return false;
        }
    }

    const std::size_t material_slot_count = printer_config.material_slot_count();
    for (std::size_t slot_index = 0; slot_index < material_slot_count; ++slot_index) {
        if (is_empty(preset_interactor.get_material_presets(
                printer_config.id,
                printer_preset_id,
                print_preset_id,
                slot_index
            )))
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief Tells whether every print preset of a printer preset can be selected with it.
 */
bool has_usable_print_presets(
    const PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer_config,
    const std::string& printer_preset_id
)
{
    bool has_print_preset = false;
    for (const auto& [print_preset, is_from_project] :
         preset_interactor.get_print_presets(printer_config.id, printer_preset_id))
    {
        has_print_preset = true;
        if (!has_presets_for_all_tools_and_slots(
                preset_interactor,
                printer_config,
                printer_preset_id,
                print_preset.get().id
            ))
        {
            return false;
        }
    }

    return has_print_preset;
}

/**
 * @brief Finds why a printer model can not be selected. The interactor ends the application without
 * a printer preset of the vendor or with the name of the selected one, or without presets below it.
 */
std::optional<std::string> find_printer_model_error(
    const PresetInteractor& preset_interactor,
    const SelectedPreset& selected_presets,
    const Domain::Preset::HwPrinterConfig& printer_model
)
{
    if (printer_model.technology == Domain::PrinterTechnology::FFF && printer_model.tool_count == 0)
    {
        return "The printer model has no tools.";
    }

    bool has_printer_preset_to_select = false;
    for (const auto& [printer_preset_reference, is_from_project] :
         preset_interactor.get_printer_presets(printer_model.id))
    {
        const Domain::Preset::EvaluatedPrinterPreset::Preset& printer_preset =
            printer_preset_reference.get();
        has_printer_preset_to_select = has_printer_preset_to_select
            || printer_preset.origin == Domain::Preset::PresetOrigin::System
            || printer_preset.short_name() == selected_presets.printer.short_name();
        if (!has_usable_print_presets(preset_interactor, printer_model, printer_preset.id)) {
            return "The presets of the printer model are not complete.";
        }
    }

    if (!has_printer_preset_to_select) {
        return "The printer model has no printer preset.";
    }

    return std::nullopt;
}

/**
 * @brief Tells whether the model is in the list that the sidebar shows, the only models that the
 * interactor selects.
 */
bool is_printer_model_offered(
    const Biz::Preset::PresetItemObservableList& offered_models,
    const std::string& printer_model_id
)
{
    for (std::size_t index = 0; index < offered_models.items().size(); ++index) {
        if (offered_models.items().at(index).hw_printer_config_id == printer_model_id) {
            return true;
        }
    }

    return false;
}

nlohmann::json printer_model_to_json(const Domain::Preset::HwPrinterConfig& printer_model)
{
    nlohmann::json model = nlohmann::json::object();
    model["id"]          = printer_model.id;
    model["name"]        = printer_model.name;
    return model;
}

/**
 * @brief Lists the selected presets that the selection of a preset replaces. A new printer preset
 * replaces all of them and a new print preset also those of the tools and the materials.
 */
std::vector<Biz::Preset::PresetSwitchKindId> find_replaced_presets(
    const SelectedPreset& selected_presets,
    const PresetKind kind,
    const std::size_t index
)
{
    if (Domain::Preset::is_tool_print(kind) || Domain::Preset::is_material(kind)) {
        return {{kind, index}};
    }

    const Domain::PrinterTechnology technology = selected_presets.technology();
    std::vector<Biz::Preset::PresetSwitchKindId> replaced_presets;
    if (Domain::Preset::is_printer(kind)) {
        replaced_presets.push_back({kind});
    }

    replaced_presets.push_back({Domain::Preset::print_kind(technology)});
    for (std::size_t tool_index = 0; tool_index < selected_presets.tools.size(); ++tool_index) {
        replaced_presets.push_back({Domain::Preset::tool_print_kind(technology), tool_index});
    }

    for (std::size_t slot_index = 0; slot_index < selected_presets.materials.size(); ++slot_index) {
        replaced_presets.push_back({Domain::Preset::material_kind(technology), slot_index});
    }

    return replaced_presets;
}

/**
 * @brief One value of a selected preset that differs from the preset that it was selected from.
 */
struct PresetChangedValue
{
    /// The kind of the preset and the index of its tool or material slot.
    PresetSwitchKindId preset;
    std::string key;
    /// Whether the option replaces a value of another preset there, as a tool or a material can.
    bool is_override{false};
    /// The value of the original preset, none for an override that is turned off.
    std::optional<Domain::ConfigItem> original_item;
    /// The changed value, none for an override that is turned off.
    std::optional<Domain::ConfigItem> changed_item;
};

/**
 * @brief The values of a selected preset and of the preset that it was selected from.
 */
struct PresetBoxes
{
    const Domain::ConfigBox* selected_box{nullptr};
    const Domain::ConfigBox* original_box{nullptr};
};

PresetBoxes
find_preset_boxes(const PresetInteractor& preset_interactor, const PresetSwitchKindId& preset)
{
    const SelectedPreset& selected_preset = preset_interactor.selected_printer_preset();
    const Domain::ConfigBox& original_preset_box =
        Biz::Preset::PresetSelectionCheck::original_box(preset_interactor, preset);
    const std::size_t index = preset.id.value_or(0);
    if (Domain::Preset::is_printer(preset.kind)) {
        return PresetBoxes{&selected_preset.printer.config_box(), &original_preset_box};
    }

    if (Domain::Preset::is_print(preset.kind)) {
        return PresetBoxes{&selected_preset.print.config_box(), &original_preset_box};
    }

    if (Domain::Preset::is_tool_print(preset.kind)) {
        return PresetBoxes{&selected_preset.tools.at(index).config_box(), &original_preset_box};
    }

    return PresetBoxes{&selected_preset.materials.at(index).config_box(), &original_preset_box};
}

std::optional<Domain::ConfigItem> to_optional_item(const Domain::ConfigItem* item)
{
    return item != nullptr ? std::optional<Domain::ConfigItem>(*item) : std::nullopt;
}

/**
 * @brief Finds the values that were changed in the given selected presets, which are lost
 * when another preset is selected in their place. The options that are hidden from the user
 * are left out.
 *
 * @param presets The selected presets to look at. The index of a tool or of a material slot
 * must exist in the selected presets.
 */
std::vector<PresetChangedValue> find_changed_values(
    const PresetInteractor& preset_interactor,
    const std::vector<PresetSwitchKindId>& presets
)
{
    std::vector<PresetChangedValue> changed_values;
    for (const PresetSwitchKindId& preset : presets) {
        const PresetBoxes boxes = find_preset_boxes(preset_interactor, preset);

        std::vector<std::string> changed_keys = boxes.selected_box->diff_keys(*boxes.original_box);
        filter_diff_keys(*boxes.selected_box, changed_keys);
        for (const std::string& key : changed_keys) {
            const Domain::ConfigItem* selected_item = boxes.selected_box->items.find(key);
            const bool is_override                  = selected_item == nullptr;
            changed_values.push_back(
                PresetChangedValue{
                    .preset        = preset,
                    .key           = key,
                    .is_override   = is_override,
                    .original_item = is_override ?
                        boxes.original_box->overrides.get(key) :
                        to_optional_item(boxes.original_box->items.find(key)),
                    .changed_item  = is_override ?
                         boxes.selected_box->overrides.get(key) :
                         to_optional_item(selected_item),
                }
            );
        }
    }

    return changed_values;
}

/**
 * @brief Makes the answer that the dialog about unsaved changes gives when the user transfers
 * all the changed values to the presets selected next. Pass it to set_unsaved_changes of the
 * preset interactor before the selection.
 */
PresetsSwitchStates make_transfer_states(const std::vector<PresetChangedValue>& changed_values)
{
    PresetsSwitchStates states;
    for (const PresetChangedValue& changed_value : changed_values) {
        PresetSwitchState& state =
            states
                .try_emplace(
                    changed_value.preset,
                    PresetSwitchState{.operation = PresetDiffOperation::Transfer}
                )
                .first->second;
        if (changed_value.is_override) {
            // An override without a value is turned off in the new preset too.
            state.overrides.emplace(
                changed_value.key,
                changed_value.changed_item.has_value() ?
                    std::optional<Domain::ConfigValue>(changed_value.changed_item->value()) :
                    std::nullopt
            );
        } else if (changed_value.changed_item.has_value()) {
            state.items.emplace(changed_value.key, changed_value.changed_item->value());
        }
    }

    return states;
}

std::string_view replaced_kind_name(const PresetKind kind)
{
    const auto preset_kind_name = std::ranges::find_if(
        preset_kind_names,
        [kind](const PresetKindName& named_kind) { return named_kind.has_name(kind); }
    );
    // The replaced presets are only of the kinds in the table.
    ASSERT(preset_kind_name != preset_kind_names.end());
    if (preset_kind_name == preset_kind_names.end()) {
        return preset_kind_names.back().name;
    }

    return preset_kind_name->name;
}

nlohmann::json item_to_json(const std::optional<Domain::ConfigItem>& item)
{
    return item.has_value() ? config_value_to_json(*item) : nlohmann::json(nullptr);
}

/**
 * @brief Lists the changed values for a client. A value is null when a tool or a material
 * does not replace the option of the print preset.
 */
nlohmann::json changed_values_to_json(const std::vector<PresetChangedValue>& changed_values)
{
    nlohmann::json listed_values = nlohmann::json::array();
    for (const PresetChangedValue& changed_value : changed_values) {
        nlohmann::json listed_value = nlohmann::json::object();
        listed_value["kind"]        = replaced_kind_name(changed_value.preset.kind);
        if (changed_value.preset.id.has_value()) {
            listed_value["index"] = *changed_value.preset.id;
        }

        listed_value["key"]            = changed_value.key;
        listed_value["original_value"] = item_to_json(changed_value.original_item);
        listed_value["changed_value"]  = item_to_json(changed_value.changed_item);
        listed_values.push_back(std::move(listed_value));
    }

    return listed_values;
}

CallToolResult make_changed_values_refusal(
    const std::vector<PresetChangedValue>& changed_values,
    const bool can_transfer
)
{
    return CallToolResult::error(
        fmt::format(
            "The presets that this call replaces have changed values, which would be lost. "
            "Call the tool again with changed_values set to discard to throw them away{}. "
            "The changed values are {}",
            can_transfer ? " or to transfer to write them to the newly selected presets" : "",
            changed_values_to_json(changed_values).dump()
        )
    );
}

const std::string& selected_preset_id(
    const SelectedPreset& selected_presets,
    const PresetKind kind,
    const std::size_t index
)
{
    if (Domain::Preset::is_printer(kind)) {
        return selected_presets.printer.id;
    }

    if (Domain::Preset::is_print(kind)) {
        return selected_presets.print.id;
    }

    if (Domain::Preset::is_tool_print(kind)) {
        return selected_presets.tools[index].id;
    }

    return selected_presets.materials[index].id;
}

} // namespace

PresetToolGroup::PresetToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{}

void PresetToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "list_printer_models",
            .title = "List printer models",
            .description =
                "Lists the printer models that the selected printer group can be switched to, "
                "with their ids. A model is a printer with its nozzle and its other hardware. "
                "The technology is FFF for an FDM printer and SLA for a resin printer. "
                "The ids are valid only until PrusaSlicer is closed. A model that is not "
                "selectable has the reason. The presets below the selected model are listed by "
                "list_presets.",
            .parameters  = {ToolParameter{
                 .name          = "search",
                 .description   = "Lists only the models whose name contains this text.",
                 .value_schema  = Biz::Mcp::string_value(),
                 .default_value = "",
            }},
            .annotations = {.read_only_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return list_printer_models(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "select_printer_model",
            .title = "Select printer model",
            .description =
                "Switches the selected printer group to another printer model by its id from "
                "list_printer_models. It selects the printer, print, tool and material presets "
                "of the new model, so the values that were changed in the selected presets are "
                "lost. The call is refused with the list of such values, unless changed_values "
                "is discard. The new model can also be of the other technology, FDM or SLA. "
                "The objects stay where they are, so on a smaller bed they can be "
                "outside of it. Returns the model and the presets that are selected after the "
                "call. An undo selects the earlier model again.",
            .parameters =
                {ToolParameter{
                     .name         = "id",
                     .description  = "The id of the printer model from list_printer_models.",
                     .value_schema = Biz::Mcp::string_value(),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "changed_values",
                     .description  = changed_values_description,
                     .value_schema = Biz::Mcp::
                         enumeration_value({refuse_changed_values, discard_changed_values}),
                     .default_value = refuse_changed_values,
                 }},
            .annotations = {.destructive_hint = true, .idempotent_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return select_printer_model(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "list_presets",
            .title = "List presets",
            .description =
                "Lists the presets of one kind that can be selected for the selected printer "
                "group, with their ids. The origin Runtime means that the preset came with the "
                "project file. The presets that are selected now are also part of get_state.",
            .parameters =
                {ToolParameter{
                     .name        = "kind",
                     .description = kind_description,
                     .value_schema =
                         Biz::Mcp::enumeration_value(collect_item_names(preset_kind_names)),
                     .required = true,
                 },
                 ToolParameter{
                     .name          = "index",
                     .description   = index_description,
                     .value_schema  = Biz::Mcp::integer_value(0),
                     .default_value = 0,
                 },
                 ToolParameter{
                     .name          = "search",
                     .description   = "Lists only the presets whose name contains this text.",
                     .value_schema  = Biz::Mcp::string_value(),
                     .default_value = "",
                 }},
            .annotations = {.read_only_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return list_presets(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "select_preset",
            .title = "Select preset",
            .description =
                "Selects a preset for the selected printer group by its id from list_presets. "
                "A new printer preset selects the print, tool and material presets again and "
                "a new print preset selects the tool and material presets again. "
                "Returns the presets that are selected after the call. "
                "The values that were changed in the replaced presets would be lost. So the "
                "call is refused with the list of such values, unless changed_values says to "
                "discard them or to transfer them to the newly selected presets. "
                "An undo does not select the earlier preset again.",
            .parameters =
                {ToolParameter{
                     .name        = "kind",
                     .description = kind_description,
                     .value_schema =
                         Biz::Mcp::enumeration_value(collect_item_names(preset_kind_names)),
                     .required = true,
                 },
                 ToolParameter{
                     .name         = "id",
                     .description  = "The id of the preset from list_presets.",
                     .value_schema = Biz::Mcp::string_value(),
                     .required     = true,
                 },
                 ToolParameter{
                     .name          = "index",
                     .description   = index_description,
                     .value_schema  = Biz::Mcp::integer_value(0),
                     .default_value = 0,
                 },
                 ToolParameter{
                     .name         = "changed_values",
                     .description  = preset_changed_values_description,
                     .value_schema = Biz::Mcp::enumeration_value(
                         {refuse_changed_values, discard_changed_values, transfer_changed_values}
                     ),
                     .default_value = refuse_changed_values,
                 }},
            .annotations = {.destructive_hint = true, .idempotent_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return select_preset(arguments); },
        }
    );
}

CallToolResult PresetToolGroup::list_printer_models(const nlohmann::json& arguments) const
{
    const PresetInteractor& preset_interactor = m_project_interactor.preset_interactor();
    const SelectedPreset& selected_presets    = preset_interactor.selected_printer_preset();
    const std::string& searched_text = arguments.at("search").get_ref<const std::string&>();

    nlohmann::json printer_models = nlohmann::json::array();
    for (const auto& [printer_model_reference, is_from_project] :
         preset_interactor.get_printer_configs())
    {
        const Domain::Preset::HwPrinterConfig& printer_model = printer_model_reference.get();
        if (!boost::icontains(printer_model.name, searched_text)) {
            continue;
        }

        const std::optional<std::string> model_error =
            find_printer_model_error(preset_interactor, selected_presets, printer_model);

        nlohmann::json listed_model         = printer_model_to_json(printer_model);
        listed_model["summary"]             = preset_interactor.ui_hw_config_summary(printer_model);
        listed_model["technology"]          = magic_enum::enum_name(printer_model.technology);
        listed_model["tool_count"]          = printer_model.tool_count;
        listed_model["material_slot_count"] = printer_model.material_slot_count();
        listed_model["is_from_project_file"] = is_from_project;
        listed_model["is_selected"]          = printer_model.id == selected_presets.hw_config.id;
        listed_model["is_selectable"]        = !model_error.has_value();
        if (model_error.has_value()) {
            listed_model["reason"] = *model_error;
        }

        printer_models.push_back(std::move(listed_model));
    }

    nlohmann::json listed_models    = nlohmann::json::object();
    listed_models["printer_models"] = std::move(printer_models);
    return CallToolResult::success(listed_models);
}

CallToolResult PresetToolGroup::select_printer_model(const nlohmann::json& arguments) const
{
    PresetInteractor& preset_interactor    = m_project_interactor.preset_interactor();
    const SelectedPreset& selected_presets = preset_interactor.selected_printer_preset();
    const std::string& printer_model_id    = arguments.at("id").get_ref<const std::string&>();
    const Domain::Preset::HwPrinterConfig* printer_model =
        preset_interactor
            .get_printer_config_unsafe(m_project_interactor.selected_project_id(), printer_model_id)
            .first;
    if (printer_model == nullptr
        || !is_printer_model_offered(preset_interactor.printer_configs(), printer_model_id))
    {
        return CallToolResult::error(
            fmt::format(
                "There is no printer model with the id {}. Call list_printer_models, the ids "
                "change when PrusaSlicer starts.",
                printer_model_id
            )
        );
    }

    if (std::optional<std::string> model_error =
            find_printer_model_error(preset_interactor, selected_presets, *printer_model))
    {
        return CallToolResult::error(std::move(*model_error));
    }

    // Selecting the selected model again would only throw away the changed values.
    if (printer_model_id != selected_presets.hw_config.id) {
        const std::vector<PresetChangedValue> changed_values = find_changed_values(
            preset_interactor,
            find_replaced_presets(
                selected_presets,
                Domain::Preset::printer_kind(selected_presets.technology()),
                0
            )
        );
        if (!changed_values.empty() && arguments.at("changed_values") == refuse_changed_values) {
            return make_changed_values_refusal(changed_values, false);
        }

        // An answer that the user gave to the dialog about changed values must not apply here.
        preset_interactor.set_unsaved_changes({});
        preset_interactor.select_printer_config(printer_model_id, {}, true);
        // The physical printer of the group must fit the new model, or none is selected.
        m_project_interactor.physical_printer_interactor().select_default();
        m_project_interactor.undo_provider().take_snapshot(
            Biz::UndoSnapshotType::SelectPrinterPreset
        );
    }

    nlohmann::json selected_model   = selected_presets_to_json(selected_presets);
    selected_model["printer_model"] = printer_model_to_json(selected_presets.hw_config);
    return CallToolResult::success(selected_model);
}

CallToolResult PresetToolGroup::list_presets(const nlohmann::json& arguments) const
{
    const PresetInteractor& preset_interactor = m_project_interactor.preset_interactor();
    const SelectedPreset& selected_presets    = preset_interactor.selected_printer_preset();
    const PresetKind kind =
        preset_kind_from_json(arguments.at("kind"), selected_presets.technology());
    const std::size_t index              = arguments.at("index").get<std::size_t>();
    const std::string& searched_text     = arguments.at("search").get_ref<const std::string&>();
    const std::string& printer_config_id = selected_presets.hw_config.id;
    if (std::optional<std::string> kind_error =
            find_preset_kind_error(selected_presets, kind, index))
    {
        return CallToolResult::error(std::move(*kind_error));
    }

    nlohmann::json listed_presets = nlohmann::json::object();
    if (Domain::Preset::is_printer(kind)) {
        listed_presets["presets"] = presets_to_json(
            preset_interactor.get_printer_presets(printer_config_id),
            selected_presets.printer.id,
            searched_text
        );
    } else if (Domain::Preset::is_print(kind)) {
        listed_presets["presets"] = presets_to_json(
            preset_interactor.get_print_presets(printer_config_id, selected_presets.printer.id),
            selected_presets.print.id,
            searched_text
        );
    } else if (Domain::Preset::is_tool_print(kind)) {
        listed_presets["presets"] = presets_to_json(
            preset_interactor.get_tool_print_presets(
                printer_config_id,
                selected_presets.printer.id,
                selected_presets.print.id,
                index
            ),
            selected_presets.tools[index].id,
            searched_text
        );
    } else {
        listed_presets["presets"] = presets_to_json(
            preset_interactor.get_material_presets(
                printer_config_id,
                selected_presets.printer.id,
                selected_presets.print.id,
                index
            ),
            selected_presets.materials[index].id,
            searched_text
        );
    }

    listed_presets["printer_model"] = selected_presets.hw_config.name;
    return CallToolResult::success(listed_presets);
}

CallToolResult PresetToolGroup::select_preset(const nlohmann::json& arguments) const
{
    PresetInteractor& preset_interactor    = m_project_interactor.preset_interactor();
    const SelectedPreset& selected_presets = preset_interactor.selected_printer_preset();
    const PresetKind kind =
        preset_kind_from_json(arguments.at("kind"), selected_presets.technology());
    const std::size_t index      = arguments.at("index").get<std::size_t>();
    const std::string& preset_id = arguments.at("id").get_ref<const std::string&>();
    if (std::optional<std::string> kind_error =
            find_preset_kind_error(selected_presets, kind, index))
    {
        return CallToolResult::error(std::move(*kind_error));
    }

    // The interactor does not report a preset that it can not select, it ends the application.
    // The identifiers are copied, because the selection writes to the selected presets.
    const Domain::SelectionId project_id = m_project_interactor.selected_project_id();
    const std::string printer_config_id  = selected_presets.hw_config.id;
    const std::string printer_preset_id  = selected_presets.printer.id;
    const std::string print_preset_id    = selected_presets.print.id;
    bool is_preset_known                 = false;
    bool is_preset_usable                = true;
    if (Domain::Preset::is_printer(kind)) {
        is_preset_known =
            preset_interactor.get_printer_preset_unsafe(project_id, printer_config_id, preset_id)
                .first
            != nullptr;
        is_preset_usable = is_preset_known
            && has_usable_print_presets(preset_interactor, selected_presets.hw_config, preset_id);
    } else if (Domain::Preset::is_print(kind)) {
        is_preset_known =
            preset_interactor
                .get_print_preset_unsafe(
                    project_id,
                    printer_config_id,
                    printer_preset_id,
                    preset_id
                )
                .first
            != nullptr;
        is_preset_usable =
            is_preset_known
            && has_presets_for_all_tools_and_slots(
                preset_interactor,
                selected_presets.hw_config,
                printer_preset_id,
                preset_id
            );
    } else if (Domain::Preset::is_tool_print(kind)) {
        is_preset_known =
            preset_interactor
                .get_tool_print_preset_unsafe(
                    project_id,
                    printer_config_id,
                    printer_preset_id,
                    print_preset_id,
                    index,
                    preset_id
                )
                .first
            != nullptr;
    } else {
        is_preset_known =
            preset_interactor
                .get_material_preset_unsafe(
                    project_id,
                    printer_config_id,
                    printer_preset_id,
                    print_preset_id,
                    index,
                    preset_id
                )
                .first
            != nullptr;
    }

    if (!is_preset_known) {
        return CallToolResult::error(
            fmt::format("There is no such preset with the id {}. Call list_presets.", preset_id)
        );
    }

    if (!is_preset_usable) {
        return CallToolResult::error(
            "The preset can not be selected, because a tool or a material slot of the printer "
            "would be left without a preset."
        );
    }

    // Selecting the selected preset again would only throw away its changed values.
    if (preset_id != selected_preset_id(selected_presets, kind, index)) {
        const std::vector<PresetChangedValue> changed_values = find_changed_values(
            preset_interactor,
            find_replaced_presets(selected_presets, kind, index)
        );
        if (!changed_values.empty() && arguments.at("changed_values") == refuse_changed_values) {
            return make_changed_values_refusal(changed_values, true);
        }

        // The interactor takes the answer about the changed values before the selection.
        // It replaces any answer that the user gave to the dialog of the application.
        preset_interactor.set_unsaved_changes(
            arguments.at("changed_values") == transfer_changed_values ?
                make_transfer_states(changed_values) :
                Biz::Preset::PresetsSwitchStates{}
        );
        if (Domain::Preset::is_printer(kind)) {
            preset_interactor.select_printer_preset(printer_config_id, preset_id, true);
            m_project_interactor.undo_provider().take_snapshot(
                Biz::UndoSnapshotType::SelectPrinterPreset
            );
        } else if (Domain::Preset::is_print(kind)) {
            preset_interactor.select_print_preset(preset_id, true);
        } else if (Domain::Preset::is_tool_print(kind)) {
            preset_interactor.select_tool_print_preset(index, preset_id, true);
        } else {
            // The empty identifier removes the link to the material database, as the sidebar does.
            preset_interactor.select_material_preset(index, preset_id, true, std::string{});
        }

        // An answer that stayed behind would be applied to a later selection of the user.
        preset_interactor.set_unsaved_changes({});
    }

    return CallToolResult::success(selected_presets_to_json(selected_presets));
}

} // namespace Slic3r::App::Mcp
