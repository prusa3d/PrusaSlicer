#include "Slic3r/App/Mcp/SceneToolGroup.hpp"

#include <array>
#include <numbers>
#include <vector>

#include <fmt/format.h>

#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/ArrangeInteractor.hpp"
#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Biz/Mcp/ToolOperation.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "ToolJsonUtils.hpp"

namespace Slic3r::App::Mcp {

using Biz::UndoSnapshotType;
using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolOperation;
using Biz::Mcp::ToolParameter;

namespace {

constexpr std::size_t shape_count = 3;

enum class ShapeKind
{
    Cube,
    Cylinder,
    Sphere
};

struct Shape
{
    std::string_view name;
    std::string_view object_name;
    ShapeKind kind;
    UndoSnapshotType object_snapshot_type;
};

constexpr std::array<Shape, shape_count> shapes{{
    {"cube", "Cube", ShapeKind::Cube, UndoSnapshotType::AddCube},
    {"cylinder", "Cylinder", ShapeKind::Cylinder, UndoSnapshotType::AddCylinder},
    {"sphere", "Sphere", ShapeKind::Sphere, UndoSnapshotType::AddSphere},
}};

struct VolumeKind
{
    Domain::ModelVolumeType type;
    /// In the order of the shapes.
    std::array<UndoSnapshotType, shape_count> snapshot_types;
};

constexpr std::array<VolumeKind, 5> volume_kinds{{
    {Domain::ModelVolumeType::MODEL_PART,
     {UndoSnapshotType::AddVolumeCube,
      UndoSnapshotType::AddVolumeCylinder,
      UndoSnapshotType::AddVolumeSphere}},
    {Domain::ModelVolumeType::NEGATIVE_VOLUME,
     {UndoSnapshotType::AddNegativeVolumeCube,
      UndoSnapshotType::AddNegativeVolumeCylinder,
      UndoSnapshotType::AddNegativeVolumeSphere}},
    {Domain::ModelVolumeType::PARAMETER_MODIFIER,
     {UndoSnapshotType::AddModifierCube,
      UndoSnapshotType::AddModifierCylinder,
      UndoSnapshotType::AddModifierSphere}},
    {Domain::ModelVolumeType::SUPPORT_BLOCKER,
     {UndoSnapshotType::AddSupportBlockerCube,
      UndoSnapshotType::AddSupportBlockerCylinder,
      UndoSnapshotType::AddSupportBlockerSphere}},
    {Domain::ModelVolumeType::SUPPORT_ENFORCER,
     {UndoSnapshotType::AddSupportModifierCube,
      UndoSnapshotType::AddSupportModifierCylinder,
      UndoSnapshotType::AddSupportModifierSphere}},
}};

// The same resolution as the shapes that the user adds from the menu.
constexpr double cylinder_angle_step = 2.0 * std::numbers::pi / 180.0;
constexpr double sphere_angle_step   = 2.0 * std::numbers::pi / 32.0;

constexpr int max_instance_count = 1000;

/**
 * @brief Finds the position of an item by its name. The name must have passed the validation.
 */
template <typename NamedItems>
std::size_t find_index_by_name(const NamedItems& named_items, const std::string& name)
{
    return static_cast<std::size_t>(
        std::ranges::find(named_items, name, [](const auto& named_item) { return named_item.name; })
        - named_items.begin()
    );
}

/**
 * @brief Makes a shape that fits into a box with all sides 1 mm long.
 */
indexed_triangle_set make_unit_shape(const ShapeKind shape_kind)
{
    using namespace Biz::Algorithms::TriangleMesh;
    switch (shape_kind) {
    case ShapeKind::Cube:
        return its_make_cube(1.0, 1.0, 1.0);
    case ShapeKind::Cylinder:
        return its_make_cylinder(0.5, 1.0, cylinder_angle_step);
    case ShapeKind::Sphere:
        return its_make_sphere(0.5, sphere_angle_step);
    }

    return indexed_triangle_set{};
}

Biz::Mcp::ToolValueSchema vector_value(const std::optional<double> minimum = std::nullopt)
{
    return Biz::Mcp::array_value(Biz::Mcp::number_value(minimum), 3, 3);
}

ToolParameter make_object_id_parameter(const std::string& description)
{
    return ToolParameter{
        .name         = "object_id",
        .description  = description,
        .value_schema = Biz::Mcp::integer_value(1),
        .required     = true,
    };
}

ToolParameter make_object_ids_parameter(const std::string& description)
{
    return ToolParameter{
        .name         = "object_ids",
        .description  = description,
        .value_schema = Biz::Mcp::array_value(Biz::Mcp::integer_value(1), 1),
        .required     = true,
    };
}

std::string make_unknown_object_message(const std::size_t object_id)
{
    return fmt::format(
        "There is no object with the id {} in the selected project. "
        "Call get_objects to list the objects.",
        object_id
    );
}

/**
 * @brief Finds the objects with the given ids in the selected project.
 *
 * @return The objects or a message that names the first id that does not exist.
 */
tl::expected<std::vector<const Domain::ModelObject*>, std::string>
find_objects(const Domain::Project& project, const nlohmann::json& object_ids)
{
    std::vector<const Domain::ModelObject*> objects;
    for (const nlohmann::json& object_id_value : object_ids) {
        const std::size_t object_id       = object_id_value.get<std::size_t>();
        const Domain::ModelObject* object = project.find_object_by_id(object_id);
        if (object == nullptr) {
            return tl::unexpected(make_unknown_object_message(object_id));
        }

        objects.push_back(object);
    }

    return objects;
}

/**
 * @brief Makes a selection of all instances of the given objects.
 */
Biz::Scene::ObjectSelection select_instances(const std::vector<const Domain::ModelObject*>& objects)
{
    Biz::Scene::ObjectSelection selection{.mode = Biz::Scene::SelectionMode::Instance};
    for (const Domain::ModelObject* object : objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            selection.elements.emplace_back(object->id().id, instance->id().id);
        }
    }

