#include "Slic3r/App/Mcp/PaintingToolGroup.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <tl/expected.hpp>

#include "PrinterUtils.hpp"
#include "ToolJsonUtils.hpp"
#include "Slic3r/Biz/Algorithms/FacetPainting.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Mcp {

using Biz::Algorithms::TriangleSelector;
using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;
using Domain::FacetsAnnotationKind;
using Domain::Transform3d;
using Domain::Vec3d;
using Domain::TriangleSelector::TriangleStateType;

namespace FacetPainting = Biz::Algorithms::FacetPainting;

namespace {

// A selector of a larger mesh would block the application for too long.
constexpr std::size_t maximum_facet_count = 1'000'000;
// A band without one of its heights reaches this far beyond the object.
constexpr double band_margin = 1.;

constexpr const char* select_all              = "all";
constexpr const char* select_height_band      = "height_band";
constexpr const char* select_normal_direction = "normal_direction";
constexpr const char* select_painted_with     = "painted_with";

constexpr const char* state_none       = "none";
constexpr const char* state_enforcer   = "enforcer";
constexpr const char* state_blocker    = "blocker";
constexpr const char* state_fuzzy_skin = "fuzzy_skin";
constexpr const char* state_extruder   = "extruder";

constexpr const char* object_id_description = "The id of the object from get_objects.";
constexpr const char* volume_id_description =
    "The id of one part of the object. All the parts of the object when left out.";
constexpr const char* instance_id_description =
    "The instance of the object whose position gives the heights and directions of the world. "
    "The first instance when left out. The painting is shared by all the instances.";
constexpr const char* state_description =
    "The state to paint with. A painting of supports or of the seam takes enforcer and blocker, "
    "fuzzy skin takes fuzzy_skin, multi material takes extruder together with the argument "
    "extruder. The state none removes the painting from the selected facets.";

/**
 * @brief Paints the mesh of one part through its selector.
 */
using Painter = std::function<void(TriangleSelector& selector, const Domain::ModelVolume& part)>;

/**
 * @brief The parts of an object that a tool works with.
 */
struct PaintingTarget
{
    const Domain::ModelObject* object{nullptr};
    /// Its position turns mesh coordinates into world coordinates.
    const Domain::ModelInstance* instance{nullptr};
    std::vector<const Domain::ModelVolume*> parts;
};

Transform3d world_transform(const PaintingTarget& target, const Domain::ModelVolume& part)
{
    return target.instance->get_matrix() * part.get_matrix();
}

/**
 * @brief Finds the object, the instance and the parts that the arguments name.
 *
 * @param is_painting Whether the tool changes the painting. Then the object must be on a bed
 * of the selected printer group, as for the tool set_object_config.
 * @return The target or a message for the client.
 */
tl::expected<PaintingTarget, std::string> find_painting_target(
    Biz::ProjectInteractor& project_interactor,
    const nlohmann::json& arguments,
    const bool is_painting
)
{
    if (project_interactor.preset_interactor().selected_printer_preset().technology()
        != Domain::PrinterTechnology::FFF)
    {
        return tl::unexpected(
            std::string("The selected printer is an SLA printer, which has no painting.")
        );
    }

    const Domain::Project& project = project_interactor.selected_project();
    const std::size_t object_id    = arguments.at("object_id").get<std::size_t>();
    PaintingTarget target{.object = project.find_object_by_id(object_id)};
    if (target.object == nullptr || target.object->instances.empty()) {
        return tl::unexpected(
            fmt::format(
                "There is no object with the id {} in the selected project. "
                "Call get_objects to list the objects.",
                object_id
            )
        );
    }

    target.instance = target.object->instances.front();
    for (const Domain::ModelInstance* instance : target.object->instances) {
        if (is_painting
            && instance->get_last_bed().config_container_id
                != project_interactor.selected_config_container_id())
        {
            return tl::unexpected(
                std::string("The object is not on a bed of the selected printer group.")
            );
        }

        if (arguments.contains("instance_id")
            && instance->id().id == arguments.at("instance_id").get<std::size_t>())
        {
            target.instance = instance;
        }
    }

    if (arguments.contains("instance_id")
        && target.instance->id().id != arguments.at("instance_id").get<std::size_t>())
    {
        return tl::unexpected(std::string("The object has no instance with the given id."));
    }

    // Only the parts of the model are painted, as in the painting gizmos.
    std::size_t facet_count = 0;
    for (const Domain::ModelVolume* volume : target.object->volumes) {
        const bool is_wanted = !arguments.contains("volume_id")
            || volume->id().id == arguments.at("volume_id").get<std::size_t>();
        if (is_wanted && volume->is_model_part()) {
            target.parts.push_back(volume);
            facet_count += volume->mesh().facets_count();
        }
    }

    if (target.parts.empty()) {
        return tl::unexpected(
            std::string(
                arguments.contains("volume_id") ?
                    "The object has no part with the given volume id. Modifiers and other "
                    "volumes can not be painted." :
                    "The object has no part that can be painted."
            )
        );
    }

    if (facet_count > maximum_facet_count) {
        return tl::unexpected(
            fmt::format(
                "The parts have {} facets together, the tool works with {} at most.",
                facet_count,
                maximum_facet_count
            )
        );
    }

    return target;
}

/**
 * @brief Lists the states of a kind of painting for a message to the client.
 */
std::string_view state_names_of(const FacetsAnnotationKind kind)
{
    switch (kind) {
    case FacetsAnnotationKind::FdmSupports:
    case FacetsAnnotationKind::Seam:
        return "none, enforcer and blocker";
    case FacetsAnnotationKind::FuzzySkin:
        return "none and fuzzy_skin";
    case FacetsAnnotationKind::MultiMaterial:
        break;
    }

    return "none and extruder";
}

/**
 * @brief Reads a state and checks that the kind of painting has it.
 *
 * @param state_argument The name of the argument with the state.
 * @param extruder_argument The name of the argument with the extruder of a multi material state.
 * @param is_painted_with Whether the facets get the state. Then the printer must have the
 * extruder. A state that the tool only looks for may be any that a painting can hold,
 * for example the extruder of a printer that the project was painted for.
 * @return The state or a message for the client.
 */
tl::expected<TriangleStateType, std::string> read_painting_state(
    Biz::ProjectInteractor& project_interactor,
    const FacetsAnnotationKind kind,
    const nlohmann::json& arguments,
    const char* state_argument,
    const char* extruder_argument,
    const bool is_painted_with
)
{
    const std::string& state_name = arguments.at(state_argument).get_ref<const std::string&>();
    const bool is_extruder_state  = state_name == state_extruder;
    if (arguments.contains(extruder_argument) && !is_extruder_state) {
        return tl::unexpected(
            fmt::format(
                "The argument {} belongs to the state extruder, but {} is {}.",
                extruder_argument,
                state_argument,
                state_name
            )
        );
    }

    if (state_name == state_none) {
        return TriangleStateType::NONE;
    }

    const bool has_enforcers =
        kind == FacetsAnnotationKind::FdmSupports || kind == FacetsAnnotationKind::Seam;
    if (has_enforcers && state_name == state_enforcer) {
        return TriangleStateType::ENFORCER;
    }

    if (has_enforcers && state_name == state_blocker) {
        return TriangleStateType::BLOCKER;
    }

    if (kind == FacetsAnnotationKind::FuzzySkin && state_name == state_fuzzy_skin) {
        return TriangleStateType::FUZZY_SKIN;
    }

    if (kind != FacetsAnnotationKind::MultiMaterial || !is_extruder_state) {
        return tl::unexpected(
            fmt::format(
                "The painting kind {} has no state {}. It has the states {}.",
                painting_kind_of(kind).name,
                state_name,
                state_names_of(kind)
            )
        );
    }

    if (!arguments.contains(extruder_argument)) {
        return tl::unexpected(
            fmt::format("The state extruder needs the argument {}.", extruder_argument)
        );
    }

    const int extruder = arguments.at(extruder_argument).get<int>();
    if (extruder >= static_cast<int>(Domain::TriangleSelector::TRIANGLE_STATE_TYPE_COUNT)) {
        return tl::unexpected(std::string("The painting can not hold such a large extruder."));
    }

    if (is_painted_with) {
        // The multi material gizmo is offered only for a printer with more material slots.
        if (project_interactor.preset_interactor().selected_printer_preset().materials.size() < 2) {
            return tl::unexpected(std::string("The selected printer has only one material slot."));
        }

        if (std::optional<std::string> extruder_error =
                find_extruder_error(project_interactor, extruder))
        {
            return tl::unexpected(std::move(*extruder_error));
        }
    }

    return static_cast<TriangleStateType>(extruder);
}

/**
 * @brief Finds an argument that the chosen selection does not use, because a call that mixes
 * two selections would paint much more than its author meant.
 *
 * @return A message for the client, or nothing when every argument fits.
 */
std::optional<std::string>
find_unused_argument_error(const nlohmann::json& arguments, const std::string& select)
{
    struct ArgumentOfSelection
    {
        const char* argument;
        const char* selection;
    };

    constexpr std::array<ArgumentOfSelection, 5> arguments_of_selections{{
        {"z_min", select_height_band},
        {"z_max", select_height_band},
        {"max_angle", select_normal_direction},
        {"painted_state", select_painted_with},
        {"painted_extruder", select_painted_with},
    }};
    for (const ArgumentOfSelection& argument_of_selection : arguments_of_selections) {
        if (arguments.contains(argument_of_selection.argument)
            && select != argument_of_selection.selection)
        {
            return fmt::format(
                "The argument {} belongs to the selection {}, but select is {}.",
                argument_of_selection.argument,
                argument_of_selection.selection,
                select
            );
        }
    }

    return std::nullopt;
}

/**
 * @brief What is painted with one state.
 */
struct StateStatistics
{
    TriangleStateType state{TriangleStateType::NONE};
    /// The number of triangles after the splitting, not of the facets of the mesh.
    int triangle_count{0};
    /// The area in world coordinates.
    double area{0.};
    double world_z_min{0.};
    double world_z_max{0.};
};

/**
 * @brief Measures for each state that occurs how much of the mesh has it.
 *
 * @return The statistics sorted by the state. The state NONE is the part that is not painted.
 */
std::vector<StateStatistics>
compute_state_statistics(const TriangleSelector& selector, const Transform3d& world_transform)
{
    std::map<TriangleStateType, StateStatistics> statistics_by_state;
    for (const TriangleSelector::Triangle& triangle : selector.triangles()) {
        // A split triangle is only the parent of the triangles that carry the states.
        if (!triangle.valid() || triangle.is_split()) {
            continue;
        }

        std::array<Vec3d, 3> corners;
        for (std::size_t corner_index = 0; corner_index < corners.size(); ++corner_index) {
            corners[corner_index] = world_transform
                * selector.vertices()[triangle.verts_idxs[corner_index]].v.cast<double>();
        }

        const double area  = (corners[1] - corners[0]).cross(corners[2] - corners[0]).norm() / 2.;
        const double z_min = std::min({corners[0].z(), corners[1].z(), corners[2].z()});
        const double z_max = std::max({corners[0].z(), corners[1].z(), corners[2].z()});

        const TriangleStateType state = triangle.get_state();
        StateStatistics& statistics =
            statistics_by_state
                .try_emplace(
                    state,
                    StateStatistics{.state = state, .world_z_min = z_min, .world_z_max = z_max}
                )
                .first->second;
        ++statistics.triangle_count;
        statistics.area += area;
        statistics.world_z_min = std::min(statistics.world_z_min, z_min);
        statistics.world_z_max = std::max(statistics.world_z_max, z_max);
    }

    std::vector<StateStatistics> statistics;
    for (const auto& [state, state_statistics] : statistics_by_state) {
        statistics.push_back(state_statistics);
    }

    return statistics;
}

/**
 * @brief Tells for a client what one part is painted with.
 */
nlohmann::json part_painting_to_json(
    const FacetsAnnotationKind kind,
    const TriangleSelector& selector,
    const Transform3d& part_world_transform
)
{
    nlohmann::json states = nlohmann::json::array();
    for (const StateStatistics& statistics :
         compute_state_statistics(selector, part_world_transform))
    {
        nlohmann::json state    = nlohmann::json::object();
        state["state"]          = painting_state_to_json(kind, statistics.state);
        state["triangle_count"] = statistics.triangle_count;
        state["area"]           = statistics.area;
        state["z_min"]          = statistics.world_z_min;
        state["z_max"]          = statistics.world_z_max;
        states.push_back(std::move(state));
    }

    return states;
}

/**
 * @brief Paints the parts of the target and takes the undo snapshot when something changed.
 *
 * @return What the parts are painted with after the call.
 */
CallToolResult apply_painting(
    Biz::ProjectInteractor& project_interactor,
    const PaintingTarget& target,
    const PaintingKind& painting_kind,
    const Painter& painter
)
{
    Domain::ElementRefs part_references;
    for (const Domain::ModelVolume* part : target.parts) {
        part_references
            .emplace_back(target.object->id().id, target.instance->id().id, part->id().id);
    }

    bool is_any_part_changed    = false;
    nlohmann::json listed_parts = nlohmann::json::array();
    project_interactor.scene_interactor().modify_facets_annotations(
        part_references,
        painting_kind.kind,
        [&](const Domain::ElementRef&, Domain::ModelVolume& part)
        {
            TriangleSelector selector(part.mesh());
            Domain::FacetsAnnotation& annotation = part.facets_annotation(painting_kind.kind);
            selector.deserialize(annotation.get_data(), false);
            painter(selector, part);
            const bool is_part_changed = FacetPainting::set_painting(annotation, selector);
            is_any_part_changed        = is_any_part_changed || is_part_changed;

            nlohmann::json listed_part = nlohmann::json::object();
            listed_part["volume_id"]   = part.id().id;
            listed_part["facet_count"] = part.mesh().facets_count();
            listed_part["changed"]     = is_part_changed;
            listed_part["states"] =
                part_painting_to_json(painting_kind.kind, selector, world_transform(target, part));
            listed_parts.push_back(std::move(listed_part));
            return is_part_changed;
        }
    );
    // One step of the undo history for the call, as the supports gizmo takes for a stroke.
    if (is_any_part_changed) {
        project_interactor.undo_provider().take_snapshot(painting_kind.snapshot_type);
    }

    nlohmann::json painting = nlohmann::json::object();
    painting["object_id"]   = target.object->id().id;
    painting["kind"]        = painting_kind.name;
    painting["changed"]     = is_any_part_changed;
    painting["volumes"]     = std::move(listed_parts);
    return CallToolResult::success(painting);
}

} // namespace

