#include <catch2/catch_test_macros.hpp>

#include <map>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Biz/Mcp/StreamableHttpTransport.hpp"
#include "Slic3r/Biz/Mcp/TestTools.hpp"

using namespace Slic3r::Biz::Mcp;

namespace asio  = boost::asio;
namespace beast = boost::beast;
namespace http  = beast::http;
using tcp       = asio::ip::tcp;

namespace {

constexpr const char* ping_request = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";

using HttpHeaders = std::map<std::string, std::string>;

http::response<http::string_body> send_http_request(
    const std::uint16_t port,
    const http::verb method,
    const std::string& target,
    const std::string& body,
    const HttpHeaders& headers = {{"Content-Type", "application/json"}}
)
{
    asio::io_context io_context;
    beast::tcp_stream stream{io_context};
    stream.connect(tcp::endpoint{asio::ip::address_v4::loopback(), port});

    http::request<http::string_body> request{method, target, 11};
    request.set(http::field::host, "127.0.0.1:" + std::to_string(port));
    for (const auto& [header_name, header_value] : headers) {
        request.set(header_name, header_value);
    }

    request.body() = body;
    request.prepare_payload();
    http::write(stream, request);

    beast::flat_buffer buffer;
    http::response<http::string_body> response;
    http::read(stream, buffer, response);
    return response;
}

constexpr const char* work_request =
    R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"work"}})";

struct StreamableHttpTransportFixture
{
    StreamableHttpTransportFixture()
    {
        REQUIRE(streamable_http_transport.start(port).has_value());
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
    StreamableHttpTransport streamable_http_transport{
        server,
        transport_listener,
        StreamableHttpTransportSettings{
            .tool_start_timeout  = std::chrono::milliseconds(50),
            .silence_limit       = std::chrono::milliseconds(150),
            .keep_alive_interval = std::chrono::milliseconds(20),
        }
    };
    std::uint16_t port{Test::find_free_port()};
};

const HttpHeaders event_stream_headers{
    {"Content-Type", "application/json"},
    {"Accept", "application/json, text/event-stream"}
};

std::string make_call_tool_request_with_progress_token(const std::string& tool_name)
{
    return nlohmann::json{
        {"jsonrpc", "2.0"},
        {"id", 1},
        {"method", "tools/call"},
        {"params", {{"name", tool_name}, {"_meta", {{"progressToken", "token"}}}}}
    }.dump();
}

/**
 * @brief Splits the body of an event stream to the JSON messages of its events.
 */
std::vector<nlohmann::json> parse_event_stream(const std::string& body)
{
    constexpr std::string_view event_prefix = "event: message\ndata: ";

    std::vector<nlohmann::json> messages;
    std::size_t event_position = body.find(event_prefix);
    while (event_position != std::string::npos) {
        const std::size_t data_position = event_position + event_prefix.size();
        const std::size_t data_end      = body.find("\n\n", data_position);
        messages.push_back(
            nlohmann::json::parse(body.substr(data_position, data_end - data_position))
        );
        event_position = body.find(event_prefix, data_end);
    }

    return messages;
}

/**
 * @brief A connection of a client that sends pings one after another.
 */
struct PingConnection
{
    explicit PingConnection(const std::uint16_t port)
    {
        stream.connect(tcp::endpoint{asio::ip::address_v4::loopback(), port});
    }

    /**
     * @brief Sends a ping with the given Authorization header, or without it when it is empty.
     */
    http::response<http::string_body> send_ping(const std::string& authorization)
    {
        http::request<http::string_body> request{http::verb::post, "/mcp", 11};
        request.set(http::field::host, "127.0.0.1");
        request.set(http::field::content_type, "application/json");
        if (!authorization.empty()) {
            request.set(http::field::authorization, authorization);
        }

        request.body() = ping_request;
        request.prepare_payload();
        http::write(stream, request);

        beast::flat_buffer buffer;
        http::response<http::string_body> response;
        http::read(stream, buffer, response);
        return response;
    }

    asio::io_context io_context;
    beast::tcp_stream stream{io_context};
};

} // namespace

TEST_CASE_METHOD(
    StreamableHttpTransportFixture,
    "MCP Streamable HTTP transport stops while a request waits for a tool",
    "[Mcp]"
)
{
    asio::io_context io_context;
    beast::tcp_stream stream{io_context};
    stream.connect(tcp::endpoint{asio::ip::address_v4::loopback(), port});

    http::request<http::string_body> request{http::verb::post, "/mcp", 11};
    request.set(http::field::host, "127.0.0.1");
    request.set(http::field::content_type, "application/json");
    request.body() = work_request;
    request.prepare_payload();
    http::write(stream, request);

    streamable_http_transport.stop();

    beast::flat_buffer buffer;
    http::response<http::string_body> response;
    beast::error_code error;
    http::read(stream, buffer, response, error);
    CHECK(error);
    // The stop was asked for, so it is no news for the owner of the transport.
    CHECK(transport_listener.stop_count == 0);
}

