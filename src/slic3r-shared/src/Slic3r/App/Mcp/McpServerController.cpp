#include "Slic3r/App/Mcp/McpServerController.hpp"

#include <string_view>
#include <utility>

#include "Slic3r/App/Mcp/ConfigToolGroup.hpp"
#include "Slic3r/App/Mcp/ExportToolGroup.hpp"
#include "Slic3r/App/Mcp/GCodePreviewToolGroup.hpp"
#include "Slic3r/App/Mcp/GCodeViewToolGroup.hpp"
#include "Slic3r/App/Mcp/HeightRangeToolGroup.hpp"
#include "Slic3r/App/Mcp/ObjectConfigToolGroup.hpp"
#include "Slic3r/App/Mcp/PaintingToolGroup.hpp"
#include "Slic3r/App/Mcp/PresetToolGroup.hpp"
#include "Slic3r/App/Mcp/ProjectToolGroup.hpp"
#include "Slic3r/App/Mcp/SceneToolGroup.hpp"
#include "Slic3r/App/Mcp/SlicingToolGroup.hpp"
#include "Slic3r/App/Mcp/StateToolGroup.hpp"
#include "Slic3r/App/Mcp/ViewToolGroup.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Biz/Platform/IMainThreadDispatcher.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Version.hpp"

