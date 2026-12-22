#pragma once

#include <memory>

#include "InboundHttpRequest.hpp"
#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/PendingRequest.hpp"

namespace Slic3r::Biz::Mcp {

class Server;

/**
 * @brief Serves the body of one POST request. It is the only place that decides the protocol era.
 *
 * @param response_sink Gets the refusal at once, or the answer of the server at once or later.
 * @return The request that waits for a tool, or null when nothing waits.
 */
std::shared_ptr<PendingRequest> serve_inbound_http_request(
    Server& server,
    const InboundHttpRequest& http_request,
    const std::shared_ptr<IResponseSink>& response_sink
);

} // namespace Slic3r::Biz::Mcp
