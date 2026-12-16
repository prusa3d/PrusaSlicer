#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <fmt/format.h>
#include <magic_enum/magic_enum.hpp>

#include "Slic3r/App/Mcp/GCodeViewToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Preview/IGCodeViewControl.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/StatusCache.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"

using Catch::Matchers::ContainsSubstring;
using Slic3r::App::libvgcode::ViewType;
using Slic3r::App::Mcp::GCodeViewToolDependencies;
using Slic3r::App::Mcp::GCodeViewToolGroup;
using Slic3r::App::Preview::GCodeViewState;
using Slic3r::App::Preview::GCodeViewStatus;
using Slic3r::App::Render::ModuleType;
using Slic3r::Biz::libpgcode::MoveType;
using Slic3r::Biz::libpgcode::MoveVertex;
using Slic3r::Biz::libpgcode::OptionType;
using Slic3r::Biz::Mcp::CallToolResult;
using Slic3r::Biz::Slicing::StatusCode;
using Slic3r::Domain::GCodeExtrusionRole;

namespace {

/**
 * @brief A G-code view that records the changes and applies them to its state as
 * PreviewRenderModule does.
 */
struct FakeGCodeViewControl final : Slic3r::App::Preview::IGCodeViewControl
{
    FakeGCodeViewControl()
    {
        state.status    = GCodeViewStatus::Ready;
        state.view_type = ViewType::FeatureType;
        state.available_view_types =
            {ViewType::FeatureType, ViewType::Height, ViewType::Speed, ViewType::Tool};
        state.layers.layer_zs          = {0.2f, 0.4f, 0.6f, 0.8f, 1.f};
        state.layers.first_shown_layer = 0;
        state.layers.last_shown_layer  = 4;
        state.moves.step_count         = step_gcode_lines.size();
        state.moves.first_shown_step   = 0;
        state.moves.last_shown_step    = step_gcode_lines.size() - 1;
        // The indices point into the moves of the result that the fixture puts into the cache.
        state.moves.first_reachable_move = 0;
        state.moves.last_reachable_move  = 2;
        state.moves.last_shown_move      = 1;
        state.available_options          = {
            OptionType::Travels,
            OptionType::Seams,
            OptionType::CenterOfGravity,
            OptionType::ToolMarker,
        };
        state.shown_options   = {OptionType::ToolMarker};
        state.available_roles = {
            GCodeExtrusionRole::Perimeter,
            GCodeExtrusionRole::ExternalPerimeter,
            GCodeExtrusionRole::InternalInfill,
        };
        state.shown_roles = state.available_roles;
    }

    GCodeViewState gcode_view_state() const override
    {
        return state;
    }

    bool show_gcode_layers(const std::size_t first_layer, const std::size_t last_layer) override
    {
        calls.push_back(fmt::format("layers {} {}", first_layer, last_layer));
        if (does_change_fail) {
            return false;
        }

        state.layers.first_shown_layer = first_layer;
        state.layers.last_shown_layer  = last_layer;
        // As in the preview, a change of the layers shows all steps again.
        state.moves.first_shown_step = 0;
        state.moves.last_shown_step  = state.moves.step_count - 1;
        return true;
    }

    bool show_gcode_move_steps(const std::size_t first_step, const std::size_t last_step) override
    {
        calls.push_back(fmt::format("steps {} {}", first_step, last_step));
        if (does_change_fail) {
            return false;
        }

        state.moves.first_shown_step = first_step;
        state.moves.last_shown_step  = last_step;
        return true;
    }

    std::optional<std::size_t> find_gcode_move_step(const std::uint32_t gcode_line) const override
    {
        const std::vector<std::uint32_t>::const_iterator line_after =
            std::ranges::upper_bound(step_gcode_lines, gcode_line);
        if (line_after == step_gcode_lines.begin()) {
            return std::nullopt;
        }

        return static_cast<std::size_t>(line_after - step_gcode_lines.begin()) - 1;
    }

    bool set_gcode_view_type(const ViewType view_type) override
    {
        calls.push_back(fmt::format("view_type {}", magic_enum::enum_name(view_type)));
        if (does_change_fail) {
            return false;
        }

        state.view_type = view_type;
        return true;
    }

