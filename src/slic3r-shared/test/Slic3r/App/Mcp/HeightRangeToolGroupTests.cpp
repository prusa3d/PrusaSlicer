#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/HeightRangeToolGroup.hpp"
#include "Slic3r/App/Mcp/SceneToolGroup.hpp"
#include "Slic3r/App/Mcp/StateToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ModelObject.hpp"

using Slic3r::App::Mcp::HeightRangeToolGroup;
using Slic3r::App::Mcp::SceneToolGroup;
using Slic3r::App::Mcp::StateToolGroup;
using Slic3r::Biz::UndoSnapshotType;

namespace {

struct HeightRangeToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    HeightRangeToolGroupFixture()
    {
        state_tool_group.register_tools(tool_registry);
        scene_tool_group.register_tools(tool_registry);
        height_range_tool_group.register_tools(tool_registry);
        object_id =
            call_tool_for_json("add_shape", {{"shape", "cube"}})["object_id"].get<std::size_t>();
        object_height = object().max_z();
        undo_provider->snapshot_types.clear();
    }

    const Slic3r::Domain::ModelObject& object() const
    {
        return *project_interactor.selected_project().find_object_by_id(object_id);
    }

    nlohmann::json add_range(nlohmann::json arguments)
    {
        arguments["object_id"] = object_id;
        return call_tool_for_json("add_height_range", arguments)["height_ranges"];
    }

    std::size_t object_id{0};
    double object_height{0.};
    Slic3r::App::Navigator navigator;
    StateToolGroup state_tool_group{project_interactor, navigator};
    SceneToolGroup scene_tool_group{project_interactor};
    HeightRangeToolGroup height_range_tool_group{project_interactor};
};

struct RecordingSceneListener : Slic3r::Biz::Scene::ISceneChangedListener
{
    void on_layer_config_ranges_changed(
        Slic3r::Domain::SelectionId /*project_id*/,
        const Slic3r::Domain::ElementRef& object_ref
    ) override
    {
        changed_object_ids.push_back(object_ref.object_id);
    }

    std::vector<std::size_t> changed_object_ids;
};

} // namespace

TEST_CASE_METHOD(HeightRangeToolGroupFixture, "MCP add_height_range adds a range", "[Mcp]")
{
    const nlohmann::json fill_density{{"value", 80.0}, {"is_percent", true}};

    SECTION("with both heights and with values")
    {
        const nlohmann::json height_ranges =
            add_range({{"z_min", 5}, {"z_max", 10}, {"values", {{"fill_density", fill_density}}}});

        REQUIRE(height_ranges.size() == 1);
        CHECK(height_ranges[0]["z_min"] == 5.);
        CHECK(height_ranges[0]["z_max"] == 10.);
        CHECK(height_ranges[0]["settings"]["fill_density"] == fill_density);
        REQUIRE(object().layer_config_ranges.size() == 1);
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::HeightRangeAdd}
        );

        const nlohmann::json listed_object = call_tool_for_json("get_objects")["objects"][0];
        CHECK(listed_object["height"] == object_height);
        CHECK(listed_object["height_ranges"] == height_ranges);
    }

    SECTION("without the upper height the range reaches to the top of the object")
    {
        const nlohmann::json height_ranges = add_range({{"z_min", 12}});

        REQUIRE(height_ranges.size() == 1);
        CHECK(height_ranges[0]["z_max"] == object_height);
    }

    SECTION("a second range may touch the first one")
    {
        add_range({{"z_min", 5}, {"z_max", 10}});

        CHECK(add_range({{"z_min", 10}, {"z_max", 15}}).size() == 2);
    }
}

