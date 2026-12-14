#include "Slic3r/App/Mcp/ConfigToolGroup.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/split.hpp>
#include <fmt/format.h>

#include "PrinterUtils.hpp"
#include "ToolJsonUtils.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"
#include "Slic3r/Domain/ConfigBoxesSLA.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/ConfigDefsSLA.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;
using Biz::Preset::PresetInteractor;
using Domain::ConfigItem;
using Domain::ConfigItemDef;
using Domain::ConfigValue;
using Domain::FDMConfigLocation;
using Domain::SLAConfigLocation;
using Domain::Preset::SelectedPreset;

namespace {

constexpr std::size_t maximum_key_count = 50;

constexpr const char* value_form_description =
    "A value has the form that the project files use. A percentage is the object "
    "{\"value\": 15, \"is_percent\": true}, a number or percentage is the same object with "
    "is_percent true or false, a point is the list [x, y] and an enum is one of the "
    "allowed_values that search_options returns.";

/**
 * @brief The part of the selected presets that holds the values of an option.
 */
enum class OptionTarget
{
    PrinterPreset,
    PrintPreset,
    ToolPresets,
    MaterialPresets
};

/**
 * @brief A value that is ready to be written to the selected presets.
 */
struct OptionWrite
{
    /// The interactor finds the presets to write to from the location of this item.
    const ConfigItem* item;
    /// The tools or the material slots to write to. Not used for a printer or a print preset.
    std::vector<std::size_t> indexes;
    ConfigValue value;
};

std::string_view location_name(const Domain::ConfigLocation& location)
{
    if (const SLAConfigLocation* sla_location = std::get_if<SLAConfigLocation>(&location)) {
        switch (*sla_location) {
        case SLAConfigLocation::Printer:
            return "printer";
        case SLAConfigLocation::Print:
            return "print";
        case SLAConfigLocation::Material:
            return "material";
        case SLAConfigLocation::Project:
            return "project";
        case SLAConfigLocation::Object:
            return "object";
        case SLAConfigLocation::MacroOverrides:
            return "print_mode";
        case SLAConfigLocation::None:
            break;
        }

        return "other";
    }

    const FDMConfigLocation* fdm_location = std::get_if<FDMConfigLocation>(&location);
    if (fdm_location == nullptr) {
        return "other";
    }

    switch (*fdm_location) {
    case FDMConfigLocation::Printer:
        return "printer";
    case FDMConfigLocation::Tool:
        return "tool";
    case FDMConfigLocation::Print:
        return "print";
    case FDMConfigLocation::Filament:
        return "material";
    case FDMConfigLocation::Project:
        return "project";
    case FDMConfigLocation::Object:
        return "object";
    case FDMConfigLocation::Volume:
        return "volume";
    case FDMConfigLocation::MacroOverrides:
    case FDMConfigLocation::MacroSlotOverrides:
        return "print_mode";
    case FDMConfigLocation::None:
        break;
    }

    return "other";
}

bool can_be_overridden_in(const ConfigItemDef& definition, const Domain::ConfigLocation& location)
{
    return definition.overrides_in.contains(location);
}

/**
 * @brief Gives the location of the material presets of a printer of the technology.
 */
Domain::ConfigLocation material_location(const Domain::PrinterTechnology technology)
{
    if (technology == Domain::PrinterTechnology::SLA) {
        return SLAConfigLocation::Material;
    }

    return FDMConfigLocation::Filament;
}

/**
 * @brief Finds the part of the selected presets that holds the values of an option.
 *
 * @param has_tool_settings Whether each tool of the printer has its own print settings.
 * @return Nothing for an option that is not a setting of a preset.
 */
std::optional<OptionTarget>
find_option_target(const ConfigItemDef& definition, const bool has_tool_settings)
{
    if (definition.category == ConfigItemDef::Category::Hidden) {
        return std::nullopt;
    }

    if (const SLAConfigLocation* sla_location =
            std::get_if<SLAConfigLocation>(&definition.location))
    {
        switch (*sla_location) {
        case SLAConfigLocation::Printer:
            return OptionTarget::PrinterPreset;
        case SLAConfigLocation::Print:
            return OptionTarget::PrintPreset;
        case SLAConfigLocation::Material:
            return OptionTarget::MaterialPresets;
        default:
            break;
        }

        return std::nullopt;
    }

    const FDMConfigLocation* location = std::get_if<FDMConfigLocation>(&definition.location);
    if (location == nullptr) {
        return std::nullopt;
    }

    switch (*location) {
    case FDMConfigLocation::Printer:
        return OptionTarget::PrinterPreset;
    case FDMConfigLocation::Print:
        // A printer with settings per tool slices with the values of the tools only.
        return has_tool_settings && can_be_overridden_in(definition, FDMConfigLocation::Tool) ?
            OptionTarget::ToolPresets :
            OptionTarget::PrintPreset;
    case FDMConfigLocation::Filament:
        return OptionTarget::MaterialPresets;
    default:
        break;
    }

    return std::nullopt;
}

Domain::ConfigBox
make_scratch_box(const OptionTarget target, const Domain::PrinterTechnology technology)
{
    if (technology == Domain::PrinterTechnology::SLA) {
        // An SLA printer has no tool presets.
        if (target == OptionTarget::PrinterPreset) {
            return Domain::SLAPrinterSettings{};
        }

        if (target == OptionTarget::MaterialPresets) {
            return Domain::SLAMaterialSettings{};
        }

        return Domain::SLAPrintSettings{};
    }

    switch (target) {
    case OptionTarget::PrinterPreset:
        return Domain::PrinterSettings{};
    case OptionTarget::PrintPreset:
        return Domain::PrintSettings{};
    case OptionTarget::ToolPresets:
        return Domain::ToolPrintSettings{};
    case OptionTarget::MaterialPresets:
        break;
    }

    return Domain::FilamentSettings{};
}

/**
 * @brief Reads the values of an option from the selected presets.
 *
 * @return One item for a printer or a print preset, otherwise one for each tool or material
 * slot. Nothing when the presets do not have the option.
 */
std::vector<ConfigItem> read_option_items(
    const SelectedPreset& selected_presets,
    const std::string& key,
    const OptionTarget target
)
{
    std::vector<ConfigItem> items;
    const ConfigItem* print_item = selected_presets.print.config_box().items.find(key);
    switch (target) {
    case OptionTarget::PrinterPreset:
        if (const ConfigItem* item = selected_presets.printer.config_box().items.find(key)) {
            items.push_back(*item);
        }

        break;
    case OptionTarget::PrintPreset:
        if (print_item != nullptr) {
            items.push_back(*print_item);
        }

        break;
    case OptionTarget::ToolPresets:
        if (print_item == nullptr) {
            break;
        }

        for (const Domain::Preset::EvaluatedToolPrintPreset::Preset& tool : selected_presets.tools)
        {
            // A tool without its own value prints with the value of the print preset.
            items.push_back(tool.config_box().overrides.get(key).value_or(*print_item));
        }

        break;
    case OptionTarget::MaterialPresets:
        for (const Domain::Preset::EvaluatedMaterialPreset::Preset& material :
             selected_presets.materials)
        {
            const ConfigItem* item = material.config_box().items.find(key);
            if (item == nullptr) {
                return {};
            }

            items.push_back(*item);
        }

        break;
    }

    return items;
}

/**
 * @brief Finds the item that tells the interactor which presets a value belongs to.
 */
const ConfigItem* find_item_to_write(
    const SelectedPreset& selected_presets,
    const std::string& key,
    const OptionTarget target
)
{
    switch (target) {
    case OptionTarget::PrinterPreset:
        return selected_presets.printer.config_box().items.find(key);
    case OptionTarget::PrintPreset:
        return selected_presets.print.config_box().items.find(key);
    case OptionTarget::ToolPresets:
        return selected_presets.tools.empty() ?
            nullptr :
            selected_presets.tools.front().config_box().overrides.find(key);
    case OptionTarget::MaterialPresets:
        break;
    }

    return selected_presets.materials.empty() ?
        nullptr :
        selected_presets.materials.front().config_box().items.find(key);
}

/**
 * @brief Lists for each material slot the value that its preset overrides the option with.
 *
 * @return Null for a slot without an override. Nothing when no slot has one.
 */
std::optional<nlohmann::json>
find_material_overrides(const SelectedPreset& selected_presets, const std::string& key)
{
    bool has_override        = false;
    nlohmann::json overrides = nlohmann::json::array();
    for (const Domain::Preset::EvaluatedMaterialPreset::Preset& material :
         selected_presets.materials)
    {
        const std::optional<ConfigItem> override_item = material.config_box().overrides.get(key);
        has_override                                  = has_override || override_item.has_value();
        overrides.push_back(
            override_item.has_value() ?
                config_value_to_json(*override_item) :
                nlohmann::json(nullptr)
        );
    }

    return has_override ? std::optional<nlohmann::json>(std::move(overrides)) : std::nullopt;
}

nlohmann::json option_values_to_json(
    const SelectedPreset& selected_presets,
    const ConfigItemDef& definition,
    const OptionTarget target,
    const std::vector<ConfigItem>& items
)
{
    nlohmann::json values = nlohmann::json::array();
    for (const ConfigItem& item : items) {
        values.push_back(config_value_to_json(item));
    }

    nlohmann::json option = nlohmann::json::object();
    option["key"]         = definition.name;
    option["location"]    = location_name(definition.location);
    switch (target) {
    case OptionTarget::PrinterPreset:
    case OptionTarget::PrintPreset:
        option["value"] = values.front();
        break;
    case OptionTarget::ToolPresets:
        option["tool_values"] = std::move(values);
        break;
    case OptionTarget::MaterialPresets:
        option["material_values"] = std::move(values);
        break;
    }

    if (can_be_overridden_in(definition, material_location(selected_presets.technology()))) {
        if (std::optional<nlohmann::json> material_overrides =
                find_material_overrides(selected_presets, definition.name))
        {
            option["material_overrides"] = std::move(*material_overrides);
        }
    }

    return option;
}

std::string type_name(const bool)
{
    return "boolean";
}

std::string type_name(const int)
{
    return "integer";
}

std::string type_name(const std::optional<int>&)
{
    return "integer or null";
}

std::string type_name(const double)
{
    return "number";
}

std::string type_name(const std::string&)
{
    return "string";
}

std::string type_name(const Domain::Vec2d&)
{
    return "point";
}

std::string type_name(const Domain::Percentage&)
{
    return "percentage";
}

std::string type_name(const Domain::FloatOrPercentage&)
{
    return "number or percentage";
}

std::string type_name(const Domain::EnumWrapper&)
{
    return "enum";
}

std::string type_name(const Domain::EnumVectorWrapper&)
{
    return "list of enum";
}

template <typename Item>
std::string type_name(const std::vector<Item>&)
{
    return "list of " + type_name(Item{});
}

/**
 * @brief Lists the values that an enum option accepts. Empty for another option.
 */
nlohmann::json allowed_values_to_json(const ConfigValue& default_value)
{
    const Domain::EnumValueDefs* enum_values = nullptr;
    if (default_value.holds_alternative<Domain::EnumWrapper>()) {
        enum_values = &default_value.get<Domain::EnumWrapper>().def();
    } else if (default_value.holds_alternative<Domain::EnumVectorWrapper>()) {
        enum_values = &default_value.get<Domain::EnumVectorWrapper>().def();
    }

    nlohmann::json allowed_values = nlohmann::json::array();
    if (enum_values != nullptr) {
        for (const Domain::EnumValueDef& enum_value : *enum_values) {
            allowed_values.push_back(enum_value.str_serialized);
        }
    }

    return allowed_values;
}

nlohmann::json option_to_json(const ConfigItemDef& definition)
{
    const ConfigItem default_item{definition, definition.location};

    nlohmann::json option = nlohmann::json::object();
    option["key"]         = definition.name;
    option["label"]    = definition.full_label.empty() ? definition.label : definition.full_label;
    option["location"] = location_name(definition.location);
    option["type"]     = default_item.visit([](const auto& value) { return type_name(value); });
    option["default"]  = config_value_to_json(default_item);
    option["description"] = definition.tooltip;
    if (!definition.units.empty()) {
        option["units"] = definition.units;
    }

    if (definition.min.has_value()) {
        option["minimum"] = *definition.min;
    }

    if (definition.max.has_value()) {
        option["maximum"] = *definition.max;
    }

    nlohmann::json allowed_values = allowed_values_to_json(default_item.value());
    if (!allowed_values.empty()) {
        option["allowed_values"] = std::move(allowed_values);
    }

    nlohmann::json overriding_locations = nlohmann::json::array();
    for (const Domain::ConfigLocation& location : definition.overrides_in) {
        const std::string_view name = location_name(location);
        if (name != "print_mode") {
            overriding_locations.push_back(name);
        }
    }

    if (!overriding_locations.empty()) {
        option["can_be_overridden_in"] = std::move(overriding_locations);
    }

    return option;
}

bool contains_all_words(const std::string& text, const std::vector<std::string>& words)
{
    return std::ranges::
        all_of(words, [&text](const std::string& word) { return boost::icontains(text, word); });
}

/**
 * @brief Tells how well an option matches the searched words. A lower number is a better match.
 *
 * @return Nothing when a word is in no text of the option.
 */
std::optional<int>
find_match_rank(const ConfigItemDef& definition, const std::vector<std::string>& words)
{
    if (contains_all_words(definition.name, words)) {
        return 0;
    }

    const std::string labels = definition.label + " " + definition.full_label;
    if (contains_all_words(labels, words)) {
        return 1;
    }

    const std::string all_texts = definition.name + " " + labels + " " + definition.tooltip;
    return contains_all_words(all_texts, words) ? std::optional<int>(2) : std::nullopt;
}

/**
 * @brief Reads the tools or the material slots that a call names. All of them when it names none.
 *
 * @param items_name How a refusal names the items, for example material slots.
 */
tl::expected<std::vector<std::size_t>, std::string> read_indexes(
    const nlohmann::json& arguments,
    const char* argument_name,
    const char* items_name,
    const std::size_t count
)
{
    std::vector<std::size_t> indexes;
    if (!arguments.contains(argument_name)) {
        for (std::size_t index = 0; index < count; ++index) {
            indexes.push_back(index);
        }

        return indexes;
    }

    for (const nlohmann::json& index_value : arguments.at(argument_name)) {
        const std::size_t index = index_value.get<std::size_t>();
        if (index >= count) {
            return tl::unexpected(fmt::format("The printer has only {} {}.", count, items_name));
        }

        indexes.push_back(index);
    }

    return indexes;
}

} // namespace