    bool set_gcode_option_shown(const OptionType option, const bool is_shown) override
    {
        calls.push_back(fmt::format("option {} {}", magic_enum::enum_name(option), is_shown));
        if (does_change_fail) {
            return false;
        }

        std::erase(state.shown_options, option);
        if (is_shown) {
            state.shown_options.push_back(option);
        }

        return true;
    }

    bool set_gcode_role_shown(const GCodeExtrusionRole role, const bool is_shown) override
    {
        calls.push_back(fmt::format("role {} {}", magic_enum::enum_name(role), is_shown));
        if (does_change_fail) {
            return false;
        }

        std::erase(state.shown_roles, role);
        if (is_shown) {
            state.shown_roles.push_back(role);
        }

        return true;
    }

    bool set_shells_shown(const bool are_shown) override
    {
        calls.push_back(fmt::format("shells {}", are_shown));
        if (does_change_fail) {
            return false;
        }

        state.are_shells_shown = are_shown;
        return true;
    }

    /// The line of the G-code of each step of the horizontal slider.
    std::vector<std::uint32_t> step_gcode_lines{100, 110, 120, 130, 140};
    GCodeViewState state;
    std::vector<std::string> calls;
    bool does_change_fail{false};
};

struct GCodeViewToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    GCodeViewToolGroupFixture()
    {
        tool_group.register_tools(tool_registry);
        put_slicing_result();
    }

    void put_slicing_result()
    {
        Slic3r::Biz::Slicing::FDMResult result;
        result.set_gcode("G1 X10 Y0 F9000\nG1 X20 Y0 E1 ; perimeter\nG1 X20 Y10.5 E1\n");
        result.moves().push_back(
            make_move(MoveType::Travel, GCodeExtrusionRole::None, 1, 10.f, 0.f)
        );
        result.moves().push_back(
            make_move(MoveType::Extrude, GCodeExtrusionRole::Perimeter, 2, 20.f, 0.f)
        );
        result.moves().push_back(
            make_move(MoveType::Extrude, GCodeExtrusionRole::ExternalPerimeter, 3, 20.f, 10.5f)
        );
        result.print_statistics = Slic3r::Domain::FullPrintStatistics{};
        put_fdm_result(std::move(result));
        set_slicing_status(StatusCode::Finished);
    }

    static MoveVertex make_move(
        const MoveType type,
        const GCodeExtrusionRole role,
        const std::uint32_t gcode_line,
        const float x,
        const float y
    )
    {
        MoveVertex move;
        move.type           = type;
        move.extrusion_role = role;
        move.gcode_id       = gcode_line;
        move.position       = Slic3r::Domain::Vec3f(x, y, 0.2f);
        return move;
    }

    std::string call_refused_tool(const std::string& tool_name, const nlohmann::json& arguments)
    {
        const CallToolResult result = call_tool(tool_name, arguments);
        INFO(text_of(result));
        CHECK(result.is_error);
        return text_of(result);
    }

    void check_every_tool_refuses(const std::string& message)
    {
        const std::vector<std::pair<std::string, nlohmann::json>> tool_calls{
            {"get_gcode_view", nlohmann::json::object()},
            {"set_gcode_view_layers", {{"last_layer", 1}}},
            {"set_gcode_view_moves", {{"last_step", 1}}},
            {"set_gcode_view_style", {{"shells", true}}},
        };
        for (const auto& [tool_name, arguments] : tool_calls) {
            INFO(tool_name);
            CHECK(call_refused_tool(tool_name, arguments) == message);
        }

        CHECK(gcode_view_control.calls.empty());
    }

    FakeGCodeViewControl gcode_view_control;
    ModuleType shown_view_type{ModuleType::Undef};
    GCodeViewToolGroup tool_group{GCodeViewToolDependencies{
        .project_interactor = project_interactor,
        .shown_view_type    = [this]() { return shown_view_type; },
        .gcode_view_control = gcode_view_control,
    }};
};

const std::string preview_not_shown_message =
    "The window does not show the preview. Call switch_view with the view preview first.";