PaintingToolGroup::PaintingToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{}

void PaintingToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    const std::vector<std::string> state_names{
        state_none,
        state_enforcer,
        state_blocker,
        state_fuzzy_skin,
        state_extruder,
    };

    tool_registry.register_tool(
        Tool{
            .name  = "paint_facets",
            .title = "Paint facets",
            .description =
                "Paints the surface of the parts of an object, as the painting gizmos do, but "
                "the facets are selected by a rule and not by a brush. The kinds are supports "
                "(where supports are enforced or blocked), seam (where the seam is enforced or "
                "blocked), multi_material (which extruder prints the surface) and fuzzy_skin. "
                "select tells which facets are painted. all takes every facet. height_band "
                "takes the surface between z_min and z_max. normal_direction takes the facets "
                "whose normal is within max_angle degrees from direction, so the direction "
                "0 0 -1 with max_angle 45 takes the overhangs. painted_with takes what is "
                "painted with painted_state now. "
                "Returns for each part the area, the number of triangles and the heights of "
                "each state after the call. The area tells the effect, the number of triangles "
                "grows when facets are split. Only the parts of an object are painted, not "
                "its modifiers. The kind multi_material needs a printer with more than one "
                "material slot, and there the state none means the extruder of the part. "
                "The call is one step of the undo history.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = object_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "volume_id",
                     .description  = volume_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name         = "kind",
                     .description  = "The kind of the painting.",
                     .value_schema = Biz::Mcp::enumeration_value(painting_kind_names()),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "state",
                     .description  = state_description,
                     .value_schema = Biz::Mcp::enumeration_value(state_names),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "extruder",
                     .description  = "The material slot of the state extruder. The first one is 1.",
                     .value_schema = Biz::Mcp::integer_value(1),
                 },
                 ToolParameter{
                     .name         = "select",
                     .description  = "The rule that selects the facets to paint.",
                     .value_schema = Biz::Mcp::enumeration_value(
                         {select_all,
                          select_height_band,
                          select_normal_direction,
                          select_painted_with}
                     ),
                     .required = true,
                 },
                 ToolParameter{
                     .name         = "z_min",
                     .description  = "For height_band, the lower height in millimeters above "
                                     "the bed. From the bottom of the object when left out.",
                     .value_schema = Biz::Mcp::number_value(),
                 },
                 ToolParameter{
                     .name         = "z_max",
                     .description  = "For height_band, the upper height in millimeters above "
                                     "the bed. To the top of the object when left out.",
                     .value_schema = Biz::Mcp::number_value(),
                 },
                 ToolParameter{
                     .name = "split_facets",
                     .description =
                         "For height_band. True paints the band itself with a "
                         "tolerance of about 0.1 mm by splitting the triangles "
                         "that cross its edges. False paints every triangle that "
                         "touches the band as a whole.",
                     .value_schema  = Biz::Mcp::boolean_value(),
                     .default_value = true,
                 },
                 ToolParameter{
                     .name          = "direction",
                     .description   = "For normal_direction, a direction in the coordinates "
                                      "of the world.",
                     .value_schema  = Biz::Mcp::array_value(Biz::Mcp::number_value(), 3, 3),
                     .default_value = nlohmann::json::array({0., 0., -1.}),
                 },
                 ToolParameter{
                     .name         = "max_angle",
                     .description  = "For normal_direction, the largest angle in degrees between "
                                     "the normal of a facet and the direction.",
                     .value_schema = Biz::Mcp::number_value(0., 180.),
                 },
                 ToolParameter{
                     .name         = "painted_state",
                     .description  = "For painted_with, the state that the facets have now.",
                     .value_schema = Biz::Mcp::enumeration_value(state_names),
                 },
                 ToolParameter{
                     .name         = "painted_extruder",
                     .description  = "For painted_with, the material slot when painted_state "
                                     "is extruder.",
                     .value_schema = Biz::Mcp::integer_value(1),
                 },
                 ToolParameter{
                     .name         = "instance_id",
                     .description  = instance_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return paint_facets(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name        = "clear_painting",
            .title       = "Clear painting",
            .description = "Removes the painting of one kind from the parts of an object. "
                           "The call is one step of the undo history.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = object_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "volume_id",
                     .description  = volume_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name         = "kind",
                     .description  = "The kind of the painting.",
                     .value_schema = Biz::Mcp::enumeration_value(painting_kind_names()),
                     .required     = true,
                 }},
            .annotations = {.destructive_hint = true, .idempotent_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return clear_painting(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "get_painting",
            .title = "Get painting",
            .description =
                "Tells what the parts of an object are painted with. For each kind of painting "
                "that a part has, it lists the states with their area, number of triangles "
                "and heights. get_objects tells more cheaply which states a volume has.",
            .parameters =
                {ToolParameter{
                     .name         = "object_id",
                     .description  = object_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                     .required     = true,
                 },
                 ToolParameter{
                     .name         = "volume_id",
                     .description  = volume_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name         = "instance_id",
                     .description  = instance_id_description,
                     .value_schema = Biz::Mcp::integer_value(0),
                 }},
            .annotations = {.read_only_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return get_painting(arguments); },
        }
    );
}

