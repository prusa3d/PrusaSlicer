#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/IModifyingToolPolicy.hpp"
#include "Slic3r/App/Mcp/MainThreadToolExecutor.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"

using Slic3r::App::Mcp::IModifyingToolPolicy;
using Slic3r::App::Mcp::MainThreadToolExecutor;
using Slic3r::App::Platform::StdMainThreadDispatcher;
using Slic3r::Biz::Mcp::CallToolResult;
using Slic3r::Biz::Mcp::ProtocolEra;
using Slic3r::Biz::Mcp::TextContent;
using Slic3r::Biz::Mcp::Tool;
using Slic3r::Biz::Mcp::ToolOperation;

namespace {

struct RecordingResponseSink final : Slic3r::Biz::Mcp::IResponseSink
{
    void send_notification(std::string) override {}

    void send_response(Slic3r::Biz::Mcp::Response) override
    {
        has_response = true;
    }

    void close_without_response() override
    {
        is_closed_without_response = true;
    }

    bool has_response{false};
    bool is_closed_without_response{false};
};

struct RecordingModifyingToolPolicy final : IModifyingToolPolicy
{
    std::optional<std::string> find_reason_to_refuse() const override
    {
        return reason_to_refuse;
    }

    void on_tool_handler_finished() override
    {
        ++finished_handler_count;
    }

    std::optional<std::string> reason_to_refuse;
    int finished_handler_count{0};
};

struct MainThreadToolExecutorFixture
{
    StdMainThreadDispatcher main_thread_dispatcher;
    RecordingModifyingToolPolicy modifying_tool_policy;
    MainThreadToolExecutor tool_executor{main_thread_dispatcher, modifying_tool_policy};

