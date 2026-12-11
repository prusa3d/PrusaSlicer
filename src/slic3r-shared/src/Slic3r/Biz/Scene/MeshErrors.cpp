#include "Slic3r/Biz/Scene/MeshErrors.hpp"

#include "Slic3r/Biz/Scene/Selection.hpp"

#include "Slic3r/Domain/ElementRef.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <set>
#include <utility>

namespace Slic3r::Biz::Scene {

namespace {
bool are_mesh_errors_reported(const Domain::ModelVolume& volume)
{
    return !volume.is_cut_connector();
}

/**
 * @brief Mesh errors of one item of a selection.
 */
struct ItemMeshErrors
{
    int open_edges{0};
    Domain::RepairedMeshErrors repaired_errors;
    std::vector<size_t> erroneous_volume_ids;

    void add(const Domain::ModelVolume& volume)
    {
        const Domain::TriangleMeshStats& stats = volume.mesh().stats();
        open_edges += stats.open_edges;
        repaired_errors.merge(stats.repaired_errors);
        if (has_remaining_mesh_errors(volume)) {
            erroneous_volume_ids.push_back(volume.id().id);
        }
    }

    bool is_of_kind(MeshErrorsKind kind) const
    {
        const bool has_remaining = !erroneous_volume_ids.empty();
        return kind == MeshErrorsKind::Remaining ? has_remaining :
                                                   !has_remaining && repaired_errors.repaired();
    }
};
} // namespace

bool has_remaining_mesh_errors(const Domain::ModelVolume& volume)
{
    return are_mesh_errors_reported(volume) && !volume.mesh().stats().manifold();
}

SelectionMeshErrors collect_selection_mesh_errors(
    const Domain::Project& project,
    const ObjectSelection& selection,
    MeshErrorsKind kind,
    const std::set<size_t>& ignored_volume_ids
)
{
    SelectionMeshErrors errors;

    // An object is listed once per selected instance, the volume id is 0 for a whole object.
    std::set<std::pair<size_t, size_t>> visited;
    for (const Domain::ElementRef& element : selection.elements) {
        if (element.is_wipe_tower()) {
            continue;
        }
        const bool is_volume = selection.mode == SelectionMode::Volume && element.has_volume();
        if (!visited.emplace(element.object_id, is_volume ? element.volume_id : 0).second) {
            continue;
        }
        const Domain::ModelObject* object = project.find_object_by_id(element.object_id);
        if (!object) {
            continue;
        }

        ItemMeshErrors item;
        const std::string* name = &object->name;
        if (is_volume) {
            const Domain::ModelVolume* volume =
                project.find_volume_by_id(element.object_id, element.volume_id);
            if (!volume || !are_mesh_errors_reported(*volume)
                || ignored_volume_ids.contains(volume->id().id)) {
                continue;
            }
            item.add(*volume);
            if (!volume->name.empty()) {
                name = &volume->name;
            }
        } else {
            for (const Domain::ModelVolume* volume : object->volumes) {
                if (are_mesh_errors_reported(*volume)
                    && !ignored_volume_ids.contains(volume->id().id)) {
                    item.add(*volume);
                }
            }
        }

        if (item.is_of_kind(kind)) {
            errors.open_edges += item.open_edges;
            errors.repaired_errors.merge(item.repaired_errors);
            errors.names.push_back(*name);
            errors.erroneous_volume_ids.insert(
                errors.erroneous_volume_ids.end(),
                item.erroneous_volume_ids.begin(),
                item.erroneous_volume_ids.end()
            );
        }
    }

    return errors;
}

} // namespace Slic3r::Biz::Scene
