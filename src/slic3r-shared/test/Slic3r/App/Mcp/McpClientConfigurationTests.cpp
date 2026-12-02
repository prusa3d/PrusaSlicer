#include <optional>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/McpClientConfiguration.hpp"

using Slic3r::App::Mcp::make_mcp_client_configuration;
using Slic3r::App::Mcp::McpClient;

namespace {

constexpr std::string_view mcp_server_url = "http://127.0.0.1:16193/mcp";

constexpr std::string_view api_key = "Ab-_09key";

} // namespace

TEST_CASE("MCP client configuration carries the address and the API key", "[Mcp]")
{
    CHECK(
        make_mcp_client_configuration(McpClient::ClaudeCode, mcp_server_url, api_key)
        == "claude mcp add --transport http --scope user prusaslicer http://127.0.0.1:16193/mcp "
           "--header \"Authorization: Bearer Ab-_09key\""
    );
    CHECK(
        make_mcp_client_configuration(McpClient::Codex, mcp_server_url, api_key)
        == "[mcp_servers.prusaslicer]\n"
           "url = \"http://127.0.0.1:16193/mcp\"\n"
           "http_headers = { \"Authorization\" = \"Bearer Ab-_09key\" }"
    );
    CHECK(
        make_mcp_client_configuration(McpClient::Antigravity, mcp_server_url, api_key)
        == "agy mcp add --type http -H \"Authorization: Bearer Ab-_09key\" prusaslicer "
           "http://127.0.0.1:16193/mcp"
    );
    CHECK(
        make_mcp_client_configuration(McpClient::GeminiCli, mcp_server_url, api_key)
        == "gemini mcp add -s user --transport http --header \"Authorization: Bearer Ab-_09key\" "
           "prusaslicer http://127.0.0.1:16193/mcp"
    );
}

TEST_CASE("MCP client configuration has no API key while the key is not required", "[Mcp]")
{
    CHECK(
        make_mcp_client_configuration(McpClient::ClaudeCode, mcp_server_url, std::nullopt)
        == "claude mcp add --transport http --scope user prusaslicer http://127.0.0.1:16193/mcp"
    );
    CHECK(
        make_mcp_client_configuration(McpClient::Codex, mcp_server_url, std::nullopt)
        == "[mcp_servers.prusaslicer]\nurl = \"http://127.0.0.1:16193/mcp\""
    );
    CHECK(
        make_mcp_client_configuration(McpClient::Antigravity, mcp_server_url, std::nullopt)
        == "agy mcp add --type http prusaslicer http://127.0.0.1:16193/mcp"
    );
    CHECK(
        make_mcp_client_configuration(McpClient::GeminiCli, mcp_server_url, std::nullopt)
        == "gemini mcp add -s user --transport http prusaslicer http://127.0.0.1:16193/mcp"
    );
}
