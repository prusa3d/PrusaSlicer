#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <string>
#include <string_view>
#include <utility>

#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Biz/Mcp/StreamableHttpTransport.hpp"
#include "Slic3r/Biz/Mcp/TestTools.hpp"

// These tests compare what the server sends to a client of the legacy era. The HTTP heads and the
// frames of the events are compared as bytes and the JSON messages as values. A text of a tool
// result that holds JSON is expected as that value. A change of the structure of the server must
// not change any of them.

// The expected values stay outside of the assertion macros, because older MSVC breaks a raw string
// with a backslash in a macro argument.

using namespace Slic3r::Biz::Mcp;

using Test::EqualsEventStream;
using Test::EqualsJsonMessage;
using Test::EqualsJsonResponse;
using Test::EventStreamEnd;
using Test::exchange;
using Test::make_http_message;
using Test::make_post_request;
using Test::RawHttpConnection;

namespace {

/**
 * @brief Servers with the test tools. One of them never starts a tool.
 */
struct LegacyWireFixture
{
    /**
     * @brief Sends one message that the server answers at once and returns the answer.
     */
    Response respond(Server& answering_server, const std::string_view message)
    {
        const Test::Exchange server_exchange = exchange(answering_server, message, false);
        REQUIRE(server_exchange.response_sink->response.has_value());
        return *server_exchange.response_sink->response;
    }

    void report_work_progress(const double progress, const double total, std::string message)
    {
        work_tool_operation->report_progress(
            ToolProgress{.progress = progress, .total = total, .message = std::move(message)}
        );
    }

    void finish_work(const nlohmann::json& value)
    {
        work_tool_operation->complete(CallToolResult::success(value));
    }

    void abort_operations(const std::string& reason)
    {
        server.abort_tool_operations(reason);
    }

    bool is_work_cancellation_requested() const
    {
        return work_tool_operation->is_cancellation_requested();
    }

    std::shared_ptr<ToolOperation> work_tool_operation;
    ToolRegistry tool_registry{Test::make_tool_registry(work_tool_operation)};
    Test::InlineToolExecutor tool_executor;
    Test::BusyToolExecutor busy_tool_executor;
    Server server{
        ServerInfo{.name = "test", .title = "Test", .version = "1.0"},
        ServerOptions{.instructions = "Some instructions"},
        tool_registry,
        tool_executor
    };
    Server busy_server{
        ServerInfo{.name = "test", .title = "Test", .version = "1.0"},
        ServerOptions{},
        tool_registry,
        busy_tool_executor
    };
};

// The first event of every event stream that the hold and stall tools start.
const nlohmann::json first_progress = nlohmann::json::parse(R"({
    "jsonrpc": "2.0",
    "method": "notifications/progress",
    "params": {"progress": 1.0, "progressToken": "token"}
})");

/**
 * @brief A transport with short time limits for a tool. Its keep alive interval is long, so that
 * no keep alive comment gets into an event stream that a test compares.
 */
template <typename ToolExecutorType>
struct LegacyHttpWireFixtureWith
{
    LegacyHttpWireFixtureWith()
    {
        tool_registry.register_tool(Test::make_hold_tool());
        REQUIRE(streamable_http_transport.start(port).has_value());
    }

    /**
     * @brief Sends the bytes of one request on a new connection and returns the response.
     */
    std::string exchange_http(const std::string& request) const
    {
        RawHttpConnection connection{port};
        connection.send(request);
        return connection.read_response();
    }

    std::shared_ptr<ToolOperation> work_tool_operation;
    ToolRegistry tool_registry{Test::make_tool_registry(work_tool_operation)};
    ToolExecutorType tool_executor;
    Server server{
        ServerInfo{.name = "test", .title = "Test", .version = "1.0"},
        ServerOptions{},
        tool_registry,
        tool_executor
    };
    Test::CountingTransportListener transport_listener;
    StreamableHttpTransport streamable_http_transport{
        server,
        transport_listener,
        StreamableHttpTransportSettings{
            .tool_start_timeout = std::chrono::milliseconds(50),
            .silence_limit      = std::chrono::milliseconds(150),
        }
    };
    std::uint16_t port{Test::find_free_port()};
};

