#include "HttpConnection.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/write.hpp>

#include "HttpEntry.hpp"

namespace Slic3r::Biz::Mcp {

namespace asio  = boost::asio;
namespace beast = boost::beast;
namespace http  = beast::http;
using tcp       = asio::ip::tcp;

namespace {

constexpr std::uint64_t max_request_body_size = 8 * 1024 * 1024;
constexpr std::chrono::minutes idle_connection_timeout{10};
constexpr std::chrono::seconds write_timeout{30};
constexpr unsigned first_http_version_with_chunks = 11;

// A comment line, which clients ignore. It only shows that the stream is alive.
constexpr std::string_view server_sent_keep_alive = ": keep-alive\n\n";

/**
 * @brief Wraps one protocol message into a server sent event. The message must be a single line.
 */
std::string make_server_sent_event(const std::string_view message)
{
    std::string event = "event: message\ndata: ";
    event.append(message);
    event.append("\n\n");
    return event;
}

/**
 * @brief Tells whether the client can get notifications as server sent events before the response.
 */
bool accepts_event_stream(const HttpRequest& request)
{
    return request.version() >= first_http_version_with_chunks
        && boost::algorithm::icontains(request[http::field::accept], "text/event-stream");
}

std::optional<std::string> find_header(const HttpRequest& request, const std::string_view name)
{
    const auto header_iterator = request.find(name);
    if (header_iterator == request.end()) {
        return std::nullopt;
    }

    return std::string(header_iterator->value());
}

bool is_header_repeated(const HttpRequest& request, const std::string_view name)
{
    return request.count(name) > 1;
}

} // namespace

/**
 * @brief Brings the answers of the server from any thread to the thread of the connection.
 */
class HttpConnection::ResponseSink final : public IResponseSink
{
public:
    ResponseSink(std::shared_ptr<HttpConnection> connection, const std::uint64_t request_number) :
        m_connection(std::move(connection)),
        m_request_number(request_number)
    {}

    void send_notification(std::string message) override
    {
        asio::post(
            m_connection->m_stream.get_executor(),
            [connection     = m_connection,
             request_number = m_request_number,
             message        = std::move(message)]() mutable
            { connection->on_notification(request_number, std::move(message)); }
        );
    }

    void send_response(Response response) override
    {
        asio::post(
            m_connection->m_stream.get_executor(),
            [connection     = m_connection,
             request_number = m_request_number,
             response       = std::move(response)]() mutable
            { connection->on_response(request_number, std::move(response)); }
        );
    }

