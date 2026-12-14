#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Biz/Mcp/StreamableHttpTransport.hpp"
#include "Slic3r/Biz/Mcp/TestTools.hpp"

// These tests compare what the server sends to a client of the modern era, so that a later change
// can not change it unnoticed. The HTTP heads and the frames of the events are compared as bytes
// and the JSON messages as values. A text of a tool result that holds JSON is expected as that
// value.

// The expected values stay outside of the assertion macros, because older MSVC breaks a raw string
// with a backslash in a macro argument.

using namespace Slic3r::Biz::Mcp;

namespace {

/**
 * @brief Parses an expected message of the modern era and adds the identity of the server to its
 * result, which every modern result carries in its metadata.
 */
nlohmann::json parse_modern_result(const std::string_view message_text)
{
    nlohmann::json message     = nlohmann::json::parse(message_text);
    message["result"]["_meta"] = nlohmann::json::parse(R"({
        "io.modelcontextprotocol/serverInfo": {"name": "test", "title": "Test", "version": "1.0"}
    })");
    return message;
}

// The first event of the event stream that the hold tool starts.
const nlohmann::json first_progress = nlohmann::json::parse(R"({
    "jsonrpc": "2.0",
    "method": "notifications/progress",
    "params": {"progress": 1.0, "progressToken": "token"}
})");

constexpr std::string_view bad_request_json_head =
    "HTTP/1.1 400 Bad Request\r\n"
    "Content-Type: application/json\r\n";

/**
 * @brief Makes the text of a request of the modern era with the metadata that a client sends.
 */
std::string make_modern_message(
    const nlohmann::json& request_id,
    const std::string& method,
    nlohmann::json params
)
{
    nlohmann::json& meta                               = params["_meta"];
    meta["io.modelcontextprotocol/protocolVersion"]    = "2026-07-28";
    meta["io.modelcontextprotocol/clientCapabilities"] = nlohmann::json::object();
    meta["io.modelcontextprotocol/clientInfo"]         = {{"name", "client"}, {"version", "1.0"}};
    return nlohmann::json{
        {"jsonrpc", "2.0"},
        {"id", request_id},
        {"method", method},
        {"params", std::move(params)}
    }.dump();
}

/**
 * @brief A server with the test tools whose entry serves both eras.
 */
struct ModernWireFixture
{
    /**
     * @brief Passes a request with its standard headers to the entry, as a modern client sends it.
     */
    Test::Exchange exchange(
        const nlohmann::json& request_id,
        const std::string& method,
        const nlohmann::json& params,
        const bool accepts_event_stream = false
    )
    {
        std::optional<std::string> tool_name;
        if (method == "tools/call" && params.contains("name") && params.at("name").is_string()) {
            tool_name = params.at("name").get<std::string>();
        }

        const std::string message = make_modern_message(request_id, method, params);
        return Test::exchange(
            server,
            InboundHttpRequest{
                .body                    = message,
                .accepts_event_stream    = accepts_event_stream,
                .protocol_version_header = "2026-07-28",
                .mcp_method_header       = method,
                .mcp_name_header         = std::move(tool_name),
            }
        );
    }

    /**
     * @brief Sends a modern request that the server answers at once and returns the answer.
     */
    Response respond(
        const nlohmann::json& request_id,
        const std::string& method,
        const nlohmann::json& params = nlohmann::json::object()
    )
    {
        const Test::Exchange server_exchange = exchange(request_id, method, params);
        REQUIRE(server_exchange.response_sink->response.has_value());
        return *server_exchange.response_sink->response;
    }

    /**
     * @brief Sends the text of a request with the given headers and returns the answer.
     */
    Response respond_raw(const std::string_view message, InboundHttpRequest http_request)
    {
        http_request.body                    = message;
        const Test::Exchange server_exchange = Test::exchange(server, http_request);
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

    std::shared_ptr<ToolOperation> work_tool_operation;
    ToolRegistry tool_registry{Test::make_tool_registry(work_tool_operation)};
    Test::InlineToolExecutor tool_executor;
    Server server{
        ServerInfo{.name = "test", .title = "Test", .version = "1.0"},
        ServerOptions{.instructions = "Some instructions"},
        tool_registry,
        tool_executor
    };
};

/**
 * @brief A transport that serves both eras.
 */
struct ModernHttpWireFixture
{
    ModernHttpWireFixture()
    {
        tool_registry.register_tool(Test::make_hold_tool());
        REQUIRE(streamable_http_transport.start(port).has_value());
    }

