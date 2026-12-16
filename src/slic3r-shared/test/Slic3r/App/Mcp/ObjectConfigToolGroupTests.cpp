#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/ObjectConfigToolGroup.hpp"
#include "Slic3r/App/Mcp/SceneToolGroup.hpp"
#include "Slic3r/App/Mcp/StateToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Percentage.hpp"

using Slic3r::App::Mcp::ObjectConfigToolGroup;
using Slic3r::App::Mcp::SceneToolGroup;
using Slic3r::App::Mcp::StateToolGroup;
using Slic3r::Biz::UndoSnapshotType;

namespace {

struct ObjectConfigToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    ObjectConfigToolGroupFixture()
    {
        state_tool_group.register_tools(tool_registry);
        scene_tool_group.register_tools(tool_registry);
        object_config_tool_group.register_tools(tool_registry);
        object_id =
            call_tool_for_json("add_shape", {{"shape", "cube"}})["object_id"].get<std::size_t>();
        undo_provider->snapshot_types.clear();
    }

    std::size_t add_modifier()
    {
        const std::size_t volume_id =
            call_tool_for_json(
                "add_volume",
                {{"object_id", object_id},
                 {"volume_type", "modifier"},
                 {"shape", "cube"},
                 {"size", {5.0, 5.0, 5.0}}}
            )["volume_id"]
                .get<std::size_t>();
        undo_provider->snapshot_types.clear();
        return volume_id;
    }

    const Slic3r::Domain::ModelObject& object() const
    {
        return *project_interactor.selected_project().find_object_by_id(object_id);
    }

    std::size_t object_id{0};
    Slic3r::App::Navigator navigator;
    StateToolGroup state_tool_group{project_interactor, navigator};
    SceneToolGroup scene_tool_group{project_interactor};
    ObjectConfigToolGroup object_config_tool_group{project_interactor};
};

} // namespace

TEST_CASE_METHOD(
    ObjectConfigToolGroupFixture,
    "MCP set_object_config sets and removes the options of an object",
    "[Mcp]"
)
{
    const nlohmann::json fill_density{{"value", 55.0}, {"is_percent", true}};

    const nlohmann::json changed_settings = call_tool_for_json(
        "set_object_config",
        {{"object_id", object_id}, {"values", {{"fill_density", fill_density}, {"perimeters", 4}}}}
    );

    CHECK(changed_settings["settings"]["fill_density"] == fill_density);
    CHECK(changed_settings["settings"]["perimeters"] == 4);
    REQUIRE(object().object_settings.overrides.get("perimeters").has_value());
    CHECK(object().object_settings.overrides.get("perimeters")->get<int>() == 4);
    CHECK(
        undo_provider->snapshot_types
        == std::vector<UndoSnapshotType>{
            UndoSnapshotType::SetPartSettingsValue,
            UndoSnapshotType::SetPartSettingsValue
        }
    );
    CHECK(call_tool_for_json("get_objects")["objects"][0]["settings"]["perimeters"] == 4);

    SECTION("the same value again changes nothing")
    {
        undo_provider->snapshot_types.clear();

        call_tool_for_json(
            "set_object_config",
            {{"object_id", object_id}, {"values", {{"perimeters", 4}}}}
        );

        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("a removed option comes from the presets again")
    {
        undo_provider->snapshot_types.clear();

        const nlohmann::json settings_without_perimeters = call_tool_for_json(
            "set_object_config",
            {{"object_id", object_id}, {"remove", {"perimeters"}}}
        )["settings"];

        CHECK_FALSE(settings_without_perimeters.contains("perimeters"));
        CHECK(settings_without_perimeters["fill_density"] == fill_density);
        CHECK_FALSE(object().object_settings.overrides.get("perimeters").has_value());
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::SetPartSettingsValue}
        );
    }
}

TEST_CASE_METHOD(
    ObjectConfigToolGroupFixture,
    "MCP set_object_config sets the extruder of an object",
    "[Mcp]"
)
{
    call_tool_for_json(
        "set_object_config",
        {{"object_id", object_id}, {"values", {{"extruder", 1}}}}
    );
    CHECK(object().object_settings.items.find("extruder")->get<int>() == 1);

    // The test printer has one material slot.
    CHECK(call_tool("set_object_config", {{"object_id", object_id}, {"values", {{"extruder", 2}}}})
              .is_error);
    CHECK(call_tool("set_object_config", {{"object_id", object_id}, {"values", {{"extruder", -1}}}})
              .is_error);
    CHECK(object().object_settings.items.find("extruder")->get<int>() == 1);
}

