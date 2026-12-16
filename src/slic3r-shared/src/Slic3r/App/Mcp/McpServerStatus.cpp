#include "Slic3r/App/Mcp/McpServerStatus.hpp"

#include <utility>

namespace Slic3r::App::Mcp {

const McpServerStatus& McpServerStatusModel::status() const
{
    return m_status;
}

void McpServerStatusModel::set_status(McpServerStatus status)
{
    if (status == m_status) {
        return;
    }

    m_status = std::move(status);
    invoke_listeners<IMcpServerStatusListener>(
        [this](IMcpServerStatusListener* listener)
        { listener->on_mcp_server_status_changed(m_status); }
    );
}

void McpServerStatusModel::request_new_key()
{
    invoke_listeners<IMcpServerKeyRequestListener>(
        [](IMcpServerKeyRequestListener* listener) { listener->on_mcp_server_new_key_requested(); }
    );
}

void McpServerStatusModel::request_key_retry()
{
    invoke_listeners<IMcpServerKeyRequestListener>(
        [](IMcpServerKeyRequestListener* listener)
        { listener->on_mcp_server_key_retry_requested(); }
    );
}

} // namespace Slic3r::App::Mcp
