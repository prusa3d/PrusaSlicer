#include <cmath>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "Slic3r/App/Mcp/SceneToolGroup.hpp"
#include "Slic3r/App/Mcp/StateToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Domain/Project.hpp"

using Catch::Matchers::WithinAbs;
using Slic3r::App::Mcp::SceneToolGroup;
using Slic3r::App::Mcp::StateToolGroup;
using Slic3r::Biz::UndoSnapshotType;
using Slic3r::Biz::Slicing::StatusCode;

namespace {

struct SceneToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    SceneToolGroupFixture()
    {
        state_tool_group.register_tools(tool_registry);
        scene_tool_group.register_tools(tool_registry);
    }

    std::size_t add_cube()
    {
        return call_tool_for_json("add_shape", {{"shape", "cube"}})["object_id"].get<std::size_t>();
    }

    nlohmann::json get_objects()
    {
        return call_tool_for_json("get_objects")["objects"];
    }

    Slic3r::App::Navigator navigator;
    StateToolGroup state_tool_group{project_interactor, navigator};
    SceneToolGroup scene_tool_group{project_interactor};
};

} // namespace

TEST_CASE_METHOD(SceneToolGroupFixture, "MCP transform_objects moves and scales objects", "[Mcp]")
{
    const std::size_t object_id       = add_cube();
    const nlohmann::json original_box = get_objects()[0]["instances"][0]["bounding_box"];
    const double original_size =
        original_box["max"][0].get<double>() - original_box["min"][0].get<double>();

    SECTION("a move shifts the bounding box")
    {
        call_tool_for_json(
            "transform_objects",
            {{"object_ids", {object_id}}, {"translate", {5.0, 0.0, 0.0}}}
        );

        const nlohmann::json moved_box = get_objects()[0]["instances"][0]["bounding_box"];
        CHECK_THAT(
            moved_box["min"][0].get<double>(),
            WithinAbs(original_box["min"][0].get<double>() + 5.0, 1e-6)
        );
    }

    SECTION("a scale changes the size and keeps the object on the bed")
    {
        call_tool_for_json(
            "transform_objects",
            {{"object_ids", {object_id}}, {"scale", {2.0, 2.0, 2.0}}}
        );

        const nlohmann::json scaled_box = get_objects()[0]["instances"][0]["bounding_box"];
        CHECK_THAT(
            scaled_box["max"][0].get<double>() - scaled_box["min"][0].get<double>(),
            WithinAbs(2.0 * original_size, 1e-6)
        );
        CHECK_THAT(scaled_box["min"][2].get<double>(), WithinAbs(0.0, 1e-6));
    }

    SECTION("a rotation turns the object around its center")
    {
        call_tool_for_json(
            "transform_objects",
            {{"object_ids", {object_id}}, {"rotate", {0.0, 0.0, 45.0}}}
        );

        const nlohmann::json rotated_box = get_objects()[0]["instances"][0]["bounding_box"];
        CHECK_THAT(
            rotated_box["max"][0].get<double>() - rotated_box["min"][0].get<double>(),
            WithinAbs(std::sqrt(2.0) * original_size, 1e-6)
        );
        for (const std::size_t axis : {0, 1, 2}) {
            CHECK_THAT(
                rotated_box["min"][axis].get<double>() + rotated_box["max"][axis].get<double>(),
                WithinAbs(
                    original_box["min"][axis].get<double>()
                        + original_box["max"][axis].get<double>(),
                    1e-6
                )
            );
        }
    }

    SECTION("a call without any change is refused")
    {
        CHECK(call_tool("transform_objects", {{"object_ids", {object_id}}}).is_error);
    }
}

TEST_CASE_METHOD(SceneToolGroupFixture, "MCP set_instance_count adds copies of an object", "[Mcp]")
{
    const std::size_t object_id = add_cube();

    call_tool_for_json("set_instance_count", {{"object_id", object_id}, {"count", 3}});

    CHECK(get_objects()[0]["instances"].size() == 3);
}