using LegacyHttpWireFixture     = LegacyHttpWireFixtureWith<Test::InlineToolExecutor>;
using BusyLegacyHttpWireFixture = LegacyHttpWireFixtureWith<Test::BusyToolExecutor>;

} // namespace

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire answers initialize with the revision that the client asked for",
    "[Mcp]"
)
{
    const Response newest = respond(
        server,
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25",)"
        R"("capabilities":{},"clientInfo":{"name":"client","version":"1.0"}}})"
    );
    CHECK(newest.status == ResponseStatus::Ok);
    const nlohmann::json expected_newest_body = nlohmann::json::parse(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "capabilities": {"tools": {}},
            "instructions": "Some instructions",
            "protocolVersion": "2025-11-25",
            "serverInfo": {"name": "test", "title": "Test", "version": "1.0"}
        }
    })");
    CHECK_THAT(newest.body, EqualsJsonMessage(expected_newest_body));

    const Response older = respond(
        server,
        R"({"jsonrpc":"2.0","id":2,"method":"initialize",)"
        R"("params":{"protocolVersion":"2025-06-18"}})"
    );
    CHECK(older.status == ResponseStatus::Ok);
    const nlohmann::json expected_older_body = nlohmann::json::parse(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {
            "capabilities": {"tools": {}},
            "instructions": "Some instructions",
            "protocolVersion": "2025-06-18",
            "serverInfo": {"name": "test", "title": "Test", "version": "1.0"}
        }
    })");
    CHECK_THAT(older.body, EqualsJsonMessage(expected_older_body));
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire answers initialize with the newest revision for any other revision",
    "[Mcp]"
)
{
    const nlohmann::json expected_body = nlohmann::json::parse(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "capabilities": {"tools": {}},
            "instructions": "Some instructions",
            "protocolVersion": "2025-11-25",
            "serverInfo": {"name": "test", "title": "Test", "version": "1.0"}
        }
    })");

    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":1,"method":"initialize",)"
            R"("params":{"protocolVersion":"1999-01-01"}})"
        )
            .body,
        EqualsJsonMessage(expected_body)
    );
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":1,"method":"initialize",)"
            R"("params":{"protocolVersion":"2026-07-28"}})"
        )
            .body,
        EqualsJsonMessage(expected_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire lists the tools by name with all their hints",
    "[Mcp]"
)
{
    const Response response = respond(server, R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})");
    CHECK(response.status == ResponseStatus::Ok);
    const nlohmann::json expected_body = nlohmann::json::parse(
        R"({"id":1,"jsonrpc":"2.0","result":{"tools":[)"
        R"({"annotations":{"destructiveHint":false,"idempotentHint":true,)"
        R"("openWorldHint":false,"readOnlyHint":false},)"
        R"("description":"Asks a running operation to stop, for example slicing. )"
        R"(The operation ends shortly after and its result says that it was cancelled.",)"
        R"("inputSchema":{"additionalProperties":false,"properties":{"operation_id":)"
        R"({"description":"Id of the operation, as returned by the tool that started it.",)"
        R"("minimum":1.0,"type":"integer"}},"required":["operation_id"],"type":"object"},)"
        R"("name":"cancel_operation","title":"Cancel operation"},)"
        R"({"annotations":{"destructiveHint":false,"idempotentHint":false,)"
        R"("openWorldHint":false,"readOnlyHint":false},)"
        R"("description":"Reports progress and finishes.",)"
        R"("inputSchema":{"additionalProperties":false,"type":"object"},)"
        R"("name":"count","title":"Count"},)"
        R"({"annotations":{"destructiveHint":false,"idempotentHint":true,)"
        R"("openWorldHint":false,"readOnlyHint":true},)"
        R"("description":"Returns the given text.",)"
        R"("inputSchema":{"additionalProperties":false,"properties":{"text":)"
        R"({"description":"Text to return.","type":"string"}},"required":["text"],)"
        R"("type":"object"},"name":"echo","title":"Echo"},)"
        R"({"annotations":{"destructiveHint":true,"idempotentHint":false,)"
        R"("openWorldHint":false,"readOnlyHint":false},)"
        R"("description":"Always fails.",)"
        R"("inputSchema":{"additionalProperties":false,"type":"object"},)"
        R"("name":"fail","title":"Fail"},)"
        R"({"annotations":{"destructiveHint":false,"idempotentHint":true,)"
        R"("openWorldHint":false,"readOnlyHint":true},)"
        R"("description":"Waits for an operation that a previous tool call left running )"
        R"(and returns its result. Use it when a tool answered with the status running )"
        R"(and an operation_id. It answers with the status running again when the )"
        R"(operation needs more time. The result of a finished operation is kept for )"
        R"(10 minutes, and only for the 16 operations that finished last.",)"
        R"("inputSchema":{"additionalProperties":false,"properties":{"operation_id":)"
        R"({"description":"Id of the operation, as returned by the tool that started it.",)"
        R"("minimum":1.0,"type":"integer"}},"required":["operation_id"],"type":"object"},)"
        R"("name":"get_operation_status","title":"Get operation status"},)"
        R"({"annotations":{"destructiveHint":false,"idempotentHint":true,)"
        R"("openWorldHint":false,"readOnlyHint":true},)"
        R"("description":"Returns the given bytes as an image.",)"
        R"("inputSchema":{"additionalProperties":false,"properties":{"bytes":)"
        R"({"description":"Bytes of the image.","type":"string"}},"required":["bytes"],)"
        R"("type":"object"},"name":"picture","title":"Picture"},)"
        R"({"annotations":{"destructiveHint":false,"idempotentHint":false,)"
        R"("openWorldHint":false,"readOnlyHint":false},)"
        R"("description":"Reports progress and never finishes.",)"
        R"("inputSchema":{"additionalProperties":false,"type":"object"},)"
        R"("name":"stall","title":"Stall"},)"
        R"({"annotations":{"destructiveHint":false,"idempotentHint":false,)"
        R"("openWorldHint":false,"readOnlyHint":false},)"
        R"("description":"Works until the test finishes it.",)"
        R"("inputSchema":{"additionalProperties":false,"type":"object"},)"
        R"("name":"work","title":"Work"}]}})"
    );
    CHECK_THAT(response.body, EqualsJsonMessage(expected_body));
}

