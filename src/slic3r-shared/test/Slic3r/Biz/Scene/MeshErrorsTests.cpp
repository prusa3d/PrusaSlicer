#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/ObjectList/ObjectObservableList.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/MeshErrors.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"

#include "Slic3r/Directories.hpp"

using namespace Slic3r;
using namespace Slic3r::Biz;

using Domain::ElementRef;
using Scene::MeshErrorsKind;
using Scene::SelectionMode;

namespace TriMesh = Slic3r::Biz::Algorithms::TriangleMesh;

namespace {
Domain::TriangleMesh cube(int open_edges = 0, int facets_reversed = 0)
{
    const indexed_triangle_set its = TriMesh::its_make_cube(20, 20, 20);
    Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
    stats.open_edges                      = open_edges;
    stats.repaired_errors.facets_reversed = facets_reversed;
    return Domain::TriangleMesh{its, stats};
}
} // namespace

/**
 * @brief Object "Broken" on the first bed: a volume repaired while loading, the volume "Open"
 * with open edges and the volume "Clean part". Object "Clean" has no mesh errors, object
 * "Repaired" was repaired while loading.
 */
struct MeshErrorsFixture
{
    MeshErrorsFixture()
    {
        set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor.new_project();

        const Domain::Project& project = project_interactor.selected_project();
        const auto bed_center = project.bed_container().beds().front()->center();
        const auto move_to_bed = [&](double x_offset)
        {
            Domain::Transform3d xform = Domain::Transform3d::Identity();
            xform.translate(Domain::Vec3d{bed_center.x() - 10 + x_offset, bed_center.y() - 10, 0});
            scene_interactor.transform_selection(xform.matrix());
        };

        scene_interactor.new_object_from_mesh(cube(0, 2), "Broken");
        move_to_bed(-20);
        scene_interactor.add_volume_from_mesh(cube(3), Domain::ModelVolumeType::MODEL_PART, "Open");
        scene_interactor.add_volume_from_mesh(
            cube(),
            Domain::ModelVolumeType::MODEL_PART,
            "Clean part"
        );
        const Domain::ModelObject& broken_object = *project.model().objects.back();

        scene_interactor.new_object_from_mesh(cube(), "Clean");
        move_to_bed(20);
        const Domain::ModelObject& clean_object = *project.model().objects.back();

        scene_interactor.new_object_from_mesh(cube(0, 1), "Repaired");
        move_to_bed(60);
        const Domain::ModelObject& repaired_object = *project.model().objects.back();

        REQUIRE(broken_object.volumes.size() == 3);
        broken        = {broken_object.id().id, broken_object.instances.front()->id().id};
        clean         = {clean_object.id().id, clean_object.instances.front()->id().id};
        auto_repaired = {repaired_object.id().id, repaired_object.instances.front()->id().id};
        repaired      = broken_object.volumes[0]->id().id;
        open          = broken_object.volumes[1]->id().id;
        clean_part    = broken_object.volumes[2]->id().id;
    }

    ElementRef volume(size_t volume_id) const
    {
        return {broken.object_id, broken.instance_id, volume_id};
    }

    Scene::SelectionMeshErrors errors(
        SelectionMode mode,
        const Domain::ElementRefs& elements,
        MeshErrorsKind kind = MeshErrorsKind::Remaining,
        const std::set<size_t>& ignored_volume_ids = {}
    ) const
    {
        return Scene::collect_selection_mesh_errors(
            project_interactor.selected_project(),
            Scene::ObjectSelection{.mode = mode, .elements = elements},
            kind,
            ignored_volume_ids
        );
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Scene::SceneInteractor& scene_interactor{project_interactor.scene_interactor()};
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};

    ElementRef broken, clean, auto_repaired;
    size_t repaired{0}, open{0}, clean_part{0};
};

