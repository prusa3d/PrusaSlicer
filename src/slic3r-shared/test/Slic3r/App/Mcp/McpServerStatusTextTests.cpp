#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/McpServerStatus.hpp"
#include "Slic3r/App/Mcp/McpServerStatusText.hpp"

using Slic3r::App::Mcp::make_mcp_server_key_text;
using Slic3r::App::Mcp::McpServerStatus;

TEST_CASE("MCP server key text shows only the end of the key", "[Mcp]")
{
    McpServerStatus status{.key = "Ab-_09key"};
    CHECK(make_mcp_server_key_text(status) == "********9key");

    status.key.clear();
    CHECK(make_mcp_server_key_text(status) == "Not available");
}
