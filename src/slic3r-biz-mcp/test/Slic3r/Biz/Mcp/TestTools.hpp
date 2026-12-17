#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/write.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/HttpEntry.hpp"
#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/IStreamableHttpTransportListener.hpp"
#include "Slic3r/Biz/Mcp/IToolExecutor.hpp"
#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"

namespace Slic3r::Biz::Mcp::Test {

/**
 * @brief Runs the tool handler directly on the calling thread.
 */
class InlineToolExecutor final : public IToolExecutor
{
public:
    void start_tool_operation(
        const Tool& tool,
        nlohmann::json arguments,
        std::shared_ptr<ToolOperation> tool_operation
    ) override
    {
        if (!tool_operation->try_start()) {
            return;
        }

        if (const SynchronousToolHandler* handler =
                std::get_if<SynchronousToolHandler>(&tool.handler))
        {
            tool_operation->complete((*handler)(arguments));
        } else {
            std::get<AsynchronousToolHandler>(tool.handler)(arguments, tool_operation);
        }
    }

    void cancel_tool_operation(std::shared_ptr<ToolOperation> tool_operation) override
    {
        tool_operation->cancel();
    }
};

/**
 * @brief Never starts a tool, like an application that is busy. It cancels on the calling thread.
 */
class BusyToolExecutor final : public IToolExecutor
{
public:
    void start_tool_operation(const Tool&, nlohmann::json, std::shared_ptr<ToolOperation>) override
    {}

    void cancel_tool_operation(std::shared_ptr<ToolOperation> tool_operation) override
    {
        tool_operation->cancel();
    }
};

/**
 * @brief Remembers what the server sent.
 */
class CollectingResponseSink final : public IResponseSink
{
public:
    void send_notification(std::string message) override
    {
        notification_messages.push_back(std::move(message));
    }

    void send_response(Response response_to_send) override
    {
        response = std::move(response_to_send);
    }

    void close_without_response() override
    {
        is_closed_without_response = true;
    }

    std::vector<std::string> notification_messages;
    std::optional<Response> response;
    bool is_closed_without_response{false};
};

/**
 * @brief What the server sent for one message, and the request that waits for a tool.
 */
struct Exchange
{
    std::shared_ptr<CollectingResponseSink> response_sink;
    /// Null when nothing waits for a tool.
    std::shared_ptr<PendingRequest> pending_request;
};

/**
 * @brief Passes one request to the server the way the HTTP entry does.
 */
inline Exchange exchange(Server& server, const InboundHttpRequest& http_request)
{
    Exchange server_exchange{.response_sink = std::make_shared<CollectingResponseSink>()};
    server_exchange.pending_request =
        serve_inbound_http_request(server, http_request, server_exchange.response_sink);
    return server_exchange;
}

/**
 * @brief Passes the text of one message without headers to the server the way the HTTP entry does.
 *
 * @param accepts_event_stream True for a client that can get notifications before the response.
 */
inline Exchange
exchange(Server& server, const std::string_view message, const bool accepts_event_stream)
{
    return exchange(
        server,
        InboundHttpRequest{.body = message, .accepts_event_stream = accepts_event_stream}
    );
}

/**
 * @brief Counts the stops that a transport reports from its I/O thread.
 */
struct CountingTransportListener final : IStreamableHttpTransportListener
{
    void on_streamable_http_transport_stopped(const std::string&) override
    {
        ++stop_count;
    }