CallToolResult PaintingToolGroup::paint_facets(const nlohmann::json& arguments) const
{
    const tl::expected<PaintingTarget, std::string> target =
        find_painting_target(m_project_interactor, arguments, true);
    if (!target.has_value()) {
        return CallToolResult::error(target.error());
    }

    const PaintingKind painting_kind =
        *find_painting_kind(arguments.at("kind").get_ref<const std::string&>());
    const tl::expected<TriangleStateType, std::string> state = read_painting_state(
        m_project_interactor,
        painting_kind.kind,
        arguments,
        "state",
        "extruder",
        true
    );
    if (!state.has_value()) {
        return CallToolResult::error(state.error());
    }

    Painter painter;
    const std::string& select = arguments.at("select").get_ref<const std::string&>();
    if (std::optional<std::string> unused_argument_error =
            find_unused_argument_error(arguments, select))
    {
        return CallToolResult::error(std::move(*unused_argument_error));
    }

    if (select == select_all) {
        painter = [&state](TriangleSelector& selector, const Domain::ModelVolume&)
        { FacetPainting::paint_all_facets(selector, *state); };
    } else if (select == select_height_band) {
        if (!arguments.contains("z_min") && !arguments.contains("z_max")) {
            return CallToolResult::error("The selection height_band needs z_min, z_max or both.");
        }

        if (arguments.contains("z_min")
            && arguments.contains("z_max")
            && arguments.at("z_min").get<double>() >= arguments.at("z_max").get<double>())
        {
            return CallToolResult::error("The height z_min must be below z_max.");
        }

        // The band is cut to the object. A height far away from it would cost the cursor,
        // which works in single precision, the exact place of the other height.
        const Domain::BoundingBox3d instance_box =
            Biz::Algorithms::ModelObject::instance_bounding_box(*target->object, *target->instance);
        const double lowest_height  = instance_box.min.z() - band_margin;
        const double highest_height = instance_box.max.z() + band_margin;
        const double z_min          = arguments.contains("z_min") ?
                     std::max(arguments.at("z_min").get<double>(), lowest_height) :
                     lowest_height;
        const double z_max          = arguments.contains("z_max") ?
                     std::min(arguments.at("z_max").get<double>(), highest_height) :
                     highest_height;
        if (z_min >= z_max) {
            return CallToolResult::error(
                fmt::format(
                    "The band does not reach the object, which lies between the heights {} "
                    "and {}.",
                    instance_box.min.z(),
                    instance_box.max.z()
                )
            );
        }

        const bool split_facets = arguments.at("split_facets").get<bool>();
        painter =
            [&target, &state, z_min, z_max, split_facets](
                TriangleSelector& selector,
                const Domain::ModelVolume& part
            )
        {
            FacetPainting::paint_height_band(
                selector,
                world_transform(*target, part),
                z_min,
                z_max,
                *state,
                split_facets
            );
        };
    } else if (select == select_normal_direction) {
        if (!arguments.contains("max_angle")) {
            return CallToolResult::error("The selection normal_direction needs max_angle.");
        }

        const Domain::Vec3d direction = vector_from_json(arguments.at("direction"));
        if (direction.isZero()) {
            return CallToolResult::error("The direction must not be zero.");
        }

        const double maximal_angle = arguments.at("max_angle").get<double>();
        painter =
            [&target,
             &state,
             direction,
             maximal_angle](TriangleSelector& selector, const Domain::ModelVolume& part)
        {
            FacetPainting::paint_facets_by_normal(
                selector,
                part.mesh().its,
                world_transform(*target, part),
                direction,
                maximal_angle,
                *state
            );
        };
    } else {
        if (!arguments.contains("painted_state")) {
            return CallToolResult::error("The selection painted_with needs painted_state.");
        }

        const tl::expected<TriangleStateType, std::string> painted_state = read_painting_state(
            m_project_interactor,
            painting_kind.kind,
            arguments,
            "painted_state",
            "painted_extruder",
            false
        );
        if (!painted_state.has_value()) {
            return CallToolResult::error(painted_state.error());
        }

        painter =
            [&state,
             painted_state = *painted_state](TriangleSelector& selector, const Domain::ModelVolume&)
        {
            selector.remap_states(
                std::map<TriangleStateType, TriangleStateType>{{painted_state, *state}}
            );
        };
    }

    return apply_painting(m_project_interactor, *target, painting_kind, painter);
}

