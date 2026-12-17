#include "Slic3r/App/Mcp/HeightRangeToolGroup.hpp"

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "PrinterUtils.hpp"
#include "ToolJsonUtils.hpp"
#include "Slic3r/Biz/Algorithms/LayerConfigRanges.hpp"
#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"
#include "Slic3r/Domain/Constants.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;
using Domain::ConfigItem;
using Domain::ConfigItemDef;
using Domain::ConfigValue;
using Domain::LayerHeightRange;

namespace LayerConfigRanges = Biz::Algorithms::LayerConfigRanges;

namespace {

constexpr const char* extruder_key = "extruder";

constexpr const char* object_id_description = "The id of the object from get_objects.";
constexpr const char* values_description =
    "The values of the range by the keys of the options, in the form that get_config "
    "describes. A range can have the options that search_options lists with volume in "
    "can_be_overridden_in.";

/**
 * @brief A value that is ready to be written to the settings of a height range.
 */
struct RangeOptionWrite
{
    std::string key;
    ConfigValue value;
};

/**
 * @brief Finds the object whose height ranges a tool changes.
 *
 * @return The object or a message for the client.
 */
tl::expected<const Domain::ModelObject*, std::string>
find_object_with_ranges(Biz::ProjectInteractor& project_interactor, const std::size_t object_id)
{
    if (project_interactor.preset_interactor().selected_printer_preset().technology()
        != Domain::PrinterTechnology::FFF)
    {
        return tl::unexpected(
            std::string("The selected printer is an SLA printer, which has no height ranges.")
        );
    }

    const Domain::ModelObject* object =
        project_interactor.selected_project().find_object_by_id(object_id);
    if (object == nullptr || object->instances.empty()) {
        return tl::unexpected(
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
            != project_interactor.selected_config_container_id())
        {
            return tl::unexpected(
                std::string("The object is not on a bed of the selected printer group.")
            );
        }
    }

    return object;
}

std::string describe_range_error(const LayerConfigRanges::RangeError error)
{
    switch (error) {
    case LayerConfigRanges::RangeError::NotFinite:
        return "The heights must be numbers.";
    case LayerConfigRanges::RangeError::BelowZero:
        return "The range starts below the object.";
    case LayerConfigRanges::RangeError::AboveObject:
        return "The range ends above the object.";
    case LayerConfigRanges::RangeError::TooThin:
        return fmt::format("The range must be at least {} mm thick.", Domain::MIN_LAYER_HEIGHT);
    case LayerConfigRanges::RangeError::Overlaps:
        break;
    }

    return "The range overlaps another height range.";
}

/**
 * @brief Tells the state of the height ranges of an object, which every tool returns.
 */
nlohmann::json object_ranges_to_json(const Domain::ModelObject& object)
{
    nlohmann::json object_ranges   = nlohmann::json::object();
    object_ranges["object_id"]     = object.id().id;
    object_ranges["object_height"] = object.max_z();
    object_ranges["height_ranges"] = height_ranges_to_json(object);
    return object_ranges;
}

/**
 * @brief Tells a client what the object has, after a call that named a wrong range.
 */
std::string describe_object_ranges(const Domain::ModelObject& object)
{
    return fmt::format(
        "The object is {} mm high and has the height ranges {}.",
        object.max_z(),
        height_ranges_to_json(object).dump()
    );
}

/**
 * @brief Finds the height range of an object that a call names by z_min and z_max.
 *
 * @return The range or a message for the client.
 */
tl::expected<Domain::LayerConfigRanges::const_iterator, std::string>
find_named_range(const Domain::ModelObject& object, const nlohmann::json& arguments)
{
    const Domain::LayerConfigRanges& ranges                     = object.layer_config_ranges;
    const Domain::LayerConfigRanges::const_iterator found_range = LayerConfigRanges::find_range(
        ranges,
        LayerHeightRange{arguments.at("z_min").get<double>(), arguments.at("z_max").get<double>()}
    );
    if (found_range == ranges.end()) {
        return tl::unexpected(
            fmt::format("The object has no such height range. {}", describe_object_ranges(object))
        );
    }

    return found_range;
}

/**
 * @brief Reads the new values of the options of a height range and checks them.
 *
 * @param range_settings The settings of the range, or new settings for a range to add.
 * @return The values to write or a message for the client.
 */
tl::expected<std::vector<RangeOptionWrite>, std::string> read_range_options(
    Biz::ProjectInteractor& project_interactor,
    const Domain::VolumeSettings& range_settings,
    const nlohmann::json& values
)
{
    std::vector<RangeOptionWrite> writes;
    for (const auto& [key, json_value] : values.items()) {
        const ConfigItemDef* definition = Domain::find_def(key, Domain::PrinterTechnology::FFF);
        const ConfigItem* override_item = range_settings.overrides.find(key);
        // The dialog of the height range gizmo offers the same options.
        if (definition == nullptr
            || override_item == nullptr
            || definition->category == ConfigItemDef::Category::Unknown
            || definition->category == ConfigItemDef::Category::Hidden)
        {
            return tl::unexpected(
                fmt::format(
                    "The option {} can not be set for a height range. See can_be_overridden_in "
                    "of search_options.",
                    key
                )
            );
        }

        tl::expected<ConfigValue, std::string> new_value = read_new_option_value(
            Domain::VolumeSettings{},
            *definition,
            override_item->value(),
            json_value
        );
        if (!new_value.has_value()) {
            return tl::unexpected(new_value.error());
        }

        if (key == extruder_key) {
            // The value 0 would not give the range the extruder of the object.
            if (new_value->get<int>() == 0) {
                return tl::unexpected(
                    std::string(
                        "The extruder 0 is not a value of a height range. A range without the "
                        "option extruder prints with the extruder of the object, so leave the "
                        "option out or name it in remove."
                    )
                );
            }

            if (std::optional<std::string> extruder_error =
                    find_extruder_error(project_interactor, new_value->get<int>()))
            {
                return tl::unexpected(std::move(*extruder_error));
            }
        }

        writes.push_back(RangeOptionWrite{.key = key, .value = std::move(*new_value)});
    }

    return writes;
}

} // namespace

