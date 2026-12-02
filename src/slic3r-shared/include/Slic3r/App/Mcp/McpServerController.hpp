#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/IAppConfigChangedListener.hpp"
#include "Slic3r/App/Mcp/MainThreadToolExecutor.hpp"
#include "Slic3r/App/Mcp/McpServerKeyStore.hpp"
#include "Slic3r/App/Mcp/McpServerStatus.hpp"
#include "Slic3r/App/Mcp/McpServerStatusNotification.hpp"
#include "Slic3r/App/Mcp/ModifyingToolPolicy.hpp"
#include "Slic3r/Biz/Mcp/IStreamableHttpTransportListener.hpp"
#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Biz/Mcp/StreamableHttpTransport.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::Biz::Platform {
class IMainThreadDispatcher;
class IRenderRequestHandler;
class ISecretStore;
} // namespace Slic3r::Biz::Platform

namespace Slic3r::Biz::Platform::JobManager {
class JobManager;
} // namespace Slic3r::Biz::Platform::JobManager

namespace Slic3r::App {
class Navigator;
class ProjectSaver;
} // namespace Slic3r::App

namespace Slic3r::App::Scene {
class IViewControl;
} // namespace Slic3r::App::Scene

namespace Slic3r::App::Preview {
class IGCodeViewControl;
} // namespace Slic3r::App::Preview

namespace Slic3r::App::PopNotification {
class PopNotificationCenter;
} // namespace Slic3r::App::PopNotification

namespace Slic3r::App::Mcp {

/**
 * @brief Parts of the application that the MCP server and its tools work with.
 */
struct McpServerDependencies
{
    AppConfigInteractor& app_config_interactor;
    Biz::Platform::IMainThreadDispatcher& main_thread_dispatcher;
    Biz::Platform::IRenderRequestHandler& render_request_handler;
    Biz::Platform::JobManager::JobManager& job_manager;
    /// Keeps the API key. No tool gets it.
    Biz::Platform::ISecretStore& secret_store;
    Navigator& navigator;
    ProjectSaver& project_saver;
    Biz::ProjectInteractor& project_interactor;
    /// Draws a frame of the window at once and returns whether it was drawn.
    std::function<bool()> render_frame;
    Scene::IViewControl& plater_view_control;
    Scene::IViewControl& preview_view_control;
    Preview::IGCodeViewControl& gcode_view_control;
    McpServerStatusModel& status_model;
    PopNotification::PopNotificationCenter& pop_notification_center;
};

/**
 * @brief Owns the MCP server and its tools and runs it according to the application settings. It
 * keeps the API key of the server, which only the Preferences can show and replace.
 */
class McpServerController :
    public IAppConfigChangedListener,
    public IMcpServerKeyRequestListener,
    public Biz::Mcp::IStreamableHttpTransportListener
{
public:
    explicit McpServerController(const McpServerDependencies& dependencies);
    ~McpServerController() override;

    void on_app_config_changed(const std::string& key) override;

    /**
     * @brief Replaces the API key once the new key is saved. A running server takes it at once and
     * a server that did not start for lack of the key starts with it.
     */
    void on_mcp_server_new_key_requested() override;

    /**
     * @brief Loads the API key again and starts the server with it.
     */
    void on_mcp_server_key_retry_requested() override;

    void on_streamable_http_transport_stopped(const std::string& message) override;

private:
    /**
     * @brief Creates all tool groups. A new group has to be added here.
     */
    void init_tool_groups(const McpServerDependencies& dependencies);

    void apply_settings();
    void stop_server();

    /**
     * @brief Gives the transport the API key, or no key when the clients need none.
     */
    void pass_key_to_transport(bool is_key_required);
    void publish_status(McpServerState state, McpServerFailure failure, std::uint16_t port);

    const AppConfigInteractor& m_app_config_interactor;
    Biz::Platform::IMainThreadDispatcher& m_main_thread_dispatcher;
    McpServerStatusModel& m_status_model;
    McpServerStatusNotification m_status_notification;
    McpServerKeyStore m_key_store;

    Biz::Mcp::ToolRegistry m_tool_registry;
    /// The handlers in the registry call into the groups.
    std::vector<std::unique_ptr<Biz::Mcp::IToolGroup>> m_tool_groups;
    ModifyingToolPolicy m_modifying_tool_policy;
    MainThreadToolExecutor m_tool_executor;
    Biz::Mcp::Server m_server;
    /// Replaced after every stop of the transport, so that a stop that its I/O thread reported
    /// before is ignored. The I/O thread reads it, so it changes only while no I/O thread runs.
    std::shared_ptr<bool> m_listening_token{std::make_shared<bool>(true)};
    Biz::Mcp::StreamableHttpTransport m_streamable_http_transport;
    /// Set while the transport listens.
    std::optional<std::uint16_t> m_listening_port;

    Biz::ListenerScope<IAppConfigChangedListener, AppConfigInteractor, McpServerController>
        m_app_config_changed_listener_scope;
    Biz::ListenerScope<IMcpServerKeyRequestListener, McpServerStatusModel, McpServerController>
        m_key_request_listener_scope;
};

} // namespace Slic3r::App::Mcp