CallToolResult PaintingToolGroup::clear_painting(const nlohmann::json& arguments) const
{
    const tl::expected<PaintingTarget, std::string> target =
        find_painting_target(m_project_interactor, arguments, true);
    if (!target.has_value()) {
        return CallToolResult::error(target.error());
    }

    const PaintingKind painting_kind =
        *find_painting_kind(arguments.at("kind").get_ref<const std::string&>());

    return apply_painting(
        m_project_interactor,
        *target,
        painting_kind,
        [](TriangleSelector& selector, const Domain::ModelVolume&)
        { FacetPainting::paint_all_facets(selector, TriangleStateType::NONE); }
    );
}

CallToolResult PaintingToolGroup::get_painting(const nlohmann::json& arguments) const
{
    const tl::expected<PaintingTarget, std::string> target =
        find_painting_target(m_project_interactor, arguments, false);
    if (!target.has_value()) {
        return CallToolResult::error(target.error());
    }

    nlohmann::json listed_parts = nlohmann::json::array();
    for (const Domain::ModelVolume* part : target->parts) {
        nlohmann::json part_painting = nlohmann::json::object();
        for (const FacetsAnnotationKind kind : Domain::ModelVolume::facets_annotation_kinds) {
            const Domain::FacetsAnnotation& annotation = part->facets_annotation(kind);
            // A selector is built only for a painting that exists.
            if (annotation.empty()) {
                continue;
            }

            TriangleSelector selector(part->mesh());
            selector.deserialize(annotation.get_data(), false);
            part_painting[std::string(painting_kind_of(kind).name)] =
                part_painting_to_json(kind, selector, world_transform(*target, *part));
        }

        nlohmann::json listed_part = nlohmann::json::object();
        listed_part["volume_id"]   = part->id().id;
        listed_part["facet_count"] = part->mesh().facets_count();
        listed_part["painting"]    = std::move(part_painting);
        listed_parts.push_back(std::move(listed_part));
    }

    nlohmann::json painting = nlohmann::json::object();
    painting["object_id"]   = target->object->id().id;
    painting["volumes"]     = std::move(listed_parts);
    return CallToolResult::success(painting);
}

} // namespace Slic3r::App::Mcp
