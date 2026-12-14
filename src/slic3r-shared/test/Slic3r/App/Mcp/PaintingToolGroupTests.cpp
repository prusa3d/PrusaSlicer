#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/PaintingToolGroup.hpp"
#include "Slic3r/App/Mcp/SceneToolGroup.hpp"
#include "Slic3r/App/Mcp/StateToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"

using Slic3r::App::Mcp::PaintingToolGroup;
using Slic3r::App::Mcp::SceneToolGroup;
using Slic3r::App::Mcp::StateToolGroup;
using Slic3r::Biz::UndoSnapshotType;

namespace {

// The cube of the tool add_shape has the edge of 20 mm and sits on the bed.
constexpr double cube_face_area = 400.;

struct PaintingToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    PaintingToolGroupFixture()
    {
        state_tool_group.register_tools(tool_registry);
        scene_tool_group.register_tools(tool_registry);
        painting_tool_group.register_tools(tool_registry);
        object_id =
            call_tool_for_json("add_shape", {{"shape", "cube"}})["object_id"].get<std::size_t>();
        undo_provider->snapshot_types.clear();
    }

    const Slic3r::Domain::ModelVolume& part() const
    {
        return *project_interactor.selected_project().find_object_by_id(object_id)->volumes.front();
    }

    /**
     * @brief Paints with the given arguments and returns the states of the only part.
     */
    nlohmann::json paint(nlohmann::json arguments)
    {
        arguments["object_id"] = object_id;
        return call_tool_for_json("paint_facets", arguments)["volumes"][0]["states"];
    }

    /**
     * @brief Returns the area that the states list for a state, zero when it is not there.
     */
    static double area_of(const nlohmann::json& states, const nlohmann::json& state)
    {
        for (const nlohmann::json& listed_state : states) {
            if (listed_state["state"] == state) {
                return listed_state["area"].get<double>();
            }
        }

        return 0.;
    }

    std::size_t object_id{0};
    Slic3r::App::Navigator navigator;
    StateToolGroup state_tool_group{project_interactor, navigator};
    SceneToolGroup scene_tool_group{project_interactor};
    PaintingToolGroup painting_tool_group{project_interactor};
};

} // namespace

TEST_CASE_METHOD(PaintingToolGroupFixture, "MCP paint_facets paints by a rule", "[Mcp]")
{
    SECTION("the overhangs get support blockers")
    {
        const nlohmann::json states = paint(
            {{"kind", "supports"},
             {"state", "blocker"},
             {"select", "normal_direction"},
             {"max_angle", 45}}
        );

        CHECK(std::abs(area_of(states, "blocker") - cube_face_area) < 1e-6);
        CHECK(std::abs(area_of(states, "none") - 5. * cube_face_area) < 1e-6);
        CHECK_FALSE(part().supported_facets.empty());
        CHECK(part().seam_facets.empty());
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::PaintOnSupportsStroke}
        );
    }

    SECTION("a band of heights gets a seam enforcer")
    {
        const nlohmann::json states = paint(
            {{"kind", "seam"},
             {"state", "enforcer"},
             {"select", "height_band"},
             {"z_min", 5},
             {"z_max", 10}}
        );

        // The band crosses the four sides and is painted with a tolerance of about 0.1 mm.
        const double enforcer_area = area_of(states, "enforcer");
        CHECK(enforcer_area <= 4. * 20. * 5. + 1e-6);
        CHECK(enforcer_area > 4. * 20. * 4.6);
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::PaintOnSeamsStroke}
        );
    }

    SECTION("a band without its upper height reaches to the top")
    {
        const nlohmann::json states = paint(
            {{"kind", "fuzzy_skin"},
             {"state", "fuzzy_skin"},
             {"select", "height_band"},
             {"z_min", 10},
             {"split_facets", false}}
        );

        // Without splitting every facet that touches the band is painted, so the top and the sides.
        CHECK(std::abs(area_of(states, "fuzzy_skin") - 5. * cube_face_area) < 1e-6);
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::PaintOnFuzzySkinStroke}
        );
    }

    SECTION("the same call again changes nothing and takes no snapshot")
    {
        const nlohmann::json arguments{
            {"object_id", object_id},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "all"}
        };
        CHECK(call_tool_for_json("paint_facets", arguments)["changed"] == true);
        undo_provider->snapshot_types.clear();

        CHECK(call_tool_for_json("paint_facets", arguments)["changed"] == false);
        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("what is painted with one state gets another")
    {
        paint({{"kind", "supports"}, {"state", "enforcer"}, {"select", "all"}});

        const nlohmann::json states = paint(
            {{"kind", "supports"},
             {"state", "blocker"},
             {"select", "painted_with"},
             {"painted_state", "enforcer"}}
        );

        CHECK(std::abs(area_of(states, "blocker") - 6. * cube_face_area) < 1e-6);
        CHECK(area_of(states, "enforcer") == 0.);
    }
}

