#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/MeshErrorsNotification.hpp"
#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Platform/IRenderRequestHandler.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/MeshErrors.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"

#include "Slic3r/Directories.hpp"

#include <optional>

using namespace Slic3r;

using Biz::Scene::SelectionMode;
using Domain::ElementRef;

namespace TriMesh = Slic3r::Biz::Algorithms::TriangleMesh;

namespace {
Domain::TriangleMesh open_cube(int open_edges)
{
    const indexed_triangle_set its = TriMesh::its_make_cube(20, 20, 20);
    Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
    stats.open_edges                = open_edges;
    return Domain::TriangleMesh{its, stats};
}

/// PopNotificationObservableList asks for a render whenever it changes.
struct RenderRequestScope : Biz::Platform::IRenderRequestHandler
{
    RenderRequestScope()
    {
        Biz::Platform::PlatformServices::instance().set_render_request_handler(this);
    }

    ~RenderRequestScope() override
    {
        Biz::Platform::PlatformServices::instance().set_render_request_handler(nullptr);
    }

    void request_render() override {}
};

/**
 * @brief Object "Body" with 3 open edges in its first volume and 2 in its volume "Lid", and
 * object "Base" with 1 open edge. Nothing is selected.
 */
struct MeshErrorsNotificationFixture
{
    MeshErrorsNotificationFixture()
    {
        set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor.new_project();
        const Domain::Project& project = project_interactor.selected_project();

        scene_interactor.new_object_from_mesh(open_cube(3), "Body");
        scene_interactor.add_volume_from_mesh(
            open_cube(2),
            Domain::ModelVolumeType::MODEL_PART,
            "Lid"
        );
        const Domain::ModelObject& body_object = *project.model().objects.back();
        scene_interactor.new_object_from_mesh(open_cube(1), "Base");
        const Domain::ModelObject& base_object = *project.model().objects.back();

        REQUIRE(body_object.volumes.size() == 2);
        body = {body_object.id().id, body_object.instances.front()->id().id};
        base = {base_object.id().id, base_object.instances.front()->id().id};
        lid  = {body.object_id, body.instance_id, body_object.volumes[1]->id().id};
        select(SelectionMode::Instance, {});
    }

    void select(SelectionMode mode, const Domain::ElementRefs& elements)
    {
        scene_interactor.set_object_selection({mode, elements});
    }

    const App::PopNotification::PopNotificationData* warning()
    {
        auto& list = notification_center.observable_list();
        for (size_t i = 0; i < list.size(); ++i) {
            if (list.at(i).type == App::PopNotification::PopNotificationType::MeshErrors) {
                return &list.at(i);
            }
        }
        return nullptr;
    }

    /** @return The text of the shown warning. */
    std::optional<std::string> warning_text()
    {
        using namespace App::PopNotification;
        const PopNotificationData* data = warning();
        if (!data) {
            return std::nullopt;
        }
        if (const auto* layout = std::get_if<PopNotificationLayoutHeaderTextButtons>(&data->layout)) {
            return layout->text;
        }
        return std::get<PopNotificationLayoutHeaderText>(data->layout).text;
    }

    /** @return The repair button of the shown warning, nullptr if it has none. */
    const App::PopNotification::PopNotificationButtonData* repair_button()
    {
        using namespace App::PopNotification;
        const PopNotificationData* data = warning();
        if (!data) {
            return nullptr;
        }
        const auto* layout = std::get_if<PopNotificationLayoutHeaderTextButtons>(&data->layout);
        return layout && !layout->buttons.empty() ? &layout->buttons.front() : nullptr;
    }

