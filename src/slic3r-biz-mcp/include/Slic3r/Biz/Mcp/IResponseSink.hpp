#pragma once

#include <string>

namespace Slic3r::Biz::Mcp {

enum class ResponseStatus
{
    Ok,
    /// The message was a notification, so there is nothing to send back.
    Accepted,
    BadRequest,
    /// The era of the request does not have its method.
    NotFound
};

enum class ResponseContentType
{
    Json,
    /// Only the refusal of a protocol version header in a request of the legacy era, as before the
    /// modern era.
    PlainText
};

struct Response
{
    ResponseStatus status;
    std::string body;
    ResponseContentType content_type{ResponseContentType::Json};
};

/**
 * @brief Where the server sends the answer to one message. It must be thread safe.
 */
class IResponseSink
{
public:
    virtual ~IResponseSink() = default;

    virtual void send_notification(std::string message) = 0;

    /**
     * @brief Sends the response, which ends the exchange.
     */
    virtual void send_response(Response response) = 0;

    /**
     * @brief Ends the exchange of a request that the client cancelled.
     */
    virtual void close_without_response() = 0;
};

} // namespace Slic3r::Biz::Mcp