ConfigToolGroup::ConfigToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{}

void ConfigToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "search_options",
            .title = "Search options",
            .description =
                "Finds print, printer and material options by words from their key, label or "
                "description. It searches the options of an FDM or of an SLA printer, as the "
                "selected printer group has. Returns for each option its key, type, default "
                "value, limits, allowed values and where it is set. Use it to find the key of an "
                "option before get_config and set_config.",
            .parameters =
                {ToolParameter{
                     .name         = "query",
                     .description  = "Words that the option must contain, for example "
                                     "infill density.",
                     .value_schema = Biz::Mcp::string_value(),
                     .required     = true,
                 },
                 ToolParameter{
                     .name          = "limit",
                     .description   = "The largest number of returned options.",
                     .value_schema  = Biz::Mcp::integer_value(1, 100),
                     .default_value = 10,
                 }},
            .annotations = {.read_only_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return search_options(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "get_config",
            .title = "Get config",
            .description =
                std::string(
                    "Reads the values of options from the selected presets of the selected "
                    "printer group. A printer or print option has one value. A material option "
                    "has a value for each material slot in material_values. On a printer whose "
                    "tools have their own settings a print option has a value for each tool in "
                    "tool_values. material_overrides lists the values that the material presets "
                    "replace a print option with, null for a slot without one. "
                )
                + value_form_description,
            .parameters  = {ToolParameter{
                 .name        = "keys",
                 .description = "The keys of the options.",
                 .value_schema =
                    Biz::Mcp::array_value(Biz::Mcp::string_value(), 1, maximum_key_count),
                 .required = true,
            }},
            .annotations = {.read_only_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return get_config(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "set_config",
            .title = "Set config",
            .description =
                std::string(
                    "Changes the values of options in the selected presets of the selected "
                    "printer group. The presets are then shown as modified, nothing is saved to "
                    "the preset files. Either all the values are written or none of them. "
                    "An undo does not revert the change. "
                )
                + value_form_description,
            .parameters =
                {ToolParameter{
                     .name         = "values",
                     .description  = "The new values by the keys of the options.",
                     .value_schema = Biz::Mcp::object_value(),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "material_slots",
                     .description  = "The material slots whose presets get the values of material "
                                     "options. The first one is 0. All the slots when left out.",
                     .value_schema = Biz::Mcp::array_value(Biz::Mcp::integer_value(0), 1),
                 },
                 ToolParameter{
                     .name = "tools",
                     .description =
                         "Only for a printer whose tools have their own settings. "
                         "The tools that get the values of print options. The first "
                         "one is 0. All the tools when left out.",
                     .value_schema = Biz::Mcp::array_value(Biz::Mcp::integer_value(0), 1),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return set_config(arguments); },
        }
    );
}

CallToolResult ConfigToolGroup::search_options(const nlohmann::json& arguments) const
{
    std::vector<std::string> words;
    boost::split(
        words,
        arguments.at("query").get_ref<const std::string&>(),
        boost::is_any_of(" _"),
        boost::token_compress_on
    );
    std::erase(words, std::string{});
    if (words.empty()) {
        return CallToolResult::error("The query has no word to search for.");
    }

    const bool is_sla_printer =
        m_project_interactor.preset_interactor().selected_printer_preset().technology()
        == Domain::PrinterTechnology::SLA;
    const Domain::ConfigDefinitions& definitions =
        is_sla_printer ? Domain::get_defs_sla() : Domain::get_defs_fdm();
    std::vector<std::pair<int, const ConfigItemDef*>> matches;
    for (const ConfigItemDef& definition : definitions.defs()) {
        if (definition.category == ConfigItemDef::Category::Hidden
            || location_name(definition.location) == "other")
        {
            continue;
        }

        if (const std::optional<int> rank = find_match_rank(definition, words)) {
            matches.emplace_back(*rank, &definition);
        }
    }

    // The definitions are sorted by their key and the stable sort keeps that order within a rank.
    std::ranges::stable_sort(matches, {}, &std::pair<int, const ConfigItemDef*>::first);

    const std::size_t limit = arguments.at("limit").get<std::size_t>();
    nlohmann::json options  = nlohmann::json::array();
    for (std::size_t index = 0; index < std::min(limit, matches.size()); ++index) {
        options.push_back(option_to_json(*matches[index].second));
    }

    nlohmann::json found_options        = nlohmann::json::object();
    found_options["options"]            = std::move(options);
    found_options["total_option_count"] = matches.size();
    return CallToolResult::success(found_options);
}

CallToolResult ConfigToolGroup::get_config(const nlohmann::json& arguments) const
{
    const SelectedPreset& selected_presets =
        m_project_interactor.preset_interactor().selected_printer_preset();
    const bool has_tool_settings = has_print_settings_per_tool(selected_presets.hw_config);

    nlohmann::json options = nlohmann::json::array();
    for (const nlohmann::json& key_value : arguments.at("keys")) {
        const std::string& key          = key_value.get_ref<const std::string&>();
        const ConfigItemDef* definition = Domain::find_def(key, selected_presets.technology());
        if (definition == nullptr) {
            return CallToolResult::error(
                fmt::format("There is no option {}. Find the key with search_options.", key)
            );
        }

        const std::optional<OptionTarget> target =
            find_option_target(*definition, has_tool_settings);
        const std::vector<ConfigItem> items = target.has_value() ?
            read_option_items(selected_presets, key, *target) :
            std::vector<ConfigItem>{};
        if (items.empty()) {
            return CallToolResult::error(
                fmt::format("The option {} is not a setting of the selected presets.", key)
            );
        }

        options.push_back(option_values_to_json(selected_presets, *definition, *target, items));
    }

    nlohmann::json config = nlohmann::json::object();
    config["options"]     = std::move(options);
    return CallToolResult::success(config);
}

CallToolResult ConfigToolGroup::set_config(const nlohmann::json& arguments) const
{
    PresetInteractor& preset_interactor    = m_project_interactor.preset_interactor();
    const SelectedPreset& selected_presets = preset_interactor.selected_printer_preset();
    const bool has_tool_settings = has_print_settings_per_tool(selected_presets.hw_config);
    if (arguments.contains("tools") && !has_tool_settings) {
        return CallToolResult::error(
            "The tools of the selected printer have no settings of their own."
        );
    }

    const tl::expected<std::vector<std::size_t>, std::string> tools =
        read_indexes(arguments, "tools", "tools", selected_presets.tools.size());
    if (!tools.has_value()) {
        return CallToolResult::error(tools.error());
    }

    const tl::expected<std::vector<std::size_t>, std::string> material_slots = read_indexes(
        arguments,
        "material_slots",
        "material slots",
        selected_presets.materials.size()
    );
    if (!material_slots.has_value()) {
        return CallToolResult::error(material_slots.error());
    }

    // Every value is checked before the first one is written, because the interactor
    // takes any value and a wrong one ends the application when the project is sliced.
    std::vector<OptionWrite> writes;
    nlohmann::json changed_keys   = nlohmann::json::array();
    nlohmann::json unchanged_keys = nlohmann::json::array();
    nlohmann::json notes          = nlohmann::json::array();
    for (const auto& [key, json_value] : arguments.at("values").items()) {
        const ConfigItemDef* definition = Domain::find_def(key, selected_presets.technology());
        if (definition == nullptr) {
            return CallToolResult::error(
                fmt::format("There is no option {}. Find the key with search_options.", key)
            );
        }

        const std::optional<OptionTarget> target =
            find_option_target(*definition, has_tool_settings);
        const std::vector<ConfigItem> current_items = target.has_value() ?
            read_option_items(selected_presets, key, *target) :
            std::vector<ConfigItem>{};
        const ConfigItem* item_to_write =
            target.has_value() ? find_item_to_write(selected_presets, key, *target) : nullptr;
        if (current_items.empty() || item_to_write == nullptr) {
            return CallToolResult::error(
                fmt::format("The option {} is not a setting of the selected presets.", key)
            );
        }

        const tl::expected<ConfigValue, std::string> new_value = read_new_option_value(
            make_scratch_box(*target, selected_presets.technology()),
            *definition,
            current_items.front().value(),
            json_value
        );
        if (!new_value.has_value()) {
            return CallToolResult::error(new_value.error());
        }

        std::vector<std::size_t> indexes{0};
        if (*target == OptionTarget::ToolPresets) {
            indexes = *tools;
        } else if (*target == OptionTarget::MaterialPresets) {
            indexes = *material_slots;
        }

        const bool is_changed = std::ranges::any_of(
            indexes,
            [&current_items, &new_value](const std::size_t index)
            { return current_items[index].value() != *new_value; }
        );
        if (!is_changed) {
            unchanged_keys.push_back(key);
            continue;
        }

        if (can_be_overridden_in(*definition, material_location(selected_presets.technology()))
            && find_material_overrides(selected_presets, key).has_value())
        {
            notes.push_back(
                fmt::format(
                    "A material preset replaces the option {} with its own value, see "
                    "material_overrides of get_config. The new value is not used with that "
                    "material.",
                    key
                )
            );
        }

        changed_keys.push_back(key);
        writes.push_back(
            OptionWrite{
                .item    = item_to_write,
                .indexes = std::move(indexes),
                .value   = *new_value,
            }
        );
    }

    for (const OptionWrite& write : writes) {
        preset_interactor.set_item_value(*write.item, write.value, write.indexes);
    }

    nlohmann::json written_config    = nlohmann::json::object();
    written_config["changed_keys"]   = std::move(changed_keys);
    written_config["unchanged_keys"] = std::move(unchanged_keys);
    if (!notes.empty()) {
        written_config["notes"] = std::move(notes);
    }

    return CallToolResult::success(written_config);
}

} // namespace Slic3r::App::Mcp
