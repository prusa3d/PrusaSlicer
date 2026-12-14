#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <cstddef>
#include <string>
#include <string_view>

#include "Slic3r/Biz/Mcp/InboundHttpRequest.hpp"
#include "Slic3r/Biz/Mcp/JsonRpc.hpp"
#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Biz/Mcp/TestTools.hpp"

using namespace Slic3r::Biz::Mcp;

namespace {

struct HttpEntryFixture
{
    /**
     * @brief Passes a request with the given headers to the entry and returns its answer.
     */
    Response respond(const InboundHttpRequest& http_request)
    {
        const Test::Exchange server_exchange = Test::exchange(server, http_request);
        REQUIRE(server_exchange.response_sink->response.has_value());
        return *server_exchange.response_sink->response;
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
};

} // namespace

TEST_CASE_METHOD(
    HttpEntryFixture,
    "MCP HTTP entry does not pass a message that it refuses to the server",
    "[Mcp]"
)
{
    const Test::Exchange invalid_id = Test::exchange(
        server,
        R"({"jsonrpc":"2.0","id":null,"method":"tools/call","params":{"name":"work"}})",
        false
    );
    REQUIRE(invalid_id.response_sink->response.has_value());
    CHECK(invalid_id.response_sink->response->status == ResponseStatus::BadRequest);
    CHECK(invalid_id.pending_request == nullptr);

    const Test::Exchange other_tool_name = Test::exchange(
        server,
        InboundHttpRequest{
            .body = R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"work",)"
                    R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
                    R"("io.modelcontextprotocol/clientCapabilities":{}}}})",
            .protocol_version_header = "2026-07-28",
            .mcp_method_header       = "tools/call",
            .mcp_name_header         = "echo",
        }
    );
    REQUIRE(other_tool_name.response_sink->response.has_value());
    CHECK(other_tool_name.response_sink->response->status == ResponseStatus::BadRequest);
    CHECK(other_tool_name.pending_request == nullptr);

    CHECK(work_tool_operation == nullptr);
}

TEST_CASE_METHOD(
    HttpEntryFixture,
    "MCP HTTP entry answers the first problem of a modern request",
    "[Mcp]"
)
{
    constexpr std::string_view list_with_unsupported_claim =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{)"
        R"("io.modelcontextprotocol/protocolVersion":"v999.0.0",)"
        R"("io.modelcontextprotocol/clientCapabilities":{}}}})";

    // The revision is checked before the standard headers, which are all missing here.
    const Response unsupported = respond(InboundHttpRequest{.body = list_with_unsupported_claim});
    CHECK(nlohmann::json::parse(unsupported.body)["error"]["code"] == -32022);

    // A header that contradicts the body is found before the revision.
    const Response contradicted = respond(
        InboundHttpRequest{
            .body                    = list_with_unsupported_claim,
            .protocol_version_header = "2026-07-28",
        }
    );
    CHECK(nlohmann::json::parse(contradicted.body)["error"]["code"] == -32020);

    // The metadata is checked before the headers.
    constexpr std::string_view list_with_invalid_claim =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/list",)"
        R"("params":{"_meta":{"io.modelcontextprotocol/protocolVersion":5}}})";
    const Response invalid_meta = respond(
        InboundHttpRequest{
            .body                    = list_with_invalid_claim,
            .protocol_version_header = "2025-11-25",
        }
    );
    CHECK(nlohmann::json::parse(invalid_meta.body)["error"]["code"] == -32602);
}

TEST_CASE_METHOD(
    HttpEntryFixture,
    "MCP HTTP entry answers a deeply nested message with a parse error and never crashes",
    "[Mcp]"
)
{
    constexpr std::size_t depth  = 100000;
    const std::string deep_value = std::string(depth, '[') + std::string(depth, ']');

    const nlohmann::json parse_error = nlohmann::json::parse(R"({
        "error": {"code": -32700, "message": "Parse error"},
        "id": null,
        "jsonrpc": "2.0"
    })");

    for (const std::string& message :
         {deep_value,
          R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":)" + deep_value + "}",
          R"({"jsonrpc":"2.0","id":1,"method":"tools/call",)"
          R"("params":{"name":"echo","arguments":{"text":)"
              + deep_value
              + "}}}",
          R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":)"
              + deep_value
              + "}}",
          R"({"jsonrpc":"2.0","id":)" + deep_value + R"(,"method":"ping"})"})
    {
        const Response response = respond(InboundHttpRequest{.body = message});
        CHECK(response.status == ResponseStatus::BadRequest);
        CHECK_THAT(response.body, Test::EqualsJsonMessage(parse_error));
    }
}

TEST_CASE_METHOD(
    HttpEntryFixture,
    "MCP HTTP entry serves a message that nests as deep as it may",
    "[Mcp]"
)
{
    // The message and its params are the first two levels.
    const auto make_ping = [](const std::size_t array_depth)
    {
        return R"({"jsonrpc":"2.0","id":1,"method":"ping","params":{"x":)"
            + std::string(array_depth, '[')
            + std::string(array_depth, ']')
            + "}}";
    };
    const nlohmann::json pong =
        nlohmann::json::parse(R"({"id": 1, "jsonrpc": "2.0", "result": {}})");

    CHECK_THAT(
        respond(InboundHttpRequest{.body = make_ping(JsonRpc::max_message_depth - 2)}).body,
        Test::EqualsJsonMessage(pong)
    );
    CHECK(respond(InboundHttpRequest{.body = make_ping(JsonRpc::max_message_depth - 1)})
              .body.starts_with(R"({"error":{"code":-32700,)"));

    // Brackets in a string do not nest.
    const std::string brackets_in_string =
        R"({"jsonrpc":"2.0","id":1,"method":"ping",)"
        R"("params":{"x":")"
        + std::string(1000, '[')
        + R"(\"]"}})";
    CHECK_THAT(
        respond(InboundHttpRequest{.body = brackets_in_string}).body,
        Test::EqualsJsonMessage(pong)
    );
}
