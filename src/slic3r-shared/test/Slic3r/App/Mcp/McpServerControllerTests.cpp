#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/Mcp/McpServerController.hpp"
#include "Slic3r/App/Mcp/McpServerKeyStore.hpp"
#include "Slic3r/App/Mcp/McpServerStatus.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/App/Preview/IGCodeViewControl.hpp"
#include "Slic3r/App/ProjectSaver.hpp"
#include "Slic3r/App/Scene/IViewControl.hpp"
#include "Slic3r/App/ThumbnailStore.hpp"
#include "Slic3r/Biz/Mcp/StreamableHttpTransport.hpp"
#include "Slic3r/Biz/Platform/IRenderRequestHandler.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/TestUtils/MemorySecretStore.hpp"

using Slic3r::App::Mcp::McpServerController;
using Slic3r::App::Mcp::McpServerDependencies;
using Slic3r::App::Mcp::McpServerFailure;
using Slic3r::App::Mcp::McpServerKeyStore;
using Slic3r::App::Mcp::McpServerState;
using Slic3r::App::Mcp::McpServerStatus;
using Slic3r::App::PopNotification::PopNotificationData;
using Slic3r::App::PopNotification::PopNotificationLayoutHeaderTextButtons;
using Slic3r::App::PopNotification::PopNotificationLevel;
using Slic3r::App::PopNotification::PopNotificationObservableList;
using Slic3r::App::PopNotification::PopNotificationType;
using Slic3r::Biz::Mcp::StreamableHttpTransport;

namespace asio  = boost::asio;
namespace beast = boost::beast;
namespace http  = beast::http;
using tcp       = asio::ip::tcp;

namespace {

/**
 * @brief A view without a scene. No tool runs in these tests, so nothing asks it for a camera
 * or an image.
 */
struct EmptyViewControl final : Slic3r::App::Scene::IViewControl
{
    std::optional<Slic3r::App::Scene::ViewCamera> view_camera() override
    {
        return std::nullopt;
    }

    tl::expected<Slic3r::Domain::Image, std::string> render_view_image(int) override
    {
        return tl::unexpected(std::string("The view shows nothing yet."));
    }
};

/**
 * @brief A preview without toolpaths. No tool runs in these tests, so nothing changes it.
 */
struct EmptyGCodeViewControl final : Slic3r::App::Preview::IGCodeViewControl
{
    Slic3r::App::Preview::GCodeViewState gcode_view_state() const override
    {
        return {};
    }

    bool show_gcode_layers(std::size_t, std::size_t) override
    {
        return false;
    }

    bool show_gcode_move_steps(std::size_t, std::size_t) override
    {
        return false;
    }

    std::optional<std::size_t> find_gcode_move_step(std::uint32_t) const override
    {
        return std::nullopt;
    }

    bool set_gcode_view_type(Slic3r::App::libvgcode::ViewType) override
    {
        return false;
    }

    bool set_gcode_option_shown(Slic3r::Biz::libpgcode::OptionType, bool) override
    {
        return false;
    }

    bool set_gcode_role_shown(Slic3r::Domain::GCodeExtrusionRole, bool) override
    {
        return false;
    }

    bool set_shells_shown(bool) override
    {
        return false;
    }
};

/**
 * @brief Listens on a free port of the loopback address, as another program would.
 */
struct PortHolder
{
    std::uint16_t port() const
    {
        return acceptor.local_endpoint().port();
    }