HeightRangeToolGroup::HeightRangeToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{}

void HeightRangeToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "add_height_range",
            .title = "Add height range",
            .description =
                "Adds a height range to an object. A height range gives its own values of print "
                "options to the part of the object between two heights above the bottom of the "
                "object, for example more infill or another layer height. The range must lie "
                "within the object and must not overlap another range of it. The layer_height "
                "of a range is not used when the object has a variable layer height profile. "
                "Returns the height of the object and all its height ranges, which get_objects "
                "lists too. The call is one step of the undo history.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = object_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "z_min",
                     .description  = "The lower height of the range in millimeters above the "
                                     "bottom of the object.",
                     .value_schema = Biz::Mcp::number_value(0.),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "z_max",
                     .description  = "The upper height of the range. The height of the object "
                                     "when left out.",
                     .value_schema = Biz::Mcp::number_value(0.),
                 },
                 ToolParameter{
                     .name          = "values",
                     .description   = values_description,
                     .value_schema  = Biz::Mcp::object_value(),
                     .default_value = nlohmann::json::object(),
                 }},
            .handler = [this](const nlohmann::json& arguments)
            { return add_height_range(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "set_height_range",
            .title = "Set height range",
            .description =
                "Sets or removes options of a height range of an object. The range is named by "
                "its two heights from get_objects. Returns the height of the object and all its "
                "height ranges. The heights of a range are changed by move_height_range. "
                "The call is one step of the undo history.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = object_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "z_min",
                     .description  = "The lower height of the range to change.",
                     .value_schema = Biz::Mcp::number_value(0.),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "z_max",
                     .description  = "The upper height of the range to change.",
                     .value_schema = Biz::Mcp::number_value(0.),
                     .required     = true,
                 },
                 ToolParameter{
                     .name          = "values",
                     .description   = values_description,
                     .value_schema  = Biz::Mcp::object_value(),
                     .default_value = nlohmann::json::object(),
                 },
                 ToolParameter{
                     .name          = "remove",
                     .description   = "The keys of the options that the range takes from the "
                                      "object again.",
                     .value_schema  = Biz::Mcp::array_value(Biz::Mcp::string_value()),
                     .default_value = nlohmann::json::array(),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return set_height_range(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "move_height_range",
            .title = "Move height range",
            .description =
                "Gives a height range of an object new heights and keeps its options. The "
                "range is named by its two heights from get_objects. Give one new height or "
                "both. The range must stay within the object and must not overlap another "
                "range of it. Returns the height of the object and all its height ranges. "
                "The call is one step of the undo history.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = object_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "z_min",
                     .description  = "The lower height of the range to move.",
                     .value_schema = Biz::Mcp::number_value(0.),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "z_max",
                     .description  = "The upper height of the range to move.",
                     .value_schema = Biz::Mcp::number_value(0.),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "new_z_min",
                     .description  = "The new lower height in millimeters above the bottom of "
                                     "the object. The lower height stays when left out.",
                     .value_schema = Biz::Mcp::number_value(0.),
                 },
                 ToolParameter{
                     .name         = "new_z_max",
                     .description  = "The new upper height. The upper height stays when left "
                                     "out.",
                     .value_schema = Biz::Mcp::number_value(0.),
                 }},
            .handler = [this](const nlohmann::json& arguments)
            { return move_height_range(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "delete_height_ranges",
            .title = "Delete height ranges",
            .description =
                "Deletes one height range of an object or all of them. One range is named by "
                "its two heights from get_objects. The part of the object that a deleted range "
                "covered prints with the settings of the object again. Returns the height of "
                "the object and the height ranges that are left. The call is one step of the "
                "undo history.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = object_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "z_min",
                     .description  = "The lower height of the one range to delete.",
                     .value_schema = Biz::Mcp::number_value(0.),
                 },
                 ToolParameter{
                     .name         = "z_max",
                     .description  = "The upper height of the one range to delete.",
                     .value_schema = Biz::Mcp::number_value(0.),
                 },
                 ToolParameter{
                     .name          = "all",
                     .description   = "True deletes every height range of the object. Then "
                                      "z_min and z_max must be left out.",
                     .value_schema  = Biz::Mcp::boolean_value(),
                     .default_value = false,
                 }},
            .annotations = {.destructive_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return delete_height_ranges(arguments); },
        }
    );
}