TEST_CASE_METHOD(
    StreamableHttpTransportFixture,
    "MCP Streamable HTTP transport keeps an event stream alive and ends it when the tool "
    "operation takes long",
    "[Mcp]"
)
{
    const http::response<http::string_body> response = send_http_request(
        port,
        http::verb::post,
        "/mcp",
        make_call_tool_request_with_progress_token("stall"),
        event_stream_headers
    );

    CHECK(response.body().find(": keep-alive") != std::string::npos);

    const std::vector<nlohmann::json> messages = parse_event_stream(response.body());
    REQUIRE(messages.size() == 2);
    CHECK(messages[0]["method"] == "notifications/progress");
    const nlohmann::json running_state =
        nlohmann::json::parse(messages[1]["result"]["content"][0]["text"].get<std::string>());
    CHECK(running_state["status"] == "running");
}

TEST_CASE_METHOD(
    StreamableHttpTransportFixture,
    "MCP Streamable HTTP transport serves the next request after an event stream",
    "[Mcp]"
)
{
    asio::io_context io_context;
    beast::tcp_stream stream{io_context};
    stream.connect(tcp::endpoint{asio::ip::address_v4::loopback(), port});

    const std::vector<std::string> request_bodies{
        make_call_tool_request_with_progress_token("count"),
        std::string(ping_request)
    };
    for (const std::string& request_body : request_bodies) {
        http::request<http::string_body> request{http::verb::post, "/mcp", 11};
        request.set(http::field::host, "127.0.0.1");
        request.set(http::field::content_type, "application/json");
        request.set(http::field::accept, "application/json, text/event-stream");
        request.body() = request_body;
        request.prepare_payload();
        http::write(stream, request);

        beast::flat_buffer buffer;
        http::response<http::string_body> response;
        http::read(stream, buffer, response);
        CHECK(response.result() == http::status::ok);
    }
}

TEST_CASE_METHOD(
    StreamableHttpTransportFixture,
    "MCP Streamable HTTP transport requires the API key as a Bearer token",
    "[Mcp]"
)
{
    streamable_http_transport.set_required_key("secret");
    PingConnection connection{port};

    const http::response<http::string_body> response_without_header = connection.send_ping({});
    CHECK(response_without_header.result() == http::status::unauthorized);
    CHECK(response_without_header[http::field::www_authenticate] == "Bearer");

    const http::response<http::string_body> response_to_other_scheme =
        connection.send_ping("Basic c2VjcmV0");
    CHECK(response_to_other_scheme.result() == http::status::unauthorized);
    CHECK(response_to_other_scheme[http::field::www_authenticate] == "Bearer");

    const std::string invalid_token_challenge = "Bearer error=\"invalid_token\"";
    // The start of the key and the key with more after it are wrong too.
    const std::vector<std::string> wrong_credentials_list{
        "Bearer other",
        "Bearer secre",
        "Bearer secrets",
    };
    for (const std::string& wrong_credentials : wrong_credentials_list) {
        const http::response<http::string_body> response_to_wrong_token =
            connection.send_ping(wrong_credentials);
        CHECK(response_to_wrong_token.result() == http::status::unauthorized);
        CHECK(response_to_wrong_token[http::field::www_authenticate] == invalid_token_challenge);
    }

    CHECK(connection.send_ping("Bearer secret").result() == http::status::ok);
    CHECK(connection.send_ping("bearer secret").result() == http::status::ok);
}

TEST_CASE_METHOD(
    StreamableHttpTransportFixture,
    "MCP Streamable HTTP transport checks a changed key from the next request",
    "[Mcp]"
)
{
    streamable_http_transport.set_required_key("old");
    PingConnection connection{port};
    REQUIRE(connection.send_ping("Bearer old").result() == http::status::ok);

    streamable_http_transport.set_required_key("new");
    CHECK(connection.send_ping("Bearer old").result() == http::status::unauthorized);
    CHECK(connection.send_ping("Bearer new").result() == http::status::ok);

    streamable_http_transport.set_required_key(std::string());
    CHECK(connection.send_ping({}).result() == http::status::unauthorized);

    streamable_http_transport.set_required_key(std::nullopt);
    CHECK(connection.send_ping({}).result() == http::status::ok);
}
