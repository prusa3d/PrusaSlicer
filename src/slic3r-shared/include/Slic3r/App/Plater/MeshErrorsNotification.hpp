#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/ISelectedProjectChangedListener.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::Biz::Scene {
struct SelectionMeshErrors;
} // namespace Slic3r::Biz::Scene

namespace Slic3r::App::PopNotification {
class PopNotificationCenter;
} // namespace Slic3r::App::PopNotification

namespace Slic3r::App::Plater {

/**
 * @brief Shows the notifications about the mesh errors of objects and volumes.
 *
 * A warning lists the errors of the selected objects or volumes in whose meshes errors
 * remain, with a button to repair them where the repair is available. The warning stays
 * until the meshes change, so it is still there after a failed repair.
 *
 * A regular notification, which closes itself after a while, lists the objects or volumes
 * just imported from files whose mesh errors were all repaired while loading.
 *
 * @note Closed by the user, the warning is not shown again for the meshes it reported. A mesh
 * is reported again after it has changed, the dismissals are not kept between the sessions.
 */
class MeshErrorsNotification final :
    public Biz::Scene::ISceneSelectionChangedListener,
    public Biz::Scene::ISceneChangedListener,
    public Biz::ISelectedProjectChangedListener,
    public Biz::IProjectsChangedListener
{
public:
    MeshErrorsNotification(
        Biz::ProjectInteractor& project_interactor,
        PopNotification::PopNotificationCenter& notify
    );

    ~MeshErrorsNotification() final;

    void on_scene_selection_changed(
        Domain::SelectionId project_id,
        const Biz::Scene::ObjectSelection& selection
    ) override;

    /**
     * @brief The errors of the selected volumes may be gone (after a repair) or new.
     */
    void on_volume_mesh_changed(
        Domain::SelectionId project_id,
        const Domain::ElementRefs& volumes
    ) override;

    void on_model_reloaded(Domain::SelectionId project_id) override;

    void on_element_renamed(Domain::SelectionId project_id, const Domain::ElementRef& id) override;

    void on_selected_project_changed(size_t index) override;

    void on_project_will_be_removed(Domain::SelectionId project_id) override;

    void on_models_imported(
        Domain::SelectionId project_id,
        const Domain::ElementRefs& instances
    ) override;

    void on_volumes_imported(
        Domain::SelectionId project_id,
        const Domain::ElementRefs& volumes
    ) override;

private:
    /**
     * @brief Shows the warning for the current selection of the active project, closes it if
     * no errors remain in the selected meshes or the user has dismissed all of them.
     */
    void refresh();

    /**
     * @brief Remembers that the user closed the warning about the @p volume_ids.
     */
    void dismiss(Domain::SelectionId project_id, const std::vector<size_t>& volume_ids);

    /**
     * @brief Shows the regular notification about the @p imported items whose mesh errors
     * were all repaired while loading, if there are any.
     */
    void show_auto_repaired(
        Domain::SelectionId project_id,
        const Biz::Scene::ObjectSelection& imported
    );

    Biz::ProjectInteractor& m_project_interactor;
    PopNotification::PopNotificationCenter& m_notify;
    std::map<Domain::SelectionId, std::set<size_t>> m_dismissed_volume_ids;
};

/**
 * @return The text of the mesh errors warning: the names of the erroneous items followed by
 * the errors repaired while loading and by the errors remaining in the meshes.
 */
std::string mesh_errors_text(const Biz::Scene::SelectionMeshErrors& errors);

/**
 * @return The text of the notification about the auto-repaired meshes: the names of the
 * repaired items, each on its own line. A long list is shortened.
 */
std::string auto_repaired_meshes_text(const std::vector<std::string>& names);

} // namespace Slic3r::App::Plater