    /**
     * @brief Makes the bytes of a modern request with the standard headers that a client sends.
     *
     * @param extra_headers More header lines, each one ended by a line break.
     */
    static std::string make_modern_post_request(
        const nlohmann::json& request_id,
        const std::string& method,
        const nlohmann::json& params,
        const std::string& extra_headers = {}
    )
    {
        std::string headers = "MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: " + method + "\r\n";
        if (method == "tools/call") {
            headers += "Mcp-Name: " + params.at("name").get<std::string>() + "\r\n";
        }

        return Test::make_post_request(
            make_modern_message(request_id, method, params),
            headers + extra_headers
        );
    }

    std::string exchange_http(const std::string& request) const
    {
        Test::RawHttpConnection connection{port};
        connection.send(request);
        return connection.read_response();
    }

    std::shared_ptr<ToolOperation> work_tool_operation;
    ToolRegistry tool_registry{Test::make_tool_registry(work_tool_operation)};
    Test::InlineToolExecutor tool_executor;
    Server server{
        ServerInfo{.name = "test", .title = "Test", .version = "1.0"},
        ServerOptions{},
        tool_registry,
        tool_executor
    };
    Test::CountingTransportListener transport_listener;
    /// The silence limit is long, so that a request that follows an operation waits for its end.
    StreamableHttpTransport streamable_http_transport{
        server,
        transport_listener,
        StreamableHttpTransportSettings{.silence_limit = std::chrono::seconds(10)}
    };
    std::uint16_t port{Test::find_free_port()};
};

} // namespace

TEST_CASE_METHOD(ModernWireFixture, "MCP modern wire answers server discover", "[Mcp]")
{
    const Response response = respond(1, "server/discover");
    CHECK(response.status == ResponseStatus::Ok);
    const nlohmann::json expected_body = parse_modern_result(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "cacheScope": "private",
            "capabilities": {"tools": {}},
            "instructions": "Some instructions",
            "resultType": "complete",
            "supportedVersions": ["2026-07-28"],
            "ttlMs": 0
        }
    })");
    CHECK_THAT(response.body, Test::EqualsJsonMessage(expected_body));
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire lists the tools with the cache fields",
    "[Mcp]"
)
{
    // The legacy wire tests compare the tools, which both eras list the same way.
    const Test::Exchange legacy_list =
        Test::exchange(server, R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})", false);
    REQUIRE(legacy_list.response_sink->response.has_value());
    const std::string& legacy_body      = legacy_list.response_sink->response->body;
    const nlohmann::json legacy_message = Test::parse_json_message(legacy_body);
    REQUIRE(legacy_message.contains(nlohmann::json::json_pointer("/result/tools")));
    nlohmann::json expected_legacy_body = nlohmann::json::parse(R"({"id": 1, "jsonrpc": "2.0"})");
    expected_legacy_body["result"]["tools"] = legacy_message.at("result").at("tools");
    REQUIRE_THAT(legacy_body, Test::EqualsJsonMessage(expected_legacy_body));

    const Response response = respond(1, "tools/list");
    CHECK(response.status == ResponseStatus::Ok);
    nlohmann::json expected_body = parse_modern_result(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {"cacheScope": "private", "resultType": "complete", "ttlMs": 0}
    })");

    expected_body["result"]["tools"] = expected_legacy_body["result"]["tools"];
    CHECK_THAT(response.body, Test::EqualsJsonMessage(expected_body));
}

