#pragma once

#include <cstdint>
#include <string>

#include "Slic3r/Biz/Platform/WithListeners.hpp"

namespace Slic3r::App::Mcp {

enum class McpServerState
{
    Off,
    Running,
    Failed,
};

enum class McpServerFailure
{
    None,
    PortInUse,
    PortNotAllowed,
    StartFailed,
    StoppedUnexpectedly,
    /// The API key is required, but the secret store could neither load nor save it.
    KeyUnavailable,
};

/**
 * @brief State of the MCP server as the user interface shows it.
 */
struct McpServerStatus
{
    McpServerState state{McpServerState::Off};
    McpServerFailure failure{McpServerFailure::None};
    /// The configured port, also while the server does not run.
    std::uint16_t port{0};
    /// Address that the clients connect to, made for the configured port.
    std::string url;
    /// True when the clients must send the API key.
    bool is_key_required{false};
    /// The API key that the clients send. Empty while it is not available.
    std::string key;
    /// True when a new key could not be saved, so the old key stays valid.
    bool is_new_key_not_saved{false};

    bool operator==(const McpServerStatus&) const = default;
};

class IMcpServerStatusListener
{
public:
    virtual ~IMcpServerStatusListener() = default;

    virtual void on_mcp_server_status_changed(const McpServerStatus& status) = 0;
};

/**
 * @brief Gets what the user asks for about the API key in the Preferences.
 */
class IMcpServerKeyRequestListener
{
public:
    virtual ~IMcpServerKeyRequestListener() = default;

    virtual void on_mcp_server_new_key_requested() = 0;

    virtual void on_mcp_server_key_retry_requested() = 0;
};

/**
 * @brief Holds the state of the MCP server for the user interface and tells it about changes. It
 * also passes on what the user asks for about the API key.
 */
class McpServerStatusModel :
    public WithListeners<IMcpServerStatusListener, IMcpServerKeyRequestListener>
{
public:
    const McpServerStatus& status() const;

    /**
     * @brief Stores a new state. The listeners are told only when it differs from the old one.
     */
    void set_status(McpServerStatus status);

    /**
     * @brief Asks for a new API key, which replaces the old one once it is saved.
     */
    void request_new_key();

    /**
     * @brief Asks to load the API key again and to start the server with it.
     */
    void request_key_retry();

private:
    McpServerStatus m_status;
};

} // namespace Slic3r::App::Mcp
