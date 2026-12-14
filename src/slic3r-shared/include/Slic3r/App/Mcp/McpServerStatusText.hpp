#pragma once

#include <string>

#include "Slic3r/App/Mcp/McpServerStatus.hpp"

namespace Slic3r::App::Mcp {

/**
 * @brief Returns the state that the Preferences show in the status row of the server.
 */
std::string make_mcp_server_status_text(const McpServerStatus& status);

/**
 * @brief Returns the header of the notification about an MCP server that does not run.
 */
std::string make_mcp_server_problem_header(McpServerFailure failure);

/**
 * @brief Returns the text of the notification about an MCP server that does not run.
 *
 * @param require_key_setting_label The translated label of the setting that requires the API key.
 */
std::string make_mcp_server_problem_text(
    const McpServerStatus& status,
    const std::string& require_key_setting_label
);

/**
 * @brief Returns what the Preferences show for the API key. Most of the key is hidden.
 */
std::string make_mcp_server_key_text(const McpServerStatus& status);

} // namespace Slic3r::App::Mcp