TEST_CASE_METHOD(ModernWireFixture, "MCP modern wire returns the result of a tool", "[Mcp]")
{
    const Response success =
        respond(2, "tools/call", {{"name", "echo"}, {"arguments", {{"text", "hello"}}}});
    CHECK(success.status == ResponseStatus::Ok);
    const nlohmann::json expected_success_body = parse_modern_result(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"text": "hello"}, "type": "text"}],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(success.body, Test::EqualsJsonMessage(expected_success_body));

    const nlohmann::json expected_image_body = parse_modern_result(R"({
        "id": 4,
        "jsonrpc": "2.0",
        "result": {
            "content": [
                {"text": {"width": 1}, "type": "text"},
                {"data": "Zm9vYmFy", "mimeType": "image/png", "type": "image"}
            ],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(
        respond(4, "tools/call", {{"name", "picture"}, {"arguments", {{"bytes", "foobar"}}}}).body,
        Test::EqualsJsonMessage(expected_image_body)
    );
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire ignores the input responses and the request state of a request",
    "[Mcp]"
)
{
    const nlohmann::json expected_echo_body = parse_modern_result(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"text": "hello"}, "type": "text"}],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(
        respond(
            2,
            "tools/call",
            {{"name", "echo"},
             {"arguments", {{"text", "hello"}}},
             {"inputResponses", nlohmann::json::object()},
             {"requestState", "state"}}
        )
            .body,
        Test::EqualsJsonMessage(expected_echo_body)
    );
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire answers a wrong tool call with a protocol error of the handler",
    "[Mcp]"
)
{
    const Response unknown_tool = respond(6, "tools/call", {{"name", "unknown"}});
    CHECK(unknown_tool.status == ResponseStatus::Ok);
    const nlohmann::json expected_unknown_tool_body = nlohmann::json::parse(R"({
        "error": {"code": -32602, "message": "Unknown tool: unknown"},
        "id": 6,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(unknown_tool.body, Test::EqualsJsonMessage(expected_unknown_tool_body));

    const Response missing_name = respond(6, "tools/call");
    CHECK(missing_name.status == ResponseStatus::Ok);
    const nlohmann::json expected_missing_name_body = nlohmann::json::parse(R"({
        "error": {"code": -32602, "message": "Missing tool name"},
        "id": 6,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(missing_name.body, Test::EqualsJsonMessage(expected_missing_name_body));

    const Response arguments_not_object =
        respond(7, "tools/call", {{"name", "echo"}, {"arguments", nlohmann::json::array({1})}});
    CHECK(arguments_not_object.status == ResponseStatus::Ok);
    const nlohmann::json expected_arguments_body = nlohmann::json::parse(R"({
        "error": {"code": -32602, "message": "Tool arguments must be an object"},
        "id": 7,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(arguments_not_object.body, Test::EqualsJsonMessage(expected_arguments_body));
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire answers the methods that the modern era does not have with not found",
    "[Mcp]"
)
{
    for (const std::string method : {"ping", "initialize", "logging/setLevel", "resources/list"}) {
        CAPTURE(method);
        const Response response = respond(1, method);
        CHECK(response.status == ResponseStatus::NotFound);
        nlohmann::json expected_body =
            nlohmann::json::parse(R"({"error": {"code": -32601}, "id": 1, "jsonrpc": "2.0"})");
        expected_body["error"]["message"] = "Method not found: " + method;
        CHECK_THAT(response.body, Test::EqualsJsonMessage(expected_body));
    }
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire streams progress and tells that an operation still runs",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(
        7,
        "tools/call",
        {{"name", "work"}, {"_meta", {{"progressToken", "token"}}}},
        true
    );
    REQUIRE(work.pending_request != nullptr);

    report_work_progress(40.0, 100.0, "Slicing");
    const nlohmann::json expected_progress = nlohmann::json::parse(R"({
        "jsonrpc": "2.0",
        "method": "notifications/progress",
        "params": {"message": "Slicing", "progress": 40.0, "progressToken": "token", "total": 100.0}
    })");
    REQUIRE(work.response_sink->notification_messages.size() == 1);
    CHECK_THAT(
        work.response_sink->notification_messages.front(),
        Test::EqualsJsonMessage(expected_progress)
    );

    work.pending_request->answer_still_running();
    REQUIRE(work.response_sink->response.has_value());
    const nlohmann::json expected_running_body = parse_modern_result(R"({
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
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(work.response_sink->response->body, Test::EqualsJsonMessage(expected_running_body));

    const Test::Exchange status = exchange(
        8,
        "tools/call",
        {{"name", "get_operation_status"}, {"arguments", {{"operation_id", 1}}}}
    );
    finish_work({{"layers", 120}});
    REQUIRE(status.response_sink->response.has_value());
    const nlohmann::json expected_status_body = parse_modern_result(R"({
        "id": 8,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"layers": 120}, "type": "text"}],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(status.response_sink->response->body, Test::EqualsJsonMessage(expected_status_body));

    const nlohmann::json expected_not_running_body = parse_modern_result(R"({
        "id": 9,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": "There is no running operation with this id.", "type": "text"}],
            "isError": true,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(
        respond(
            9,
            "tools/call",
            {{"name", "cancel_operation"}, {"arguments", {{"operation_id", 1}}}}
        ).body,
        Test::EqualsJsonMessage(expected_not_running_body)
    );
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire lets the two eras follow the operations of each other",
    "[Mcp]"
)
{
    const Test::Exchange modern_work   = exchange(1, "tools/call", {{"name", "work"}});
    const Test::Exchange legacy_status = Test::exchange(
        server,
        R"({"jsonrpc":"2.0","id":2,"method":"tools/call",)"
        R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})",
        false
    );
    finish_work({{"layers", 120}});

    REQUIRE(legacy_status.response_sink->response.has_value());
    const nlohmann::json expected_legacy_status_body = nlohmann::json::parse(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {"content": [{"text": {"layers": 120}, "type": "text"}], "isError": false}
    })");
    CHECK_THAT(
        legacy_status.response_sink->response->body,
        Test::EqualsJsonMessage(expected_legacy_status_body)
    );
    const nlohmann::json expected_modern_status_body = parse_modern_result(R"({
        "id": 3,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"layers": 120}, "type": "text"}],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(
        respond(
            3,
            "tools/call",
            {{"name", "get_operation_status"}, {"arguments", {{"operation_id", 1}}}}
        ).body,
        Test::EqualsJsonMessage(expected_modern_status_body)
    );
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire keeps an operation when a request that only follows it disconnects",
    "[Mcp]"
)
{
    const Test::Exchange work     = exchange(1, "tools/call", {{"name", "work"}});
    const Test::Exchange follower = exchange(
        2,
        "tools/call",
        {{"name", "get_operation_status"}, {"arguments", {{"operation_id", 1}}}}
    );
    REQUIRE(follower.pending_request != nullptr);

    follower.pending_request->on_client_disconnected();
    CHECK_FALSE(work_tool_operation->is_cancellation_requested());

    finish_work({{"layers", 120}});
    REQUIRE(work.response_sink->response.has_value());
    const nlohmann::json expected_work_body = parse_modern_result(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"layers": 120}, "type": "text"}],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(work.response_sink->response->body, Test::EqualsJsonMessage(expected_work_body));
    CHECK_FALSE(follower.response_sink->response.has_value());
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire keeps an operation when a client disconnects after it was told that it runs",
    "[Mcp]"
)
{
    const Test::Exchange work = exchange(1, "tools/call", {{"name", "work"}});
    REQUIRE(work.pending_request != nullptr);

    work.pending_request->answer_still_running();
    work.pending_request->on_client_disconnected();
    CHECK_FALSE(work_tool_operation->is_cancellation_requested());
    REQUIRE(work.response_sink->response.has_value());
    const nlohmann::json expected_running_body = parse_modern_result(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "content": [{
                "text": {"operation_id": 1, "status": "running", "tool": "work"},
                "type": "text"
            }],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(work.response_sink->response->body, Test::EqualsJsonMessage(expected_running_body));
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire refuses a request whose metadata or headers are wrong",
    "[Mcp]"
)
{
    const std::string list_with_claim =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{)"
        R"("io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";

    const Response incomplete = respond_raw(
        R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{)"
        R"("io.modelcontextprotocol/protocolVersion":"2026-07-28"}}})",
        InboundHttpRequest{
            .protocol_version_header = "2026-07-28",
            .mcp_method_header       = "tools/list",
        }
    );
    CHECK(incomplete.status == ResponseStatus::BadRequest);
    const nlohmann::json expected_incomplete_body = nlohmann::json::parse(
        R"({"error":{"code":-32602,"message":"Invalid _meta envelope for protocol revision )"
        R"(2026-07-28: io.modelcontextprotocol/clientCapabilities: missing"},"id":1,)"
        R"("jsonrpc":"2.0"})"
    );
    CHECK_THAT(incomplete.body, Test::EqualsJsonMessage(expected_incomplete_body));

    const Response other_version = respond_raw(
        list_with_claim,
        InboundHttpRequest{
            .protocol_version_header = "2025-11-25",
            .mcp_method_header       = "tools/list",
        }
    );
    CHECK(other_version.status == ResponseStatus::BadRequest);
    const nlohmann::json expected_other_version_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body envelope names protocol version 2026-07-28 but the )"
        R"(MCP-Protocol-Version header names 2025-11-25"},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(other_version.body, Test::EqualsJsonMessage(expected_other_version_body));

    const nlohmann::json expected_other_method_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body names method tools/list but the Mcp-Method header names )"
        R"(tools/call"},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(
        respond_raw(
            list_with_claim,
            InboundHttpRequest{
                .protocol_version_header = "2026-07-28",
                .mcp_method_header       = "tools/call",
            }
        )
            .body,
        Test::EqualsJsonMessage(expected_other_method_body)
    );

    const nlohmann::json expected_absent_version_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body envelope names protocol version 2026-07-28 but the required )"
        R"(MCP-Protocol-Version header is absent"},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(
        respond_raw(list_with_claim, InboundHttpRequest{.mcp_method_header = "tools/list"}).body,
        Test::EqualsJsonMessage(expected_absent_version_body)
    );

    const nlohmann::json expected_absent_method_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body names method tools/list but the required Mcp-Method header is )"
        R"(absent"},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(
        respond_raw(list_with_claim, InboundHttpRequest{.protocol_version_header = "2026-07-28"})
            .body,
        Test::EqualsJsonMessage(expected_absent_method_body)
    );
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire answers an invalid request that claims the modern era with its id",
    "[Mcp]"
)
{
    const InboundHttpRequest headers{
        .protocol_version_header = "2026-07-28",
        .mcp_method_header       = "tools/list",
    };
    const std::string claim =
        R"("params":{"_meta":{)"
        R"("io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";

    const Response wrong_version =
        respond_raw(R"({"jsonrpc":"1.0","id":5,"method":"tools/list",)" + claim, headers);
    CHECK(wrong_version.status == ResponseStatus::BadRequest);
    const nlohmann::json expected_wrong_version_body = nlohmann::json::parse(R"({
        "error": {"code": -32600, "message": "Invalid request"},
        "id": 5,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(wrong_version.body, Test::EqualsJsonMessage(expected_wrong_version_body));

    // An id that is not a valid id can not be read, and a request without the claim is legacy.
    const nlohmann::json expected_invalid_id_body = nlohmann::json::parse(R"({
        "error": {"code": -32600, "message": "Invalid request id"},
        "id": null,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(
        respond_raw(R"({"jsonrpc":"2.0","id":1.5,"method":"tools/list",)" + claim, headers).body,
        Test::EqualsJsonMessage(expected_invalid_id_body)
    );
    const nlohmann::json expected_legacy_body = nlohmann::json::parse(R"({
        "error": {"code": -32600, "message": "Invalid request"},
        "id": null,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(
        respond_raw(R"({"jsonrpc":"1.0","id":5,"method":"tools/list"})", headers).body,
        Test::EqualsJsonMessage(expected_legacy_body)
    );
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire repeats at most a hundred bytes of an untrusted value",
    "[Mcp]"
)
{
    const std::string long_text = std::string(200, 'x');
    const std::string cut_text  = std::string(100, 'x') + "...[cut]";

    const Response unknown_method = respond(1, long_text);
    CHECK(unknown_method.status == ResponseStatus::NotFound);
    nlohmann::json expected_unknown_method_body =
        nlohmann::json::parse(R"({"error": {"code": -32601}, "id": 1, "jsonrpc": "2.0"})");
    expected_unknown_method_body["error"]["message"] = "Method not found: " + cut_text;
    CHECK_THAT(unknown_method.body, Test::EqualsJsonMessage(expected_unknown_method_body));

    nlohmann::json expected_unknown_tool_body =
        nlohmann::json::parse(R"({"error": {"code": -32602}, "id": 2, "jsonrpc": "2.0"})");
    expected_unknown_tool_body["error"]["message"] = "Unknown tool: " + cut_text;
    CHECK_THAT(
        respond(2, "tools/call", {{"name", long_text}}).body,
        Test::EqualsJsonMessage(expected_unknown_tool_body)
    );

    const Response unsupported = respond_raw(
        R"({"jsonrpc":"2.0","id":3,"method":"tools/list","params":{"_meta":{)"
        R"("io.modelcontextprotocol/protocolVersion":")"
            + long_text
            + R"(","io.modelcontextprotocol/clientCapabilities":{}}}})",
        InboundHttpRequest{.protocol_version_header = long_text, .mcp_method_header = "tools/list"}
    );
    nlohmann::json expected_unsupported_body = nlohmann::json::parse(R"({
        "error": {"code": -32022, "data": {"supported": ["2026-07-28"]}},
        "id": 3,
        "jsonrpc": "2.0"
    })");

    expected_unsupported_body["error"]["data"]["requested"] = cut_text;
    expected_unsupported_body["error"]["message"] = "Unsupported protocol version: " + cut_text;
    CHECK_THAT(unsupported.body, Test::EqualsJsonMessage(expected_unsupported_body));
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire checks the name of the tool in its header",
    "[Mcp]"
)
{
    const std::string echo_call =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"echo",)"
        R"("arguments":{"text":"hello"},"_meta":{)"
        R"("io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";
    const InboundHttpRequest headers{
        .protocol_version_header = "2026-07-28",
        .mcp_method_header       = "tools/call",
    };

    const nlohmann::json expected_without_name_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body carries params.name=\"echo\" but the required Mcp-Name header )"
        R"(is absent"},"id":1,"jsonrpc":"2.0"})"
    );
    InboundHttpRequest without_name = headers;
    CHECK_THAT(
        respond_raw(echo_call, without_name).body,
        Test::EqualsJsonMessage(expected_without_name_body)
    );

    const nlohmann::json expected_other_name_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body carries params.name=\"echo\" but the Mcp-Name header names )"
        R"(\"fail\""},"id":1,"jsonrpc":"2.0"})"
    );
    InboundHttpRequest other_name = headers;
    other_name.mcp_name_header    = "fail";
    CHECK_THAT(
        respond_raw(echo_call, other_name).body,
        Test::EqualsJsonMessage(expected_other_name_body)
    );

    const nlohmann::json expected_invalid_name_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the Mcp-Name header carries an invalid Base64 sentinel value"},)"
        R"("id":1,"jsonrpc":"2.0"})"
    );
    InboundHttpRequest invalid_name = headers;
    invalid_name.mcp_name_header    = "=?base64?ZWNobw?=";
    CHECK_THAT(
        respond_raw(echo_call, invalid_name).body,
        Test::EqualsJsonMessage(expected_invalid_name_body)
    );

    InboundHttpRequest encoded_name = headers;
    encoded_name.mcp_name_header    = "=?base64?ZWNobw==?=";
    CHECK(respond_raw(echo_call, encoded_name).status == ResponseStatus::Ok);
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire answers a revision that it does not serve with the ones it does",
    "[Mcp]"
)
{
    const std::string list_with_claim =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{)"
        R"("io.modelcontextprotocol/protocolVersion":"v999.0.0",)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";

    const Response unsupported = respond_raw(
        list_with_claim,
        InboundHttpRequest{.protocol_version_header = "v999.0.0", .mcp_method_header = "tools/list"}
    );
    CHECK(unsupported.status == ResponseStatus::BadRequest);
    const nlohmann::json expected_unsupported_body = nlohmann::json::parse(R"({
        "error": {
            "code": -32022,
            "data": {"requested": "v999.0.0", "supported": ["2026-07-28"]},
            "message": "Unsupported protocol version: v999.0.0"
        },
        "id": 1,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(unsupported.body, Test::EqualsJsonMessage(expected_unsupported_body));

    const nlohmann::json expected_other_version_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body envelope names protocol version v999.0.0 but the )"
        R"(MCP-Protocol-Version header names 2026-07-28"},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(
        respond_raw(
            list_with_claim,
            InboundHttpRequest{
                .protocol_version_header = "2026-07-28",
                .mcp_method_header       = "tools/list"
            }
        )
            .body,
        Test::EqualsJsonMessage(expected_other_version_body)
    );
}