TEST_CASE_METHOD(
    SceneToolGroupFixture,
    "MCP add_volume drops the slicing result of every bed with a copy of the object",
    "[Mcp]"
)
{
    const std::size_t object_id = add_cube();
    const std::unique_ptr<Slic3r::Domain::ConfigContainer>& config_container =
        project_interactor.selected_project().config_containers().front();
    Slic3r::Biz::Scene::SceneInteractor& scene_interactor = project_interactor.scene_interactor();
    scene_interactor.add_bed_instance(config_container->id().id);
    const Slic3r::Domain::Vec3d bed_pitch =
        config_container->bed_instances()[1]->transformation.get_offset()
        - config_container->bed_instances()[0]->transformation.get_offset();
    scene_interactor.add_instance(Slic3r::Domain::Vec2d(bed_pitch.x(), bed_pitch.y()));
    dispatcher.dispatch_enqueued();

    const Slic3r::Domain::SelectionId project_id = project_interactor.selected_project_id();
    for (const std::unique_ptr<Slic3r::Domain::BedInstance>& bed_instance :
         config_container->bed_instances())
    {
        REQUIRE(bed_instance->model_instances.size() == 1);
        project_interactor.status_cache().on_status_changed(
            Slic3r::Biz::Slicing::StatusUpdate{.code = StatusCode::Finished},
            Slic3r::Domain::SlicingId{project_id, bed_instance->id().id}
        );
    }

    call_tool_for_json(
        "add_volume",
        {{"object_id", object_id}, {"volume_type", "part"}, {"shape", "cube"}, {"size", {1, 1, 1}}}
    );
    dispatcher.dispatch_enqueued();

    const nlohmann::json beds = call_tool_for_json("get_state")["printer_groups"][0]["beds"];
    REQUIRE(beds.size() == 2);
    for (const nlohmann::json& bed : beds) {
        CHECK(bed["slicing_status"] != "Finished");
    }
}

TEST_CASE_METHOD(SceneToolGroupFixture, "MCP scene tools refuse an unknown object id", "[Mcp]")
{
    CHECK(call_tool("delete_objects", {{"object_ids", {12345}}}).is_error);
    CHECK(call_tool("transform_objects", {{"object_ids", {12345}}, {"scale", {2, 2, 2}}}).is_error);
    CHECK(call_tool("set_instance_count", {{"object_id", 12345}, {"count", 2}}).is_error);
    CHECK(
        call_tool(
            "add_volume",
            {{"object_id", 12345}, {"volume_type", "part"}, {"shape", "cube"}, {"size", {1, 1, 1}}}
        ).is_error
    );
}

TEST_CASE_METHOD(SceneToolGroupFixture, "MCP scene tools take one undo snapshot per call", "[Mcp]")
{
    const std::size_t object_id = add_cube();
    REQUIRE(
        undo_provider->snapshot_types == std::vector<UndoSnapshotType>{UndoSnapshotType::AddCube}
    );

    call_tool_for_json(
        "add_volume",
        {{"object_id", object_id},
         {"volume_type", "negative_volume"},
         {"shape", "sphere"},
         {"size", {2.0, 2.0, 2.0}}}
    );
    call_tool_for_json("transform_objects", {{"object_ids", {object_id}}, {"rotate", {0, 0, 45}}});
    call_tool_for_json("delete_objects", {{"object_ids", {object_id}}});

    CHECK(
        undo_provider->snapshot_types
        == std::vector<UndoSnapshotType>{
            UndoSnapshotType::AddCube,
            UndoSnapshotType::AddNegativeVolumeSphere,
            UndoSnapshotType::SetRotation,
            UndoSnapshotType::DeleteSelection
        }
    );
}

TEST_CASE_METHOD(SceneToolGroupFixture, "MCP undo and redo go through the undo history", "[Mcp]")
{
    SECTION("there is nothing to undo in a new project")
    {
        CHECK(call_tool("undo").is_error);
        CHECK(call_tool("redo").is_error);
    }

    SECTION("a change can be reverted and applied again")
    {
        add_cube();

        CHECK_FALSE(call_tool("undo").is_error);
        CHECK_FALSE(call_tool("redo").is_error);
        REQUIRE(undo_provider->selected_snapshots.size() == 2);
        CHECK(
            std::holds_alternative<
                Slic3r::Biz::UndoSnapshotSelection::Prev>(undo_provider->selected_snapshots[0])
        );
        CHECK(
            std::holds_alternative<
                Slic3r::Biz::UndoSnapshotSelection::Next>(undo_provider->selected_snapshots[1])
        );
    }
}

TEST_CASE_METHOD(SceneToolGroupFixture, "MCP get_state tells the printer technology", "[Mcp]")
{
    CHECK(call_tool_for_json("get_state")["printer_groups"][0]["technology"] == "FFF");

    select_sla_printer();

    CHECK(call_tool_for_json("get_state")["printer_groups"][0]["technology"] == "SLA");
}