    asio::io_context io_context;
    /// Without the reuse of the address, so that the port is held on every system.
    tcp::acceptor acceptor{io_context, tcp::endpoint{asio::ip::address_v4::loopback(), 0}, false};
};

std::uint16_t find_free_port()
{
    return PortHolder{}.port();
}

bool accepts_connections(const std::uint16_t port)
{
    asio::io_context io_context;
    tcp::socket socket{io_context};
    boost::system::error_code error;
    socket.connect(tcp::endpoint{asio::ip::address_v4::loopback(), port}, error);
    return !error;
}

/**
 * @brief Lets the notification center outlive the project interactor, which it listens to.
 */
struct NotificationCenterHolder
{
    std::optional<Slic3r::App::PopNotification::PopNotificationCenter> pop_notification_center;
};

/**
 * @brief An application without a window, whose MCP server is switched off.
 */
struct McpServerControllerFixture :
    NotificationCenterHolder,
    Slic3r::App::Mcp::Test::ToolGroupFixture
{
    McpServerControllerFixture()
    {
        // The notifications ask for a render, and an earlier test may have left its handler there.
        Slic3r::Biz::Platform::PlatformServices::instance().set_render_request_handler(
            &render_request_handler
        );
        pop_notification_center.emplace(project_interactor);
        app_config.bind(app_config_interactor);
        app_config_interactor.set("mcp_server_port", static_cast<int>(port));
    }

    ~McpServerControllerFixture()
    {
        Slic3r::Biz::Platform::PlatformServices::instance().set_render_request_handler(nullptr);
    }

    void create_controller()
    {
        Slic3r::Biz::Platform::JobManager::JobManager& job_manager =
            Slic3r::Biz::Platform::PlatformServices::instance().job_manager();
        controller.emplace(
            McpServerDependencies{
                .app_config_interactor   = app_config_interactor,
                .main_thread_dispatcher  = dispatcher,
                .render_request_handler  = render_request_handler,
                .job_manager             = job_manager,
                .secret_store            = secret_store,
                .navigator               = navigator,
                .project_saver           = project_saver,
                .project_interactor      = project_interactor,
                .render_frame            = []() { return false; },
                .plater_view_control     = view_control,
                .preview_view_control    = view_control,
                .gcode_view_control      = gcode_view_control,
                .status_model            = status_model,
                .pop_notification_center = *pop_notification_center,
            }
        );
    }

    /**
     * @brief Returns the API key in the secret store, or an empty text when there is none.
     */
    std::string stored_key() const
    {
        const auto record_iterator =
            secret_store.secrets.find(std::string(McpServerKeyStore::secret_store_service));
        if (record_iterator == secret_store.secrets.end()) {
            return {};
        }

        return record_iterator->second.second;
    }

    /**
     * @brief Makes the state that the controller publishes while the stored key is required.
     */
    McpServerStatus make_status(
        const McpServerState state,
        const McpServerFailure failure,
        const std::uint16_t status_port
    ) const
    {
        return McpServerStatus{
            .state           = state,
            .failure         = failure,
            .port            = status_port,
            .url             = StreamableHttpTransport::endpoint_url(status_port),
            .is_key_required = true,
            .key             = stored_key(),
        };
    }

    /**
     * @brief Sends a ping to the server and returns the HTTP status of the answer.
     *
     * @param key The API key to send as a Bearer token, or an empty text to send none.
     */
    http::status send_ping(const std::string& key) const
    {
        asio::io_context io_context;
        beast::tcp_stream stream{io_context};
        stream.connect(tcp::endpoint{asio::ip::address_v4::loopback(), port});

        http::request<http::string_body> request{http::verb::post, "/mcp", 11};
        request.set(http::field::host, "127.0.0.1");
        request.set(http::field::content_type, "application/json");
        if (!key.empty()) {
            request.set(http::field::authorization, "Bearer " + key);
        }

        request.body() = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";
        request.prepare_payload();
        http::write(stream, request);

        beast::flat_buffer buffer;
        http::response<http::string_body> response;
        http::read(stream, buffer, response);
        return response.result();
    }

    const PopNotificationData* find_server_notification()
    {
        PopNotificationObservableList& notifications = pop_notification_center->observable_list();
        for (std::size_t index = 0; index < notifications.size(); ++index) {
            if (notifications.at(index).type == PopNotificationType::McpServerProblem) {
                return &notifications.at(index);
            }
        }

        return nullptr;
    }

    Slic3r::App::AppConfig app_config;
    Slic3r::App::AppConfigInteractor app_config_interactor;
    Slic3r::Biz::Platform::NullRenderRequestHandler render_request_handler;
    /// It has no render modules, as in an application that did not finish its start.
    Slic3r::App::Navigator navigator;
    Slic3r::App::ThumbnailStore thumbnail_store{project_interactor};
    Slic3r::App::ProjectSaver project_saver{project_interactor, thumbnail_store};
    EmptyViewControl view_control;
    EmptyGCodeViewControl gcode_view_control;
    Slic3r::App::Mcp::McpServerStatusModel status_model;
    Tests::MemorySecretStore secret_store;
    std::uint16_t port{find_free_port()};
    /// Last, so that it is destroyed before everything that it works with.
    std::optional<McpServerController> controller;
};

} // namespace