TEST_CASE_METHOD(
    ModernWireFixture,
    "MCP modern wire refuses a modern version header on a request without metadata",
    "[Mcp]"
)
{
    const Response response = respond_raw(
        R"({"jsonrpc":"2.0","id":1,"method":"ping"})",
        InboundHttpRequest{.protocol_version_header = "2026-07-28", .mcp_method_header = "ping"}
    );
    CHECK(response.status == ResponseStatus::BadRequest);
    const nlohmann::json expected_missing_meta_body = nlohmann::json::parse(
        R"({"error":{"code":-32602,"message":"Invalid params: the MCP-Protocol-Version header )"
        R"(names protocol revision 2026-07-28, but the request is missing the required )"
        R"(per-request envelope key(s): _meta"},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(response.body, Test::EqualsJsonMessage(expected_missing_meta_body));

    const Response initialize = respond_raw(
        R"({"jsonrpc":"2.0","id":2,"method":"initialize",)"
        R"("params":{"protocolVersion":"2025-11-25"}})",
        InboundHttpRequest{.protocol_version_header = "2026-07-28"}
    );
    CHECK(initialize.status == ResponseStatus::BadRequest);
    const nlohmann::json expected_initialize_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: an initialize request (legacy handshake) was sent with a modern )"
        R"(MCP-Protocol-Version header"},"id":2,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(initialize.body, Test::EqualsJsonMessage(expected_initialize_body));

    // A notification gets no answer in either era, so nothing checks its headers.
    const Response notification = respond_raw(
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})",
        InboundHttpRequest{.protocol_version_header = "2026-07-28"}
    );
    CHECK(notification.status == ResponseStatus::Accepted);
    CHECK(notification.body.empty());
}

