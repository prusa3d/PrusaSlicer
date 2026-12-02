#include "Slic3r/App/Mcp/McpClientConfiguration.hpp"

#include <string_view>

#include <fmt/format.h>

#include "Slic3r/Biz/I18N.hpp"

namespace Slic3r::App::Mcp {

namespace {

/// The name under which the AI agents list the MCP server.
constexpr std::string_view mcp_server_name = "prusaslicer";

/// Where Codex reads its configuration, written as its documentation writes it.
constexpr std::string_view codex_configuration_path = "~/.codex/config.toml";

/**
 * @brief Returns the option of a command that sends the API key in the Authorization header, or
 * nothing while the agents need no key. The option starts with a space, so that a left out option
 * leaves no gap.
 */
std::string make_authorization_option(
    const std::string_view option_name,
    const std::optional<std::string_view> key
)
{
    if (!key.has_value()) {
        return {};
    }

    return fmt::format(" {} \"Authorization: Bearer {}\"", option_name, *key);
}

} // namespace

std::string make_mcp_client_configuration(
    const McpClient client,
    const std::string_view url,
    const std::optional<std::string_view> key
)
{
    switch (client) {
    case McpClient::ClaudeCode:
        return fmt::format(
            "claude mcp add --transport http --scope user {} {}{}",
            mcp_server_name,
            url,
            make_authorization_option("--header", key)
        );
    case McpClient::Codex: {
        std::string configuration =
            fmt::format("[mcp_servers.{}]\nurl = \"{}\"", mcp_server_name, url);
        if (key.has_value()) {
            configuration +=
                fmt::format("\nhttp_headers = {{ \"Authorization\" = \"Bearer {}\" }}", *key);
        }

        return configuration;
    }
    case McpClient::Antigravity:
        // Antigravity takes its options only before the name of the server.
        return fmt::format(
            "agy mcp add --type http{} {} {}",
            make_authorization_option("-H", key),
            mcp_server_name,
            url
        );
    case McpClient::GeminiCli:
        return fmt::format(
            "gemini mcp add -s user --transport http{} {} {}",
            make_authorization_option("--header", key),
            mcp_server_name,
            url
        );
    }

    return {};
}

std::string make_mcp_client_configuration_hint(const McpClient client)
{
    switch (client) {
    case McpClient::ClaudeCode:
    case McpClient::Antigravity:
    case McpClient::GeminiCli:
        // TRN Tooltip of a Copy button in the Preferences that copies a command for an AI agent.
        return Biz::_u8L("Paste into a terminal");
    case McpClient::Codex:
        return fmt::format(
            // TRN Tooltip of a Copy button in the Preferences. {0} is the path of a settings file.
            fmt::runtime(Biz::_u8L("Paste into {0}")),
            codex_configuration_path
        );
    }

    return {};
}

} // namespace Slic3r::App::Mcp