    return selection;
}

nlohmann::json instances_to_json(const Domain::ElementRefs& instances)
{
    nlohmann::json instance_ids = nlohmann::json::array();
    for (const Domain::ElementRef& instance : instances) {
        instance_ids.push_back(instance.instance_id);
    }

    return instance_ids;
}

} // namespace

SceneToolGroup::SceneToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{}

void SceneToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    const ToolParameter shape_parameter{
        .name         = "shape",
        .description  = "Shape to add.",
        .value_schema = Biz::Mcp::enumeration_value(collect_item_names(shapes)),
        .required     = true,
    };

    tool_registry.register_tool(
        Tool{
            .name  = "add_shape",
            .title = "Add shape",
            .description =
                "Adds a cube, cylinder or sphere as a new object to the selected bed and arranges "
                "it next to the other objects. The shape has the default size of the application. "
                "Use transform_objects to resize it. "
                "Returns the ids of the new object and instance.",
            .parameters = {shape_parameter},
            .handler =
                [this](
                    const nlohmann::json& arguments,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { add_shape(arguments, tool_operation); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "add_volume",
            .title = "Add volume to object",
            .description =
                "Adds a cube, cylinder or sphere to an existing object as a part, a negative "
                "volume, a modifier, a support blocker or a support enforcer. A modifier changes "
                "the print settings inside its shape, use set_object_config with its volume id. "
                "Returns the id of the new volume.",
            .parameters =
                {make_object_id_parameter("Id of the object that gets the volume."),
                 ToolParameter{
                     .name         = "volume_type",
                     .description  = "What the volume is for.",
                     .value_schema = Biz::Mcp::enumeration_value(volume_type_names()),
                     .required     = true,
                 },
                 shape_parameter,
                 ToolParameter{
                     .name         = "size",
                     .description  = "Size of the volume along X, Y and Z in millimeters.",
                     .value_schema = vector_value(0.001),
                     .required     = true,
                 },
                 ToolParameter{
                     .name = "position",
                     .description =
                         "Center of the volume in the coordinates of the object, in millimeters. "
                         "The center of the object is used when it is not given.",
                     .value_schema = vector_value(),
                 }},
            .handler = [this](const nlohmann::json& arguments) { return add_volume(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "transform_objects",
            .title = "Move, rotate or scale objects",
            .description =
                "Moves, rotates and scales objects together around their common center. "
                "The scale comes first, then the rotation and then the move. "
                "At least one of translate, rotate and scale must be given.",
            .parameters =
                {make_object_ids_parameter("Ids of the objects to transform."),
                 ToolParameter{
                     .name         = "translate",
                     .description  = "Move along X, Y and Z in millimeters.",
                     .value_schema = vector_value(),
                 },
                 ToolParameter{
                     .name         = "rotate",
                     .description  = "Rotation around the X, Y and Z axis in degrees.",
                     .value_schema = vector_value(),
                 },
                 ToolParameter{
                     .name         = "scale",
                     .description  = "Scale factors along X, Y and Z, where 1 keeps the size.",
                     .value_schema = vector_value(0.001),
                 },
                 ToolParameter{
                     .name          = "place_on_bed",
                     .description   = "Put the objects back on the bed after the change.",
                     .value_schema  = Biz::Mcp::boolean_value(),
                     .default_value = true,
                 }},
            .handler = [this](const nlohmann::json& arguments)
            { return transform_objects(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name        = "delete_objects",
            .title       = "Delete objects",
            .description = "Deletes objects with all their instances from the selected project. "
                           "Use it only when the user asks for it. It can be reverted with undo.",
            .parameters  = {make_object_ids_parameter("Ids of the objects to delete.")},
            .annotations = {.destructive_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return delete_objects(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "set_instance_count",
            .title = "Set number of copies",
            .description =
                "Sets how many copies of an object are printed. New copies are arranged on the "
                "bed, a lower number removes copies.",
            .parameters =
                {make_object_id_parameter("Id of the object."),
                 ToolParameter{
                     .name         = "count",
                     .description  = "Number of copies including the original.",
                     .value_schema = Biz::Mcp::integer_value(1, max_instance_count),
                     .required     = true,
                 }},
            .annotations = {.destructive_hint = true, .idempotent_hint = true},
            .handler =
                [this](
                    const nlohmann::json& arguments,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { set_instance_count(arguments, tool_operation); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "undo",
            .title = "Undo",
            .description =
                "Reverts the last step of the undo history of the selected project. "
                "It does not revert the values of the presets nor which presets are selected.",
            .handler = [this](const nlohmann::json&) { return undo(); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name        = "redo",
            .title       = "Redo",
            .description = "Applies again the change that the last undo reverted.",
            .handler     = [this](const nlohmann::json&) { return redo(); },
        }
    );
}

void SceneToolGroup::add_shape(
    const nlohmann::json& arguments,
    const std::shared_ptr<ToolOperation>& tool_operation
) const
{
    Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    if (scene_interactor.bed_selection().empty()) {
        tool_operation->complete(CallToolResult::error("No bed is selected in PrusaSlicer."));
        return;
    }

    const std::size_t shape_index =
        find_index_by_name(shapes, arguments.at("shape").get_ref<const std::string&>());
    const Shape& shape = shapes[shape_index];

    const Domain::ElementRefs new_instances = scene_interactor.add_object_to_active_bed(
        make_unit_shape(shape.kind),
        std::string(shape.object_name)
    );
    // The arrangement runs in the background and takes the undo snapshot when it finishes.
    m_project_interactor.arrange_interactor().arrange_added_instances(
        m_project_interactor.selected_project_id(),
        new_instances,
        scene_interactor.bed_selection().last_selected_bed(),
        shape.object_snapshot_type
    );
    m_project_interactor.arrange_interactor().run_when_added_arranged(
        [tool_operation, new_instances]()
        {
            nlohmann::json added_object  = nlohmann::json::object();
            added_object["object_id"]    = new_instances.front().object_id;
            added_object["instance_ids"] = instances_to_json(new_instances);
            tool_operation->complete(CallToolResult::success(added_object));
        }
    );
}

CallToolResult SceneToolGroup::add_volume(const nlohmann::json& arguments) const
{
    const Domain::Project& project    = m_project_interactor.selected_project();
    const std::size_t object_id       = arguments.at("object_id").get<std::size_t>();
    const Domain::ModelObject* object = project.find_object_by_id(object_id);
    if (object == nullptr || object->instances.empty()) {
        return CallToolResult::error(make_unknown_object_message(object_id));
    }

    const std::size_t shape_index =
        find_index_by_name(shapes, arguments.at("shape").get_ref<const std::string&>());
    const Domain::ModelVolumeType volume_type =
        volume_type_from_name(arguments.at("volume_type").get_ref<const std::string&>());
    const VolumeKind& volume_kind =
        *std::ranges::find(volume_kinds, volume_type, &VolumeKind::type);
    const Domain::ModelInstance& instance = *object->instances.front();

    // The center of the mesh is its origin, so the position of the volume is its center.
    Domain::TriangleMesh mesh{make_unit_shape(shapes[shape_index].kind)};
    mesh.translate(-Biz::Algorithms::BoundingBox::center(mesh.bounding_box()).cast<float>());
    mesh.scale(vector_from_json(arguments.at("size")).cast<float>());

    const Domain::Vec3d position = arguments.contains("position") ?
        vector_from_json(arguments.at("position")) :
        Biz::Algorithms::BoundingBox::
            center(Biz::Algorithms::ModelObject::instance_bounding_box(*object, instance, true));

    Domain::Transform3d volume_transformation = Domain::Transform3d::Identity();
    volume_transformation.translation()       = position;

    // Added like from the menu to the selected object, which updates the beds of all its instances.
    Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    scene_interactor.set_object_selection(
        Biz::Scene::ObjectSelection{
            .mode     = Biz::Scene::SelectionMode::Instance,
            .elements = {Domain::ElementRef(object_id, instance.id().id)},
        }
    );
    scene_interactor.add_volume_from_mesh(
        std::move(mesh),
        volume_type,
        std::string(shapes[shape_index].object_name),
        volume_transformation.matrix()
    );
    m_project_interactor.undo_provider().take_snapshot(volume_kind.snapshot_types[shape_index]);

    nlohmann::json added_volume = nlohmann::json::object();
    added_volume["object_id"]   = object_id;
    // The new volume is selected. It need not be the last volume, the volumes are sorted by type.
    added_volume["volume_id"] = scene_interactor.object_selection().elements.front().volume_id;
    return CallToolResult::success(added_volume);
}

CallToolResult SceneToolGroup::transform_objects(const nlohmann::json& arguments) const
{
    const bool is_translated = arguments.contains("translate");
    const bool is_rotated    = arguments.contains("rotate");
    const bool is_scaled     = arguments.contains("scale");
    if (!is_translated && !is_rotated && !is_scaled) {
        return CallToolResult::error("Give at least one of translate, rotate and scale.");
    }

    const tl::expected<std::vector<const Domain::ModelObject*>, std::string> objects =
        find_objects(m_project_interactor.selected_project(), arguments.at("object_ids"));
    if (!objects.has_value()) {
        return CallToolResult::error(objects.error());
    }

    Domain::BoundingBox3d bounding_box;
    for (const Domain::ModelObject* object : *objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            bounding_box = Biz::Algorithms::BoundingBox::merge(
                bounding_box,
                Biz::Algorithms::ModelObject::instance_bounding_box(*object, *instance)
            );
        }
    }

    const Domain::Vec3d center = Biz::Algorithms::BoundingBox::center(bounding_box);

    // Applied to a point from the last line to the first one.
    Domain::Transform3d transform = Domain::Transform3d::Identity();
    if (is_translated) {
        transform.translate(vector_from_json(arguments.at("translate")));
    }

    transform.translate(center);
    if (is_rotated) {
        const Domain::Vec3d angles =
            vector_from_json(arguments.at("rotate")) * (std::numbers::pi / 180.0);
        transform.rotate(Eigen::AngleAxisd(angles.z(), Domain::Vec3d::UnitZ()));
        transform.rotate(Eigen::AngleAxisd(angles.y(), Domain::Vec3d::UnitY()));
        transform.rotate(Eigen::AngleAxisd(angles.x(), Domain::Vec3d::UnitX()));
    }

    if (is_scaled) {
        transform.scale(vector_from_json(arguments.at("scale")));
    }

    transform.translate(-center);

    Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    scene_interactor.set_object_selection(select_instances(*objects));
    scene_interactor
        .transform_selection(transform.matrix(), arguments.at("place_on_bed").get<bool>());
    m_project_interactor.undo_provider().take_snapshot(
        is_scaled      ? UndoSnapshotType::SetScale :
            is_rotated ? UndoSnapshotType::SetRotation :
                         UndoSnapshotType::SetTranslation
    );

    nlohmann::json transformed_objects    = nlohmann::json::object();
    transformed_objects["object_ids"]     = arguments.at("object_ids");
    transformed_objects["instance_count"] = scene_interactor.object_selection().elements.size();
    return CallToolResult::success(transformed_objects);
}

CallToolResult SceneToolGroup::delete_objects(const nlohmann::json& arguments) const
{
    const tl::expected<std::vector<const Domain::ModelObject*>, std::string> objects =
        find_objects(m_project_interactor.selected_project(), arguments.at("object_ids"));
    if (!objects.has_value()) {
        return CallToolResult::error(objects.error());
    }

    Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    scene_interactor.set_object_selection(select_instances(*objects));
    scene_interactor.delete_selected_elements();
    m_project_interactor.undo_provider().take_snapshot(UndoSnapshotType::DeleteSelection);

    nlohmann::json deleted_objects        = nlohmann::json::object();
    deleted_objects["deleted_object_ids"] = arguments.at("object_ids");
    return CallToolResult::success(deleted_objects);
}

void SceneToolGroup::set_instance_count(
    const nlohmann::json& arguments,
    const std::shared_ptr<ToolOperation>& tool_operation
) const
{
    const std::size_t object_id = arguments.at("object_id").get<std::size_t>();
    const Domain::ModelObject* object =
        m_project_interactor.selected_project().find_object_by_id(object_id);
    if (object == nullptr || object->instances.empty()) {
        tool_operation->complete(CallToolResult::error(make_unknown_object_message(object_id)));
        return;
    }

    const int instance_count                      = arguments.at("count").get<int>();
    Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    scene_interactor.set_object_selection(
        Biz::Scene::ObjectSelection{
            .mode     = Biz::Scene::SelectionMode::Instance,
            .elements = {Domain::ElementRef(object_id, object->instances.front()->id().id)},
        }
    );
    const Domain::ElementRefs new_instances =
        scene_interactor.set_selected_objects_instance_count(instance_count);
    // The arrangement runs in the background and takes the undo snapshot when it finishes.
    m_project_interactor.arrange_interactor().arrange_added_instances(
        m_project_interactor.selected_project_id(),
        new_instances,
        scene_interactor.bed_selection().last_selected_bed(),
        UndoSnapshotType::SetNumberOfInstances
    );
    m_project_interactor.arrange_interactor().run_when_added_arranged(
        [tool_operation, object_id, instance_count, new_instances]()
        {
            nlohmann::json changed_object      = nlohmann::json::object();
            changed_object["object_id"]        = object_id;
            changed_object["instance_count"]   = instance_count;
            changed_object["new_instance_ids"] = instances_to_json(new_instances);
            tool_operation->complete(CallToolResult::success(changed_object));
        }
    );
}

CallToolResult SceneToolGroup::undo() const
{
    Biz::IUndoProvider& undo_provider = m_project_interactor.undo_provider();
    if (!undo_provider.is_undo_possible()) {
        return CallToolResult::error("There is nothing to undo.");
    }

    undo_provider.select_snapshot(Biz::UndoSnapshotSelection::Prev{});
    return CallToolResult::success({{"can_undo", undo_provider.is_undo_possible()}});
}

CallToolResult SceneToolGroup::redo() const
{
    Biz::IUndoProvider& undo_provider = m_project_interactor.undo_provider();
    if (!undo_provider.is_redo_possible()) {
        return CallToolResult::error("There is nothing to redo.");
    }

    undo_provider.select_snapshot(Biz::UndoSnapshotSelection::Next{});
    return CallToolResult::success({{"can_redo", undo_provider.is_redo_possible()}});
}

} // namespace Slic3r::App::Mcp