TEST_CASE_METHOD(ModernHttpWireFixture, "MCP modern wire answers over HTTP", "[Mcp]")
{
    const nlohmann::json expected_discover_body = parse_modern_result(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "cacheScope": "private",
            "capabilities": {"tools": {}},
            "resultType": "complete",
            "supportedVersions": ["2026-07-28"],
            "ttlMs": 0
        }
    })");
    CHECK_THAT(
        exchange_http(make_modern_post_request(1, "server/discover", nlohmann::json::object())),
        Test::EqualsJsonResponse(Test::ok_json_response_head, expected_discover_body)
    );
    const nlohmann::json expected_ping_body = nlohmann::json::parse(R"({
        "error": {"code": -32601, "message": "Method not found: ping"},
        "id": 1,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(
        exchange_http(make_modern_post_request(1, "ping", nlohmann::json::object())),
        Test::EqualsJsonResponse(
            "HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\n",
            expected_ping_body
        )
    );
    const nlohmann::json expected_other_name_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body carries params.name=\"echo\" but the Mcp-Name header names )"
        R"(\"fail\""},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(
        exchange_http(
            Test::make_post_request(
                make_modern_message(1, "tools/call", {{"name", "echo"}}),
                "MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: tools/call\r\nMcp-Name: fail\r\n"
            )
        ),
        Test::EqualsJsonResponse(bad_request_json_head, expected_other_name_body)
    );
}