TEST_CASE_METHOD(
    HeightRangeToolGroupFixture,
    "MCP add_height_range refuses an unknown object and wrong options",
    "[Mcp]"
)
{
    add_range({{"z_min", 5}, {"z_max", 10}});
    undo_provider->snapshot_types.clear();

    const nlohmann::json wrong_calls = nlohmann::json::array({
        nlohmann::json{{"object_id", 12345}, {"z_min", 1}, {"z_max", 2}},
        // Heights that overlap the range above, are reversed or end above the object.
        nlohmann::json{{"object_id", object_id}, {"z_min", 8}, {"z_max", 12}},
        nlohmann::json{{"object_id", object_id}, {"z_min", 12}, {"z_max", 11}},
        nlohmann::json{{"object_id", object_id}, {"z_min", 16}, {"z_max", object_height + 5.}},
        // Options that a range can not have or wrong values of them.
        nlohmann::json{{"object_id", object_id}, {"z_min", 12}, {"values", {{"temperature", 220}}}},
        nlohmann::
            json{{"object_id", object_id}, {"z_min", 12}, {"values", {{"no_such_option", 1}}}},
        nlohmann::json{{"object_id", object_id}, {"z_min", 12}, {"values", {{"perimeters", -1}}}},
        // The test printer has one material slot.
        nlohmann::json{{"object_id", object_id}, {"z_min", 12}, {"values", {{"extruder", 2}}}},
    });

    for (const nlohmann::json& wrong_call : wrong_calls) {
        INFO(wrong_call.dump());
        CHECK(call_tool("add_height_range", wrong_call).is_error);
    }

    CHECK(object().layer_config_ranges.size() == 1);
    CHECK(undo_provider->snapshot_types.empty());

    select_sla_printer();
    const Slic3r::Biz::Mcp::CallToolResult sla_result =
        call_tool("add_height_range", {{"object_id", object_id}, {"z_min", 12}});
    CHECK(sla_result.is_error);
    CHECK(text_of(sla_result).find("which has no height ranges") != std::string::npos);
}

TEST_CASE_METHOD(
    HeightRangeToolGroupFixture,
    "MCP set_height_range sets and removes the options of a range",
    "[Mcp]"
)
{
    add_range({{"z_min", 5}, {"z_max", 10}, {"values", {{"perimeters", 4}}}});
    undo_provider->snapshot_types.clear();
    const nlohmann::json range{{"object_id", object_id}, {"z_min", 5}, {"z_max", 10}};

    SECTION("a new value and a removed option in one call")
    {
        nlohmann::json arguments = range;
        arguments["values"]      = {{"fill_density", {{"value", 60.0}, {"is_percent", true}}}};
        arguments["remove"]      = {"perimeters"};

        const nlohmann::json settings =
            call_tool_for_json("set_height_range", arguments)["height_ranges"][0]["settings"];

        CHECK(settings["fill_density"]["value"] == 60.0);
        CHECK_FALSE(settings.contains("perimeters"));
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::HeightRangeOverrideChange}
        );
    }

    SECTION("a value that the range has already changes nothing")
    {
        nlohmann::json arguments = range;
        arguments["values"]      = {{"perimeters", 4}};

        call_tool_for_json("set_height_range", arguments);

        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("a wrong call is refused")
    {
        nlohmann::json unknown_range   = range;
        unknown_range["z_max"]         = 11;
        unknown_range["values"]        = {{"perimeters", 5}};
        nlohmann::json set_and_removed = range;
        set_and_removed["values"]      = {{"perimeters", 5}};
        set_and_removed["remove"]      = {"perimeters"};
        nlohmann::json wrong_value     = range;
        wrong_value["values"]          = {{"perimeters", "five"}};

        CHECK(call_tool("set_height_range", unknown_range).is_error);
        CHECK(call_tool("set_height_range", set_and_removed).is_error);
        CHECK(call_tool("set_height_range", wrong_value).is_error);
        CHECK(call_tool("set_height_range", range).is_error);
        CHECK(undo_provider->snapshot_types.empty());
    }
}

TEST_CASE_METHOD(
    HeightRangeToolGroupFixture,
    "MCP add_height_range tells how a range gets the extruder of the object",
    "[Mcp]"
)
{
    // The extruder 0 would not mean the extruder of the object in a range.
    const Slic3r::Biz::Mcp::CallToolResult no_extruder = call_tool(
        "add_height_range",
        {{"object_id", object_id}, {"z_min", 12}, {"values", {{"extruder", 0}}}}
    );
    CHECK(no_extruder.is_error);
    CHECK(
        text_of(no_extruder).find("leave the option out or name it in remove") != std::string::npos
    );
    CHECK(object().layer_config_ranges.empty());
    CHECK(undo_provider->snapshot_types.empty());
}

