#include "Slic3r/App/Mcp/McpServerStatusText.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include <fmt/format.h>

#include "Slic3r/Biz/I18N.hpp"

namespace Slic3r::App::Mcp {

namespace {

std::string insert_port(const std::string& text_format, const std::uint16_t port)
{
    return fmt::format(fmt::runtime(text_format), port);
}

/// The end of the key that stays visible, so that the user can tell a new key from the old one.
constexpr std::size_t visible_key_end_length = 4;

/// Stands for the hidden part of the key, as in a password field.
constexpr std::string_view hidden_key_mark = "********";

} // namespace

std::string make_mcp_server_status_text(const McpServerStatus& status)
{
    switch (status.failure) {
    case McpServerFailure::PortInUse:
        return insert_port(
            // TRN State of the MCP server in the Preferences. {0} is the number of a port.
            Biz::_u8L(
                "Not running. Port {0} is used by another program, possibly by another "
                "PrusaSlicer window."
            ),
            status.port
        );
    case McpServerFailure::PortNotAllowed:
        return insert_port(
            // TRN State of the MCP server in the Preferences. {0} is the number of a port.
            Biz::_u8L(
                "Not running. Port {0} can not be used on this computer. Choose another port."
            ),
            status.port
        );
    case McpServerFailure::StartFailed:
        return insert_port(
            // TRN State of the MCP server in the Preferences. {0} is the number of a port.
            Biz::_u8L("Not running. The server could not listen on port {0}. Choose another port."),
            status.port
        );
    case McpServerFailure::StoppedUnexpectedly:
        // TRN State of the MCP server in the Preferences.
        return Biz::_u8L(
            "Not running. The server stopped unexpectedly. Switch it off and on to start it again."
        );
    case McpServerFailure::KeyUnavailable:
        // TRN State of the MCP server in the Preferences. The API key is what AI agents send.
        return Biz::_u8L(
            "Not running. The API key could neither be loaded from nor saved to the system "
            "password store."
        );
    case McpServerFailure::None:
        break;
    }

    if (status.state == McpServerState::Running && !status.is_key_required) {
        // TRN State of the MCP server in the Preferences while AI agents send no API key.
        return Biz::_u8L(
            "Running without an API key. Any program on this computer can control PrusaSlicer."
        );
    }

    if (status.state == McpServerState::Running) {
        // TRN State of the MCP server in the Preferences while AI agents can connect to it.
        return Biz::_u8L("Running");
    }

    // TRN State of the MCP server in the Preferences while it is switched off.
    return Biz::_u8L("Not running");
}

std::string make_mcp_server_problem_header(const McpServerFailure failure)
{
    if (failure == McpServerFailure::StoppedUnexpectedly) {
        // TRN Header of a notification. The MCP server lets AI agents control the application.
        return Biz::_u8L("MCP server stopped");
    }

    // TRN Header of a notification. The MCP server lets AI agents control the application.
    return Biz::_u8L("MCP server is not running");
}

std::string make_mcp_server_problem_text(
    const McpServerStatus& status,
    const std::string& require_key_setting_label
)
{
    switch (status.failure) {
    case McpServerFailure::PortInUse:
        return insert_port(
            // TRN Text of a notification about the MCP server. {0} is the number of a port.
            Biz::_u8L(
                "Port {0} is used by another program. If another PrusaSlicer window is open, "
                "AI agents control that window. Otherwise choose another port in Preferences."
            ),
            status.port
        );
    case McpServerFailure::PortNotAllowed:
        return insert_port(
            // TRN Text of a notification about the MCP server. {0} is the number of a port.
            Biz::_u8L(
                "Port {0} can not be used on this computer. Choose another port in Preferences."
            ),
            status.port
        );
    case McpServerFailure::StartFailed:
        return insert_port(
            // TRN Text of a notification about the MCP server. {0} is the number of a port.
            Biz::_u8L(
                "The server could not listen on port {0}. Choose another port in Preferences."
            ),
            status.port
        );
    case McpServerFailure::StoppedUnexpectedly:
        // TRN Text of a notification about the MCP server.
        return Biz::_u8L(
            "The server stopped unexpectedly and AI agents lost their connection. Switch the "
            "server off and on in Preferences to start it again."
        );
    case McpServerFailure::KeyUnavailable:
        return fmt::format(
            // TRN Text of a notification about the MCP server. The API key is what AI agents send.
            // {0} is the name of a setting in the Preferences.
            fmt::runtime(
                Biz::_u8L(
                    "The API key could neither be loaded from nor saved to the system password "
                    "store. Retry in Preferences, or turn off \"{0}\" there."
                )
            ),
            require_key_setting_label
        );
    case McpServerFailure::None:
        break;
    }

    return {};
}

std::string make_mcp_server_key_text(const McpServerStatus& status)
{
    if (status.key.empty()) {
        // TRN Shown in the Preferences instead of the API key that AI agents send. The system
        // password store could neither load nor save the key.
        return Biz::_u8L("Not available");
    }

    const std::size_t visible_length = std::min(status.key.size(), visible_key_end_length);
    const std::string masked_key =
        std::string(hidden_key_mark) + status.key.substr(status.key.size() - visible_length);
    if (!status.is_new_key_not_saved) {
        return masked_key;
    }

    return fmt::format(
        // TRN Shown in the Preferences. {0} is the API key that AI agents send, mostly hidden.
        fmt::runtime(
            Biz::_u8L(
                "{0} The new key could not be saved in the system password store, so this key "
                "stays valid."
            )
        ),
        masked_key
    );
}

} // namespace Slic3r::App::Mcp