TEST_CASE_METHOD(
    ModernHttpWireFixture,
    "MCP modern wire compares a standard header with an empty value with the body",
    "[Mcp]"
)
{
    const std::string echo_call = make_modern_message(1, "tools/call", {{"name", "echo"}});

    const nlohmann::json expected_empty_version_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body envelope names protocol version 2026-07-28 but the )"
        R"(MCP-Protocol-Version header names "},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(
        exchange_http(
            Test::make_post_request(
                echo_call,
                "MCP-Protocol-Version:\r\nMcp-Method: tools/call\r\nMcp-Name: echo\r\n"
            )
        ),
        Test::EqualsJsonResponse(bad_request_json_head, expected_empty_version_body)
    );

    // A request without the metadata is a legacy one, for which an empty version is no version.
    const nlohmann::json expected_pong =
        nlohmann::json::parse(R"({"id": 2, "jsonrpc": "2.0", "result": {}})");
    CHECK_THAT(
        exchange_http(
            Test::make_post_request(
                R"({"jsonrpc":"2.0","id":2,"method":"ping"})",
                "MCP-Protocol-Version:\r\n"
            )
        ),
        Test::EqualsJsonResponse(Test::ok_json_response_head, expected_pong)
    );
}

TEST_CASE_METHOD(
    ModernHttpWireFixture,
    "MCP modern wire refuses a modern request that repeats a standard header",
    "[Mcp]"
)
{
    const std::string echo_call = make_modern_message(1, "tools/call", {{"name", "echo"}});
    const std::string version   = "MCP-Protocol-Version: 2026-07-28\r\n";
    const std::string method    = "Mcp-Method: tools/call\r\n";
    const std::string name      = "Mcp-Name: echo\r\n";

    for (const auto& [headers, repeated_header] :
         {std::pair<
              std::string,
              std::string>{version + version + method + name, "MCP-Protocol-Version"},
          {version + method + method + name, "Mcp-Method"},
          {version + method + name + name, "Mcp-Name"},
          {version + method + name + "mcp-name: fail\r\n", "Mcp-Name"}})
    {
        CAPTURE(headers);
        nlohmann::json expected_body =
            nlohmann::json::parse(R"({"error": {"code": -32020}, "id": 1, "jsonrpc": "2.0"})");
        expected_body["error"]["message"] =
            "Bad Request: the request headers and body disagree: the "
            + repeated_header
            + " header is sent more than once";
        CHECK_THAT(
            exchange_http(Test::make_post_request(echo_call, headers)),
            Test::EqualsJsonResponse(bad_request_json_head, expected_body)
        );
    }

    // A legacy request keeps the first value of a repeated header, as before the modern era.
    const nlohmann::json expected_pong =
        nlohmann::json::parse(R"({"id": 2, "jsonrpc": "2.0", "result": {}})");
    CHECK_THAT(
        exchange_http(
            Test::make_post_request(
                R"({"jsonrpc":"2.0","id":2,"method":"ping"})",
                "MCP-Protocol-Version: 2025-11-25\r\nMCP-Protocol-Version: 2025-11-25\r\n"
            )
        ),
        Test::EqualsJsonResponse(Test::ok_json_response_head, expected_pong)
    );
}