TEST_CASE_METHOD(
    McpServerControllerFixture,
    "MCP server controller runs the server while it is switched on",
    "[Mcp]"
)
{
    create_controller();

    app_config_interactor.set("mcp_server_enabled", true);
    CHECK(
        status_model.status() == make_status(McpServerState::Running, McpServerFailure::None, port)
    );
    CHECK(accepts_connections(port));
    CHECK(find_server_notification() == nullptr);

    app_config_interactor.set("mcp_server_enabled", false);
    CHECK(status_model.status() == make_status(McpServerState::Off, McpServerFailure::None, port));
}

TEST_CASE_METHOD(
    McpServerControllerFixture,
    "MCP server controller moves the server to another port",
    "[Mcp]"
)
{
    app_config_interactor.set("mcp_server_enabled", true);
    create_controller();
    REQUIRE(status_model.status().state == McpServerState::Running);

    const std::uint16_t other_port = find_free_port();
    app_config_interactor.set("mcp_server_port", static_cast<int>(other_port));

    CHECK(
        status_model.status()
        == make_status(McpServerState::Running, McpServerFailure::None, other_port)
    );
    CHECK(accepts_connections(other_port));
}

TEST_CASE_METHOD(
    McpServerControllerFixture,
    "MCP server controller tells that another program uses the port",
    "[Mcp]"
)
{
    std::optional<PortHolder> port_holder;
    port_holder.emplace();
    const std::uint16_t held_port = port_holder->port();
    app_config_interactor.set("mcp_server_port", static_cast<int>(held_port));
    app_config_interactor.set("mcp_server_enabled", true);
    create_controller();

    CHECK(
        status_model.status()
        == make_status(McpServerState::Failed, McpServerFailure::PortInUse, held_port)
    );
    const PopNotificationData* notification = find_server_notification();
    REQUIRE(notification != nullptr);
    CHECK(notification->level == PopNotificationLevel::Warning);
    const PopNotificationLayoutHeaderTextButtons& layout =
        std::get<PopNotificationLayoutHeaderTextButtons>(notification->layout);
    CHECK(layout.header == "MCP server is not running");
    CHECK(layout.text.find(std::to_string(held_port)) != std::string::npos);
    CHECK(layout.buttons.size() == 1);

    // When the port gets free, the server waits until the user switches it off and on, also when
    // the user asks for a new API key.
    port_holder.reset();
    CHECK(status_model.status().state == McpServerState::Failed);
    status_model.request_new_key();
    CHECK(
        status_model.status()
        == make_status(McpServerState::Failed, McpServerFailure::PortInUse, held_port)
    );

    app_config_interactor.set("mcp_server_enabled", false);
    CHECK(status_model.status().state == McpServerState::Off);
    CHECK(find_server_notification() == nullptr);

    app_config_interactor.set("mcp_server_enabled", true);
    CHECK(
        status_model.status()
        == make_status(McpServerState::Running, McpServerFailure::None, held_port)
    );
}

TEST_CASE_METHOD(
    McpServerControllerFixture,
    "MCP server controller tells that the server stopped unexpectedly",
    "[Mcp]"
)
{
    app_config_interactor.set("mcp_server_enabled", true);
    create_controller();
    REQUIRE(status_model.status().state == McpServerState::Running);

    // As the I/O thread of the transport reports an error of its acceptor.
    controller->on_streamable_http_transport_stopped("Test error.");

    SECTION("the report changes the state on the main thread")
    {
        CHECK(status_model.status().state == McpServerState::Running);
        dispatcher.dispatch_enqueued();

        CHECK(
            status_model.status()
            == make_status(McpServerState::Failed, McpServerFailure::StoppedUnexpectedly, port)
        );
        const PopNotificationData* notification = find_server_notification();
        REQUIRE(notification != nullptr);
        CHECK(
            std::get<PopNotificationLayoutHeaderTextButtons>(notification->layout).header
            == "MCP server stopped"
        );

        app_config_interactor.set("mcp_server_enabled", false);
        app_config_interactor.set("mcp_server_enabled", true);
        CHECK(
            status_model.status()
            == make_status(McpServerState::Running, McpServerFailure::None, port)
        );
    }

    SECTION("a report of a server that started again in the meantime is ignored")
    {
        const std::uint16_t other_port = find_free_port();
        app_config_interactor.set("mcp_server_port", static_cast<int>(other_port));
        dispatcher.dispatch_enqueued();

        CHECK(
            status_model.status()
            == make_status(McpServerState::Running, McpServerFailure::None, other_port)
        );
        CHECK(accepts_connections(other_port));
    }

    SECTION("a report that arrives after the controller is gone is ignored")
    {
        controller.reset();
        dispatcher.dispatch_enqueued();

        CHECK(status_model.status().state == McpServerState::Running);
    }
}