CallToolResult HeightRangeToolGroup::add_height_range(const nlohmann::json& arguments) const
{
    const std::size_t object_id = arguments.at("object_id").get<std::size_t>();
    const tl::expected<const Domain::ModelObject*, std::string> object =
        find_object_with_ranges(m_project_interactor, object_id);
    if (!object.has_value()) {
        return CallToolResult::error(object.error());
    }

    const double object_height = (*object)->max_z();
    const LayerHeightRange range{
        arguments.at("z_min").get<double>(),
        arguments.contains("z_max") ? arguments.at("z_max").get<double>() : object_height,
    };
    if (range.first >= range.second) {
        return CallToolResult::error(
            fmt::format(
                "The height z_min must be below z_max, which is {} here. {}",
                range.second,
                describe_object_ranges(**object)
            )
        );
    }

    if (const std::optional<LayerConfigRanges::RangeError> range_error = LayerConfigRanges::
            find_range_error((*object)->layer_config_ranges, range, object_height))
    {
        return CallToolResult::error(
            fmt::format(
                "{} {}",
                describe_range_error(*range_error),
                describe_object_ranges(**object)
            )
        );
    }

    const tl::expected<std::vector<RangeOptionWrite>, std::string> option_writes =
        read_range_options(m_project_interactor, Domain::VolumeSettings{}, arguments.at("values"));
    if (!option_writes.has_value()) {
        return CallToolResult::error(option_writes.error());
    }

    m_project_interactor.scene_interactor().modify_layer_config_ranges(
        Domain::ElementRef(object_id),
        [&range, &option_writes](Domain::ModelObject& changed_object)
        {
            Domain::VolumeSettings& range_settings = changed_object.layer_config_ranges[range];
            for (const RangeOptionWrite& option_write : *option_writes) {
                range_settings.overrides.set(option_write.key, option_write.value);
            }
        }
    );
    m_project_interactor.undo_provider().take_snapshot(Biz::UndoSnapshotType::HeightRangeAdd);

    return CallToolResult::success(object_ranges_to_json(**object));
}