TEST_CASE_METHOD(
    HeightRangeToolGroupFixture,
    "MCP move_height_range gives a range new heights",
    "[Mcp]"
)
{
    add_range({{"z_min", 5}, {"z_max", 10}, {"values", {{"perimeters", 4}}}});
    add_range({{"z_min", 12}, {"z_max", 15}});
    undo_provider->snapshot_types.clear();
    const nlohmann::json range{{"object_id", object_id}, {"z_min", 5}, {"z_max", 10}};

    SECTION("both heights change and the options stay")
    {
        nlohmann::json arguments = range;
        arguments["new_z_min"]   = 6;
        arguments["new_z_max"]   = 12;

        const nlohmann::json height_ranges =
            call_tool_for_json("move_height_range", arguments)["height_ranges"];

        REQUIRE(height_ranges.size() == 2);
        CHECK(height_ranges[0]["z_min"] == 6.);
        CHECK(height_ranges[0]["z_max"] == 12.);
        CHECK(height_ranges[0]["settings"]["perimeters"] == 4);
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::HeightRangeValueChange}
        );
    }

    SECTION("one height may change alone")
    {
        nlohmann::json arguments = range;
        arguments["new_z_max"]   = 8;

        const nlohmann::json height_ranges =
            call_tool_for_json("move_height_range", arguments)["height_ranges"];

        CHECK(height_ranges[0]["z_min"] == 5.);
        CHECK(height_ranges[0]["z_max"] == 8.);
    }

    SECTION("the same heights change nothing")
    {
        nlohmann::json arguments = range;
        arguments["new_z_min"]   = 5;

        call_tool_for_json("move_height_range", arguments);

        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("a wrong call is refused")
    {
        nlohmann::json onto_neighbour = range;
        onto_neighbour["new_z_max"]   = 13;
        nlohmann::json above_object   = range;
        above_object["new_z_min"]     = 16;
        above_object["new_z_max"]     = object_height + 5.;
        nlohmann::json reversed       = range;
        reversed["new_z_min"]         = 11;
        nlohmann::json unknown_range  = range;
        unknown_range["z_max"]        = 11;
        unknown_range["new_z_max"]    = 9;

        const Slic3r::Biz::Mcp::CallToolResult neighbour_result =
            call_tool("move_height_range", onto_neighbour);
        CHECK(neighbour_result.is_error);
        CHECK(text_of(neighbour_result).find("overlaps another height range") != std::string::npos);
        CHECK(call_tool("move_height_range", above_object).is_error);
        CHECK(call_tool("move_height_range", reversed).is_error);
        CHECK(call_tool("move_height_range", unknown_range).is_error);
        // A call without a new height.
        CHECK(call_tool("move_height_range", range).is_error);
        CHECK(object().layer_config_ranges.contains({5., 10.}));
        CHECK(undo_provider->snapshot_types.empty());
    }
}

TEST_CASE_METHOD(
    HeightRangeToolGroupFixture,
    "MCP delete_height_ranges deletes one range or all of them",
    "[Mcp]"
)
{
    add_range({{"z_min", 5}, {"z_max", 10}});
    add_range({{"z_min", 12}, {"z_max", 15}});
    undo_provider->snapshot_types.clear();

    SECTION("one range")
    {
        const nlohmann::json height_ranges = call_tool_for_json(
            "delete_height_ranges",
            {{"object_id", object_id}, {"z_min", 5}, {"z_max", 10}}
        )["height_ranges"];

        REQUIRE(height_ranges.size() == 1);
        CHECK(height_ranges[0]["z_min"] == 12.);
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::HeightRangeDelete}
        );
    }

    SECTION("all the ranges")
    {
        const nlohmann::json all_ranges{{"object_id", object_id}, {"all", true}};

        CHECK(call_tool_for_json("delete_height_ranges", all_ranges)["height_ranges"].empty());
        CHECK(object().layer_config_ranges.empty());
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::HeightRangeRestart}
        );

        // An object without ranges stays as it is.
        call_tool_for_json("delete_height_ranges", all_ranges);
        CHECK(undo_provider->snapshot_types.size() == 1);
    }

    SECTION("a wrong call is refused")
    {
        const nlohmann::json wrong_calls = nlohmann::json::array({
            nlohmann::json{{"object_id", object_id}},
            nlohmann::json{{"object_id", object_id}, {"z_min", 5}},
            nlohmann::json{{"object_id", object_id}, {"z_min", 5}, {"z_max", 10}, {"all", true}},
            nlohmann::json{{"object_id", object_id}, {"z_min", 5}, {"z_max", 11}},
            nlohmann::json{{"object_id", 12345}, {"all", true}},
        });

        for (const nlohmann::json& wrong_call : wrong_calls) {
            INFO(wrong_call.dump());
            CHECK(call_tool("delete_height_ranges", wrong_call).is_error);
        }

        CHECK(object().layer_config_ranges.size() == 2);
        CHECK(undo_provider->snapshot_types.empty());
    }
}