TEST_CASE_METHOD(LegacyWireFixture, "MCP legacy wire returns the result of a tool", "[Mcp]")
{
    const Response success = respond(
        server,
        R"({"jsonrpc":"2.0","id":2,"method":"tools/call",)"
        R"("params":{"name":"echo","arguments":{"text":"hello"}}})"
    );
    CHECK(success.status == ResponseStatus::Ok);
    const nlohmann::json expected_success_body = nlohmann::json::parse(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"text": "hello"}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(success.body, EqualsJsonMessage(expected_success_body));

    const Response failure = respond(
        server,
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"fail"}})"
    );
    CHECK(failure.status == ResponseStatus::Ok);
    const nlohmann::json expected_failure_body = nlohmann::json::parse(R"({
        "id": 3,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": "It failed.", "type": "text"}], "isError": true}
    })");
    CHECK_THAT(failure.body, EqualsJsonMessage(expected_failure_body));

    const Response image = respond(
        server,
        R"({"jsonrpc":"2.0","id":4,"method":"tools/call",)"
        R"("params":{"name":"picture","arguments":{"bytes":"foobar"}}})"
    );
    CHECK(image.status == ResponseStatus::Ok);
    const nlohmann::json expected_image_body = nlohmann::json::parse(R"({
        "id": 4,
        "jsonrpc": "2.0",
        "result": {
            "content": [
                {"text": {"width": 1}, "type": "text"},
                {"data": "Zm9vYmFy", "mimeType": "image/png", "type": "image"}
            ],
            "isError": false
        }
    })");
    CHECK_THAT(image.body, EqualsJsonMessage(expected_image_body));
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire reports wrong arguments in the result of a tool",
    "[Mcp]"
)
{
    const nlohmann::json expected_body = nlohmann::json::parse(R"({
        "id": 5,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": "Missing required argument 'text'.", "type": "text"}],
            "isError": true
        }
    })");
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"echo"}})"
        )
            .body,
        EqualsJsonMessage(expected_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire refuses a wrong tool request as a protocol error",
    "[Mcp]"
)
{
    const Response unknown_tool = respond(
        server,
        R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"unknown"}})"
    );
    CHECK(unknown_tool.status == ResponseStatus::Ok);
    const nlohmann::json expected_unknown_tool_body = nlohmann::json::parse(R"({
        "error": {"code": -32602, "message": "Unknown tool: unknown"},
        "id": 6,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(unknown_tool.body, EqualsJsonMessage(expected_unknown_tool_body));

    const nlohmann::json expected_arguments_body = nlohmann::json::parse(R"({
        "error": {"code": -32602, "message": "Tool arguments must be an object"},
        "id": 6,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":6,"method":"tools/call",)"
            R"("params":{"name":"echo","arguments":[1]}})"
        )
            .body,
        EqualsJsonMessage(expected_arguments_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire accepts notifications without a response body",
    "[Mcp]"
)
{
    for (const std::string_view notification :
         {R"({"jsonrpc":"2.0","method":"notifications/initialized"})",
          R"({"jsonrpc":"2.0","method":"notifications/unknown","params":{}})",
          R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":[1]})",
          R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":9}})"})
    {
        const Response response = respond(server, notification);
        CHECK(response.status == ResponseStatus::Accepted);
        CHECK(response.body.empty());
    }
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire refuses messages that are not valid requests",
    "[Mcp]"
)
{
    const nlohmann::json parse_error        = nlohmann::json::parse(R"({
        "error": {"code": -32700, "message": "Parse error"},
        "id": null,
        "jsonrpc": "2.0"
    })");
    const nlohmann::json invalid_request    = nlohmann::json::parse(R"({
        "error": {"code": -32600, "message": "Invalid request"},
        "id": null,
        "jsonrpc": "2.0"
    })");
    const nlohmann::json invalid_request_id = nlohmann::json::parse(R"({
        "error": {"code": -32600, "message": "Invalid request id"},
        "id": null,
        "jsonrpc": "2.0"
    })");

    for (const std::string_view message : {"{not json", "", R"({"jsonrpc":"2.0","id":1)"}) {
        const Response response = respond(server, message);
        CHECK(response.status == ResponseStatus::BadRequest);
        CHECK_THAT(response.body, EqualsJsonMessage(parse_error));
    }

    for (const std::string_view message :
         {R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])",
          R"(5)",
          R"({"id":1,"method":"ping"})",
          R"({"jsonrpc":"1.0","id":1,"method":"ping"})",
          R"({"jsonrpc":"2.0","id":1})",
          R"({"jsonrpc":"2.0","id":1,"method":5})",
          R"({"jsonrpc":"2.0"})"})
    {
        const Response response = respond(server, message);
        CHECK(response.status == ResponseStatus::BadRequest);
        CHECK_THAT(response.body, EqualsJsonMessage(invalid_request));
    }

    for (const std::string_view message :
         {R"({"jsonrpc":"2.0","id":null,"method":"ping"})",
          R"({"jsonrpc":"2.0","id":1.5,"method":"ping"})",
          R"({"jsonrpc":"2.0","id":{},"method":"ping"})",
          R"({"jsonrpc":"2.0","id":null,"method":"ping","params":[1]})"})
    {
        const Response response = respond(server, message);
        CHECK(response.status == ResponseStatus::BadRequest);
        CHECK_THAT(response.body, EqualsJsonMessage(invalid_request_id));
    }
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire refuses params that are not an object before an unknown method",
    "[Mcp]"
)
{
    const Response unknown_method_not_object =
        respond(server, R"({"jsonrpc":"2.0","id":"b","method":"resources/list","params":"x"})");
    CHECK(unknown_method_not_object.status == ResponseStatus::Ok);
    const nlohmann::json expected_not_object_body = nlohmann::json::parse(R"({
        "error": {"code": -32602, "message": "Params must be an object"},
        "id": "b",
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(unknown_method_not_object.body, EqualsJsonMessage(expected_not_object_body));

    const Response unknown_method =
        respond(server, R"({"jsonrpc":"2.0","id":3,"method":"resources/list"})");
    CHECK(unknown_method.status == ResponseStatus::Ok);
    const nlohmann::json expected_unknown_method_body = nlohmann::json::parse(R"({
        "error": {"code": -32601, "message": "Method not found: resources/list"},
        "id": 3,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(unknown_method.body, EqualsJsonMessage(expected_unknown_method_body));
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire streams progress and tells that an operation still runs",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call",)"
        R"("params":{"name":"work","_meta":{"progressToken":"token"}}})",
        true
    );
    REQUIRE(work.pending_request != nullptr);
    CHECK_FALSE(work.response_sink->response.has_value());

    report_work_progress(40.0, 100.0, "Slicing");
    const nlohmann::json expected_progress = nlohmann::json::parse(R"({
        "jsonrpc": "2.0",
        "method": "notifications/progress",
        "params": {"message": "Slicing", "progress": 40.0, "progressToken": "token", "total": 100.0}
    })");
    REQUIRE(work.response_sink->notification_messages.size() == 1);
    CHECK_THAT(
        work.response_sink->notification_messages.front(),
        EqualsJsonMessage(expected_progress)
    );

    work.pending_request->answer_still_running();
    REQUIRE(work.response_sink->response.has_value());
    CHECK(work.response_sink->response->status == ResponseStatus::Ok);
    const nlohmann::json expected_running_body = nlohmann::json::parse(R"({
        "id": 7,
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {
                    "message": "Slicing",
                    "operation_id": 1,
                    "progress": 40.0,
                    "status": "running",
                    "tool": "work",
                    "total": 100.0
                },
                "type": "text"
            }],
            "isError": false
        }
    })");
    CHECK_THAT(work.response_sink->response->body, EqualsJsonMessage(expected_running_body));

    const Test::Exchange status = exchange(
        server,
        R"({"jsonrpc":"2.0","id":8,"method":"tools/call",)"
        R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})",
        false
    );
    REQUIRE(status.pending_request != nullptr);
    CHECK_FALSE(status.response_sink->response.has_value());

    finish_work({{"layers", 120}});
    REQUIRE(status.response_sink->response.has_value());
    CHECK(status.response_sink->response->status == ResponseStatus::Ok);
    const nlohmann::json expected_status_body = nlohmann::json::parse(R"({
        "id": 8,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"layers": 120}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(status.response_sink->response->body, EqualsJsonMessage(expected_status_body));

    const nlohmann::json expected_repeated_status_body = nlohmann::json::parse(R"({
        "id": 9,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"layers": 120}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":9,"method":"tools/call",)"
            R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})"
        )
            .body,
        EqualsJsonMessage(expected_repeated_status_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire sends progress only to a client that asked for it and can get it",
    "[Mcp]"
)
{
    const Test::Exchange without_event_stream = exchange(
        server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call",)"
        R"("params":{"name":"work","_meta":{"progressToken":"token"}}})",
        false
    );
    report_work_progress(1.0, 2.0, "");
    CHECK(without_event_stream.response_sink->notification_messages.empty());

    const Test::Exchange without_token = exchange(
        server,
        R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"work"}})",
        true
    );
    report_work_progress(1.0, 2.0, "");
    CHECK(without_token.response_sink->notification_messages.empty());

    const Test::Exchange with_number_token = exchange(
        server,
        R"({"jsonrpc":"2.0","id":9,"method":"tools/call",)"
        R"("params":{"name":"work","_meta":{"progressToken":5}}})",
        true
    );
    report_work_progress(1.0, 2.0, "");
    const nlohmann::json expected_progress = nlohmann::json::parse(R"({
        "jsonrpc": "2.0",
        "method": "notifications/progress",
        "params": {"progress": 1.0, "progressToken": 5, "total": 2.0}
    })");
    REQUIRE(with_number_token.response_sink->notification_messages.size() == 1);
    CHECK_THAT(
        with_number_token.response_sink->notification_messages.front(),
        EqualsJsonMessage(expected_progress)
    );
}