TEST_CASE_METHOD(
    ObjectConfigToolGroupFixture,
    "MCP set_object_config sets the options of a modifier",
    "[Mcp]"
)
{
    SECTION("the only volume of an object is refused")
    {
        const std::size_t part_id = object().volumes.front()->id().id;

        CHECK(
            call_tool(
                "set_object_config",
                {{"object_id", object_id}, {"volume_id", part_id}, {"values", {{"perimeters", 4}}}}
            ).is_error
        );
    }

    SECTION("a modifier of an object with more volumes")
    {
        const std::size_t modifier_id = add_modifier();

        const nlohmann::json changed_settings = call_tool_for_json(
            "set_object_config",
            {{"object_id", object_id},
             {"volume_id", modifier_id},
             {"values", {{"perimeters", 6}, {"extruder", 1}}}}
        );

        CHECK(changed_settings["volume_id"] == modifier_id);
        CHECK(changed_settings["settings"]["perimeters"] == 6);
        CHECK(changed_settings["settings"]["extruder"] == 1);
        CHECK_FALSE(object().object_settings.overrides.get("perimeters").has_value());
        CHECK(
            project_interactor.scene_interactor().object_selection().mode
            == Slic3r::Biz::Scene::SelectionMode::Volume
        );

        // The extruder 0 gives the volume the extruder of the object again.
        const nlohmann::json settings_without_extruder = call_tool_for_json(
            "set_object_config",
            {{"object_id", object_id}, {"volume_id", modifier_id}, {"values", {{"extruder", 0}}}}
        )["settings"];
        CHECK_FALSE(settings_without_extruder.contains("extruder"));
        CHECK(settings_without_extruder["perimeters"] == 6);
    }
}

TEST_CASE_METHOD(
    ObjectConfigToolGroupFixture,
    "MCP set_object_config sets the options of an object for an SLA printer",
    "[Mcp]"
)
{
    select_sla_printer();
    undo_provider->snapshot_types.clear();

    const nlohmann::json changed_settings = call_tool_for_json(
        "set_object_config",
        {{"object_id", object_id}, {"values", {{"hollowing_enable", true}}}}
    );

    CHECK(changed_settings["settings"]["hollowing_enable"] == true);
    REQUIRE(object().object_settings_sla.overrides.get("hollowing_enable").has_value());
    CHECK(object().object_settings_sla.overrides.get("hollowing_enable")->get<bool>());
    CHECK(
        undo_provider->snapshot_types
        == std::vector<UndoSnapshotType>{UndoSnapshotType::SetPartSettingsValue}
    );
    const nlohmann::json listed_object = call_tool_for_json("get_objects")["objects"][0];
    CHECK(listed_object["settings"]["hollowing_enable"] == true);
    CHECK_FALSE(listed_object["volumes"][0].contains("settings"));

    // A volume has no options and the options of an FDM printer do not exist.
    const std::size_t part_id = object().volumes.front()->id().id;
    CHECK(call_tool(
              "set_object_config",
              {{"object_id", object_id}, {"volume_id", part_id}, {"values", {{"pad_enable", true}}}}
    ).is_error);
    CHECK(call_tool("set_object_config", {{"object_id", object_id}, {"values", {{"extruder", 1}}}})
              .is_error);
    CHECK(
        call_tool("set_object_config", {{"object_id", object_id}, {"values", {{"perimeters", 4}}}})
            .is_error
    );
}

TEST_CASE_METHOD(
    ObjectConfigToolGroupFixture,
    "MCP set_object_config refuses a wrong call and writes nothing",
    "[Mcp]"
)
{
    const nlohmann::json wrong_calls = nlohmann::json::array({
        nlohmann::json{{"object_id", 12345}, {"values", {{"perimeters", 4}}}},
        nlohmann::json{{"object_id", object_id}},
        nlohmann::
            json{{"object_id", object_id}, {"volume_id", 12345}, {"values", {{"perimeters", 4}}}},
        nlohmann::json{{"object_id", object_id}, {"values", {{"temperature", 220}}}},
        nlohmann::json{{"object_id", object_id}, {"values", {{"no_such_option", 1}}}},
        nlohmann::
            json{{"object_id", object_id}, {"values", {{"perimeters", 4}, {"fill_pattern", 7}}}},
        nlohmann::json{{"object_id", object_id}, {"values", {{"perimeters", -3}}}},
        nlohmann::json{{"object_id", object_id}, {"remove", {"extruder"}}},
        nlohmann::json{
            {"object_id", object_id},
            {"values", {{"perimeters", 4}}},
            {"remove", {"perimeters"}}
        },
    });

    for (const nlohmann::json& wrong_call : wrong_calls) {
        INFO(wrong_call.dump());
        CHECK(call_tool("set_object_config", wrong_call).is_error);
    }

    CHECK(object().object_settings.overrides.overridden_items().empty());
    CHECK(undo_provider->snapshot_types.empty());
}
