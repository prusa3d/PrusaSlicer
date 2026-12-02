#include "Slic3r/App/Mcp/ObjectConfigToolGroup.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "PrinterUtils.hpp"
#include "ToolJsonUtils.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/ObjectSettingsObservableList.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"
#include "Slic3r/Domain/ConfigBoxesSLA.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;
using Domain::ConfigItem;
using Domain::ConfigItemDef;
using Domain::ConfigValue;

namespace {

constexpr const char* extruder_key = "extruder";

/**
 * @brief A value that is ready to be written to the settings of the object or the volume.
 */
struct SettingWrite
{
    /// The interactor finds the settings to write to from the location of this item.
    const ConfigItem* item;
    ConfigValue value;
};

/**
 * @brief Tells whether the settings of the selected elements offer the option, without which the
 * interactor ends the application when it writes to them.
 *
 * @param is_override Whether the option replaces a value of the presets there.
 */
bool has_option_of_selection(
    const Biz::ObjectSettingsObservableList& settings_of_selection,
    const ConfigItem& item,
    const bool is_override
)
{
    for (std::size_t index = 0; index < settings_of_selection.size(); ++index) {
        const Biz::OverrideItem& listed_item = settings_of_selection.at(index);
        if (listed_item.name == item.name()) {
            return listed_item.is_override() == is_override;
        }
    }

    return false;
}

} // namespace

ObjectConfigToolGroup::ObjectConfigToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{}

void ObjectConfigToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "set_object_config",
            .title = "Set object config",
            .description =
                "Sets options for one object, or for one part or modifier of it when volume_id is "
                "given. Such a value replaces the value of the print preset for that object or "
                "volume. On an SLA printer only an object has options, for example "
                "hollowing_enable. The option extruder of an FDM printer is the material slot to "
                "print with, counted from 1, and 0 means the default one. search_options tells in "
                "can_be_overridden_in which options an object or a volume can have. "
                "The values have the form that get_config describes. "
                "The tool selects the object or the volume and returns the settings that it has "
                "after the call, which get_objects lists too. "
                "Each changed option is a step of the undo history.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = "The id of the object from get_objects.",
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "volume_id",
                     .description  = "The id of a part or a modifier of the object. The object "
                                     "must have more than one volume.",
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name          = "values",
                     .description   = "The new values by the keys of the options.",
                     .value_schema  = Biz::Mcp::object_value(),
                     .default_value = nlohmann::json::object(),
                 },
                 ToolParameter{
                     .name          = "remove",
                     .description   = "The keys of the options that the object or the volume "
                                      "takes from the presets again.",
                     .value_schema  = Biz::Mcp::array_value(Biz::Mcp::string_value()),
                     .default_value = nlohmann::json::array(),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return set_object_config(arguments); },
        }
    );
}