namespace Slic3r::App::Mcp {

namespace {

// The name under which the clients know the server.
constexpr std::string_view server_name = "prusaslicer";

constexpr std::string_view server_instructions =
    "This server controls a running PrusaSlicer, an application that prepares 3D models for "
    "3D printing. Call get_state first to see what is open.";

McpServerFailure
to_server_failure(const Biz::Mcp::StreamableHttpTransportStartFailure start_failure)
{
    switch (start_failure) {
    case Biz::Mcp::StreamableHttpTransportStartFailure::PortInUse:
        return McpServerFailure::PortInUse;
    case Biz::Mcp::StreamableHttpTransportStartFailure::PortNotAllowed:
        return McpServerFailure::PortNotAllowed;
    case Biz::Mcp::StreamableHttpTransportStartFailure::Other:
        break;
    }

    return McpServerFailure::StartFailed;
}

} // namespace

McpServerController::McpServerController(const McpServerDependencies& dependencies) :
    m_app_config_interactor(dependencies.app_config_interactor),
    m_main_thread_dispatcher(dependencies.main_thread_dispatcher),
    m_status_model(dependencies.status_model),
    m_status_notification(
        dependencies.status_model,
        dependencies.pop_notification_center,
        dependencies.navigator,
        dependencies.app_config_interactor
    ),
    m_key_store(dependencies.secret_store),
    m_modifying_tool_policy(dependencies.navigator, dependencies.render_request_handler),
    m_tool_executor(dependencies.main_thread_dispatcher, m_modifying_tool_policy),
    m_server(
        Biz::Mcp::ServerInfo{
            .name    = std::string(server_name),
            .title   = Slic3r::APP_NAME,
            .version = Slic3r::VERSION,
        },
        Biz::Mcp::ServerOptions{.instructions = std::string(server_instructions)},
        m_tool_registry,
        m_tool_executor
    ),
    m_streamable_http_transport(m_server, *this),
    m_app_config_changed_listener_scope(dependencies.app_config_interactor, *this),
    m_key_request_listener_scope(dependencies.status_model, *this)
{
    init_tool_groups(dependencies);
    apply_settings();
}

McpServerController::~McpServerController()
{
    stop_server();
    // Also when the server does not listen, so that nothing queued touches the destroyed tools.
    m_tool_executor.stop();
}

void McpServerController::on_app_config_changed(const std::string& key)
{
    if (key.starts_with("mcp_server_")) {
        apply_settings();
    }
}

void McpServerController::on_mcp_server_new_key_requested()
{
    if (!m_key_store.regenerate()) {
        SPDLOG_ERROR("MCP server did not get a new API key.");
        McpServerStatus status      = m_status_model.status();
        status.is_new_key_not_saved = true;
        m_status_model.set_status(std::move(status));
        return;
    }

    SPDLOG_INFO("MCP server has a new API key.");
    const McpServerStatus& status = m_status_model.status();
    // A server that listens takes the new key without a restart. Only a server that lacked the key
    // starts, any other failure waits until the user switches the server off and on.
    if (m_listening_port.has_value() || status.failure == McpServerFailure::KeyUnavailable) {
        apply_settings();
        return;
    }

    publish_status(status.state, status.failure, status.port);
}

void McpServerController::on_mcp_server_key_retry_requested()
{
    apply_settings();
}

void McpServerController::on_streamable_http_transport_stopped(const std::string& message)
{
    SPDLOG_ERROR("MCP server stopped unexpectedly. {}", message);
    m_main_thread_dispatcher.dispatch_on_main_thread(
        [this, listening_token = std::weak_ptr<bool>(m_listening_token)]()
        {
            // The server was stopped or the controller destroyed in the meantime.
            if (listening_token.expired()) {
                return;
            }

            const std::uint16_t port = *m_listening_port;
            stop_server();
            publish_status(McpServerState::Failed, McpServerFailure::StoppedUnexpectedly, port);
        }
    );
}

void McpServerController::init_tool_groups(const McpServerDependencies& dependencies)
{
    Biz::ProjectInteractor& project_interactor = dependencies.project_interactor;
    const std::function<Render::ModuleType()> shown_view_type =
        [&navigator = dependencies.navigator]() { return navigator.shown_module_type(); };

    m_tool_groups.push_back(
        std::make_unique<StateToolGroup>(project_interactor, dependencies.navigator)
    );
    m_tool_groups.push_back(
        std::make_unique<ProjectToolGroup>(
            project_interactor,
            dependencies.project_saver,
            dependencies.job_manager
        )
    );
    m_tool_groups.push_back(std::make_unique<SceneToolGroup>(project_interactor));
    m_tool_groups.push_back(std::make_unique<PresetToolGroup>(project_interactor));
    m_tool_groups.push_back(std::make_unique<ConfigToolGroup>(project_interactor));
    m_tool_groups.push_back(std::make_unique<ObjectConfigToolGroup>(project_interactor));
    m_tool_groups.push_back(std::make_unique<PaintingToolGroup>(project_interactor));
    m_tool_groups.push_back(std::make_unique<HeightRangeToolGroup>(project_interactor));
    m_tool_groups.push_back(std::make_unique<SlicingToolGroup>(project_interactor));
    m_tool_groups.push_back(std::make_unique<GCodePreviewToolGroup>(project_interactor));
    m_tool_groups.push_back(
        std::make_unique<ExportToolGroup>(project_interactor, dependencies.job_manager)
    );
    m_tool_groups.push_back(
        std::make_unique<ViewToolGroup>(ViewToolDependencies{
            .project_interactor   = project_interactor,
            .navigator            = dependencies.navigator,
            .shown_view_type      = shown_view_type,
            .plater_view_control  = dependencies.plater_view_control,
            .preview_view_control = dependencies.preview_view_control,
            .render_frame         = dependencies.render_frame,
        })
    );
    m_tool_groups.push_back(
        std::make_unique<GCodeViewToolGroup>(GCodeViewToolDependencies{
            .project_interactor = project_interactor,
            .shown_view_type    = shown_view_type,
            .gcode_view_control = dependencies.gcode_view_control,
        })
    );

    for (const std::unique_ptr<Biz::Mcp::IToolGroup>& tool_group : m_tool_groups) {
        tool_group->register_tools(m_tool_registry);
    }
}

void McpServerController::stop_server()
{
    if (!m_listening_port.has_value()) {
        return;
    }

    m_tool_executor.stop();
    m_streamable_http_transport.stop();
    m_listening_token = std::make_shared<bool>(true);
    // The operations of the tools keep running in the application, only nobody waits for them.
    m_server.abort_tool_operations("The MCP server of PrusaSlicer was stopped.");
    m_listening_port = std::nullopt;
    SPDLOG_INFO("MCP server stopped");
}

void McpServerController::apply_settings()
{
    const bool is_enabled      = m_app_config_interactor.get<bool>("mcp_server_enabled");
    const bool is_key_required = m_app_config_interactor.get<bool>("mcp_server_require_key");
    const std::uint16_t port =
        static_cast<std::uint16_t>(m_app_config_interactor.get<int>("mcp_server_port"));
    // A restart would break the requests of the connected clients, so it is done only when needed.
    if (is_enabled && m_listening_port == port && (!is_key_required || m_key_store.is_available()))
    {
        const bool stops_requiring_key =
            m_status_model.status().is_key_required && !is_key_required;
        pass_key_to_transport(is_key_required);
        publish_status(McpServerState::Running, McpServerFailure::None, port);
        if (stops_requiring_key) {
            m_status_notification.show_running_without_key();
        }

        return;
    }

    stop_server();
    if (!is_enabled) {
        publish_status(McpServerState::Off, McpServerFailure::None, port);
        return;
    }

    // Loaded at every start, so that a store that works again or a key saved by another
    // PrusaSlicer window is used.
    if (is_key_required && !m_key_store.load_or_create()) {
        publish_status(McpServerState::Failed, McpServerFailure::KeyUnavailable, port);
        SPDLOG_ERROR("MCP server did not start, because its API key could not be loaded or saved.");
        return;
    }

    pass_key_to_transport(is_key_required);
    m_tool_executor.resume();
    const tl::expected<void, Biz::Mcp::StreamableHttpTransportStartError> start_result =
        m_streamable_http_transport.start(port);
    if (start_result.has_value()) {
        m_listening_port = port;
        publish_status(McpServerState::Running, McpServerFailure::None, port);
        SPDLOG_INFO(
            "MCP server listens on {}",
            Biz::Mcp::StreamableHttpTransport::endpoint_url(port)
        );
        if (!is_key_required) {
            m_status_notification.show_running_without_key();
        }
    } else {
        publish_status(
            McpServerState::Failed,
            to_server_failure(start_result.error().failure),
            port
        );
        SPDLOG_ERROR("MCP server did not start. {}", start_result.error().message);
    }
}

void McpServerController::pass_key_to_transport(const bool is_key_required)
{
    m_streamable_http_transport.set_required_key(
        is_key_required ? std::optional<std::string>(m_key_store.key()) : std::nullopt
    );
}

void McpServerController::publish_status(
    const McpServerState state,
    const McpServerFailure failure,
    const std::uint16_t port
)
{
    m_status_model.set_status(
        McpServerStatus{
            .state           = state,
            .failure         = failure,
            .port            = port,
            .url             = Biz::Mcp::StreamableHttpTransport::endpoint_url(port),
            .is_key_required = m_app_config_interactor.get<bool>("mcp_server_require_key"),
            .key             = m_key_store.key(),
        }
    );
}

} // namespace Slic3r::App::Mcp
