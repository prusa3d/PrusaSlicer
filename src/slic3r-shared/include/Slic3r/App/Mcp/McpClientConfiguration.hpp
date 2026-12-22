#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace Slic3r::App::Mcp {

/**
 * @brief An AI agent for which the Preferences copy a ready configuration of the MCP server.
 */
enum class McpClient
{
    /// Claude Code, which is configured by a command in a terminal.
    ClaudeCode,
    /// Codex, which is configured by a section of its configuration file in TOML.
    Codex,
    /// Antigravity, which is configured by a command in a terminal.
    Antigravity,
    /// Gemini CLI, which is configured by a command in a terminal.
    GeminiCli,
};

/**
 * @brief Returns the text that adds the MCP server at the address to the AI agent.
 *
 * @param key The API key that the agent sends, or nothing while the agents need no key.
 */
std::string make_mcp_client_configuration(
    McpClient client,
    std::string_view url,
    std::optional<std::string_view> key
);

/**
 * @brief Returns where the user pastes the configuration of the AI agent.
 */
std::string make_mcp_client_configuration_hint(McpClient client);

} // namespace Slic3r::App::Mcp
