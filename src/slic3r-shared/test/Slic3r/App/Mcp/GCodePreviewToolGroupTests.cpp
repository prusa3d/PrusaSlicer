#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/GCodePreviewToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"

using Slic3r::App::Mcp::GCodePreviewToolGroup;

namespace {

struct GCodePreviewToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    GCodePreviewToolGroupFixture()
    {
        gcode_preview_tool_group.register_tools(tool_registry);
    }

    GCodePreviewToolGroup gcode_preview_tool_group{project_interactor};
};

} // namespace

// The test presets can not slice through the scene, so the layers of a real result
// are checked against the application.
TEST_CASE_METHOD(GCodePreviewToolGroupFixture, "MCP get_gcode_layers needs a sliced bed", "[Mcp]")
{
    const Slic3r::Biz::Mcp::CallToolResult result = call_tool("get_gcode_layers");

    CHECK(result.is_error);
    CHECK(text_of(result).find("Call slice") != std::string::npos);
    CHECK(call_tool("get_gcode_layers", {{"bed_id", 12345}}).is_error);
    CHECK(call_tool("get_gcode_layers", {{"max_layers", 0}}).is_error);
}

TEST_CASE_METHOD(
    GCodePreviewToolGroupFixture,
    "MCP get_gcode_layers refuses the bed of an SLA printer",
    "[Mcp]"
)
{
    select_sla_printer();

    const Slic3r::Biz::Mcp::CallToolResult result = call_tool("get_gcode_layers");

    CHECK(result.is_error);
    CHECK(text_of(result).find("SLA printer, which has no G-code") != std::string::npos);
}