CallToolResult HeightRangeToolGroup::set_height_range(const nlohmann::json& arguments) const
{
    const std::size_t object_id = arguments.at("object_id").get<std::size_t>();
    const tl::expected<const Domain::ModelObject*, std::string> object =
        find_object_with_ranges(m_project_interactor, object_id);
    if (!object.has_value()) {
        return CallToolResult::error(object.error());
    }

    const tl::expected<Domain::LayerConfigRanges::const_iterator, std::string> named_range =
        find_named_range(**object, arguments);
    if (!named_range.has_value()) {
        return CallToolResult::error(named_range.error());
    }

    const Domain::LayerConfigRanges::const_iterator found_range = *named_range;
    const Domain::VolumeSettings& range_settings                = found_range->second;

    const nlohmann::json& values       = arguments.at("values");
    const nlohmann::json& removed_keys = arguments.at("remove");
    if (values.empty() && removed_keys.empty()) {
        return CallToolResult::error("Give the values to set or the options to remove.");
    }

    tl::expected<std::vector<RangeOptionWrite>, std::string> option_writes =
        read_range_options(m_project_interactor, range_settings, values);
    if (!option_writes.has_value()) {
        return CallToolResult::error(option_writes.error());
    }

    // A value that the range has already is not written again.
    std::erase_if(
        *option_writes,
        [&range_settings](const RangeOptionWrite& option_write)
        {
            const std::optional<ConfigItem> current_item =
                range_settings.overrides.get(option_write.key);
            return current_item.has_value() && current_item->value() == option_write.value;
        }
    );

    std::vector<std::string> removed_options;
    for (const nlohmann::json& key_value : removed_keys) {
        const std::string& key = key_value.get_ref<const std::string&>();
        if (range_settings.overrides.find(key) == nullptr || values.contains(key)) {
            return CallToolResult::error(
                fmt::format(
                    "The option {} can not be removed. Only an option of a height range can "
                    "be, and not one that the same call sets.",
                    key
                )
            );
        }

        if (range_settings.overrides.get(key).has_value()) {
            removed_options.push_back(key);
        }
    }

    if (!option_writes->empty() || !removed_options.empty()) {
        const LayerHeightRange range = found_range->first;
        m_project_interactor.scene_interactor().modify_layer_config_ranges(
            Domain::ElementRef(object_id),
            [&range, &option_writes, &removed_options](Domain::ModelObject& changed_object)
            {
                Domain::VolumeSettings& changed_settings =
                    changed_object.layer_config_ranges.at(range);
                for (const RangeOptionWrite& option_write : *option_writes) {
                    changed_settings.overrides.set(option_write.key, option_write.value);
                }

                for (const std::string& removed_option : removed_options) {
                    changed_settings.overrides.disable(removed_option);
                }
            }
        );
        m_project_interactor.undo_provider().take_snapshot(
            Biz::UndoSnapshotType::HeightRangeOverrideChange
        );
    }

    return CallToolResult::success(object_ranges_to_json(**object));
}