TEST_CASE_METHOD(PaintingToolGroupFixture, "MCP painting can be read and cleared", "[Mcp]")
{
    paint({{"kind", "supports"}, {"state", "enforcer"}, {"select", "all"}});
    undo_provider->snapshot_types.clear();

    const nlohmann::json painting =
        call_tool_for_json("get_painting", {{"object_id", object_id}})["volumes"][0];
    CHECK(painting["facet_count"] == 12);
    REQUIRE(painting["painting"].contains("supports"));
    CHECK_FALSE(painting["painting"].contains("seam"));
    CHECK(
        std::abs(area_of(painting["painting"]["supports"], "enforcer") - 6. * cube_face_area) < 1e-6
    );

    const nlohmann::json listed_volume =
        call_tool_for_json("get_objects")["objects"][0]["volumes"][0];
    CHECK(listed_volume["painting"]["supports"] == nlohmann::json::array({"enforcer"}));

    const nlohmann::json cleared =
        call_tool_for_json("clear_painting", {{"object_id", object_id}, {"kind", "supports"}});
    CHECK(cleared["changed"] == true);
    CHECK(part().supported_facets.empty());
    CHECK(
        undo_provider->snapshot_types
        == std::vector<UndoSnapshotType>{UndoSnapshotType::PaintOnSupportsStroke}
    );
    CHECK_FALSE(call_tool_for_json("get_objects")["objects"][0]["volumes"][0].contains("painting"));

    // Clearing what is not painted changes nothing.
    undo_provider->snapshot_types.clear();
    CHECK(
        call_tool_for_json("clear_painting", {{"object_id", object_id}, {"kind", "supports"}})
            ["changed"]
        == false
    );
    CHECK(undo_provider->snapshot_types.empty());
}

TEST_CASE_METHOD(PaintingToolGroupFixture, "MCP paint_facets refuses a wrong call", "[Mcp]")
{
    const nlohmann::json
        supports_all{{"kind", "supports"}, {"state", "enforcer"}, {"select", "all"}};
    const std::size_t part_id        = part().id().id;
    const nlohmann::json wrong_calls = nlohmann::json::array({
        nlohmann::json{
            {"object_id", 12345},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "all"}
        },
        nlohmann::json{
            {"object_id", object_id},
            {"volume_id", 12345},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "all"}
        },
        nlohmann::json{
            {"object_id", object_id},
            {"instance_id", 12345},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "all"}
        },
        // A state that the kind does not have.
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "supports"},
            {"state", "fuzzy_skin"},
            {"select", "all"}
        },
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "fuzzy_skin"},
            {"state", "enforcer"},
            {"select", "all"}
        },
        // The test printer has one material slot.
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "multi_material"},
            {"state", "extruder"},
            {"extruder", 1},
            {"select", "all"}
        },
        // A selection without what it needs.
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "height_band"}
        },
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "height_band"},
            {"z_min", 10},
            {"z_max", 5}
        },
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "normal_direction"}
        },
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "normal_direction"},
            {"max_angle", 30},
            {"direction", {0, 0, 0}}
        },
        nlohmann::json{
            {"object_id", object_id},
            {"kind", "supports"},
            {"state", "enforcer"},
            {"select", "painted_with"}
        },
    });

    for (const nlohmann::json& wrong_call : wrong_calls) {
        INFO(wrong_call.dump());
        CHECK(call_tool("paint_facets", wrong_call).is_error);
    }

    CHECK(part().supported_facets.empty());
    CHECK(undo_provider->snapshot_types.empty());

    SECTION("a modifier can not be painted, only the parts are")
    {
        const std::size_t modifier_id =
            call_tool_for_json(
                "add_volume",
                {{"object_id", object_id},
                 {"volume_type", "modifier"},
                 {"shape", "cube"},
                 {"size", {5.0, 5.0, 5.0}}}
            )["volume_id"]
                .get<std::size_t>();
        nlohmann::json modifier_call = supports_all;
        modifier_call["object_id"]   = object_id;
        modifier_call["volume_id"]   = modifier_id;
        CHECK(call_tool("paint_facets", modifier_call).is_error);

        nlohmann::json object_call = supports_all;
        object_call["object_id"]   = object_id;
        const nlohmann::json painted_volumes =
            call_tool_for_json("paint_facets", object_call)["volumes"];
        REQUIRE(painted_volumes.size() == 1);
        CHECK(painted_volumes[0]["volume_id"] == part_id);
    }

    SECTION("an SLA printer has no painting")
    {
        select_sla_printer();
        nlohmann::json sla_call = supports_all;
        sla_call["object_id"]   = object_id;

        const Slic3r::Biz::Mcp::CallToolResult sla_result = call_tool("paint_facets", sla_call);
        CHECK(sla_result.is_error);
        CHECK(text_of(sla_result).find("which has no painting") != std::string::npos);
    }
}