TEST_CASE_METHOD(LegacyWireFixture, "MCP legacy wire reports unknown operations", "[Mcp]")
{
    const nlohmann::json expected_body = nlohmann::json::parse(
        R"({"id":4,"jsonrpc":"2.0","result":{"content":[{"text":"Unknown operation id. )"
        R"(The result of a finished operation is kept only for a limited time.",)"
        R"("type":"text"}],"isError":true}})"
    );
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":4,"method":"tools/call",)"
            R"("params":{"name":"get_operation_status","arguments":{"operation_id":999}}})"
        )
            .body,
        EqualsJsonMessage(expected_body)
    );
}

TEST_CASE_METHOD(LegacyWireFixture, "MCP legacy wire cancels an operation by its tool", "[Mcp]")
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"work"}})",
        false
    );

    const Response cancelled = respond(
        server,
        R"({"jsonrpc":"2.0","id":8,"method":"tools/call",)"
        R"("params":{"name":"cancel_operation","arguments":{"operation_id":1}}})"
    );
    CHECK(cancelled.status == ResponseStatus::Ok);
    const nlohmann::json expected_cancelled_body = nlohmann::json::parse(R"({
        "id": 8,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"status": "cancellation_requested"}, "type": "text"}],
            "isError": false
        }
    })");
    CHECK_THAT(cancelled.body, EqualsJsonMessage(expected_cancelled_body));
    CHECK_FALSE(work.response_sink->response.has_value());

    finish_work({{"cancelled", true}});
    const nlohmann::json expected_not_running_body = nlohmann::json::parse(R"({
        "id": 9,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": "There is no running operation with this id.", "type": "text"}],
            "isError": true
        }
    })");
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":9,"method":"tools/call",)"
            R"("params":{"name":"cancel_operation","arguments":{"operation_id":1}}})"
        )
            .body,
        EqualsJsonMessage(expected_not_running_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire ends a request that the client cancelled without a response",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":"abc","method":"tools/call","params":{"name":"work"}})",
        true
    );

    const Response response = respond(
        server,
        R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":"abc"}})"
    );
    CHECK(response.status == ResponseStatus::Accepted);
    CHECK(response.body.empty());
    CHECK(work.response_sink->is_closed_without_response);
    CHECK_FALSE(work.response_sink->response.has_value());
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire ignores a cancellation whose id names two requests",
    "[Mcp]"
)
{
    const std::string work_call =
        R"({"jsonrpc":"2.0","id":"abc","method":"tools/call","params":{"name":"work"}})";
    const Test::Exchange first_work = exchange(server, work_call, true);
    const std::shared_ptr<ToolOperation> first_work_tool_operation = work_tool_operation;
    const Test::Exchange second_work = exchange(server, work_call, true);

    const Response response = respond(
        server,
        R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":"abc"}})"
    );
    CHECK(response.status == ResponseStatus::Accepted);
    CHECK_FALSE(first_work_tool_operation->is_cancellation_requested());
    CHECK_FALSE(is_work_cancellation_requested());
    CHECK_FALSE(first_work.response_sink->is_closed_without_response);
    CHECK_FALSE(second_work.response_sink->is_closed_without_response);

    first_work_tool_operation->complete(CallToolResult::success({{"layers", 120}}));
    REQUIRE(first_work.response_sink->response.has_value());
    const nlohmann::json expected_first_work_body = nlohmann::json::parse(R"({
        "id": "abc",
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"layers": 120}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(
        first_work.response_sink->response->body,
        EqualsJsonMessage(expected_first_work_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire keeps an operation when the client cancels a request that only follows it",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":"abc","method":"tools/call","params":{"name":"work"}})",
        true
    );
    const Test::Exchange status = exchange(
        server,
        R"({"jsonrpc":"2.0","id":"def","method":"tools/call",)"
        R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})",
        true
    );

    const Response response = respond(
        server,
        R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":"def"}})"
    );
    CHECK(response.status == ResponseStatus::Accepted);
    CHECK(status.response_sink->is_closed_without_response);
    CHECK_FALSE(is_work_cancellation_requested());
    CHECK_FALSE(work.response_sink->is_closed_without_response);

    finish_work({{"layers", 120}});
    REQUIRE(work.response_sink->response.has_value());
    const nlohmann::json expected_work_body = nlohmann::json::parse(R"({
        "id": "abc",
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"layers": 120}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(work.response_sink->response->body, EqualsJsonMessage(expected_work_body));
    CHECK_FALSE(status.response_sink->response.has_value());
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire keeps an operation when the client cancels a request that was answered",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":"abc","method":"tools/call","params":{"name":"work"}})",
        true
    );
    REQUIRE(work.pending_request != nullptr);
    work.pending_request->answer_still_running();

    const Response response = respond(
        server,
        R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":"abc"}})"
    );
    CHECK(response.status == ResponseStatus::Accepted);
    CHECK_FALSE(is_work_cancellation_requested());
    CHECK_FALSE(work.response_sink->is_closed_without_response);
    REQUIRE(work.response_sink->response.has_value());
    const nlohmann::json expected_running_body = nlohmann::json::parse(R"({
        "id": "abc",
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {"operation_id": 1, "status": "running", "tool": "work"},
                "type": "text"
            }],
            "isError": false
        }
    })");
    CHECK_THAT(work.response_sink->response->body, EqualsJsonMessage(expected_running_body));
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire ends an operation that is cancelled before it starts",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        busy_server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"work"}})",
        false
    );

    const Response cancelled = respond(
        busy_server,
        R"({"jsonrpc":"2.0","id":8,"method":"tools/call",)"
        R"("params":{"name":"cancel_operation","arguments":{"operation_id":1}}})"
    );
    const nlohmann::json expected_cancelled_body = nlohmann::json::parse(R"({
        "id": 8,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"status": "cancellation_requested"}, "type": "text"}],
            "isError": false
        }
    })");
    CHECK_THAT(cancelled.body, EqualsJsonMessage(expected_cancelled_body));
    REQUIRE(work.response_sink->response.has_value());
    CHECK(work.response_sink->response->status == ResponseStatus::Ok);
    const nlohmann::json expected_work_body = nlohmann::json::parse(R"({
        "id": 7,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": "The operation was cancelled before it started.", "type": "text"}],
            "isError": true
        }
    })");
    CHECK_THAT(work.response_sink->response->body, EqualsJsonMessage(expected_work_body));
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire ends the running operations when the server is aborted",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"work"}})",
        false
    );

    abort_operations("The server is stopping.");
    REQUIRE(work.response_sink->response.has_value());
    const nlohmann::json expected_body = nlohmann::json::parse(R"({
        "id": 7,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": "The server is stopping.", "type": "text"}],
            "isError": true
        }
    })");
    CHECK_THAT(work.response_sink->response->body, EqualsJsonMessage(expected_body));
}