CallToolResult HeightRangeToolGroup::move_height_range(const nlohmann::json& arguments) const
{
    const std::size_t object_id = arguments.at("object_id").get<std::size_t>();
    const tl::expected<const Domain::ModelObject*, std::string> object =
        find_object_with_ranges(m_project_interactor, object_id);
    if (!object.has_value()) {
        return CallToolResult::error(object.error());
    }

    const tl::expected<Domain::LayerConfigRanges::const_iterator, std::string> named_range =
        find_named_range(**object, arguments);
    if (!named_range.has_value()) {
        return CallToolResult::error(named_range.error());
    }

    if (!arguments.contains("new_z_min") && !arguments.contains("new_z_max")) {
        return CallToolResult::error("Give new_z_min, new_z_max or both.");
    }

    const LayerHeightRange current_range = (*named_range)->first;
    const LayerHeightRange new_range{
        arguments.contains("new_z_min") ?
            arguments.at("new_z_min").get<double>() :
            current_range.first,
        arguments.contains("new_z_max") ?
            arguments.at("new_z_max").get<double>() :
            current_range.second,
    };
    if (new_range.first >= new_range.second) {
        return CallToolResult::error(
            fmt::format(
                "The lower height {} of the moved range must be below its upper height {}. {}",
                new_range.first,
                new_range.second,
                describe_object_ranges(**object)
            )
        );
    }

    if (const std::optional<LayerConfigRanges::RangeError> range_error =
            LayerConfigRanges::find_range_error(
                (*object)->layer_config_ranges,
                new_range,
                (*object)->max_z(),
                current_range
            ))
    {
        return CallToolResult::error(
            fmt::format(
                "{} {}",
                describe_range_error(*range_error),
                describe_object_ranges(**object)
            )
        );
    }

    const bool is_range_moved = std::abs(new_range.first - current_range.first) >= Domain::EPSILON
        || std::abs(new_range.second - current_range.second) >= Domain::EPSILON;
    if (is_range_moved) {
        bool has_new_heights = false;
        m_project_interactor.scene_interactor().modify_layer_config_ranges(
            Domain::ElementRef(object_id),
            [&current_range, &new_range, &has_new_heights](Domain::ModelObject& changed_object)
            {
                has_new_heights = LayerConfigRanges::change_range_heights(
                    changed_object.layer_config_ranges,
                    current_range,
                    new_range
                );
            }
        );
        if (!has_new_heights) {
            return CallToolResult::error(
                fmt::format(
                    "The range could not get the new heights. {}",
                    describe_object_ranges(**object)
                )
            );
        }

        m_project_interactor.undo_provider().take_snapshot(
            Biz::UndoSnapshotType::HeightRangeValueChange
        );
    }

    return CallToolResult::success(object_ranges_to_json(**object));
}

CallToolResult HeightRangeToolGroup::delete_height_ranges(const nlohmann::json& arguments) const
{
    const std::size_t object_id = arguments.at("object_id").get<std::size_t>();
    const tl::expected<const Domain::ModelObject*, std::string> object =
        find_object_with_ranges(m_project_interactor, object_id);
    if (!object.has_value()) {
        return CallToolResult::error(object.error());
    }

    const bool deletes_all_ranges = arguments.at("all").get<bool>();
    if (deletes_all_ranges) {
        if (arguments.contains("z_min") || arguments.contains("z_max")) {
            return CallToolResult::error(
                "The arguments z_min and z_max name one range, but all is true. Give either "
                "the two heights or all."
            );
        }

        if (!(*object)->layer_config_ranges.empty()) {
            m_project_interactor.scene_interactor().modify_layer_config_ranges(
                Domain::ElementRef(object_id),
                [](Domain::ModelObject& changed_object)
                { changed_object.layer_config_ranges.clear(); }
            );
            m_project_interactor.undo_provider().take_snapshot(
                Biz::UndoSnapshotType::HeightRangeRestart
            );
        }

        return CallToolResult::success(object_ranges_to_json(**object));
    }

    if (!arguments.contains("z_min") || !arguments.contains("z_max")) {
        return CallToolResult::error(
            "Give z_min and z_max of the range to delete, or all to delete every range."
        );
    }

    const tl::expected<Domain::LayerConfigRanges::const_iterator, std::string> named_range =
        find_named_range(**object, arguments);
    if (!named_range.has_value()) {
        return CallToolResult::error(named_range.error());
    }

    const LayerHeightRange deleted_range = (*named_range)->first;
    m_project_interactor.scene_interactor().modify_layer_config_ranges(
        Domain::ElementRef(object_id),
        [&deleted_range](Domain::ModelObject& changed_object)
        { changed_object.layer_config_ranges.erase(deleted_range); }
    );
    m_project_interactor.undo_provider().take_snapshot(Biz::UndoSnapshotType::HeightRangeDelete);

    return CallToolResult::success(object_ranges_to_json(**object));
}

} // namespace Slic3r::App::Mcp