    /** @brief Closes the shown warning the way its close button does. */
    void close_warning()
    {
        const App::PopNotification::PopNotificationData* data = warning();
        REQUIRE(data != nullptr);
        notification_center.observable_list().on_notification_close_button(data);
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    RenderRequestScope render_request_scope;
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Biz::Scene::SceneInteractor& scene_interactor{project_interactor.scene_interactor()};
    // The notification center has to outlive the callbacks flushed by the dispatcher on closing.
    App::PopNotification::PopNotificationCenter notification_center{project_interactor};
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
    App::Plater::MeshErrorsNotification notification{project_interactor, notification_center};

    ElementRef body, base, lid;
};
} // namespace

TEST_CASE_METHOD(
    MeshErrorsNotificationFixture,
    "Mesh errors warning follows the selection",
    "[MeshErrors]"
)
{
    CHECK_FALSE(warning_text().has_value());

    select(SelectionMode::Instance, {body});
    CHECK(warning_text() == "Body\nRemaining: 5 open edges");

    select(SelectionMode::Volume, {lid});
    CHECK(warning_text() == "Lid\nRemaining: 2 open edges");

    select(SelectionMode::Instance, {});
    CHECK_FALSE(warning_text().has_value());
}

TEST_CASE_METHOD(
    MeshErrorsNotificationFixture,
    "Mesh errors warning follows the renaming",
    "[MeshErrors]"
)
{
    select(SelectionMode::Instance, {base});
    scene_interactor.edit_name(base, "Stand");
    CHECK(warning_text() == "Stand\nRemaining: 1 open edge");

    select(SelectionMode::Volume, {lid});
    scene_interactor.edit_name(lid, "Cover");
    CHECK(warning_text() == "Cover\nRemaining: 2 open edges");
}

#if SLIC3R_ENABLE_WIN10_MESH_REPAIR
TEST_CASE_METHOD(
    MeshErrorsNotificationFixture,
    "Mesh errors warning offers the repair of a single selected item",
    "[MeshErrors]"
)
{
    select(SelectionMode::Instance, {base});
    CHECK(repair_button() != nullptr);

    select(SelectionMode::Volume, {lid});
    CHECK(repair_button() != nullptr);

    select(SelectionMode::Instance, {body, base});
    REQUIRE(warning() != nullptr);
    CHECK(repair_button() == nullptr);
}

TEST_CASE_METHOD(
    MeshErrorsNotificationFixture,
    "Mesh errors warning stays when the repair is started",
    "[MeshErrors]"
)
{
    select(SelectionMode::Instance, {base});
    const App::PopNotification::PopNotificationButtonData* button = repair_button();
    REQUIRE(button != nullptr);

    // The button does not close the warning: the mesh is unchanged until the repair succeeds.
    CHECK_FALSE(button->callback());
    Biz::Platform::PlatformServices::instance().job_manager().cancel_job("RepairObjectMesh");
    CHECK(warning_text() == "Base\nRemaining: 1 open edge");

    SECTION("The repair is not a dismissal")
    {
        select(SelectionMode::Instance, {});
        select(SelectionMode::Instance, {base});
        CHECK(warning_text() == "Base\nRemaining: 1 open edge");
    }

    SECTION("The warning can still be dismissed")
    {
        close_warning();
        select(SelectionMode::Instance, {});
        select(SelectionMode::Instance, {base});
        CHECK_FALSE(warning_text().has_value());
    }
}
#endif // SLIC3R_ENABLE_WIN10_MESH_REPAIR

TEST_CASE_METHOD(
    MeshErrorsNotificationFixture,
    "Closed mesh errors warning is not shown again",
    "[MeshErrors]"
)
{
    select(SelectionMode::Volume, {lid});
    close_warning();
    CHECK_FALSE(warning_text().has_value());

    SECTION("The dismissed mesh stays silent when selected again")
    {
        select(SelectionMode::Instance, {});
        select(SelectionMode::Volume, {lid});
        CHECK_FALSE(warning_text().has_value());
    }

    SECTION("The other meshes are still reported")
    {
        select(SelectionMode::Instance, {base});
        CHECK(warning_text() == "Base\nRemaining: 1 open edge");

        // The object is reported without its dismissed volume.
        select(SelectionMode::Instance, {body});
        CHECK(warning_text() == "Body\nRemaining: 3 open edges");
    }

    SECTION("An object is silent when all its erroneous volumes are dismissed")
    {
        select(SelectionMode::Instance, {body});
        close_warning();

        select(SelectionMode::Instance, {});
        select(SelectionMode::Instance, {body});
        CHECK_FALSE(warning_text().has_value());

        select(SelectionMode::Instance, {body, base});
        CHECK(warning_text() == "Base\nRemaining: 1 open edge");
    }

    SECTION("A changed mesh is reported again")
    {
        // The volume with the new mesh gets selected.
        scene_interactor.change_volume_meshes(
            Biz::Scene::SceneInteractor::RefMeshes{{lid, open_cube(4)}}
        );
        CHECK(warning_text() == "Lid\nRemaining: 4 open edges");
    }
}

TEST_CASE("Mesh errors warning text", "[MeshErrors]")
{
    Biz::Scene::SelectionMeshErrors errors;
    errors.names = {"Body"};

    SECTION("Repaired and remaining errors are listed on their own lines")
    {
        errors.repaired_errors.degenerate_facets = 1;
        errors.repaired_errors.facets_reversed   = 2;
        errors.open_edges                        = 3;
        CHECK(
            App::Plater::mesh_errors_text(errors)
            == "Body\nAuto-repaired: 1 degenerate facet, 2 facets reversed\nRemaining: 3 open edges"
        );
    }

    SECTION("Only the present kind of errors is listed")
    {
        errors.open_edges = 1;
        CHECK(App::Plater::mesh_errors_text(errors) == "Body\nRemaining: 1 open edge");
    }

    SECTION("A long list of names is shortened")
    {
        errors.names      = {"A", "B", "C", "D"};
        errors.open_edges = 5;
        CHECK(App::Plater::mesh_errors_text(errors) == "A, B, C...\nRemaining: 5 open edges");
    }
}

TEST_CASE("Auto-repaired meshes notification text", "[MeshErrors]")
{
    SECTION("Each name is on its own line")
    {
        CHECK(App::Plater::auto_repaired_meshes_text({"Body", "Lid"}) == "Body\nLid");
    }

    SECTION("A long list of names is shortened")
    {
        const std::vector<std::string> names{"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11"};
        CHECK(App::Plater::auto_repaired_meshes_text(names) == "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n...");
    }
}