TEST_CASE_METHOD(
    PaintingToolGroupFixture,
    "MCP paint_facets takes a face on the edge of a band",
    "[Mcp]"
)
{
    // The bottom of the cube lies on the bed, exactly at the lower height of the band.
    const nlohmann::json states = paint(
        {{"kind", "supports"},
         {"state", "blocker"},
         {"select", "height_band"},
         {"z_min", 0},
         {"z_max", 5}}
    );

    const double blocker_area = area_of(states, "blocker");
    CHECK(blocker_area >= cube_face_area + 4. * 20. * 4.6);
    CHECK(blocker_area <= cube_face_area + 4. * 20. * 5. + 1.);

    SECTION("a height far above the object does not move the other height")
    {
        const nlohmann::json upper_states = paint(
            {{"kind", "seam"},
             {"state", "enforcer"},
             {"select", "height_band"},
             {"z_min", 15},
             {"z_max", 1e9}}
        );

        // The top face and the upper quarter of the four walls.
        const double enforcer_area = area_of(upper_states, "enforcer");
        CHECK(enforcer_area >= cube_face_area + 4. * 20. * 4.6);
        CHECK(enforcer_area <= cube_face_area + 4. * 20. * 5. + 1.);
    }
}

TEST_CASE_METHOD(
    PaintingToolGroupFixture,
    "MCP paint_facets refuses arguments that the call does not use",
    "[Mcp]"
)
{
    const Slic3r::Biz::Mcp::CallToolResult band_argument = call_tool(
        "paint_facets",
        {{"object_id", object_id},
         {"kind", "supports"},
         {"state", "enforcer"},
         {"select", "all"},
         {"z_min", 5}}
    );
    CHECK(band_argument.is_error);
    CHECK(
        text_of(band_argument).find("z_min belongs to the selection height_band")
        != std::string::npos
    );

    const Slic3r::Biz::Mcp::CallToolResult extruder_argument = call_tool(
        "paint_facets",
        {{"object_id", object_id},
         {"kind", "supports"},
         {"state", "enforcer"},
         {"extruder", 1},
         {"select", "all"}}
    );
    CHECK(extruder_argument.is_error);
    CHECK(
        text_of(extruder_argument).find("extruder belongs to the state extruder")
        != std::string::npos
    );

    CHECK(part().supported_facets.empty());
    CHECK(undo_provider->snapshot_types.empty());
}

TEST_CASE_METHOD(
    PaintingToolGroupFixture,
    "MCP paint_facets can look for an extruder that the printer does not have",
    "[Mcp]"
)
{
    // A project may be painted for a printer with more slots than the selected one has.
    const nlohmann::json painting = call_tool_for_json(
        "paint_facets",
        {{"object_id", object_id},
         {"kind", "multi_material"},
         {"state", "none"},
         {"select", "painted_with"},
         {"painted_state", "extruder"},
         {"painted_extruder", 5}}
    );

    CHECK(painting["changed"] == false);
}

TEST_CASE_METHOD(
    PaintingToolGroupFixture,
    "MCP paint_facets paints one part or all of them",
    "[Mcp]"
)
{
    const std::size_t first_part_id = part().id().id;
    const std::size_t second_part_id =
        call_tool_for_json(
            "add_volume",
            {{"object_id", object_id},
             {"volume_type", "part"},
             {"shape", "cube"},
             {"size", {5.0, 5.0, 5.0}},
             {"position", {30.0, 0.0, 0.0}}}
        )["volume_id"]
            .get<std::size_t>();
    undo_provider->snapshot_types.clear();
    const std::size_t instance_id =
        call_tool_for_json("get_objects")["objects"][0]["instances"][0]["id"].get<std::size_t>();

    SECTION("without a volume all the parts are painted in one step")
    {
        const nlohmann::json painting = call_tool_for_json(
            "paint_facets",
            {{"object_id", object_id},
             {"instance_id", instance_id},
             {"kind", "supports"},
             {"state", "enforcer"},
             {"select", "all"}}
        );

        CHECK(painting["volumes"].size() == 2);
        CHECK(undo_provider->snapshot_types.size() == 1);
    }

    SECTION("with a volume only that part is painted")
    {
        const nlohmann::json painting = call_tool_for_json(
            "paint_facets",
            {{"object_id", object_id},
             {"volume_id", second_part_id},
             {"kind", "supports"},
             {"state", "enforcer"},
             {"select", "all"}}
        );

        REQUIRE(painting["volumes"].size() == 1);
        CHECK(painting["volumes"][0]["volume_id"] == second_part_id);
        CHECK(part().supported_facets.empty());
        CHECK(first_part_id != second_part_id);
    }
}
