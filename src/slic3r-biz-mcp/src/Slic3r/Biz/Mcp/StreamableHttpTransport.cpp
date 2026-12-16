#include "Slic3r/Biz/Mcp/StreamableHttpTransport.hpp"

#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/strand.hpp>
#include <fmt/format.h>
#include <jthread/JThread.hpp>

#include "HttpConnection.hpp"
#include "HttpRequestValidation.hpp"
#include "Slic3r/Biz/Mcp/IStreamableHttpTransportListener.hpp"
#include "Slic3r/Biz/Mcp/Server.hpp"

namespace Slic3r::Biz::Mcp {

namespace asio  = boost::asio;
namespace beast = boost::beast;
using tcp       = asio::ip::tcp;

namespace {

StreamableHttpTransportStartFailure find_start_failure(const beast::error_code& error)
{
    if (error == asio::error::address_in_use) {
        return StreamableHttpTransportStartFailure::PortInUse;
    }

    if (error == asio::error::access_denied) {
        return StreamableHttpTransportStartFailure::PortNotAllowed;
    }

    return StreamableHttpTransportStartFailure::Other;
}

} // namespace

/**
 * @brief Accepts the connections of clients on one port and serves them on its own I/O thread.
 */
class StreamableHttpTransport::Acceptor
{
public:
    Acceptor(
        Server& server,
        IStreamableHttpTransportListener& transport_listener,
        const StreamableHttpTransportSettings& settings,
        const RequiredKey& required_key
    ) :
        m_server(server),
        m_transport_listener(transport_listener),
        m_settings(settings),
        m_required_key(required_key)
    {}

    ~Acceptor()
    {
        if (!m_io_thread.joinable()) {
            return;
        }

        asio::post(
            m_io_context,
            [this]()
            {
                beast::error_code ignored_error;
                m_tcp_acceptor.close(ignored_error);
                for (const std::weak_ptr<HttpConnection>& weak_connection : m_connections) {
                    if (const std::shared_ptr<HttpConnection> connection = weak_connection.lock()) {
                        connection->close();
                    }
                }

                m_io_context.stop();
            }
        );
        m_io_thread.join();
    }

    tl::expected<void, StreamableHttpTransportStartError> listen(const std::uint16_t port)
    {
        const tcp::endpoint endpoint{asio::ip::address_v4::loopback(), port};

        beast::error_code error;
        m_tcp_acceptor.open(endpoint.protocol(), error);
#ifndef _WIN32
        // Not on Windows, where this option lets another application take a port that is in use.
        if (!error) {
            m_tcp_acceptor.set_option(asio::socket_base::reuse_address(true), error);
        }
#endif
        if (!error) {
            m_tcp_acceptor.bind(endpoint, error);
        }

        if (!error) {
            m_tcp_acceptor.listen(asio::socket_base::max_listen_connections, error);
        }

        if (error) {
            return tl::unexpected(
                StreamableHttpTransportStartError{
                    .failure = find_start_failure(error),
                    .message =
                        fmt::format("Can not listen on 127.0.0.1:{}. {}", port, error.message()),
                }
            );
        }

        accept_connection();
        m_io_thread = JThread::JThread([this]() { m_io_context.run(); });
        return {};
    }

private:
    void accept_connection()
    {
        m_tcp_acceptor.async_accept(
            asio::make_strand(m_io_context),
            [this](const beast::error_code error, tcp::socket socket)
            {
                if (error == asio::error::operation_aborted) {
                    return;
                }

                if (error) {
                    // Asio itself accepts again after an error of a single connection, so this
                    // error would come back at once.
                    beast::error_code ignored_error;
                    m_tcp_acceptor.close(ignored_error);
                    m_transport_listener.on_streamable_http_transport_stopped(error.message());
                    return;
                }

                std::erase_if(
                    m_connections,
                    [](const std::weak_ptr<HttpConnection>& weak_connection)
                    { return weak_connection.expired(); }
                );
                const std::shared_ptr<HttpConnection> connection = std::make_shared<
                    HttpConnection>(std::move(socket), m_server, m_settings, m_required_key);
                m_connections.push_back(connection);
                connection->read_request();
                accept_connection();
            }
        );
    }

    Server& m_server;
    IStreamableHttpTransportListener& m_transport_listener;
    const StreamableHttpTransportSettings m_settings;
    const RequiredKey& m_required_key;
    /// One thread runs everything, because a tool operation never blocks it.
    asio::io_context m_io_context{1};
    tcp::acceptor m_tcp_acceptor{m_io_context};
    /// Connections keep themselves alive while they have something to do.
    std::vector<std::weak_ptr<HttpConnection>> m_connections;
    JThread::JThread m_io_thread;
};

StreamableHttpTransport::StreamableHttpTransport(
    Server& server,
    IStreamableHttpTransportListener& transport_listener,
    const StreamableHttpTransportSettings& settings
) :
    m_server(server),
    m_transport_listener(transport_listener),
    m_settings(settings),
    m_required_key(std::make_unique<RequiredKey>())
{}

StreamableHttpTransport::~StreamableHttpTransport()
{
    stop();
}

tl::expected<void, StreamableHttpTransportStartError>
StreamableHttpTransport::start(const std::uint16_t port)
{
    stop();

    std::unique_ptr<Acceptor> acceptor =
        std::make_unique<Acceptor>(m_server, m_transport_listener, m_settings, *m_required_key);
    tl::expected<void, StreamableHttpTransportStartError> listen_result = acceptor->listen(port);
    if (listen_result.has_value()) {
        m_acceptor = std::move(acceptor);
    }

    return listen_result;
}

void StreamableHttpTransport::stop()
{
    m_acceptor.reset();
}

void StreamableHttpTransport::set_required_key(std::optional<std::string> required_key)
{
    m_required_key->set(std::move(required_key));
}

std::string StreamableHttpTransport::endpoint_url(const std::uint16_t port)
{
    return fmt::format("http://127.0.0.1:{}{}", port, endpoint_path);
}

} // namespace Slic3r::Biz::Mcp
