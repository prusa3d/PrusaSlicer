#include "HttpEntry.hpp"

#include <variant>

#include "InboundClassification.hpp"
#include "JsonRpc.hpp"
#include "Slic3r/Biz/Mcp/Server.hpp"
#include "Slic3r/Log.hpp"
#include "TextUtils.hpp"

namespace Slic3r::Biz::Mcp {

std::shared_ptr<PendingRequest> serve_inbound_http_request(
    Server& server,
    const InboundHttpRequest& http_request,
    const std::shared_ptr<IResponseSink>& response_sink
)
{
    // Only a modern request answers a version that the server does not serve in its own way.
    // Every other message gets the refusal that it got before the modern era.
    const bool is_version_header_refused =
        is_protocol_version_header_refused(http_request.protocol_version_header);

    tl::expected<JsonRpcMessage, JsonRpc::InvalidMessage> message =
        JsonRpc::parse_message(http_request.body);
    if (!message.has_value()) {
        response_sink->send_response(
            is_version_header_refused ?
                make_refused_protocol_version_header_response() :
                make_invalid_message_response(message.error())
        );
        return nullptr;
    }

    // A notification gets no answer in either era, so its era is not decided.
    if (const JsonRpcNotification* notification = std::get_if<JsonRpcNotification>(&*message)) {
        if (is_version_header_refused) {
            response_sink->send_response(make_refused_protocol_version_header_response());
            return nullptr;
        }

        server.handle_notification(*notification);
        response_sink->send_response(Response{.status = ResponseStatus::Accepted, .body = {}});
        return nullptr;
    }

    const JsonRpcRequest& request = std::get<JsonRpcRequest>(*message);
    tl::expected<MessageClassification, Response> found_classification =
        classify_inbound_request(request, http_request);
    if (!found_classification.has_value()) {
        response_sink->send_response(std::move(found_classification.error()));
        return nullptr;
    }

    MessageClassification classification = std::move(*found_classification);
    SPDLOG_DEBUG(
        "MCP request {} of the {} era",
        make_loggable_text(request.method),
        classification.era == ProtocolEra::Modern ? "modern" : "legacy"
    );

    if (classification.era == ProtocolEra::Legacy && is_version_header_refused) {
        response_sink->send_response(make_refused_protocol_version_header_response());
        return nullptr;
    }

    if (classification.era == ProtocolEra::Modern) {
        if (!is_modern_protocol_version_supported(classification.revision)) {
            response_sink->send_response(
                make_unsupported_protocol_version_response(request, classification.revision)
            );
            return nullptr;
        }

        if (std::optional<Response> header_error =
                find_standard_header_error(request, http_request, classification))
        {
            response_sink->send_response(std::move(*header_error));
            return nullptr;
        }
    }

    return server.handle_request(
        request,
        TransportContext{
            .accepts_notifications = http_request.accepts_event_stream,
            .classification        = std::move(classification),
        },
        response_sink
    );
}

} // namespace Slic3r::Biz::Mcp