CallToolResult ObjectConfigToolGroup::set_object_config(const nlohmann::json& arguments) const
{
    Biz::Preset::PresetInteractor& preset_interactor = m_project_interactor.preset_interactor();
    const Domain::PrinterTechnology technology =
        preset_interactor.selected_printer_preset().technology();
    const bool is_sla_printer = technology == Domain::PrinterTechnology::SLA;

    const Domain::Project& project    = m_project_interactor.selected_project();
    const std::size_t object_id       = arguments.at("object_id").get<std::size_t>();
    const Domain::ModelObject* object = project.find_object_by_id(object_id);
    if (object == nullptr || object->instances.empty()) {
        return CallToolResult::error(
            fmt::format(
                "There is no object with the id {} in the selected project. "
                "Call get_objects to list the objects.",
                object_id
            )
        );
    }

    // The interactor slices again only the beds of the selected printer group.
    for (const Domain::ModelInstance* instance : object->instances) {
        if (instance->get_last_bed().config_container_id
            != m_project_interactor.selected_config_container_id())
        {
            return CallToolResult::error(
                "The object is not on a bed of the selected printer group."
            );
        }
    }

    const Domain::ModelVolume* volume  = nullptr;
    const Domain::ConfigBox* settings  = &object->object_settings;
    Domain::ConfigBox scratch_settings = Domain::ObjectSettings{};
    if (is_sla_printer) {
        settings         = &object->object_settings_sla;
        scratch_settings = Domain::SLAObjectSettings{};
    }

    if (arguments.contains("volume_id")) {
        if (is_sla_printer) {
            return CallToolResult::error(
                "The selected printer is an SLA printer, whose parts and modifiers have no "
                "options of their own."
            );
        }

        const std::size_t volume_id = arguments.at("volume_id").get<std::size_t>();
        volume                      = project.find_volume_by_id(object_id, volume_id);
        if (volume == nullptr) {
            return CallToolResult::error(
                fmt::format("The object has no volume with the id {}.", volume_id)
            );
        }

        if (!volume->is_model_part() && !volume->is_modifier()) {
            return CallToolResult::error("Only a part or a modifier has options of its own.");
        }

        // The only volume of an object can not be selected, the whole object is selected then.
        if (object->volumes.size() < 2) {
            return CallToolResult::error(
                "The object has only one volume, so set the options of the object."
            );
        }

        settings         = &volume->volume_settings;
        scratch_settings = Domain::VolumeSettings{};
    }

    const nlohmann::json& values       = arguments.at("values");
    const nlohmann::json& removed_keys = arguments.at("remove");
    if (values.empty() && removed_keys.empty()) {
        return CallToolResult::error("Give the values to set or the options to remove.");
    }

    // Everything is checked before the first write, as in set_config.
    std::vector<SettingWrite> writes;
    std::vector<const ConfigItem*> removed_overrides;
    for (const auto& [key, json_value] : values.items()) {
        const ConfigItemDef* definition = Domain::find_def(key, technology);
        const ConfigItem* item          = settings->items.find(key);
        const bool is_override          = item == nullptr;
        if (is_override) {
            item = settings->overrides.find(key);
        }

        if (definition == nullptr || item == nullptr) {
            return CallToolResult::error(
                fmt::format(
                    "The option {} can not be set for {}. See can_be_overridden_in of "
                    "search_options.",
                    key,
                    volume != nullptr ? "a volume" : "an object"
                )
            );
        }

        const tl::expected<ConfigValue, std::string> new_value =
            read_new_option_value(scratch_settings, *definition, item->value(), json_value);
        if (!new_value.has_value()) {
            return CallToolResult::error(new_value.error());
        }

        if (key == extruder_key) {
            const int extruder = new_value->get<int>();
            if (std::optional<std::string> extruder_error =
                    find_extruder_error(m_project_interactor, extruder))
            {
                return CallToolResult::error(std::move(*extruder_error));
            }

            // A volume without its own extruder prints with the extruder of the object.
            if (is_override && extruder == 0) {
                if (settings->overrides.get(key).has_value()) {
                    removed_overrides.push_back(item);
                }

                continue;
            }
        }

        const std::optional<ConfigItem> current_override =
            is_override ? settings->overrides.get(key) : std::nullopt;
        const bool is_changed = is_override ?
            !current_override.has_value() || current_override->value() != *new_value :
            item->value() != *new_value;
        if (is_changed) {
            writes.push_back(SettingWrite{.item = item, .value = *new_value});
        }
    }

    for (const nlohmann::json& key_value : removed_keys) {
        const std::string& key          = key_value.get_ref<const std::string&>();
        const ConfigItem* override_item = settings->overrides.find(key);
        if (override_item == nullptr || values.contains(key)) {
            return CallToolResult::error(
                fmt::format(
                    "The option {} can not be removed. Only an option that replaces a value of "
                    "the presets can be, and not one that the same call sets.",
                    key
                )
            );
        }

        if (settings->overrides.get(key).has_value()) {
            removed_overrides.push_back(override_item);
        }
    }

    if (!writes.empty() || !removed_overrides.empty()) {
        Biz::Scene::ObjectSelection selection{
            .mode = volume != nullptr ?
                Biz::Scene::SelectionMode::Volume :
                Biz::Scene::SelectionMode::Instance
        };
        if (volume != nullptr) {
            selection.elements
                .emplace_back(object_id, object->instances.front()->id().id, volume->id().id);
        } else {
            for (const Domain::ModelInstance* instance : object->instances) {
                selection.elements.emplace_back(object_id, instance->id().id);
            }
        }

        Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
        scene_interactor.set_object_selection(selection);

        const std::shared_ptr<Biz::ObjectSettingsObservableList> settings_of_selection =
            preset_interactor.object_settings_interactor().object_observable_list().lock();
        bool can_write = settings_of_selection != nullptr
            && scene_interactor.object_selection().mode == selection.mode;
        for (const SettingWrite& write : writes) {
            can_write =
                can_write
                && has_option_of_selection(
                    *settings_of_selection,
                    *write.item,
                    settings->items.find(write.item->name()) == nullptr
                );
        }

        for (const ConfigItem* removed_override : removed_overrides) {
            can_write = can_write
                && has_option_of_selection(*settings_of_selection, *removed_override, true);
        }

        if (!can_write) {
            return CallToolResult::error(
                "The options can not be changed, because the application does not offer them for "
                "this object or volume now."
            );
        }

        // The interactor takes the undo snapshot itself for each written and each removed option,
        // so the tool takes none and an undo works as after the same change in the sidebar.
        for (const SettingWrite& write : writes) {
            preset_interactor.set_item_value(*write.item, write.value);
        }

        for (const ConfigItem* removed_override : removed_overrides) {
            preset_interactor.set_item_override(*removed_override, false);
        }
    }

    nlohmann::json changed_settings = nlohmann::json::object();
    changed_settings["object_id"]   = object_id;
    if (volume != nullptr) {
        changed_settings["volume_id"] = volume->id().id;
    }

    changed_settings["settings"] = config_box_to_json(*settings);
    return CallToolResult::success(changed_settings);
}

} // namespace Slic3r::App::Mcp
