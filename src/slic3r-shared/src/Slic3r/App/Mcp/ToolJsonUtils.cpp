#include "ToolJsonUtils.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <cstdint>
#include <limits>

#include <fmt/format.h>

#include "Slic3r/Assert.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Biz/Config/ConfigSerialize.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/TemplateUtils.hpp"

namespace Slic3r::App::Mcp {

using Domain::FacetsAnnotationKind;
using Domain::TriangleSelector::TriangleStateType;

namespace {

/**
 * @brief Tells whether the value holds a whole number too large for the options, which the loader
 * would cut without any notice.
 */
bool has_too_large_integer(const nlohmann::json& value)
{
    if (value.is_number_unsigned()) {
        return value.get<std::uint64_t>()
            > static_cast<std::uint64_t>(std::numeric_limits<int>::max());
    }

    if (value.is_number_integer()) {
        const std::int64_t number = value.get<std::int64_t>();
        return number < std::numeric_limits<int>::min() || number > std::numeric_limits<int>::max();
    }

    if (value.is_structured()) {
        for (const nlohmann::json& member : value) {
            if (has_too_large_integer(member)) {
                return true;
            }
        }
    }

    return false;
}

template <typename Item>
concept FixedListItem = std::same_as<Item, bool>
    || std::same_as<Item, int>
    || std::same_as<Item, std::optional<int>>
    || std::same_as<Item, double>
    || std::same_as<Item, Domain::Percentage>
    || std::same_as<Item, Domain::FloatOrPercentage>;

template <typename Value>
std::optional<std::size_t> find_list_size(const Value& value)
{
    if constexpr (Domain::is_std_vector_v<Value>) {
        return value.size();
    } else {
        return std::nullopt;
    }
}

template <typename Value>
bool is_list_of_fixed_size(const Value&)
{
    if constexpr (Domain::is_std_vector_v<Value>) {
        return FixedListItem<typename Value::value_type>;
    } else {
        return false;
    }
}

/**
 * @brief Finds why a new list can not replace the current one. A list whose numbers the slicer
 * reads by their position keeps its length.
 */
std::optional<std::string> find_list_size_error(
    const Domain::ConfigItemDef& definition,
    const Domain::ConfigValue& current_value,
    const Domain::ConfigValue& new_value
)
{
    const bool has_fixed_size = definition.require_tool_parity
        || current_value.visit([](const auto& value) { return is_list_of_fixed_size(value); });
    const std::optional<std::size_t> current_size =
        current_value.visit([](const auto& value) { return find_list_size(value); });
    const std::optional<std::size_t> new_size =
        new_value.visit([](const auto& value) { return find_list_size(value); });
    if (has_fixed_size && current_size != new_size) {
        return fmt::format(
            "The option {} is a list of {} values.",
            definition.name,
            current_size.value_or(0)
        );
    }

    return std::nullopt;
}

/**
 * @brief Reads the value of an option from the form that the project files use.
 *
 * @param scratch_box A new box of the kind that the value is going to be written to.
 * @return The value with the type of the option, or a message for the client.
 */
tl::expected<Domain::ConfigValue, std::string> config_value_from_json(
    Domain::ConfigBox scratch_box,
    const std::string& key,
    const nlohmann::json& value
)
{
    if (has_too_large_integer(value)) {
        return tl::unexpected(fmt::format("A number of the option {} is too large.", key));
    }

    nlohmann::ordered_json box_values   = nlohmann::ordered_json::object();
    box_values[key]                     = nlohmann::ordered_json(value);
    const Biz::Config::BoxIssues issues = Biz::Config::load_box(box_values, scratch_box);
    // The loader also reports every option of the box that is not among the values.
    const Biz::Config::BoxIssues::const_iterator issue = issues.find(key);
    if (issue != issues.end()) {
        return tl::unexpected(
            fmt::format("The value of the option {} is not valid. {}", key, issue->second.message)
        );
    }

    if (const Domain::ConfigItem* item = scratch_box.items.find(key)) {
        return item->value();
    }

    // The loader leaves an override without a value when it gets null.
    if (const std::optional<Domain::ConfigItem> override_item = scratch_box.overrides.get(key)) {
        return override_item->value();
    }

    return tl::unexpected(fmt::format("The option {} needs a value.", key));
}

constexpr std::size_t painting_kind_count = 4;

constexpr std::array<PaintingKind, painting_kind_count> painting_kinds{{
    {"supports", FacetsAnnotationKind::FdmSupports, Biz::UndoSnapshotType::PaintOnSupportsStroke},
    {"seam", FacetsAnnotationKind::Seam, Biz::UndoSnapshotType::PaintOnSeamsStroke},
    {"multi_material",
     FacetsAnnotationKind::MultiMaterial,
     Biz::UndoSnapshotType::MMPaintingStroke},
    {"fuzzy_skin", FacetsAnnotationKind::FuzzySkin, Biz::UndoSnapshotType::PaintOnFuzzySkinStroke},
}};

struct NamedVolumeType
{
    std::string_view name;
    Domain::ModelVolumeType type;
};

constexpr std::array<NamedVolumeType, 5> named_volume_types{{
    {"part", Domain::ModelVolumeType::MODEL_PART},
    {"negative_volume", Domain::ModelVolumeType::NEGATIVE_VOLUME},
    {"modifier", Domain::ModelVolumeType::PARAMETER_MODIFIER},
    {"support_blocker", Domain::ModelVolumeType::SUPPORT_BLOCKER},
    {"support_enforcer", Domain::ModelVolumeType::SUPPORT_ENFORCER},
}};

} // namespace

nlohmann::json vector_to_json(const Domain::Vec3d& vector)
{
    return nlohmann::json::array({vector.x(), vector.y(), vector.z()});
}

Domain::Vec3d vector_from_json(const nlohmann::json& array)
{
    return Domain::Vec3d(array[0].get<double>(), array[1].get<double>(), array[2].get<double>());
}

nlohmann::json bounding_box_to_json(const Domain::BoundingBox3d& bounding_box)
{
    nlohmann::json box = nlohmann::json::object();
    box["min"]         = vector_to_json(bounding_box.min);
    box["max"]         = vector_to_json(bounding_box.max);
    return box;
}

nlohmann::json config_value_to_json(const Domain::ConfigItem& item)
{
    nlohmann::ordered_json ordered_value;
    Domain::to_json(ordered_value, item);
    return nlohmann::json(ordered_value);
}

tl::expected<Domain::ConfigValue, std::string> read_new_option_value(
    Domain::ConfigBox scratch_box,
    const Domain::ConfigItemDef& definition,
    const Domain::ConfigValue& current_value,
    const nlohmann::json& value
)
{
    tl::expected<Domain::ConfigValue, std::string> new_value =
        config_value_from_json(std::move(scratch_box), definition.name, value);
    if (!new_value.has_value()) {
        return new_value;
    }

    if (std::optional<std::string> range_error =
            Biz::Config::find_value_range_error(definition, *new_value))
    {
        return tl::unexpected(std::move(*range_error));
    }

    if (std::optional<std::string> list_size_error =
            find_list_size_error(definition, current_value, *new_value))
    {
        return tl::unexpected(std::move(*list_size_error));
    }

    return new_value;
}

nlohmann::json config_box_to_json(const Domain::ConfigBox& box)
{
    nlohmann::ordered_json ordered_values;
    Domain::to_json(ordered_values, box);
    return nlohmann::json(ordered_values);
}

nlohmann::json height_ranges_to_json(const Domain::ModelObject& object)
{
    nlohmann::json height_ranges = nlohmann::json::array();
    for (const Domain::LayerConfigRanges::value_type& range : object.layer_config_ranges) {
        nlohmann::json height_range = nlohmann::json::object();
        height_range["z_min"]       = range.first.first;
        height_range["z_max"]       = range.first.second;
        height_range["settings"]    = config_box_to_json(range.second);
        height_ranges.push_back(std::move(height_range));
    }

    return height_ranges;
}

std::vector<std::string> painting_kind_names()
{
    return collect_item_names(painting_kinds);
}

std::optional<PaintingKind> find_painting_kind(const std::string_view name)
{
    const std::array<PaintingKind, painting_kind_count>::const_iterator found_kind =
        std::ranges::find(painting_kinds, name, &PaintingKind::name);
    return found_kind != painting_kinds.end() ?
        std::optional<PaintingKind>(*found_kind) :
        std::nullopt;
}

const PaintingKind& painting_kind_of(const FacetsAnnotationKind kind)
{
    return *std::ranges::find(painting_kinds, kind, &PaintingKind::kind);
}

nlohmann::json
painting_state_to_json(const FacetsAnnotationKind kind, const TriangleStateType state)
{
    if (state == TriangleStateType::NONE) {
        return "none";
    }

    switch (kind) {
    case FacetsAnnotationKind::FdmSupports:
    case FacetsAnnotationKind::Seam:
        return state == TriangleStateType::ENFORCER ? "enforcer" : "blocker";
    case FacetsAnnotationKind::FuzzySkin:
        return "fuzzy_skin";
    case FacetsAnnotationKind::MultiMaterial:
        break;
    }

    // The states of multi material painting are the numbers of the extruders.
    return static_cast<int>(state);
}

nlohmann::json painted_states_to_json(const Domain::ModelVolume& volume)
{
    nlohmann::json painting = nlohmann::json::object();
    for (const PaintingKind& painting_kind : painting_kinds) {
        const Domain::FacetsAnnotation& annotation = volume.facets_annotation(painting_kind.kind);
        if (annotation.empty()) {
            continue;
        }

        // The painting stores a flag for each state that some triangle has.
        const std::vector<bool>& used_states = annotation.get_data().used_states;
        nlohmann::json states                = nlohmann::json::array();
        for (std::size_t state_index = 0; state_index < used_states.size(); ++state_index) {
            const TriangleStateType state = static_cast<TriangleStateType>(state_index);
            if (used_states[state_index] && state != TriangleStateType::NONE) {
                states.push_back(painting_state_to_json(painting_kind.kind, state));
            }
        }

        painting[std::string(painting_kind.name)] = std::move(states);
    }

    return painting;
}

std::vector<std::string> volume_type_names()
{
    return collect_item_names(named_volume_types);
}

Domain::ModelVolumeType volume_type_from_name(const std::string_view name)
{
    return std::ranges::find(named_volume_types, name, &NamedVolumeType::name)->type;
}

std::string_view volume_type_name(const Domain::ModelVolumeType type)
{
    const auto named_volume_type =
        std::ranges::find(named_volume_types, type, &NamedVolumeType::type);
    // Every volume of a model has one of the named types.
    ASSERT(named_volume_type != named_volume_types.end());
    if (named_volume_type == named_volume_types.end()) {
        return named_volume_types.front().name;
    }

    return named_volume_type->name;
}

} // namespace Slic3r::App::Mcp
