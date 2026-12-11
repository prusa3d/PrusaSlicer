#include "Slic3r/App/Plater/MeshErrorsOverlay.hpp"

#include "Slic3r/App/Plater/PlaterSceneLayer.hpp"
#include "Slic3r/App/Render/Device.hpp"
#include "Slic3r/App/Render/GeometryBuilder.hpp"
#include "Slic3r/App/Scene/Node.hpp"
#include "Slic3r/App/Scene/NodeBuilder.hpp"
#include "Slic3r/App/Scene/Scene.hpp"
#include "Slic3r/App/Scene/SceneNodeTag.hpp"

#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Scene/MeshErrors.hpp"

#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <set>

#include <fmt/format.h>

namespace Slic3r::App::Plater {

using Scene::SceneNodeTag;

namespace {
// Moves the lines towards the camera, in the normalized depth, to get them in front of the
// triangles they lie on.
constexpr float OpenEdgesDepthOffset = 0.00001f;

std::set<size_t> erroneous_volume_ids(const Domain::Project& project)
{
    std::set<size_t> ids;
    for (const Domain::ModelObject* object : project.model().objects) {
        for (const Domain::ModelVolume* volume : object->volumes) {
            if (Biz::Scene::has_remaining_mesh_errors(*volume)) {
                ids.insert(volume->id().id);
            }
        }
    }
    return ids;
}

Scene::Node* open_edges_node(const Scene::Node& volume_node)
{
    for (const std::unique_ptr<Scene::Node>& child : volume_node.children()) {
        if (child->tag_of_type<MeshErrorsNodeTag>() != nullptr) {
            return child.get();
        }
    }
    return nullptr;
}

// Replaces the color and the transparency the lines would take over from their volume node.
Render::Material open_edges_material_override(const Domain::ColorRGBA& color)
{
    return Render::Material{}.set_uniform("uniform_color", color).set_transparent(false);
}
} // namespace

std::vector<Domain::Vec3f> open_edges_lines(const Domain::TriangleMesh& mesh)
{
    const indexed_triangle_set& its = mesh.its;

    std::vector<Domain::Vec3f> lines;
    for (const auto& [from, to] : Biz::Algorithms::TriangleMesh::its_get_open_edges(its)) {
        lines.push_back(its.vertices[from]);
        lines.push_back(its.vertices[to]);
    }
    return lines;
}

Domain::ColorRGBA open_edges_color(const Domain::ColorRGBA& mesh_color)
{
    // The opposite corner of the RGB cube differs by a half of the range in every channel at least.
    const auto opposite = [](float channel) { return channel < 0.5f ? 1.0f : 0.0f; };
    return {opposite(mesh_color.r()), opposite(mesh_color.g()), opposite(mesh_color.b()), 1.0f};
}

void update_open_edges_color(Scene::Node& volume_node, const Domain::ColorRGBA& mesh_color)
{
    if (Scene::Node* node = open_edges_node(volume_node)) {
        node->set_material_override(open_edges_material_override(open_edges_color(mesh_color)));
    }
}

Render::Geometry* MeshErrorsOverlay::open_edges_geometry(
    Render::Device& device,
    const Domain::Project& project,
    size_t object_id,
    size_t volume_id
)
{
    if (Render::Geometry* geometry = m_geometry_manager.get(volume_id)) {
        return geometry;
    }
    if (m_volume_ids_without_open_edges.contains(volume_id)) {
        return nullptr;
    }
    const Domain::ModelVolume* volume = project.find_volume_by_id(object_id, volume_id);
    if (!volume) {
        return nullptr;
    }
    const std::vector<Domain::Vec3f> lines = open_edges_lines(volume->mesh());
    if (lines.empty()) {
        m_volume_ids_without_open_edges.insert(volume_id);
        return nullptr;
    }
    m_geometry_manager.set(volume_id, Render::geometry_from_lines(device, lines));
    return m_geometry_manager.get(volume_id);
}

bool MeshErrorsOverlay::update_scene(
    Render::Device& device,
    const Domain::Project& project,
    Scene::Scene& scene
)
{
    const std::set<size_t> erroneous_ids = erroneous_volume_ids(project);
    std::erase_if(
        m_volume_ids_without_open_edges,
        [&erroneous_ids](size_t volume_id) { return !erroneous_ids.contains(volume_id); }
    );
    // Every node with open edges uses a kept geometry: there is nothing to add or to remove.
    if (erroneous_ids.empty() && m_geometry_manager.is_empty()) {
        return false;
    }

    Scene::Node::NodeList volume_nodes;
    scene.root().query(
        [](const Scene::Node* node)
        {
            const SceneNodeTag* tag = node->tag_of_type<SceneNodeTag>();
            return tag != nullptr && tag->volume_id != 0;
        },
        volume_nodes,
        true
    );

    // The same depth test as of the contours of the painted areas: the lines lie on the mesh.
    const Render::Material material =
        Render::Material{}
            .set_shader(device.context().shader_manager().shader("mm_contour"))
            .set_uniform("offset", OpenEdgesDepthOffset);

    bool added = false;
    std::set<size_t> shown_volume_ids;
    for (Scene::Node* volume_node : volume_nodes) {
        const SceneNodeTag& tag = *volume_node->tag_of_type<SceneNodeTag>();
        Scene::Node* shown_node = open_edges_node(*volume_node);

        if (!erroneous_ids.contains(tag.volume_id)) {
            if (shown_node) {
                scene.remove_child(shown_node);
            }
            continue;
        }
        if (shown_node) {
            shown_volume_ids.insert(tag.volume_id);
            continue;
        }
        Render::Geometry* geometry =
            open_edges_geometry(device, project, tag.object_id, tag.volume_id);
        if (!geometry) {
            continue;
        }
        shown_volume_ids.insert(tag.volume_id);

        Scene::NodeBuilder builder{scene};
        builder.set_debug_name(fmt::format("mesh_errors_{}_{}", tag.instance_id, tag.volume_id))
            .set_tag(MeshErrorsNodeTag{})
            .set_mesh(geometry, material, Scene::RenderLayerId(PlaterSceneLayer::DocumentObjects))
            .set_shadows({false, false});

        Scene::Node* node = builder.build().release();
        node->set_material_override(open_edges_material_override(Domain::ColorRGBA::RED()));
        scene.add_child(node, volume_node);
        added = true;
    }

    m_geometry_manager.release_if(
        [&shown_volume_ids](const size_t& volume_id, const Render::Geometry&)
        { return !shown_volume_ids.contains(volume_id); }
    );
    return added;
}

} // namespace Slic3r::App::Plater