TEST_CASE_METHOD(MeshErrorsFixture, "Remaining mesh errors of selected objects", "[MeshErrors]")
{
    SECTION("All the volumes of a selected object are summed up")
    {
        const Scene::SelectionMeshErrors result = errors(SelectionMode::Instance, {broken});
        CHECK(result.names == std::vector<std::string>{"Broken"});
        CHECK(result.open_edges == 3);
        CHECK(result.repaired_errors.facets_reversed == 2);
    }

    SECTION("An object selected by more instances is counted once")
    {
        scene_interactor.set_object_selection({SelectionMode::Instance, {broken}});
        const Domain::ElementRefs added = scene_interactor.add_instance(Domain::Vec2d(0, 30));
        REQUIRE(added.size() == 1);

        const Scene::SelectionMeshErrors result =
            errors(SelectionMode::Instance, {broken, added.front()});
        CHECK(result.names == std::vector<std::string>{"Broken"});
        CHECK(result.open_edges == 3);
        CHECK(result.repaired_errors.facets_reversed == 2);
    }

    SECTION("Only the objects with remaining errors are covered")
    {
        CHECK(errors(SelectionMode::Instance, {clean}).empty());
        CHECK(errors(SelectionMode::Instance, {auto_repaired}).empty());

        const Scene::SelectionMeshErrors result =
            errors(SelectionMode::Instance, {broken, clean, auto_repaired});
        CHECK(result.names == std::vector<std::string>{"Broken"});
        CHECK(result.open_edges == 3);
        CHECK(result.repaired_errors.facets_reversed == 2);
    }
}

TEST_CASE_METHOD(MeshErrorsFixture, "Remaining mesh errors of selected volumes", "[MeshErrors]")
{
    SECTION("Only the selected volumes are covered")
    {
        const Scene::SelectionMeshErrors result = errors(SelectionMode::Volume, {volume(open)});
        CHECK(result.names == std::vector<std::string>{"Open"});
        CHECK(result.open_edges == 3);
        CHECK_FALSE(result.repaired_errors.repaired());
    }

    SECTION("A volume repaired while loading or without errors reports nothing")
    {
        CHECK(errors(SelectionMode::Volume, {volume(repaired)}).empty());
        CHECK(errors(SelectionMode::Volume, {volume(clean_part)}).empty());
    }

    SECTION("Only the volumes with remaining errors are covered")
    {
        const Scene::SelectionMeshErrors result =
            errors(SelectionMode::Volume, {volume(repaired), volume(open), volume(clean_part)});
        CHECK(result.names == std::vector<std::string>{"Open"});
        CHECK(result.open_edges == 3);
        CHECK_FALSE(result.repaired_errors.repaired());
    }
}

TEST_CASE_METHOD(MeshErrorsFixture, "Mesh errors of ignored volumes", "[MeshErrors]")
{
    SECTION("The volumes with remaining errors are reported")
    {
        CHECK(
            errors(SelectionMode::Instance, {broken, clean}).erroneous_volume_ids
            == std::vector<size_t>{open}
        );
        CHECK(
            errors(SelectionMode::Volume, {volume(repaired), volume(open)}).erroneous_volume_ids
            == std::vector<size_t>{open}
        );
    }

    SECTION("An ignored volume is not covered")
    {
        CHECK(errors(SelectionMode::Volume, {volume(open)}, MeshErrorsKind::Remaining, {open})
                  .empty());
    }

    SECTION("An object is not covered when all its volumes with remaining errors are ignored")
    {
        CHECK(errors(SelectionMode::Instance, {broken}, MeshErrorsKind::Remaining, {open})
                  .empty());
    }

    SECTION("Only the volumes which are not ignored are summed up")
    {
        scene_interactor.set_object_selection({SelectionMode::Instance, {broken}});
        scene_interactor.add_volume_from_mesh(
            cube(5),
            Domain::ModelVolumeType::MODEL_PART,
            "Open too"
        );

        const Scene::SelectionMeshErrors result =
            errors(SelectionMode::Instance, {broken}, MeshErrorsKind::Remaining, {open});
        CHECK(result.names == std::vector<std::string>{"Broken"});
        CHECK(result.open_edges == 5);
        CHECK(result.repaired_errors.facets_reversed == 2);
        REQUIRE(result.erroneous_volume_ids.size() == 1);
        CHECK(result.erroneous_volume_ids.front() != open);
    }
}