TEST_CASE_METHOD(
    McpServerControllerFixture,
    "MCP server controller requires the API key from the secret store and replaces it on request",
    "[Mcp]"
)
{
    create_controller();
    CHECK(stored_key().empty());
    CHECK(status_model.status() == make_status(McpServerState::Off, McpServerFailure::None, port));

    app_config_interactor.set("mcp_server_enabled", true);
    const std::string first_key = stored_key();
    REQUIRE(!first_key.empty());
    REQUIRE(
        status_model.status() == make_status(McpServerState::Running, McpServerFailure::None, port)
    );
    CHECK(send_ping(first_key) == http::status::ok);
    CHECK(send_ping({}) == http::status::unauthorized);

    status_model.request_new_key();
    const std::string second_key = stored_key();
    CHECK(second_key != first_key);
    CHECK(
        status_model.status() == make_status(McpServerState::Running, McpServerFailure::None, port)
    );
    CHECK(send_ping(first_key) == http::status::unauthorized);
    CHECK(send_ping(second_key) == http::status::ok);

    secret_store.fail_saving = true;
    status_model.request_new_key();
    CHECK(status_model.status().is_new_key_not_saved);
    CHECK(status_model.status().key == second_key);
    CHECK(send_ping(second_key) == http::status::ok);
}

TEST_CASE_METHOD(
    McpServerControllerFixture,
    "MCP server controller does not start while the API key is not available",
    "[Mcp]"
)
{
    secret_store.fail_loading = true;
    secret_store.fail_saving  = true;
    app_config_interactor.set("mcp_server_enabled", true);
    create_controller();

    CHECK(
        status_model.status()
        == make_status(McpServerState::Failed, McpServerFailure::KeyUnavailable, port)
    );
    CHECK(status_model.status().key.empty());
    CHECK(!accepts_connections(port));
    CHECK(find_server_notification() != nullptr);

    secret_store.fail_loading = false;
    secret_store.fail_saving  = false;
    status_model.request_key_retry();
    CHECK(
        status_model.status() == make_status(McpServerState::Running, McpServerFailure::None, port)
    );
    CHECK(find_server_notification() == nullptr);
}

TEST_CASE_METHOD(
    McpServerControllerFixture,
    "MCP server controller runs without the API key only when the key is not required",
    "[Mcp]"
)
{
    app_config_interactor.set("mcp_server_require_key", false);
    app_config_interactor.set("mcp_server_enabled", true);
    create_controller();

    CHECK(status_model.status().state == McpServerState::Running);
    CHECK(!status_model.status().is_key_required);
    CHECK(stored_key().empty());
    CHECK(send_ping({}) == http::status::ok);
    const PopNotificationData* notification = find_server_notification();
    REQUIRE(notification != nullptr);
    CHECK(
        std::get<PopNotificationLayoutHeaderTextButtons>(notification->layout).header
        == "MCP server runs without an API key"
    );

    app_config_interactor.set("mcp_server_require_key", true);
    CHECK(
        status_model.status() == make_status(McpServerState::Running, McpServerFailure::None, port)
    );
    CHECK(send_ping({}) == http::status::unauthorized);
    CHECK(send_ping(stored_key()) == http::status::ok);
    CHECK(find_server_notification() == nullptr);

    app_config_interactor.set("mcp_server_require_key", false);
    notification = find_server_notification();
    REQUIRE(notification != nullptr);
    CHECK(
        std::get<PopNotificationLayoutHeaderTextButtons>(notification->layout).header
        == "MCP server runs without an API key"
    );
}