    int handler_call_count{0};
    const Tool echo_tool{
        .name        = "echo",
        .annotations = {.read_only_hint = true},
        .handler     = [this](const nlohmann::json& arguments)
        {
            ++handler_call_count;
            return CallToolResult::success(arguments);
        },
    };
    const std::shared_ptr<ToolOperation> tool_operation =
        std::make_shared<ToolOperation>(1, "echo");
};

} // namespace

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP tool handler runs when the main thread handles its queue",
    "[Mcp]"
)
{
    tool_executor
        .start_tool_operation(echo_tool, nlohmann::json{{"text", "hello"}}, tool_operation);
    CHECK(handler_call_count == 0);
    CHECK_FALSE(tool_operation->is_completed());

    main_thread_dispatcher.dispatch_enqueued();

    CHECK(handler_call_count == 1);
    CHECK(tool_operation->is_completed());
}

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP tool handler does not run after the executor was stopped",
    "[Mcp]"
)
{
    tool_executor.start_tool_operation(echo_tool, nlohmann::json::object(), tool_operation);
    tool_executor.stop();
    main_thread_dispatcher.dispatch_enqueued();

    CHECK(handler_call_count == 0);
    CHECK_FALSE(tool_operation->is_completed());
}

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP tool operation fails when the application is closing",
    "[Mcp]"
)
{
    main_thread_dispatcher.close();
    tool_executor.start_tool_operation(echo_tool, nlohmann::json::object(), tool_operation);

    CHECK(tool_operation->is_completed());
    CHECK(handler_call_count == 0);
}

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP tool that throws completes its operation with an error",
    "[Mcp]"
)
{
    const Tool throwing_tool{
        .name    = "throw",
        .handler = [](const nlohmann::json&) -> CallToolResult
        { throw std::runtime_error("broken"); },
    };
    tool_executor.start_tool_operation(throwing_tool, nlohmann::json::object(), tool_operation);
    main_thread_dispatcher.dispatch_enqueued();

    CHECK(tool_operation->is_completed());
}

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP tool operation is cancelled on the main thread",
    "[Mcp]"
)
{
    REQUIRE(tool_operation->try_start());
    bool is_cancellation_handler_called = false;
    tool_operation->set_cancellation_handler(
        [&is_cancellation_handler_called]() { is_cancellation_handler_called = true; }
    );

    tool_executor.cancel_tool_operation(tool_operation);
    CHECK_FALSE(is_cancellation_handler_called);

    main_thread_dispatcher.dispatch_enqueued();
    CHECK(is_cancellation_handler_called);
}

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP tool operation that is cancelled while its start waits for the main thread never starts",
    "[Mcp]"
)
{
    const Tool modifying_tool{
        .name    = "modify",
        .handler = [this](const nlohmann::json& arguments)
        {
            ++handler_call_count;
            return CallToolResult::success(arguments);
        },
    };
    tool_executor.start_tool_operation(modifying_tool, nlohmann::json::object(), tool_operation);

    tool_executor.cancel_tool_operation(tool_operation);
    // The cancel completes the operation at once, before the main thread gets to the start.
    REQUIRE(tool_operation->is_completed());
    main_thread_dispatcher.dispatch_enqueued();

    CHECK(handler_call_count == 0);
    CHECK(modifying_tool_policy.finished_handler_count == 0);
    const std::optional<CallToolResult> result = tool_operation->subscribe({}).result;
    REQUIRE(result.has_value());
    CHECK(result->is_error);
    CHECK(
        std::get<TextContent>(result->content.front()).text
        == "The operation was cancelled before it started."
    );
}

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP request that ends while its tool waits for the main thread never starts the tool",
    "[Mcp]"
)
{
    Slic3r::Biz::Mcp::ToolRegistry tool_registry;
    tool_registry.register_tool(
        Tool{
            .name    = "modify",
            .title   = "Modify",
            .handler = [this](const nlohmann::json& arguments)
            {
                ++handler_call_count;
                return CallToolResult::success(arguments);
            },
        }
    );
    Slic3r::Biz::Mcp::Server server{
        Slic3r::Biz::Mcp::ServerInfo{.name = "test", .title = "Test", .version = "1.0"},
        Slic3r::Biz::Mcp::ServerOptions{},
        tool_registry,
        tool_executor
    };
    const std::shared_ptr<RecordingResponseSink> response_sink =
        std::make_shared<RecordingResponseSink>();
    const Slic3r::Biz::Mcp::JsonRpcRequest modify_request{
        .id     = 1,
        .method = "tools/call",
        .params = {{"name", "modify"}},
    };

    SECTION("a client of the modern era closes the connection")
    {
        const std::shared_ptr<Slic3r::Biz::Mcp::PendingRequest> pending_request =
            server.handle_request(
                modify_request,
                Slic3r::Biz::Mcp::TransportContext{
                    .classification = {.era = ProtocolEra::Modern, .revision = "2026-07-28"},
                },
                response_sink
            );
        REQUIRE(pending_request != nullptr);
        pending_request->on_client_disconnected();
        main_thread_dispatcher.dispatch_enqueued();

        CHECK(handler_call_count == 0);
        CHECK_FALSE(response_sink->has_response);
        CHECK_FALSE(response_sink->is_closed_without_response);
    }

    SECTION("a client of the legacy era sends a cancellation")
    {
        // Held like the connection holds it, because the server keeps only a weak reference.
        const std::shared_ptr<Slic3r::Biz::Mcp::PendingRequest> pending_request =
            server.handle_request(
                modify_request,
                Slic3r::Biz::Mcp::TransportContext{},
                response_sink
            );
        REQUIRE(pending_request != nullptr);
        server.handle_notification(
            Slic3r::Biz::Mcp::JsonRpcNotification{
                .method = "notifications/cancelled",
                .params = {{"requestId", 1}},
            }
        );
        main_thread_dispatcher.dispatch_enqueued();

        CHECK(handler_call_count == 0);
        CHECK_FALSE(response_sink->has_response);
        CHECK(response_sink->is_closed_without_response);
    }
}

TEST_CASE_METHOD(
    MainThreadToolExecutorFixture,
    "MCP tool that changes the application follows the policy for such tools",
    "[Mcp]"
)
{
    const Tool modifying_tool{
        .name    = "modify",
        .handler = [this](const nlohmann::json& arguments)
        {
            ++handler_call_count;
            return CallToolResult::success(arguments);
        },
    };

    SECTION("it runs and the policy is told when nothing is against it")
    {
        tool_executor
            .start_tool_operation(modifying_tool, nlohmann::json::object(), tool_operation);
        main_thread_dispatcher.dispatch_enqueued();

        CHECK(handler_call_count == 1);
        CHECK(modifying_tool_policy.finished_handler_count == 1);
    }

    SECTION("it does not run when the policy refuses it")
    {
        modifying_tool_policy.reason_to_refuse = "A dialog is open.";
        tool_executor
            .start_tool_operation(modifying_tool, nlohmann::json::object(), tool_operation);
        main_thread_dispatcher.dispatch_enqueued();

        CHECK(handler_call_count == 0);
        CHECK(tool_operation->is_completed());
        CHECK(modifying_tool_policy.finished_handler_count == 0);
    }

    SECTION("a tool that only reads is not affected")
    {
        modifying_tool_policy.reason_to_refuse = "A dialog is open.";
        tool_executor.start_tool_operation(echo_tool, nlohmann::json::object(), tool_operation);
        main_thread_dispatcher.dispatch_enqueued();

        CHECK(handler_call_count == 1);
        CHECK(modifying_tool_policy.finished_handler_count == 0);
    }
}