TEST_CASE_METHOD(MeshErrorsFixture, "Mesh errors of cut connectors are not reported", "[MeshErrors]")
{
    Domain::ModelVolume* connector =
        project_interactor.selected_project().find_volume_by_id(broken.object_id, open);
    REQUIRE(connector != nullptr);
    REQUIRE(Scene::has_remaining_mesh_errors(*connector));

    connector->cut_info = {Domain::CutConnectorType::Plug, 0.0, 0.0, true};

    CHECK_FALSE(Scene::has_remaining_mesh_errors(*connector));
    CHECK(errors(SelectionMode::Instance, {broken}).empty());
    CHECK(errors(SelectionMode::Volume, {volume(open)}).empty());
}

TEST_CASE_METHOD(MeshErrorsFixture, "Auto-repaired mesh errors", "[MeshErrors]")
{
    SECTION("Only the objects without remaining errors are covered")
    {
        const Scene::SelectionMeshErrors result = errors(
            SelectionMode::Instance,
            {broken, clean, auto_repaired},
            MeshErrorsKind::AutoRepaired
        );
        CHECK(result.names == std::vector<std::string>{"Repaired"});
        CHECK(result.open_edges == 0);
        CHECK(result.repaired_errors.facets_reversed == 1);
    }

    SECTION("Only the volumes without remaining errors are covered")
    {
        const Scene::SelectionMeshErrors result = errors(
            SelectionMode::Volume,
            {volume(repaired), volume(open), volume(clean_part)},
            MeshErrorsKind::AutoRepaired
        );
        CHECK(result.names == std::vector<std::string>{"Broken"});
        CHECK(result.open_edges == 0);
        CHECK(result.repaired_errors.facets_reversed == 2);
    }
}

TEST_CASE_METHOD(MeshErrorsFixture, "ObjectList rows know about remaining mesh errors", "[MeshErrors]")
{
    const Domain::Project& project = project_interactor.selected_project();
    ObjectList::ObjectObservableList list(
        project_interactor,
        project_interactor.selected_project_id(),
        project_interactor.selected_config_container_id(),
        project.config_containers().front()->bed_instances().front()->id().id
    );

    const auto find_object = [&list](size_t object_id) -> const ObjectList::Object&
    {
        for (size_t i = 0; i < list.size(); ++i) {
            if (list.at(i).id == object_id) {
                return list.at(i);
            }
        }
        FAIL("The object is not listed");
        return list.at(0);
    };
    const auto volume_flags = [&find_object](size_t object_id)
    {
        std::vector<bool> flags;
        const auto& volumes = find_object(object_id).volumes_list;
        for (size_t i = 0; i < volumes->size(); ++i) {
            flags.push_back(volumes->at(i).has_remaining_mesh_errors);
        }
        return flags;
    };

    REQUIRE(list.size() == 3);
    CHECK(find_object(broken.object_id).has_remaining_mesh_errors);
    // The volume repaired while loading is not flagged.
    CHECK(volume_flags(broken.object_id) == std::vector<bool>{false, true, false});
    CHECK_FALSE(find_object(clean.object_id).has_remaining_mesh_errors);
    CHECK(volume_flags(clean.object_id) == std::vector<bool>{false});
    CHECK_FALSE(find_object(auto_repaired.object_id).has_remaining_mesh_errors);

    SECTION("The object is erroneous until its volume with remaining errors is repaired")
    {
        scene_interactor.change_volume_meshes(
            Scene::SceneInteractor::RefMeshes{{volume(open), cube()}}
        );
        CHECK_FALSE(find_object(broken.object_id).has_remaining_mesh_errors);
        CHECK(volume_flags(broken.object_id) == std::vector<bool>{false, false, false});
    }
}
