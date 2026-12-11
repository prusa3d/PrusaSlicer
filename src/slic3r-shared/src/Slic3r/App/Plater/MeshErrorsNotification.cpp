#include "Slic3r/App/Plater/MeshErrorsNotification.hpp"

#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"

#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/MeshErrors.hpp"

#include <chrono>

#include <fmt/format.h>
#include <fmt/ranges.h>

namespace Slic3r::App::Plater {

using namespace Slic3r::Biz;
using namespace Slic3r::App::PopNotification;

namespace {
constexpr size_t MaxListedNames = 3;
constexpr size_t MaxListedAutoRepairedNames = 10;
constexpr std::chrono::seconds AutoRepairedTimeout{10};

void append_count(std::vector<std::string>& items, const std::string& format, int count)
{
    if (count > 0) {
        items.push_back(fmt::format(fmt::runtime(format), count));
    }
}

std::string join(const std::vector<std::string>& items)
{
    return fmt::format("{}", fmt::join(items, ", "));
}

std::string listed_names(const std::vector<std::string>& names)
{
    if (names.size() <= MaxListedNames) {
        return join(names);
    }
    return fmt::format(
        "{}...",
        join(std::vector<std::string>(names.begin(), names.begin() + MaxListedNames))
    );
}

std::string repaired_errors_list(const Domain::RepairedMeshErrors& errors)
{
    std::vector<std::string> items;
    append_count(
        items,
        // TRN Mesh errors notification: {} is a number of degenerate facets removed while loading the model.
        _L_PLURAL_u8("{} degenerate facet", "{} degenerate facets", errors.degenerate_facets),
        errors.degenerate_facets
    );
    append_count(
        items,
        // TRN Mesh errors notification: {} is a number of edges fixed while loading the model.
        _L_PLURAL_u8("{} edge fixed", "{} edges fixed", errors.edges_fixed),
        errors.edges_fixed
    );
    append_count(
        items,
        // TRN Mesh errors notification: {} is a number of facets removed while loading the model.
        _L_PLURAL_u8("{} facet removed", "{} facets removed", errors.facets_removed),
        errors.facets_removed
    );
    append_count(
        items,
        // TRN Mesh errors notification: {} is a number of facets reversed while loading the model.
        _L_PLURAL_u8("{} facet reversed", "{} facets reversed", errors.facets_reversed),
        errors.facets_reversed
    );
    append_count(
        items,
        // TRN Mesh errors notification: {} is a number of backward edges fixed while loading the model.
        _L_PLURAL_u8("{} backward edge", "{} backward edges", errors.backwards_edges),
        errors.backwards_edges
    );
    return join(items);
}
} // namespace

std::string auto_repaired_meshes_text(const std::vector<std::string>& names)
{
    if (names.size() <= MaxListedAutoRepairedNames) {
        return fmt::format("{}", fmt::join(names, "\n"));
    }
    return fmt::format(
        "{}\n...",
        fmt::join(names.begin(), names.begin() + MaxListedAutoRepairedNames, "\n")
    );
}

std::string mesh_errors_text(const Scene::SelectionMeshErrors& errors)
{
    std::string text = listed_names(errors.names);

    if (errors.repaired_errors.repaired()) {
        text += "\n" + fmt::format(
            // TRN Mesh errors notification: {} is a list of the errors fixed while loading the model, e.g. "3 degenerate facets, 5 edges fixed".
            fmt::runtime(_u8L("Auto-repaired: {}")),
            repaired_errors_list(errors.repaired_errors)
        );
    }
    if (errors.open_edges > 0) {
        text += "\n" + fmt::format(
            // TRN Mesh errors notification: {} is a list of the errors left in the mesh, e.g. "7 open edges".
            fmt::runtime(_u8L("Remaining: {}")),
            fmt::format(
                // TRN Mesh errors notification: {} is a number of open edges left in the mesh.
                fmt::runtime(_L_PLURAL_u8("{} open edge", "{} open edges", errors.open_edges)),
                errors.open_edges
            )
        );
    }
    return text;
}

MeshErrorsNotification::MeshErrorsNotification(
    ProjectInteractor& project_interactor,
    PopNotificationCenter& notify
) :
    m_project_interactor(project_interactor),
    m_notify(notify)
{
    Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    scene_interactor.add_listener<Scene::ISceneSelectionChangedListener>(this);
    scene_interactor.add_listener<Scene::ISceneChangedListener>(this);
    m_project_interactor.add_listener<ISelectedProjectChangedListener>(this);
    m_project_interactor.add_listener<IProjectsChangedListener>(this);
}

MeshErrorsNotification::~MeshErrorsNotification()
{
    m_notify.close_notifications_of_type(PopNotificationType::MeshErrors);
    m_notify.close_notifications_of_type(PopNotificationType::MeshErrorsAutoRepaired);

    Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    scene_interactor.remove_listener<Scene::ISceneSelectionChangedListener>(this);
    scene_interactor.remove_listener<Scene::ISceneChangedListener>(this);
    m_project_interactor.remove_listener<ISelectedProjectChangedListener>(this);
    m_project_interactor.remove_listener<IProjectsChangedListener>(this);
}

void MeshErrorsNotification::on_scene_selection_changed(
    Domain::SelectionId /*project_id*/,
    const Scene::ObjectSelection& /*selection*/
)
{
    refresh();
}

void MeshErrorsNotification::on_volume_mesh_changed(
    Domain::SelectionId /*project_id*/,
    const Domain::ElementRefs& /*volumes*/
)
{
    refresh();
}

void MeshErrorsNotification::on_model_reloaded(Domain::SelectionId /*project_id*/)
{
    refresh();
}

void MeshErrorsNotification::on_element_renamed(
    Domain::SelectionId /*project_id*/,
    const Domain::ElementRef& /*id*/
)
{
    refresh();
}

void MeshErrorsNotification::on_selected_project_changed(size_t /*index*/)
{
    refresh();
}

void MeshErrorsNotification::on_project_will_be_removed(Domain::SelectionId project_id)
{
    m_dismissed_volume_ids.erase(project_id);
}

void MeshErrorsNotification::on_models_imported(
    Domain::SelectionId project_id,
    const Domain::ElementRefs& instances
)
{
    show_auto_repaired(project_id, {Scene::SelectionMode::Instance, instances});
}

void MeshErrorsNotification::on_volumes_imported(
    Domain::SelectionId project_id,
    const Domain::ElementRefs& volumes
)
{
    show_auto_repaired(project_id, {Scene::SelectionMode::Volume, volumes});
}

void MeshErrorsNotification::dismiss(
    Domain::SelectionId project_id,
    const std::vector<size_t>& volume_ids
)
{
    m_dismissed_volume_ids[project_id].insert(volume_ids.begin(), volume_ids.end());
}

void MeshErrorsNotification::refresh()
{
    const Domain::SelectionId project_id = m_project_interactor.selected_project_id();
    if (!m_project_interactor.project_exists(project_id)) {
        m_notify.close_notifications_of_type(PopNotificationType::MeshErrors);
        return;
    }

    static const std::set<size_t> none_dismissed;
    const auto dismissed = m_dismissed_volume_ids.find(project_id);

    Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    const Scene::SelectionMeshErrors errors = Scene::collect_selection_mesh_errors(
        m_project_interactor.project(project_id),
        scene_interactor.object_selection(project_id),
        Scene::MeshErrorsKind::Remaining,
        dismissed != m_dismissed_volume_ids.end() ? dismissed->second : none_dismissed
    );
    if (errors.empty()) {
        m_notify.close_notifications_of_type(PopNotificationType::MeshErrors);
        return;
    }

    // TRN Header of the notification listing the mesh errors of the selected objects.
    const std::string header = _u8L("Mesh errors");
    const std::string text   = mesh_errors_text(errors);

    PopNotificationLayout layout = PopNotificationLayoutHeaderText{.header = header, .text = text};
#if SLIC3R_ENABLE_WIN10_MESH_REPAIR
    if (scene_interactor.can_repair_selected_object()) {
        layout = PopNotificationLayoutHeaderTextButtons{
            .header  = header,
            .text    = text,
            .buttons = {PopNotificationButtonData{
                // TRN Button of the mesh errors notification, it starts the repair of the selected object.
                .text     = _u8L("Repair"),
                .callback = [this]() -> bool
                {
                    m_project_interactor.scene_interactor().repair_selected_object();
                    // The warning stays until the mesh changes, the repair may fail.
                    return false;
                }
            }}
        };
    }
#endif

    m_notify.upsert_notification(
        PopNotificationData{
            .type          = PopNotificationType::MeshErrors,
            .level         = PopNotificationLevel::Warning,
            .timeout       = 0s,
            .layout        = std::move(layout),
            .project_id    = project_id,
            .on_user_close = [this, project_id, volume_ids = errors.erroneous_volume_ids]()
            { dismiss(project_id, volume_ids); }
        },
        always_equal_matcher
    );
}

void MeshErrorsNotification::show_auto_repaired(
    Domain::SelectionId project_id,
    const Scene::ObjectSelection& imported
)
{
    if (!m_project_interactor.project_exists(project_id)) {
        return;
    }
    const Scene::SelectionMeshErrors errors = Scene::collect_selection_mesh_errors(
        m_project_interactor.project(project_id),
        imported,
        Scene::MeshErrorsKind::AutoRepaired
    );
    if (errors.empty()) {
        return;
    }

    m_notify.upsert_notification(
        PopNotificationData{
            .type       = PopNotificationType::MeshErrorsAutoRepaired,
            .level      = PopNotificationLevel::Regular,
            .timeout    = AutoRepairedTimeout,
            .layout     = PopNotificationLayoutHeaderText{
                // TRN Header of the notification listing the just loaded objects, all the errors of their meshes were fixed while loading.
                .header = _u8L("Auto-repaired meshes"),
                .text   = auto_repaired_meshes_text(errors.names)
            },
            .project_id = project_id
        },
        never_equal_matcher
    );
}

} // namespace Slic3r::App::Plater