TEST_CASE_METHOD(
    ModernHttpWireFixture,
    "MCP modern wire answers an old revision of a modern request with the revisions it serves",
    "[Mcp]"
)
{
    const nlohmann::json expected_unsupported_body = nlohmann::json::parse(R"({
        "error": {
            "code": -32022,
            "data": {"requested": "2025-03-26", "supported": ["2026-07-28"]},
            "message": "Unsupported protocol version: 2025-03-26"
        },
        "id": 1,
        "jsonrpc": "2.0"
    })");
    CHECK_THAT(
        exchange_http(
            Test::make_post_request(
                R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{)"
                R"("io.modelcontextprotocol/protocolVersion":"2025-03-26",)"
                R"("io.modelcontextprotocol/clientCapabilities":{}}}})",
                "MCP-Protocol-Version: 2025-03-26\r\nMcp-Method: tools/list\r\n"
            )
        ),
        Test::EqualsJsonResponse(bad_request_json_head, expected_unsupported_body)
    );

    const nlohmann::json expected_other_version_body = nlohmann::json::parse(
        R"({"error":{"code":-32020,"message":"Bad Request: the request headers and body )"
        R"(disagree: the body envelope names protocol version 2026-07-28 but the )"
        R"(MCP-Protocol-Version header names 2025-03-26"},"id":1,"jsonrpc":"2.0"})"
    );
    CHECK_THAT(
        exchange_http(
            Test::make_post_request(
                make_modern_message(1, "tools/list", nlohmann::json::object()),
                "MCP-Protocol-Version: 2025-03-26\r\nMcp-Method: tools/list\r\n"
            )
        ),
        Test::EqualsJsonResponse(bad_request_json_head, expected_other_version_body)
    );

    // Messages that are not modern requests get the refusal that they got before the modern era.
    const std::string unsupported_version_response = Test::make_http_message(
        "HTTP/1.1 400 Bad Request\r\nContent-Type: text/plain\r\n",
        "Unsupported protocol version."
    );
    for (const std::string message :
         {R"({"jsonrpc":"2.0","id":1,"method":"ping"})",
          R"({"jsonrpc":"2.0","method":"notifications/initialized"})",
          R"({not json)"})
    {
        CAPTURE(message);
        CHECK(
            exchange_http(Test::make_post_request(message, "MCP-Protocol-Version: 2025-03-26\r\n"))
            == unsupported_version_response
        );
    }
}

