#pragma once

#include <set>
#include <vector>

#include "Slic3r/App/Render/GeometryManager.hpp"
#include "Slic3r/Domain/Color.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

namespace Slic3r::Domain {
class Project;
} // namespace Slic3r::Domain

namespace Slic3r::App::Scene {
class Node;
class Scene;
} // namespace Slic3r::App::Scene

namespace Slic3r::App::Render {
class Device;
} // namespace Slic3r::App::Render

namespace Slic3r::App::Plater {

/**
 * @brief Tags the scene node which shows the open edges of its parent volume node.
 */
struct MeshErrorsNodeTag
{
};

/**
 * @brief Shows the errors remaining in meshes: the open edges of a volume are drawn as lines
 * on its surface, hidden by the geometry in front of them.
 */
class MeshErrorsOverlay
{
public:
    /**
     * @brief Shows the open edges of all the volumes of the @p scene in whose meshes errors
     * remain and removes them from the other volumes.
     *
     * @return Whether lines were added: they get the color contrasting with their volume by
     * update_open_edges_color().
     */
    bool update_scene(Render::Device& device, const Domain::Project& project, Scene::Scene& scene);

private:
    /**
     * @return The geometry of the open edges of the volume, nullptr if the volume is not found
     * or its mesh has no open edges.
     */
    Render::Geometry* open_edges_geometry(
        Render::Device& device,
        const Domain::Project& project,
        size_t object_id,
        size_t volume_id
    );

    Render::GeometryManager<size_t> m_geometry_manager{"mesh_errors"};
    /** @brief The erroneous volumes whose meshes turned out to have no open edges to show. */
    std::set<size_t> m_volume_ids_without_open_edges;
};

/**
 * @brief Makes the open edges shown at the @p volume_node, if any, contrast with the
 * @p mesh_color the volume is drawn with.
 */
void update_open_edges_color(Scene::Node& volume_node, const Domain::ColorRGBA& mesh_color);

/**
 * @return The opaque color of the open edges of a mesh drawn with the @p mesh_color: the one
 * of the pure colors, black and white which differs from it the most.
 */
Domain::ColorRGBA open_edges_color(const Domain::ColorRGBA& mesh_color);

/**
 * @return The open edges of the @p mesh, each as a pair of its end points.
 */
std::vector<Domain::Vec3f> open_edges_lines(const Domain::TriangleMesh& mesh);

} // namespace Slic3r::App::Plater
