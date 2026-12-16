#pragma once

#include <string>

#include "Slic3r/App/Mcp/McpServerStatus.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"

namespace Slic3r::App {
class AppConfigInteractor;
class Navigator;
} // namespace Slic3r::App

namespace Slic3r::App::PopNotification {
class PopNotificationCenter;
} // namespace Slic3r::App::PopNotification

namespace Slic3r::App::Mcp {

/**
 * @brief Shows a notification while the MCP server is switched on but does not run, and when it
 * starts without the API key or stops requiring it.
 */
class McpServerStatusNotification : public IMcpServerStatusListener
{
public:
    McpServerStatusNotification(
        McpServerStatusModel& status_model,
        PopNotification::PopNotificationCenter& pop_notification_center,
        Navigator& navigator,
        AppConfigInteractor& app_config_interactor
    );

    void on_mcp_server_status_changed(const McpServerStatus& status) override;

    /**
     * @brief Called once per start and when the running server stops requiring the key, so that
     * a closed notification does not come back.
     */
    void show_running_without_key();

private:
    void show_notification(std::string header, std::string text);

    PopNotification::PopNotificationCenter& m_pop_notification_center;
    Navigator& m_navigator;
    AppConfigInteractor& m_app_config_interactor;

    Biz::ListenerScope<IMcpServerStatusListener, McpServerStatusModel, McpServerStatusNotification>
        m_status_listener_scope;
};

} // namespace Slic3r::App::Mcp