TEST_CASE_METHOD(LegacyHttpWireFixture, "MCP legacy wire accepts a notification over HTTP", "[Mcp]")
{
    CHECK(
        exchange_http(
            make_post_request(R"({"jsonrpc":"2.0","method":"notifications/initialized"})")
        )
        == "HTTP/1.1 202 Accepted\r\n"
           "Content-Length: 0\r\n"
           "\r\n"
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire streams the progress of a tool as events over HTTP",
    "[Mcp]"
)
{
    const nlohmann::json expected_progress = nlohmann::json::parse(R"({
        "jsonrpc": "2.0",
        "method": "notifications/progress",
        "params": {"progress": 1.0, "progressToken": "token", "total": 2.0}
    })");
    const nlohmann::json expected_result   = nlohmann::json::parse(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"count": 2}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","id":1,"method":"tools/call",)"
            R"("params":{"name":"count","_meta":{"progressToken":"token"}}})",
            "Accept: application/json, text/event-stream\r\n"
        )),
        EqualsEventStream({expected_progress, expected_result}, EventStreamEnd::Ended)
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire answers with JSON over HTTP when the client can not get events",
    "[Mcp]"
)
{
    const std::string body =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call",)"
        R"("params":{"name":"count","_meta":{"progressToken":"token"}}})";
    const nlohmann::json expected_body = nlohmann::json::parse(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"count": 2}, "type": "text"}], "isError": false}
    })");

    CHECK_THAT(
        exchange_http(make_http_message(
            "POST /mcp HTTP/1.0\r\n"
            "Host: 127.0.0.1\r\n"
            "Content-Type: application/json\r\n"
            "Accept: application/json, text/event-stream\r\n",
            body
        )),
        EqualsJsonResponse("HTTP/1.0 200 OK\r\nContent-Type: application/json\r\n", expected_body)
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire refuses HTTP requests that it must not serve",
    "[Mcp]"
)
{
    const std::string ping = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";

    const std::string expected_origin_refusal = make_http_message(
        "HTTP/1.1 403 Forbidden\r\nContent-Type: text/plain\r\n",
        "Invalid Origin header."
    );
    CHECK(
        exchange_http(make_post_request(ping, "Origin: https://example.com\r\n"))
        == expected_origin_refusal
    );
    const std::string expected_host_refusal = make_http_message(
        "HTTP/1.1 403 Forbidden\r\nContent-Type: text/plain\r\n",
        "Invalid Host header."
    );
    CHECK(
        exchange_http(make_http_message(
            "POST /mcp HTTP/1.1\r\n"
            "Host: example.com\r\n"
            "Content-Type: application/json\r\n",
            ping
        ))
        == expected_host_refusal
    );
    const std::string expected_endpoint_refusal = make_http_message(
        "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\n",
        "Use the /mcp endpoint."
    );
    CHECK(
        exchange_http(make_http_message(
            "POST /other HTTP/1.1\r\n"
            "Host: 127.0.0.1\r\n"
            "Content-Type: application/json\r\n",
            ping
        ))
        == expected_endpoint_refusal
    );
    CHECK(
        exchange_http("GET /mcp HTTP/1.1\r\n"
                      "Host: 127.0.0.1\r\n"
                      "Accept: text/event-stream\r\n"
                      "\r\n")
        == "HTTP/1.1 405 Method Not Allowed\r\n"
           "Content-Length: 0\r\n"
           "Allow: POST\r\n"
           "\r\n"
    );
    const std::string expected_content_type_refusal = make_http_message(
        "HTTP/1.1 415 Unsupported Media Type\r\nContent-Type: text/plain\r\n",
        "Use the application/json content type."
    );
    CHECK(
        exchange_http(make_http_message(
            "POST /mcp HTTP/1.1\r\n"
            "Host: 127.0.0.1\r\n"
            "Content-Type: text/plain\r\n",
            ping
        ))
        == expected_content_type_refusal
    );

    const std::string expected_version_refusal = make_http_message(
        "HTTP/1.1 400 Bad Request\r\nContent-Type: text/plain\r\n",
        "Unsupported protocol version."
    );
    CHECK(
        exchange_http(make_post_request(ping, "MCP-Protocol-Version: 1999-01-01\r\n"))
        == expected_version_refusal
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire tells over HTTP that a slow operation still runs",
    "[Mcp]"
)
{
    const nlohmann::json expected_running_body = nlohmann::json::parse(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {"operation_id": 1, "status": "running", "tool": "work"},
                "type": "text"
            }],
            "isError": false
        }
    })");
    CHECK_THAT(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"work"}})"
        )),
        EqualsJsonResponse(Test::ok_json_response_head, expected_running_body)
    );
}