    void close_without_response() override
    {
        asio::post(
            m_connection->m_stream.get_executor(),
            [connection = m_connection, request_number = m_request_number]()
            { connection->on_exchange_closed(request_number); }
        );
    }

private:
    /// Owned, so that the connection lives until the answer to its request arrives.
    const std::shared_ptr<HttpConnection> m_connection;
    const std::uint64_t m_request_number;
};

HttpConnection::HttpConnection(
    tcp::socket&& socket,
    Server& server,
    const StreamableHttpTransportSettings& settings,
    const RequiredKey& required_key
) :
    m_stream(std::move(socket)),
    m_server(server),
    m_settings(settings),
    m_required_key(required_key),
    m_pending_request_timer(m_stream.get_executor()),
    m_keep_alive_timer(m_stream.get_executor())
{}

void HttpConnection::read_request()
{
    m_request_parser.emplace();
    m_request_parser->body_limit(max_request_body_size);
    m_stream.expires_after(idle_connection_timeout);
    http::async_read(
        m_stream,
        m_buffer,
        *m_request_parser,
        beast::bind_front_handler(&HttpConnection::on_request_read, shared_from_this())
    );
}

void HttpConnection::close()
{
    if (m_pending_request != nullptr) {
        m_pending_request->detach();
    }

    stop_waiting_for_response();
    m_is_event_stream_open = false;
    m_keep_alive_timer.cancel();
    m_events_to_write.clear();

    beast::error_code ignored_error;
    m_stream.socket().close(ignored_error);
}

void HttpConnection::on_client_gone()
{
    if (m_pending_request != nullptr) {
        m_pending_request->on_client_disconnected();
    }

    close();
}

void HttpConnection::on_request_read(const beast::error_code error, std::size_t)
{
    if (error) {
        // The client closed the connection, was idle too long or did not send valid HTTP.
        close();
        return;
    }

    handle_request();
}

void HttpConnection::handle_request()
{
    const HttpRequest& request = m_request_parser->get();
    if (std::optional<HttpResponse> error_response =
            find_http_request_error(request, m_required_key.get()))
    {
        write_response(std::move(*error_response));
        return;
    }

    ++m_request_number;
    m_is_waiting_for_response = true;
    m_stream.expires_never();

    const std::shared_ptr<ResponseSink> response_sink =
        std::make_shared<ResponseSink>(shared_from_this(), m_request_number);
    m_pending_request = serve_inbound_http_request(
        m_server,
        InboundHttpRequest{
            .body                    = request.body(),
            .accepts_event_stream    = accepts_event_stream(request),
            .protocol_version_header = find_header(request, protocol_version_header_name),
            .mcp_method_header       = find_header(request, mcp_method_header_name),
            .mcp_name_header         = find_header(request, mcp_name_header_name),
            .is_protocol_version_header_repeated =
                is_header_repeated(request, protocol_version_header_name),
            .is_mcp_method_header_repeated = is_header_repeated(request, mcp_method_header_name),
            .is_mcp_name_header_repeated   = is_header_repeated(request, mcp_name_header_name),
        },
        response_sink
    );
    if (m_pending_request != nullptr) {
        m_last_message_time = Clock::now();
        watch_for_disconnect();
        wait_for_tool_start();
    }
}

void HttpConnection::write_response(HttpResponse response)
{
    m_response = std::move(response);
    m_stream.expires_after(write_timeout);
    http::async_write(
        m_stream,
        m_response,
        [connection = shared_from_this()](const beast::error_code error, std::size_t)
        { connection->on_answer_written(error, connection->m_response.keep_alive()); }
    );
}

void HttpConnection::on_answer_written(const beast::error_code error, const bool is_connection_kept)
{
    if (error) {
        on_client_gone();
        return;
    }

    if (!is_connection_kept) {
        // Only tells the client that nothing more comes. Closing the socket at once could
        // destroy the answer before the client reads it.
        beast::error_code ignored_error;
        m_stream.socket().shutdown(tcp::socket::shutdown_send, ignored_error);
        return;
    }

    if (m_is_watching_for_disconnect) {
        // Only one read may run at a time, so the next request has to wait for the watch to end.
        m_is_next_request_waiting_for_watch = true;
        beast::error_code ignored_error;
        m_stream.socket().cancel(ignored_error);
        return;
    }

    read_request();
}

void HttpConnection::watch_for_disconnect()
{
    // Waiting does not consume the data, so a request sent ahead is still read later.
    m_is_watching_for_disconnect = true;
    m_stream.socket().async_wait(
        tcp::socket::wait_read,
        beast::bind_front_handler(&HttpConnection::on_disconnect_watch_finished, shared_from_this())
    );
}

void HttpConnection::on_disconnect_watch_finished(const beast::error_code error)
{
    m_is_watching_for_disconnect = false;
    if (m_is_next_request_waiting_for_watch) {
        m_is_next_request_waiting_for_watch = false;
        read_request();
        return;
    }

    if (error == asio::error::operation_aborted) {
        return;
    }

    // The wait only says that something happened. A peek tells what it was and consumes nothing.
    beast::error_code peek_error = error;
    if (!peek_error) {
        m_stream.socket().non_blocking(true, peek_error);
    }

    if (!peek_error) {
        char peeked_byte = 0;
        m_stream.socket()
            .receive(asio::buffer(&peeked_byte, 1), tcp::socket::message_peek, peek_error);
    }

    if (!peek_error) {
        // The client sent the next request ahead. It is read after the answer to this one.
        return;
    }

    if (peek_error == asio::error::would_block) {
        watch_for_disconnect();
        return;
    }

    on_client_gone();
}

void HttpConnection::wait_for_tool_start()
{
    m_is_tool_start_checked = false;
    m_pending_request_timer.expires_at(m_last_message_time + m_settings.tool_start_timeout);
    m_pending_request_timer.async_wait(
        [connection = shared_from_this()](const beast::error_code error)
        {
            if (error || connection->m_pending_request == nullptr) {
                return;
            }

            connection->m_pending_request->abandon_tool_operation_that_did_not_start();
            connection->m_is_tool_start_checked = true;
            connection->wait_for_silence_limit();
        }
    );
}

void HttpConnection::wait_for_silence_limit()
{
    m_pending_request_timer.expires_at(m_last_message_time + m_settings.silence_limit);
    m_pending_request_timer.async_wait(
        [connection = shared_from_this()](const beast::error_code error)
        {
            if (error || connection->m_pending_request == nullptr) {
                return;
            }

            connection->m_pending_request->answer_still_running();
        }
    );
}

void HttpConnection::wait_for_keep_alive_time()
{
    m_keep_alive_timer.expires_after(m_settings.keep_alive_interval);
    m_keep_alive_timer.async_wait(
        [connection = shared_from_this()](const beast::error_code error)
        {
            if (error || !connection->m_is_event_stream_open) {
                return;
            }

            connection->write_event(std::string(server_sent_keep_alive));
            connection->wait_for_keep_alive_time();
        }
    );
}

void HttpConnection::on_notification(const std::uint64_t request_number, std::string message)
{
    if (!m_is_waiting_for_response || request_number != m_request_number) {
        return;
    }

    if (!m_is_event_stream_open) {
        start_event_stream();
    }

    write_event(make_server_sent_event(message));

    // The client just heard from the server, so the silence is measured again from now.
    m_last_message_time = Clock::now();
    if (m_is_tool_start_checked) {
        wait_for_silence_limit();
    }
}

void HttpConnection::on_response(const std::uint64_t request_number, Response response)
{
    if (!m_is_waiting_for_response || request_number != m_request_number) {
        return;
    }

    stop_waiting_for_response();

    if (m_is_event_stream_open) {
        write_event(make_server_sent_event(response.body));
        end_event_stream();
        return;
    }

    const HttpRequest& request = m_request_parser->get();
    const std::string_view content_type =
        response.content_type == ResponseContentType::PlainText ? "text/plain" : "application/json";
    switch (response.status) {
    case ResponseStatus::Ok:
        write_response(
            make_http_response(request, http::status::ok, std::move(response.body), content_type)
        );
        return;
    case ResponseStatus::Accepted:
        write_response(make_http_response(request, http::status::accepted));
        return;
    case ResponseStatus::BadRequest:
        write_response(make_http_response(
            request,
            http::status::bad_request,
            std::move(response.body),
            content_type
        ));
        return;
    case ResponseStatus::NotFound:
        write_response(make_http_response(
            request,
            http::status::not_found,
            std::move(response.body),
            content_type
        ));
        return;
    }
}

void HttpConnection::on_exchange_closed(const std::uint64_t request_number)
{
    if (!m_is_waiting_for_response || request_number != m_request_number) {
        return;
    }

    // The client cancelled the request and expects no response.
    if (m_is_event_stream_open) {
        stop_waiting_for_response();
        end_event_stream();
    } else {
        close();
    }
}

void HttpConnection::stop_waiting_for_response()
{
    m_is_waiting_for_response = false;
    m_pending_request         = nullptr;
    m_pending_request_timer.cancel();
}

void HttpConnection::start_event_stream()
{
    const HttpRequest& request = m_request_parser->get();
    m_event_stream_header.emplace(http::status::ok, request.version());
    m_event_stream_header->set(http::field::content_type, "text/event-stream");
    m_event_stream_header->set(http::field::cache_control, "no-store");
    // A proxy that buffers responses passes each event on at once.
    m_event_stream_header->set("X-Accel-Buffering", "no");
    m_event_stream_header->keep_alive(request.keep_alive());
    m_event_stream_header->chunked(true);
    m_event_stream_header_serializer.emplace(*m_event_stream_header);

    m_is_event_stream_open   = true;
    m_is_event_stream_ending = false;
    m_is_writing_event       = true;
    m_stream.expires_after(write_timeout);
    http::async_write_header(
        m_stream,
        *m_event_stream_header_serializer,
        [connection = shared_from_this()](const beast::error_code error, std::size_t)
        {
            connection->m_is_writing_event = false;
            if (error) {
                connection->on_client_gone();
                return;
            }

            connection->write_next_event();
        }
    );
    wait_for_keep_alive_time();
}

void HttpConnection::write_event(std::string event)
{
    m_events_to_write.push_back(std::move(event));
    if (!m_is_writing_event) {
        write_next_event();
    }
}

void HttpConnection::write_next_event()
{
    if (!m_is_event_stream_open) {
        return;
    }

    const auto on_chunk_written =
        [connection = shared_from_this()](const beast::error_code error, std::size_t)
    {
        connection->m_is_writing_event = false;
        if (error) {
            connection->on_client_gone();
            return;
        }

        if (!connection->m_events_to_write.empty()) {
            connection->m_events_to_write.pop_front();
        }

        connection->write_next_event();
    };

    if (!m_events_to_write.empty()) {
        m_is_writing_event = true;
        m_stream.expires_after(write_timeout);
        asio::async_write(
            m_stream,
            http::make_chunk(asio::buffer(m_events_to_write.front())),
            on_chunk_written
        );
        return;
    }

    if (m_is_event_stream_ending) {
        m_is_event_stream_open = false;
        m_keep_alive_timer.cancel();
        m_stream.expires_after(write_timeout);
        asio::async_write(
            m_stream,
            http::make_chunk_last(),
            [connection = shared_from_this()](const beast::error_code error, std::size_t)
            {
                connection
                    ->on_answer_written(error, connection->m_event_stream_header->keep_alive());
            }
        );
    }
}

void HttpConnection::end_event_stream()
{
    m_is_event_stream_ending = true;
    if (!m_is_writing_event) {
        write_next_event();
    }
}

} // namespace Slic3r::Biz::Mcp
