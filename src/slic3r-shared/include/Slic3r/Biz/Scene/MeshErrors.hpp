#pragma once

#include <set>
#include <string>
#include <vector>

#include "Slic3r/Domain/TriangleMesh.hpp"

namespace Slic3r::Domain {
class ModelVolume;
class Project;
} // namespace Slic3r::Domain

namespace Slic3r::Biz::Scene {

struct ObjectSelection;

/**
 * @return Whether errors remain in the mesh of the @p volume, they were not repaired while
 * loading. The cut connectors are never reported: they are not listed in the object list.
 */
bool has_remaining_mesh_errors(const Domain::ModelVolume& volume);

/**
 * @brief Tells which erroneous items of a selection are collected.
 */
enum class MeshErrorsKind
{
    Remaining,   ///< The items with errors remaining in their meshes.
    AutoRepaired ///< The items whose mesh errors were all repaired while loading.
};

/**
 * @brief Mesh errors of the items of a selection, summed up.
 */
struct SelectionMeshErrors
{
    int open_edges{0};
    Domain::RepairedMeshErrors repaired_errors;
    /** @brief Names of the collected objects or volumes. */
    std::vector<std::string> names;
    /** @brief Ids of the volumes of the collected items in whose meshes errors remain. */
    std::vector<size_t> erroneous_volume_ids;

    bool empty() const
    {
        return names.empty();
    }
};

/**
 * @brief Collects the mesh errors of the items of @p selection which are of the given @p kind.
 *
 * An item is a selected volume of a volume selection, a selected object with all its volumes
 * otherwise. All the errors of a collected item are summed up, the repaired ones included.
 * The cut connectors are left out.
 *
 * @param ignored_volume_ids Volumes left out, as if they were not part of the project
 */
SelectionMeshErrors collect_selection_mesh_errors(
    const Domain::Project& project,
    const ObjectSelection& selection,
    MeshErrorsKind kind,
    const std::set<size_t>& ignored_volume_ids = {}
);

} // namespace Slic3r::Biz::Scene
