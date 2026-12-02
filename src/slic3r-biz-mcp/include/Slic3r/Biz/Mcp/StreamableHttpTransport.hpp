#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <tl/expected.hpp>

namespace Slic3r::Biz::Mcp {

class IStreamableHttpTransportListener;
class RequiredKey;
class Server;

struct StreamableHttpTransportSettings
{
    /// How long a tool operation may wait until the application starts its tool.
    std::chrono::milliseconds tool_start_timeout{std::chrono::seconds(30)};
    /// After this time without any message the client is told that the tool operation still runs.
    std::chrono::milliseconds silence_limit{std::chrono::seconds(90)};
    /// How often an open event stream shows the client that it is alive.
    std::chrono::milliseconds keep_alive_interval{std::chrono::seconds(15)};
};

enum class StreamableHttpTransportStartFailure
{
    PortInUse,
    PortNotAllowed,
    Other,
};

/**
 * @brief Tells why the transport could not start to listen.
 */
struct StreamableHttpTransportStartError
{
    StreamableHttpTransportStartFailure failure;
    /// Text of the operating system, meant for the log.
    std::string message;
};

/**
 * @brief Serves the protocol over Streamable HTTP on 127.0.0.1 without blocking any thread. A
 * client posts every message to the /mcp endpoint. A request gets one JSON response, or server
 * sent events that end with the response when the client accepts them and a tool reports
 * progress first. There is no GET stream and no session. The era of a request is decided from
 * its body and headers. The Host and Origin headers must name this computer against DNS
 * rebinding. When a key is required, every request must carry it as a Bearer token in the
 * Authorization header.
 * @see https://modelcontextprotocol.io/specification/2026-07-28/basic/transports
 * @see https://modelcontextprotocol.io/specification/2025-11-25/basic/transports
 * @see https://www.rfc-editor.org/rfc/rfc6750
 */
class StreamableHttpTransport
{
public:
    StreamableHttpTransport(
        Server& server,
        IStreamableHttpTransportListener& transport_listener,
        const StreamableHttpTransportSettings& settings = {}
    );
    ~StreamableHttpTransport();

    /**
     * @brief Starts to listen on the given port. A running transport is stopped first.
     *
     * @return The reason when the port can not be used.
     */
    tl::expected<void, StreamableHttpTransportStartError> start(std::uint16_t port);

    /**
     * @brief Stops to listen and closes all connections. Waiting requests get no response.
     */
    void stop();

    /**
     * @brief Sets the API key that every later request must carry, or none. An empty key matches
     * no request. Any thread may call it, also while the transport listens.
     */
    void set_required_key(std::optional<std::string> required_key);

    /**
     * @brief Returns the address that the clients of a transport on the given port connect to.
     */
    static std::string endpoint_url(std::uint16_t port);

private:
    class Acceptor;

    Server& m_server;
    IStreamableHttpTransportListener& m_transport_listener;
    const StreamableHttpTransportSettings m_settings;
    /// Kept across restarts. The connections read it on the I/O thread.
    const std::unique_ptr<RequiredKey> m_required_key;
    std::unique_ptr<Acceptor> m_acceptor;
};

} // namespace Slic3r::Biz::Mcp