TEST_CASE_METHOD(
    BusyLegacyHttpWireFixture,
    "MCP legacy wire fails over HTTP an operation that the application did not start in time",
    "[Mcp]"
)
{
    const nlohmann::json expected_busy_body = nlohmann::json::parse(
        R"({"id":1,"jsonrpc":"2.0","result":{"content":[{"text":"PrusaSlicer is busy and )"
        R"(did not start the tool in time. Try it again later.","type":"text"}],)"
        R"("isError":true}})"
    );
    CHECK_THAT(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"work"}})"
        )),
        EqualsJsonResponse(Test::ok_json_response_head, expected_busy_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire keeps an operation running when its client disconnects",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call",)"
        R"("params":{"name":"work","_meta":{"progressToken":"token"}}})",
        true
    );
    REQUIRE(work.pending_request != nullptr);

    work.pending_request->on_client_disconnected();
    CHECK_FALSE(is_work_cancellation_requested());

    report_work_progress(40.0, 100.0, "Slicing");
    finish_work({{"layers", 120}});
    CHECK(work.response_sink->notification_messages.empty());
    CHECK_FALSE(work.response_sink->response.has_value());
    CHECK_FALSE(work.response_sink->is_closed_without_response);

    const nlohmann::json expected_status_body = nlohmann::json::parse(R"({
        "id": 8,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"layers": 120}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":8,"method":"tools/call",)"
            R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})"
        )
            .body,
        EqualsJsonMessage(expected_status_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire sends progress to a request that follows an operation it did not start",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"work"}})",
        true
    );
    const Test::Exchange follower = exchange(
        server,
        R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"get_operation_status",)"
        R"("arguments":{"operation_id":1},"_meta":{"progressToken":"follow"}}})",
        true
    );
    REQUIRE(follower.pending_request != nullptr);

    report_work_progress(40.0, 100.0, "Slicing");
    CHECK(work.response_sink->notification_messages.empty());
    const nlohmann::json expected_progress = nlohmann::json::parse(R"({
        "jsonrpc": "2.0",
        "method": "notifications/progress",
        "params": {
            "message": "Slicing",
            "progress": 40.0,
            "progressToken": "follow",
            "total": 100.0
        }
    })");
    REQUIRE(follower.response_sink->notification_messages.size() == 1);
    CHECK_THAT(
        follower.response_sink->notification_messages.front(),
        EqualsJsonMessage(expected_progress)
    );

    follower.pending_request->answer_still_running();
    REQUIRE(follower.response_sink->response.has_value());
    const nlohmann::json expected_running_body = nlohmann::json::parse(R"({
        "id": 8,
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {
                    "message": "Slicing",
                    "operation_id": 1,
                    "progress": 40.0,
                    "status": "running",
                    "tool": "work",
                    "total": 100.0
                },
                "type": "text"
            }],
            "isError": false
        }
    })");
    CHECK_THAT(follower.response_sink->response->body, EqualsJsonMessage(expected_running_body));
    CHECK_FALSE(work.response_sink->response.has_value());
}

