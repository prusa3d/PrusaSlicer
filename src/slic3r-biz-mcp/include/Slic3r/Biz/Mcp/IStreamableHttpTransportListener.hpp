#pragma once

#include <string>

namespace Slic3r::Biz::Mcp {

/**
 * @brief Learns about the events of a transport. It is called on the I/O thread of the transport.
 */
class IStreamableHttpTransportListener
{
public:
    virtual ~IStreamableHttpTransportListener() = default;

    /**
     * @brief Tells that the transport stopped to accept connections because of an error.
     *
     * @param message Text of the operating system, meant for the log.
     */
    virtual void on_streamable_http_transport_stopped(const std::string& message) = 0;
};

} // namespace Slic3r::Biz::Mcp