TEST_CASE_METHOD(
    ModernHttpWireFixture,
    "MCP modern wire streams the progress of a tool as events over HTTP",
    "[Mcp]"
)
{
    const nlohmann::json expected_progress = nlohmann::json::parse(R"({
        "jsonrpc": "2.0",
        "method": "notifications/progress",
        "params": {"progress": 1.0, "progressToken": "token", "total": 2.0}
    })");
    const nlohmann::json expected_result   = parse_modern_result(R"({
        "id": 1,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": {"count": 2}, "type": "text"}],
            "isError": false,
            "resultType": "complete"
        }
    })");
    CHECK_THAT(
        exchange_http(make_modern_post_request(
            1,
            "tools/call",
            {{"name", "count"}, {"_meta", {{"progressToken", "token"}}}},
            "Accept: application/json, text/event-stream\r\n"
        )),
        Test::EqualsEventStream({expected_progress, expected_result}, Test::EventStreamEnd::Ended)
    );
}

TEST_CASE_METHOD(
    ModernHttpWireFixture,
    "MCP modern wire cancels the operation of a client that disconnects",
    "[Mcp]"
)
{
    {
        Test::RawHttpConnection client{port};
        client.send(make_modern_post_request(
            1,
            "tools/call",
            {{"name", "hold"}, {"_meta", {{"progressToken", "token"}}}},
            "Accept: application/json, text/event-stream\r\n"
        ));
        CHECK_THAT(
            client.read_until("\n\n\r\n"),
            Test::EqualsEventStream({first_progress}, Test::EventStreamEnd::Open)
        );
    }

    // The tool ends a cancelled operation at once, so its result is there without waiting.
    const nlohmann::json expected_cancelled_body = nlohmann::json::parse(R"({
        "id": 2,
        "jsonrpc": "2.0",
        "result": {
            "content": [{"text": "The operation was cancelled.", "type": "text"}],
            "isError": true
        }
    })");
    CHECK_THAT(
        exchange_http(
            Test::make_post_request(
                R"({"jsonrpc":"2.0","id":2,"method":"tools/call",)"
                R"("params":{"name":"get_operation_status","arguments":{"operation_id":1}}})"
            )
        ),
        Test::EqualsJsonResponse(Test::ok_json_response_head, expected_cancelled_body)
    );
}