TEST_CASE_METHOD(LegacyWireFixture, "MCP legacy wire sends only progress that increases", "[Mcp]")
{
    const Test::Exchange work = exchange(
        server,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call",)"
        R"("params":{"name":"work","_meta":{"progressToken":"token"}}})",
        true
    );

    report_work_progress(40.0, 100.0, "");
    report_work_progress(40.0, 100.0, "");
    report_work_progress(30.0, 100.0, "");
    const nlohmann::json expected_progress = nlohmann::json::parse(R"({
        "jsonrpc": "2.0",
        "method": "notifications/progress",
        "params": {"progress": 40.0, "progressToken": "token", "total": 100.0}
    })");
    REQUIRE(work.response_sink->notification_messages.size() == 1);
    CHECK_THAT(
        work.response_sink->notification_messages.front(),
        EqualsJsonMessage(expected_progress)
    );
}

TEST_CASE_METHOD(LegacyWireFixture, "MCP legacy wire answers unusual requests as before", "[Mcp]")
{
    const nlohmann::json expected_negative_id_body =
        nlohmann::json::parse(R"({"id": -5, "jsonrpc": "2.0", "result": {}})");
    CHECK_THAT(
        respond(server, R"({"jsonrpc":"2.0","id":-5,"method":"ping"})").body,
        EqualsJsonMessage(expected_negative_id_body)
    );
    const nlohmann::json expected_empty_id_body =
        nlohmann::json::parse(R"({"id": "", "jsonrpc": "2.0", "result": {}})");
    CHECK_THAT(
        respond(server, R"({"jsonrpc":"2.0","id":"","method":"ping"})").body,
        EqualsJsonMessage(expected_empty_id_body)
    );
    const std::string ping_with_escaped_id = R"({"jsonrpc":"2.0","id":"a\"b\\c","method":"ping"})";
    const nlohmann::json expected_escaped_id_body =
        nlohmann::json::parse(R"({"id": "a\"b\\c", "jsonrpc": "2.0", "result": {}})");
    CHECK_THAT(
        respond(server, ping_with_escaped_id).body,
        EqualsJsonMessage(expected_escaped_id_body)
    );
}