const std::string changed_during_call_advice = "Call get_gcode_view and try again";

} // namespace

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP G-code view tools need the preview with sliced G-code",
    "[Mcp]"
)
{
    SECTION("the window shows no view")
    {
        check_every_tool_refuses(preview_not_shown_message);
    }

    SECTION("the G-code is older than the project")
    {
        shown_view_type                 = ModuleType::Preview;
        gcode_view_control.state.status = GCodeViewStatus::Outdated;
        check_every_tool_refuses(
            "The G-code of the selected bed is older than the project. Call slice again."
        );
    }

    SECTION("the selected bed belongs to an SLA printer")
    {
        shown_view_type = ModuleType::Preview;
        select_sla_printer();
        check_every_tool_refuses("The bed belongs to an SLA printer, which has no G-code.");
    }
}

TEST_CASE_METHOD(GCodeViewToolGroupFixture, "MCP get_gcode_view describes the preview", "[Mcp]")
{
    shown_view_type = ModuleType::Preview;

    const nlohmann::json gcode_view = call_tool_for_json("get_gcode_view");

    CHECK(gcode_view["bed_id"] == project_interactor.selected_bed_slicing_id().bed_instance_id);
    CHECK(gcode_view["view_type"] == "FeatureType");
    CHECK(
        gcode_view["available_view_types"]
        == nlohmann::json::array({"FeatureType", "Height", "Speed", "Tool"})
    );
    CHECK(
        gcode_view["layers"]
        == nlohmann::json{
            {"count", 5},
            {"first", 0},
            {"last", 4},
            {"first_z", 0.2},
            {"last_z", 1.},
            {"lowest_z", 0.2},
            {"highest_z", 1.},
            {"one_layer_mode", false},
        }
    );
    CHECK(
        gcode_view["moves"]
        == nlohmann::json{
            {"step_count", 5},
            {"first_step", 0},
            {"last_step", 4},
            {"covers", "shown_layers"},
            {"first_gcode_line", 1},
            {"last_gcode_line", 3},
            {"current",
             {
                 {"gcode_line", 2},
                 {"gcode", "G1 X20 Y0 E1 ; perimeter"},
                 {"type", "Extrude"},
                 {"role", "Perimeter"},
                 {"layer", 0},
                 {"position", {20., 0., 0.2}},
             }},
        }
    );
    // Only the options and the roles that the G-code has are listed.
    CHECK(
        gcode_view["options"]
        == nlohmann::json{
            {"Travels", false},
            {"Seams", false},
            {"CenterOfGravity", false},
            {"ToolMarker", true},
        }
    );
    CHECK(
        gcode_view["roles"]
        == nlohmann::json{
            {"Perimeter", true},
            {"ExternalPerimeter", true},
            {"InternalInfill", true},
        }
    );
    CHECK(gcode_view["shells"] == false);

    gcode_view_control.state.moves.covers_only_top_layer = true;
    gcode_view_control.state.layers.is_one_layer_mode    = true;
    const nlohmann::json top_layer_view                  = call_tool_for_json("get_gcode_view");
    CHECK(top_layer_view["moves"]["covers"] == "top_layer");
    CHECK(top_layer_view["layers"]["one_layer_mode"] == true);

    // Only an extrusion has a role.
    gcode_view_control.state.moves.last_shown_move = 0;
    const nlohmann::json travel_view               = call_tool_for_json("get_gcode_view");
    CHECK(travel_view["moves"]["current"]["type"] == "Travel");
    CHECK(travel_view["moves"]["current"]["gcode"] == "G1 X10 Y0 F9000");
    CHECK_FALSE(travel_view["moves"]["current"].contains("role"));
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP G-code view tools refuse toolpaths whose slicing is not valid any more",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Preview;

    SECTION("the project changed after the slicing")
    {
        // The viewer still shows the old toolpaths as if they were valid.
        set_slicing_status(StatusCode::Modified);
        check_every_tool_refuses(
            "The G-code of the selected bed is older than the project. Call slice again."
        );
    }

    SECTION("the slicing runs")
    {
        set_slicing_status(StatusCode::Running);
        check_every_tool_refuses(
            "The selected bed is being sliced. Call slice, it waits until the slicing ends."
        );
        gcode_view_control.state.status = GCodeViewStatus::Outdated;
        check_every_tool_refuses(
            "The selected bed is being sliced. Call slice, it waits until the slicing ends."
        );
    }
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP set_gcode_view_layers shows the layers by index or by height",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Preview;

    SECTION("both indices")
    {
        const nlohmann::json gcode_view =
            call_tool_for_json("set_gcode_view_layers", {{"first_layer", 1}, {"last_layer", 3}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"layers 1 3"});
        CHECK(gcode_view["layers"]["first"] == 1);
        CHECK(gcode_view["layers"]["last"] == 3);
        CHECK(gcode_view["layers"]["first_z"] == 0.4);
        CHECK(gcode_view["layers"]["last_z"] == 0.8);
    }

    SECTION("one layer")
    {
        call_tool_for_json("set_gcode_view_layers", {{"first_layer", 2}, {"last_layer", 2}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"layers 2 2"});
    }

    SECTION("an end that is not given stays")
    {
        gcode_view_control.state.layers.first_shown_layer = 1;
        gcode_view_control.state.layers.last_shown_layer  = 3;

        call_tool_for_json("set_gcode_view_layers", {{"last_layer", 2}});
        call_tool_for_json("set_gcode_view_layers", {{"z_min", 0.2}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"layers 1 2", "layers 0 2"});
    }

    SECTION("heights of layers")
    {
        call_tool_for_json("set_gcode_view_layers", {{"z_min", 0.4}, {"z_max", 0.8}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"layers 1 3"});
    }

    SECTION("heights within the tolerance of a layer")
    {
        call_tool_for_json("set_gcode_view_layers", {{"z_min", 0.40005}, {"z_max", 0.79995}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"layers 1 3"});
    }

    SECTION("heights between layers")
    {
        call_tool_for_json("set_gcode_view_layers", {{"z_min", 0.41}, {"z_max", 0.79}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"layers 2 2"});
    }
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP set_gcode_view_layers refuses unclear arguments and changes nothing",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Preview;

    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", nlohmann::json::object()),
        ContainsSubstring("at least one")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", {{"first_layer", 1}, {"z_min", 0.4}}),
        ContainsSubstring("first_layer and z_min")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", {{"last_layer", 1}, {"z_max", 0.4}}),
        ContainsSubstring("last_layer and z_max")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", {{"last_layer", 5}}),
        ContainsSubstring("at most 4")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", {{"z_min", 1.1}}),
        ContainsSubstring("highest layer is at 1 mm")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", {{"z_max", 0.1}}),
        ContainsSubstring("lowest layer is at 0.2 mm")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", {{"first_layer", 3}, {"last_layer", 1}}),
        ContainsSubstring("above the last layer")
    );
    CHECK(gcode_view_control.calls.empty());
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP set_gcode_view_moves shows the steps of the horizontal slider",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Preview;

    SECTION("both steps")
    {
        const nlohmann::json gcode_view =
            call_tool_for_json("set_gcode_view_moves", {{"first_step", 1}, {"last_step", 3}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"steps 1 3"});
        CHECK(gcode_view["moves"]["first_step"] == 1);
        CHECK(gcode_view["moves"]["last_step"] == 3);
    }

    SECTION("an end that is not given stays")
    {
        gcode_view_control.state.moves.first_shown_step = 1;
        gcode_view_control.state.moves.last_shown_step  = 3;

        call_tool_for_json("set_gcode_view_moves", {{"last_step", 2}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"steps 1 2"});
    }

    SECTION("the last step at or before a line of the G-code")
    {
        call_tool_for_json("set_gcode_view_moves", {{"last_gcode_line", 125}});
        call_tool_for_json("set_gcode_view_moves", {{"last_gcode_line", 130}});
        call_tool_for_json("set_gcode_view_moves", {{"last_gcode_line", 100000}});

        CHECK(
            gcode_view_control.calls
            == std::vector<std::string>{"steps 0 2", "steps 0 3", "steps 0 4"}
        );
    }

    SECTION("a slider that covers only the top layer")
    {
        gcode_view_control.state.moves.covers_only_top_layer = true;

        call_tool_for_json("set_gcode_view_moves", {{"last_step", 3}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"steps 0 3"});
    }
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP set_gcode_view_moves refuses unclear arguments and changes nothing",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Preview;

    CHECK_THAT(
        call_refused_tool("set_gcode_view_moves", nlohmann::json::object()),
        ContainsSubstring("at least one")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_moves", {{"last_step", 1}, {"last_gcode_line", 120}}),
        ContainsSubstring("last_step and last_gcode_line")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_moves", {{"last_step", 5}}),
        ContainsSubstring("at most 4")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_moves", {{"last_gcode_line", 99}}),
        ContainsSubstring("first_gcode_line")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_moves", {{"first_step", 3}, {"last_step", 1}}),
        ContainsSubstring("after the last step")
    );

    gcode_view_control.state.moves.covers_only_top_layer = true;
    CHECK_THAT(
        call_refused_tool("set_gcode_view_moves", {{"first_step", 1}}),
        ContainsSubstring("use last_step")
    );
    CHECK(gcode_view_control.calls.empty());
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP set_gcode_view_style applies the view type, the options, the roles and the shells",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Preview;

    SECTION("everything in a fixed order")
    {
        const nlohmann::json gcode_view = call_tool_for_json(
            "set_gcode_view_style",
            {{"shells", true},
             {"roles", {{"InternalInfill", false}}},
             {"options", {{"Travels", true}, {"ToolMarker", false}}},
             {"view_type", "Speed"}}
        );

        CHECK(
            gcode_view_control.calls
            == std::vector<std::string>{
                "view_type Speed",
                "option ToolMarker false",
                "option Travels true",
                "role InternalInfill false",
                "shells true",
            }
        );
        CHECK(gcode_view["view_type"] == "Speed");
        CHECK(gcode_view["options"]["Travels"] == true);
        CHECK(gcode_view["options"]["ToolMarker"] == false);
        CHECK(gcode_view["roles"]["InternalInfill"] == false);
        CHECK(gcode_view["shells"] == true);
    }

    SECTION("a value that does not change")
    {
        const nlohmann::json gcode_view =
            call_tool_for_json("set_gcode_view_style", {{"options", {{"ToolMarker", true}}}});

        CHECK(gcode_view_control.calls == std::vector<std::string>{"option ToolMarker true"});
        CHECK(gcode_view["options"]["ToolMarker"] == true);
    }
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP set_gcode_view_style refuses wrong arguments and changes nothing",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Preview;

    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", nlohmann::json::object()),
        ContainsSubstring("at least one")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"view_type", "LayerTimeLinear"}}),
        ContainsSubstring("no layer times")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"options", {{"Shells", true}}}}),
        ContainsSubstring("no option Shells")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"options", {{"COUNT", true}}}}),
        ContainsSubstring("no option COUNT")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"options", {{"Travels", 1}}}}),
        ContainsSubstring("true or false")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"options", {{"Wipes", true}}}}),
        ContainsSubstring("The G-code has no Wipes")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"roles", {{"Count", true}}}}),
        ContainsSubstring("no role Count")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"roles", {{"Perimeter", "no"}}}}),
        ContainsSubstring("true or false")
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"roles", {{"SupportMaterial", false}}}}),
        ContainsSubstring("no extrusions of the role SupportMaterial")
    );
    // A wrong option stops also the view type that comes first in the order of changes.
    CHECK_THAT(
        call_refused_tool(
            "set_gcode_view_style",
            {{"view_type", "Speed"}, {"options", {{"Wipes", true}}}, {"shells", true}}
        ),
        ContainsSubstring("no Wipes")
    );
    CHECK(gcode_view_control.calls.empty());
}

TEST_CASE_METHOD(
    GCodeViewToolGroupFixture,
    "MCP G-code view tools tell when the view changed during the call",
    "[Mcp]"
)
{
    shown_view_type                     = ModuleType::Preview;
    gcode_view_control.does_change_fail = true;

    CHECK_THAT(
        call_refused_tool("set_gcode_view_layers", {{"last_layer", 2}}),
        ContainsSubstring(changed_during_call_advice)
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_moves", {{"last_step", 2}}),
        ContainsSubstring(changed_during_call_advice)
    );
    CHECK_THAT(
        call_refused_tool("set_gcode_view_style", {{"view_type", "Height"}, {"shells", true}}),
        ContainsSubstring(changed_during_call_advice)
    );
    // The first refused change ends the call.
    CHECK(
        gcode_view_control.calls
        == std::vector<std::string>{"layers 0 2", "steps 0 2", "view_type Height"}
    );
}