    std::atomic<int> stop_count{0};
};

inline std::uint16_t find_free_port()
{
    boost::asio::io_context io_context;
    boost::asio::ip::tcp::acceptor acceptor{
        io_context,
        boost::asio::ip::tcp::endpoint{boost::asio::ip::address_v4::loopback(), 0}
    };
    return acceptor.local_endpoint().port();
}

/**
 * @brief Makes tools for the tests. The tool work runs until a test completes work_tool_operation.
 */
inline ToolRegistry make_tool_registry(std::shared_ptr<ToolOperation>& work_tool_operation)
{
    ToolRegistry tool_registry;
    tool_registry.register_tool(
        Tool{
            .name        = "echo",
            .title       = "Echo",
            .description = "Returns the given text.",
            .parameters  = {ToolParameter{
                 .name         = "text",
                 .description  = "Text to return.",
                 .value_schema = string_value(),
                 .required     = true,
            }},
            .annotations = {.read_only_hint = true, .idempotent_hint = true},
            .handler     = [](const nlohmann::json& arguments)
            { return CallToolResult::success(arguments); },
        }
    );
    tool_registry.register_tool(
        Tool{
            .name        = "fail",
            .title       = "Fail",
            .description = "Always fails.",
            .annotations = {.destructive_hint = true},
            .handler = [](const nlohmann::json&) { return CallToolResult::error("It failed."); },
        }
    );
    tool_registry.register_tool(
        Tool{
            .name        = "work",
            .title       = "Work",
            .description = "Works until the test finishes it.",
            .handler =
                [&work_tool_operation](
                    const nlohmann::json&,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { work_tool_operation = tool_operation; },
        }
    );
    tool_registry.register_tool(
        Tool{
            .name        = "count",
            .title       = "Count",
            .description = "Reports progress and finishes.",
            .handler =
                [](const nlohmann::json&, const std::shared_ptr<ToolOperation>& tool_operation)
            {
                tool_operation->report_progress(ToolProgress{.progress = 1.0, .total = 2.0});
                tool_operation->complete(CallToolResult::success({{"count", 2}}));
            },
        }
    );
    tool_registry.register_tool(
        Tool{
            .name        = "picture",
            .title       = "Picture",
            .description = "Returns the given bytes as an image.",
            .parameters  = {ToolParameter{
                 .name         = "bytes",
                 .description  = "Bytes of the image.",
                 .value_schema = string_value(),
                 .required     = true,
            }},
            .annotations = {.read_only_hint = true, .idempotent_hint = true},
            .handler     = [](const nlohmann::json& arguments)
            {
                CallToolResult result = CallToolResult::success({{"width", 1}});
                result.content.push_back(
                    ImageContent{
                        .bytes     = arguments.at("bytes").get<std::string>(),
                        .mime_type = "image/png",
                    }
                );
                return result;
            },
        }
    );
    tool_registry.register_tool(
        Tool{
            .name        = "stall",
            .title       = "Stall",
            .description = "Reports progress and never finishes.",
            .handler =
                [](const nlohmann::json&, const std::shared_ptr<ToolOperation>& tool_operation)
            { tool_operation->report_progress(ToolProgress{.progress = 1.0}); },
        }
    );
    return tool_registry;
}

/**
 * @brief Makes a tool that reports progress and runs until it is cancelled.
 */
inline Tool make_hold_tool()
{
    // Like the slicing and view tools, it completes its operation when it is cancelled.
    return Tool{
        .name        = "hold",
        .title       = "Hold",
        .description = "Reports progress and runs until it is cancelled.",
        .handler = [](const nlohmann::json&, const std::shared_ptr<ToolOperation>& tool_operation)
        {
            tool_operation->set_cancellation_handler(
                [weak_tool_operation = std::weak_ptr<ToolOperation>(tool_operation)]()
                {
                    if (const std::shared_ptr<ToolOperation> cancelled_tool_operation =
                            weak_tool_operation.lock())
                    {
                        cancelled_tool_operation->complete(
                            CallToolResult::error("The operation was cancelled.")
                        );
                    }
                }
            );
            tool_operation->report_progress(ToolProgress{.progress = 1.0});
        },
    };
}

/**
 * @brief Makes the bytes of an HTTP message whose last header is the length of its body.
 *
 * @param head The start line and the headers before the length, each one ended by a line break.
 */
inline std::string make_http_message(const std::string_view head, const std::string_view body)
{
    return std::string(head)
        + "Content-Length: "
        + std::to_string(body.size())
        + "\r\n\r\n"
        + std::string(body);
}

/**
 * @brief Makes the bytes of a request with a JSON body that a client posts to the endpoint.
 *
 * @param extra_headers More header lines, each one ended by a line break.
 */
inline std::string
make_post_request(const std::string_view body, const std::string_view extra_headers = {})
{
    return make_http_message(
        "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
            + std::string(extra_headers),
        body
    );
}

/**
 * @brief A connection of a client that sends bytes and reads the bytes of the server as they came.
 */
class RawHttpConnection
{
public:
    explicit RawHttpConnection(const std::uint16_t port)
    {
        m_socket.connect(
            boost::asio::ip::tcp::endpoint{boost::asio::ip::address_v4::loopback(), port}
        );
    }

    void send(const std::string& bytes)
    {
        boost::asio::write(m_socket, boost::asio::buffer(bytes));
    }

    /**
     * @brief Reads up to the end of the given text and returns the bytes with the text.
     */
    std::string read_until(const std::string_view end_text)
    {
        const std::size_t byte_count = boost::asio::
            read_until(m_socket, boost::asio::dynamic_buffer(m_unread_bytes), end_text);
        std::string bytes = m_unread_bytes.substr(0, byte_count);
        m_unread_bytes.erase(0, byte_count);
        return bytes;
    }

    /**
     * @brief Reads one response, whose body has a known length or comes in chunks.
     */
    std::string read_response()
    {
        std::string response = read_until("\r\n\r\n");
        if (response.find("Transfer-Encoding: chunked\r\n") != std::string::npos) {
            return response + read_until("\r\n0\r\n\r\n");
        }

        constexpr std::string_view length_field = "Content-Length: ";
        const std::size_t length_position       = response.find(length_field) + length_field.size();
        const std::size_t body_size             = std::stoul(response.substr(
            length_position,
            response.find("\r\n", length_position) - length_position
        ));
        if (m_unread_bytes.size() < body_size) {
            boost::asio::read(
                m_socket,
                boost::asio::dynamic_buffer(m_unread_bytes),
                boost::asio::transfer_exactly(body_size - m_unread_bytes.size())
            );
        }

        response += m_unread_bytes.substr(0, body_size);
        m_unread_bytes.erase(0, body_size);
        return response;
    }

    /**
     * @brief Reads until the server closes the connection and returns the bytes that came before.
     */
    std::string read_until_closed()
    {
        boost::system::error_code ignored_error;
        boost::asio::read(m_socket, boost::asio::dynamic_buffer(m_unread_bytes), ignored_error);
        return std::exchange(m_unread_bytes, {});
    }

private:
    boost::asio::io_context m_io_context;
    boost::asio::ip::tcp::socket m_socket{m_io_context};
    /// Bytes that a read took from the socket beyond what it returned.
    std::string m_unread_bytes;
};

/**
 * @brief The status line and the headers of a successful JSON response before the length header.
 */
inline constexpr std::string_view ok_json_response_head =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: application/json\r\n";

/**
 * @brief The status line and the headers of an event stream, which sends every event in a chunk.
 */
inline constexpr std::string_view event_stream_head =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/event-stream\r\n"
    "Cache-Control: no-store\r\n"
    "X-Accel-Buffering: no\r\n"
    "Transfer-Encoding: chunked\r\n"
    "\r\n";

/**
 * @brief Parses the text of a JSON message for a comparison of values. A text of a tool result that
 * holds a JSON object or array becomes that value. A message that is not JSON and a text of a tool
 * result that is not a string never compare equal.
 */
inline nlohmann::json parse_json_message(const std::string_view message_text)
{
    nlohmann::json message = nlohmann::json::parse(message_text, nullptr, false);
    const nlohmann::json::json_pointer content_pointer("/result/content");
    if (!message.contains(content_pointer) || !message.at(content_pointer).is_array()) {
        return message;
    }

    for (nlohmann::json& content_item : message.at(content_pointer)) {
        if (!content_item.is_object() || !content_item.contains("text")) {
            continue;
        }

        nlohmann::json& text = content_item.at("text");
        if (!text.is_string()) {
            text = nlohmann::json(nlohmann::json::value_t::discarded);
            continue;
        }

        nlohmann::json text_value =
            nlohmann::json::parse(text.get_ref<const std::string&>(), nullptr, false);
        if (text_value.is_object() || text_value.is_array()) {
            text = std::move(text_value);
        }
    }

    return message;
}

/**
 * @brief Matches the text of a JSON message whose value equals the expected message.
 */
class EqualsJsonMessage final : public Catch::Matchers::MatcherBase<std::string>
{
public:
    explicit EqualsJsonMessage(nlohmann::json expected_message) :
        m_expected_message(std::move(expected_message))
    {}

    bool match(const std::string& message_text) const override
    {
        const nlohmann::json message = parse_json_message(message_text);
        m_patch                      = nlohmann::json::diff(message, m_expected_message);
        return message == m_expected_message;
    }

    std::string describe() const override
    {
        return "equals the JSON message "
            + m_expected_message.dump(4)
            + "\nThe patch from the actual message to the expected one is "
            + m_patch.dump(4);
    }

private:
    nlohmann::json m_expected_message;
    /// The difference that the last match found.
    mutable nlohmann::json m_patch;
};

/**
 * @brief Matches the bytes of an HTTP response whose head is the expected bytes and whose body is a
 * JSON message with the expected value.
 */
class EqualsJsonResponse final : public Catch::Matchers::MatcherBase<std::string>
{
public:
    /**
     * @brief Expects the given head, then the length of the body as the last header and the body.
     *
     * @param head The status line and the headers before the length.
     */
    EqualsJsonResponse(const std::string_view head, nlohmann::json expected_body) :
        m_head(head),
        m_body_matcher(std::move(expected_body))
    {}

    bool match(const std::string& response) const override
    {
        const std::size_t head_end = response.find("\r\n\r\n");
        const std::string body =
            head_end == std::string::npos ? std::string() : response.substr(head_end + 4);
        const bool is_body_equal = m_body_matcher.match(body);
        return response == make_http_message(m_head, body) && is_body_equal;
    }

    std::string describe() const override
    {
        return "has the head "
            + m_head
            + "Content-Length of the body\nand a body that "
            + m_body_matcher.describe();
    }

private:
    std::string m_head;
    EqualsJsonMessage m_body_matcher;
};

/**
 * @brief Tells whether the bytes of an event stream end with its last chunk.
 */
enum class EventStreamEnd
{
    Ended,
    Open,
};

/**
 * @brief Matches the bytes of an event stream. The head and the frames of the chunks and the events
 * are compared as bytes, and the data of every event as a JSON message.
 */
class EqualsEventStream final : public Catch::Matchers::MatcherBase<std::string>
{
public:
    EqualsEventStream(
        std::vector<nlohmann::json> expected_messages,
        const EventStreamEnd expected_end
    ) :
        m_expected_messages(std::move(expected_messages)),
        m_expected_end(expected_end)
    {}

    bool match(const std::string& event_stream) const override
    {
        if (!event_stream.starts_with(event_stream_head)) {
            m_mismatch = "The head differs.";
            return false;
        }

        std::string_view unread_bytes = event_stream;
        unread_bytes.remove_prefix(event_stream_head.size());
        for (const nlohmann::json& expected_message : m_expected_messages) {
            const std::optional<std::string_view> data = take_event_data(unread_bytes);
            if (!data.has_value()) {
                m_mismatch = "An event is missing or its chunk or event frame differs.";
                return false;
            }

            const nlohmann::json message = parse_json_message(*data);
            if (message == expected_message) {
                continue;
            }

            m_mismatch = "The event with the data "
                + std::string(*data)
                + " differs by the patch "
                + nlohmann::json::diff(message, expected_message).dump(4);
            return false;
        }

        const std::string_view expected_rest =
            m_expected_end == EventStreamEnd::Ended ? "0\r\n\r\n" : "";
        if (unread_bytes != expected_rest) {
            m_mismatch = "The bytes after the expected events differ.";
            return false;
        }

        m_mismatch.clear();
        return true;
    }

    std::string describe() const override
    {
        return "is an event stream with the messages "
            + nlohmann::json(m_expected_messages).dump(4)
            + (m_expected_end == EventStreamEnd::Ended ? "\nand its last chunk\n" : "\n")
            + m_mismatch;
    }

private:
    /**
     * @brief Takes one chunk with one event from the start of the bytes.
     *
     * @return The data of the event, or nothing when the chunk or the event has another frame.
     */
    static std::optional<std::string_view> take_event_data(std::string_view& unread_bytes)
    {
        constexpr std::string_view event_start = "event: message\ndata: ";
        constexpr std::string_view event_end   = "\n\n";

        // The data is one line, so the first empty line ends the event and the chunk ends after it.
        const std::size_t size_end           = unread_bytes.find("\r\n");
        const std::size_t event_end_position = unread_bytes.find("\n\n\r\n");
        if (size_end == std::string_view::npos
            || event_end_position == std::string_view::npos
            || event_end_position < size_end)
        {
            return std::nullopt;
        }

        const std::string_view size_text = unread_bytes.substr(0, size_end);
        const std::string_view chunk =
            unread_bytes.substr(size_end + 2, event_end_position - size_end);
        unread_bytes.remove_prefix(event_end_position + 4);

        std::ostringstream expected_size_text;
        expected_size_text << std::hex << chunk.size();
        if (size_text != expected_size_text.str() || !chunk.starts_with(event_start)) {
            return std::nullopt;
        }

        const std::string_view data =
            chunk.substr(event_start.size(), chunk.size() - event_start.size() - event_end.size());
        if (data.find_first_of("\r\n") != std::string_view::npos) {
            return std::nullopt;
        }

        return data;
    }

    std::vector<nlohmann::json> m_expected_messages;
    EventStreamEnd m_expected_end;
    /// The first difference that the last match found.
    mutable std::string m_mismatch;
};

} // namespace Slic3r::Biz::Mcp::Test
