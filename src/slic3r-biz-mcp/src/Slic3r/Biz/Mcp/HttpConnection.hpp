#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include "HttpRequestValidation.hpp"
#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/PendingRequest.hpp"
#include "Slic3r/Biz/Mcp/StreamableHttpTransport.hpp"

namespace Slic3r::Biz::Mcp {

class Server;

/**
 * @brief Serves the requests of one client connection, with all its methods on one thread. It
 * passes a request to the server and, while it waits for the answer from a sink, watches whether
 * the client disconnected and whether the tool operation takes too long. The answer is one JSON
 * response, or a stream of server sent events that ends with the response when the server sends
 * a notification first. After the answer is written, the next request is read.
 */
class HttpConnection : public std::enable_shared_from_this<HttpConnection>
{
public:
    HttpConnection(
        boost::asio::ip::tcp::socket&& socket,
        Server& server,
        const StreamableHttpTransportSettings& settings,
        const RequiredKey& required_key
    );

    void read_request();

    /**
     * @brief Ends the connection at once. A waiting request gets no response.
     */
    void close();

private:
    class ResponseSink;

    using Clock = std::chrono::steady_clock;

    void on_request_read(boost::beast::error_code error, std::size_t transferred_byte_count);

    /**
     * @brief Ends the connection of a client that is gone. Only this tells a waiting request about
     * it, which cancels the operation of a modern request. A failed write calls it too, because a
     * client that closes while an answer is written can in rare cases be seen there before the
     * disconnect watch sees it.
     */
    void on_client_gone();
    void handle_request();
    void write_response(HttpResponse response);
    void on_answer_written(boost::beast::error_code error, bool is_connection_kept);

    void watch_for_disconnect();
    void on_disconnect_watch_finished(boost::beast::error_code error);

    void wait_for_tool_start();
    void wait_for_silence_limit();
    void wait_for_keep_alive_time();

    void on_notification(std::uint64_t request_number, std::string message);
    void on_response(std::uint64_t request_number, Response response);
    void on_exchange_closed(std::uint64_t request_number);
    void stop_waiting_for_response();

    void start_event_stream();
    void write_event(std::string event);
    void write_next_event();
    void end_event_stream();

    boost::beast::tcp_stream m_stream;
    boost::beast::flat_buffer m_buffer;
    /// The parser can be used for one request only.
    std::optional<boost::beast::http::request_parser<boost::beast::http::string_body>>
        m_request_parser;
    HttpResponse m_response;
    Server& m_server;
    const StreamableHttpTransportSettings m_settings;
    /// Owned by the transport, which outlives the thread of every connection.
    const RequiredKey& m_required_key;

    /// Tells apart the answers to the current request from late answers to an earlier one.
    std::uint64_t m_request_number{0};
    bool m_is_waiting_for_response{false};
    std::shared_ptr<PendingRequest> m_pending_request;
    Clock::time_point m_last_message_time;
    bool m_is_tool_start_checked{false};
    boost::asio::steady_timer m_pending_request_timer;

    bool m_is_watching_for_disconnect{false};
    bool m_is_next_request_waiting_for_watch{false};

    /// The header of the event stream and its serializer must live until the header is written.
    std::optional<boost::beast::http::response<boost::beast::http::empty_body>>
        m_event_stream_header;
    std::optional<boost::beast::http::response_serializer<boost::beast::http::empty_body>>
        m_event_stream_header_serializer;
    bool m_is_event_stream_open{false};
    bool m_is_event_stream_ending{false};
    bool m_is_writing_event{false};
    std::deque<std::string> m_events_to_write;
    boost::asio::steady_timer m_keep_alive_timer;
};

} // namespace Slic3r::Biz::Mcp