TEST_CASE_METHOD(
    LegacyWireFixture,
    "MCP legacy wire keeps the results of the last sixteen completed operations",
    "[Mcp]"
)
{
    for (int call_index = 0; call_index < 18; ++call_index) {
        respond(
            server,
            R"({"jsonrpc":"2.0","id":1,"method":"tools/call",)"
            R"("params":{"name":"echo","arguments":{"text":"hello"}}})"
        );
    }

    const nlohmann::json expected_unknown_body = nlohmann::json::parse(
        R"({"id":2,"jsonrpc":"2.0","result":{"content":[{"text":"Unknown operation id. )"
        R"(The result of a finished operation is kept only for a limited time.",)"
        R"("type":"text"}],"isError":true}})"
    );
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":2,"method":"tools/call",)"
            R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})"
        )
            .body,
        EqualsJsonMessage(expected_unknown_body)
    );
    const nlohmann::json expected_kept_status_body = nlohmann::json::parse(R"({
        "id": 3,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"text": "hello"}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(
        respond(
            server,
            R"({"jsonrpc":"2.0","id":3,"method":"tools/call",)"
            R"("params":{"name":"get_operation_status","arguments":{"operation_id":2}}})"
        )
            .body,
        EqualsJsonMessage(expected_kept_status_body)
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire keeps an operation running when its client disconnects during an event stream",
    "[Mcp]"
)
{
    {
        RawHttpConnection client{port};
        client.send(make_post_request(
            R"({"jsonrpc":"2.0","id":1,"method":"tools/call",)"
            R"("params":{"name":"hold","_meta":{"progressToken":"token"}}})",
            "Accept: application/json, text/event-stream\r\n"
        ));
        CHECK_THAT(
            client.read_until("\n\n\r\n"),
            EqualsEventStream({first_progress}, EventStreamEnd::Open)
        );
    }

    // The tool ends a cancelled operation at once, so a cancellation would show here.
    const nlohmann::json expected_running_body = nlohmann::json::parse(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {"operation_id": 1, "progress": 1.0, "status": "running", "tool": "hold"},
                "type": "text"
            }],
            "isError": false
        }
    })");
    CHECK_THAT(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","id":2,"method":"tools/call",)"
            R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})"
        )),
        EqualsJsonResponse(Test::ok_json_response_head, expected_running_body)
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire ends an event stream without a response when the client cancels its request",
    "[Mcp]"
)
{
    RawHttpConnection client{port};
    client.send(make_post_request(
        R"({"jsonrpc":"2.0","id":"abc","method":"tools/call",)"
        R"("params":{"name":"stall","_meta":{"progressToken":"token"}}})",
        "Accept: application/json, text/event-stream\r\n"
    ));
    CHECK_THAT(
        client.read_until("\n\n\r\n"),
        EqualsEventStream({first_progress}, EventStreamEnd::Open)
    );

    CHECK(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":"abc"}})"
        ))
        == "HTTP/1.1 202 Accepted\r\n"
           "Content-Length: 0\r\n"
           "\r\n"
    );
    CHECK(client.read_until("0\r\n\r\n") == "0\r\n\r\n");
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire closes the connection of a request that the client cancels",
    "[Mcp]"
)
{
    RawHttpConnection client{port};
    // Closes the connection after a response, so that a wrong answer can not keep the test waiting.
    client.send(make_post_request(
        R"({"jsonrpc":"2.0","id":"abc","method":"tools/call","params":{"name":"work"}})",
        "Connection: close\r\n"
    ));

    CHECK(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":"abc"}})"
        ))
        == "HTTP/1.1 202 Accepted\r\n"
           "Content-Length: 0\r\n"
           "\r\n"
    );
    CHECK(client.read_until_closed().empty());
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire ignores the headers of the modern era that it does not check",
    "[Mcp]"
)
{
    const std::string ping = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";
    const nlohmann::json pong =
        nlohmann::json::parse(R"({"id": 1, "jsonrpc": "2.0", "result": {}})");

    CHECK_THAT(
        exchange_http(make_post_request(ping, "MCP-Protocol-Version: 2025-11-25\r\n")),
        EqualsJsonResponse(Test::ok_json_response_head, pong)
    );
    const nlohmann::json expected_echo_body = nlohmann::json::parse(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"text": "hello"}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","id":1,"method":"tools/call",)"
            R"("params":{"name":"echo","arguments":{"text":"hello"}}})",
            "Mcp-Method: tools/list\r\nMcp-Name: other\r\n"
        )),
        EqualsJsonResponse(Test::ok_json_response_head, expected_echo_body)
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire tells inside an event stream that a slow operation still runs",
    "[Mcp]"
)
{
    const nlohmann::json expected_running_result = nlohmann::json::parse(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {"operation_id": 1, "progress": 1.0, "status": "running", "tool": "stall"},
                "type": "text"
            }],
            "isError": false
        }
    })");
    CHECK_THAT(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","id":1,"method":"tools/call",)"
            R"("params":{"name":"stall","_meta":{"progressToken":"token"}}})",
            "Accept: application/json, text/event-stream\r\n"
        )),
        EqualsEventStream({first_progress, expected_running_result}, EventStreamEnd::Ended)
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire serves the requests of one connection in turn",
    "[Mcp]"
)
{
    const nlohmann::json first_pong =
        nlohmann::json::parse(R"({"id": 1, "jsonrpc": "2.0", "result": {}})");
    RawHttpConnection client{port};
    client.send(make_post_request(R"({"jsonrpc":"2.0","id":1,"method":"ping"})"));
    CHECK_THAT(client.read_response(), EqualsJsonResponse(Test::ok_json_response_head, first_pong));

    // The second request comes while the first one still waits for its tool.
    client.send(
        make_post_request(
            R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"work"}})"
        )
        + make_post_request(R"({"jsonrpc":"2.0","id":3,"method":"ping"})")
    );
    const nlohmann::json expected_running_body = nlohmann::json::parse(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {"operation_id": 1, "status": "running", "tool": "work"},
                "type": "text"
            }],
            "isError": false
        }
    })");
    CHECK_THAT(
        client.read_response(),
        EqualsJsonResponse(Test::ok_json_response_head, expected_running_body)
    );
    const nlohmann::json third_pong =
        nlohmann::json::parse(R"({"id": 3, "jsonrpc": "2.0", "result": {}})");
    CHECK_THAT(client.read_response(), EqualsJsonResponse(Test::ok_json_response_head, third_pong));
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire closes the connection after a response when the client asks for it",
    "[Mcp]"
)
{
    const nlohmann::json pong =
        nlohmann::json::parse(R"({"id": 1, "jsonrpc": "2.0", "result": {}})");
    RawHttpConnection client{port};
    client.send(
        make_post_request(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", "Connection: close\r\n")
    );
    CHECK_THAT(
        client.read_until_closed(),
        EqualsJsonResponse(
            "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n",
            pong
        )
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire serves a local client in every form of its requests",
    "[Mcp]"
)
{
    const std::string ping = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";
    const nlohmann::json pong =
        nlohmann::json::parse(R"({"id": 1, "jsonrpc": "2.0", "result": {}})");

    for (const std::string_view host :
         {"localhost", "localhost:16193", "127.0.0.1:16193", "[::1]", "[::1]:16193"})
    {
        CHECK_THAT(
            exchange_http(make_http_message(
                "POST /mcp HTTP/1.1\r\nHost: "
                    + std::string(host)
                    + "\r\nContent-Type: application/json\r\n",
                ping
            )),
            EqualsJsonResponse(Test::ok_json_response_head, pong)
        );
    }

    CHECK_THAT(
        exchange_http(make_http_message(
            "POST /mcp?session=1 HTTP/1.1\r\n"
            "Host: 127.0.0.1\r\n"
            "Content-Type: application/json; charset=utf-8\r\n",
            ping
        )),
        EqualsJsonResponse(Test::ok_json_response_head, pong)
    );
    CHECK_THAT(
        exchange_http(make_post_request(ping, "Origin: http://localhost:3000\r\n")),
        EqualsJsonResponse(Test::ok_json_response_head, pong)
    );
    CHECK_THAT(
        exchange_http(make_post_request(ping, "Origin: https://127.0.0.1\r\n")),
        EqualsJsonResponse(Test::ok_json_response_head, pong)
    );
}

TEST_CASE_METHOD(
    LegacyHttpWireFixture,
    "MCP legacy wire sends no response after a cancellation that ends the operation at once",
    "[Mcp]"
)
{
    RawHttpConnection client{port};
    client.send(make_post_request(
        R"({"jsonrpc":"2.0","id":"abc","method":"tools/call",)"
        R"("params":{"name":"hold","_meta":{"progressToken":"token"}}})",
        "Accept: application/json, text/event-stream\r\n"
    ));
    CHECK_THAT(
        client.read_until("\n\n\r\n"),
        EqualsEventStream({first_progress}, EventStreamEnd::Open)
    );

    CHECK(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":"abc"}})"
        ))
        == "HTTP/1.1 202 Accepted\r\n"
           "Content-Length: 0\r\n"
           "\r\n"
    );
    CHECK(client.read_until("0\r\n\r\n") == "0\r\n\r\n");

    const nlohmann::json expected_cancelled_body = nlohmann::json::parse(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": "The operation was cancelled.", "type": "text"}],
            "isError": true
        }
    })");
    CHECK_THAT(
        exchange_http(make_post_request(
            R"({"jsonrpc":"2.0","id":2,"method":"tools/call",)"
            R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})"
        )),
        EqualsJsonResponse(Test::ok_json_response_head, expected_cancelled_body)
    );
}
