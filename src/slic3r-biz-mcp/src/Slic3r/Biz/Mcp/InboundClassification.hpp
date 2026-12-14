#pragma once

#include <optional>
#include <string>
#include <string_view>

#include <tl/expected.hpp>

#include "InboundHttpRequest.hpp"
#include "JsonRpc.hpp"
#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/JsonRpcMessage.hpp"
#include "Slic3r/Biz/Mcp/TransportContext.hpp"

namespace Slic3r::Biz::Mcp {

/**
 * @brief Tells which HTTP status goes with an error that the protocol itself found in a request.
 * It is the only place that decides it, as in the inbound modules of the reference SDKs. An error
 * that a method handler finds always goes with the status OK.
 */
ResponseStatus protocol_error_status(ProtocolEra era, JsonRpc::ErrorCode error_code);

/**
 * @brief Makes the list of the revisions that the server serves to a modern request.
 */
nlohmann::json make_supported_modern_versions();

/**
 * @brief Decides which era a request belongs to. The body decides and the headers must agree.
 *
 * @return The classification, or the response for a request that contradicts itself.
 */
tl::expected<MessageClassification, Response>
classify_inbound_request(const JsonRpcRequest& request, const InboundHttpRequest& http_request);

/**
 * @brief Checks that a request of the modern era has the standard headers and that they match it.
 *
 * @param classification The classification of the request, which must be of the modern era.
 * @return The response for a request with a missing or different header.
 */
std::optional<Response> find_standard_header_error(
    const JsonRpcRequest& request,
    const InboundHttpRequest& http_request,
    const MessageClassification& classification
);

/**
 * @brief Makes the response for a request that names a revision that the server does not serve.
 */
Response make_unsupported_protocol_version_response(
    const JsonRpcRequest& request,
    std::string_view requested_version
);

/**
 * @brief Makes the answer to a text that is not a valid message. A request that claims the modern
 * era gets it with its id.
 */
Response make_invalid_message_response(const JsonRpc::InvalidMessage& invalid_message);

/**
 * @brief Tells whether a message that is not a modern request names a protocol version in its
 * header that the server does not serve to it. A version of the modern era passes, because the
 * body decides. An empty value counts as no header.
 */
bool is_protocol_version_header_refused(const std::optional<std::string>& protocol_version_header);

/**
 * @brief Makes the plain text refusal of such a header, the same as before the modern era.
 */
Response make_refused_protocol_version_header_response();

} // namespace Slic3r::Biz::Mcp