TEST_CASE_METHOD(
    HeightRangeToolGroupFixture,
    "MCP height range tools tell the listeners of the scene about every change",
    "[Mcp]"
)
{
    // The open height range gizmo takes the ranges from the model again after this event.
    RecordingSceneListener listener;
    const Slic3r::Biz::ListenerScope<
        Slic3r::Biz::Scene::ISceneChangedListener,
        Slic3r::Biz::Scene::SceneInteractor,
        RecordingSceneListener>
        listener_scope{project_interactor.scene_interactor(), listener};
    const nlohmann::json range{{"object_id", object_id}, {"z_min", 5}, {"z_max", 10}};
    const std::vector<std::size_t> one_change{object_id};

    add_range({{"z_min", 5}, {"z_max", 10}});
    CHECK(listener.changed_object_ids == one_change);
    listener.changed_object_ids.clear();

    nlohmann::json option_change = range;
    option_change["values"]      = {{"perimeters", 4}};
    call_tool_for_json("set_height_range", option_change);
    CHECK(listener.changed_object_ids == one_change);
    listener.changed_object_ids.clear();

    nlohmann::json refused_move = range;
    refused_move["new_z_max"]   = object_height + 5.;
    CHECK(call_tool("move_height_range", refused_move).is_error);
    CHECK(listener.changed_object_ids.empty());

    nlohmann::json move = range;
    move["new_z_max"]   = 12;
    call_tool_for_json("move_height_range", move);
    CHECK(listener.changed_object_ids == one_change);
    listener.changed_object_ids.clear();

    call_tool_for_json(
        "delete_height_ranges",
        {{"object_id", object_id}, {"z_min", 5}, {"z_max", 12}}
    );
    CHECK(listener.changed_object_ids == one_change);
    listener.changed_object_ids.clear();

    add_range({{"z_min", 5}, {"z_max", 10}});
    listener.changed_object_ids.clear();
    call_tool_for_json("delete_height_ranges", {{"object_id", object_id}, {"all", true}});
    CHECK(listener.changed_object_ids == one_change);
}

TEST_CASE_METHOD(
    HeightRangeToolGroupFixture,
    "MCP height range tools find a range whose heights are not round numbers",
    "[Mcp]"
)
{
    add_range({{"z_min", 5.3}, {"z_max", 10.7}, {"values", {{"perimeters", 4}}}});
    add_range({{"z_min", 12}, {"z_max", 15}});
    undo_provider->snapshot_types.clear();
    // The heights that a client sends back may differ by a rounding error.
    const nlohmann::json range{{"object_id", object_id}, {"z_min", 5.30001}, {"z_max", 10.69999}};

    SECTION("a move by less than the rounding error changes nothing")
    {
        nlohmann::json arguments = range;
        arguments["new_z_min"]   = 5.30002;

        call_tool_for_json("move_height_range", arguments);

        CHECK(object().layer_config_ranges.contains({5.3, 10.7}));
        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("a range may move past another one")
    {
        nlohmann::json arguments = range;
        arguments["new_z_min"]   = 16.5;
        arguments["new_z_max"]   = 18.25;

        const nlohmann::json height_ranges =
            call_tool_for_json("move_height_range", arguments)["height_ranges"];

        REQUIRE(height_ranges.size() == 2);
        CHECK(height_ranges[0]["z_min"] == 12.);
        CHECK(height_ranges[1]["z_min"] == 16.5);
        CHECK(height_ranges[1]["z_max"] == 18.25);
        CHECK(height_ranges[1]["settings"]["perimeters"] == 4);
    }

    SECTION("the range is deleted")
    {
        call_tool_for_json("delete_height_ranges", range);

        CHECK(object().layer_config_ranges.size() == 1);
        CHECK(object().layer_config_ranges.contains({12., 15.}));
    }
}
