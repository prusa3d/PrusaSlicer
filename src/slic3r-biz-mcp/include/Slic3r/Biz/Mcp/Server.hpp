#pragma once

#include <array>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/JsonRpcMessage.hpp"
#include "Slic3r/Biz/Mcp/PendingRequest.hpp"
#include "Slic3r/Biz/Mcp/ServerInfo.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"
#include "Slic3r/Biz/Mcp/ToolOperationRegistry.hpp"
#include "Slic3r/Biz/Mcp/TransportContext.hpp"

namespace Slic3r::Biz::Mcp {

class IToolExecutor;
class ResultEncoder;
class ToolRegistry;

namespace JsonRpc {
enum class ErrorCode : int;
} // namespace JsonRpc

struct ServerOptions
{
    /// Guidance for the model on how to use the tools.
    std::string instructions;
};

/**
 * @brief Implements the server side of the Model Context Protocol for any transport, with
 * JSON-RPC 2.0 messages without batches. It serves the legacy era, which starts with the
 * initialize handshake, in the revisions of legacy_protocol_versions and the modern era, whose
 * every request carries its revision and the client capabilities, in the revisions of
 * modern_protocol_versions. It keeps no state of a client and offers only tools, with progress
 * notifications, cancellation and the tools get_operation_status and cancel_operation.
 * @see https://modelcontextprotocol.io/specification/2026-07-28
 * @see https://modelcontextprotocol.io/specification/2025-11-25
 * @see https://modelcontextprotocol.io/specification/2025-06-18
 */
class Server
{
public:
    Server(
        ServerInfo server_info,
        ServerOptions options,
        const ToolRegistry& tool_registry,
        IToolExecutor& tool_executor
    );

    /**
     * @brief Handles a notification of a client. It can be called from any thread.
     */
    void handle_notification(const JsonRpcNotification& notification);

    /**
     * @brief Handles a request of a client. It can be called from any thread.
     *
     * @param response_sink Gets the answer, at once or later from the thread of a tool.
     * @return The request that waits for a tool, or null when the request needs no tool.
     */
    std::shared_ptr<PendingRequest> handle_request(
        const JsonRpcRequest& request,
        const TransportContext& transport_context,
        const std::shared_ptr<IResponseSink>& response_sink
    );

    /**
     * @brief Ends all running tool operations with an error. Call it on the thread of the tools.
     */
    void abort_tool_operations(const std::string& reason);

private:
    /**
     * @brief What every handler of a request method gets.
     */
    struct InboundRequest
    {
        const JsonRpcRequest& request;
        const TransportContext& transport_context;
        const std::shared_ptr<IResponseSink>& response_sink;
    };

    using RequestHandler = std::shared_ptr<PendingRequest> (Server::*)(const InboundRequest&);

    struct RequestHandlerEntry
    {
        std::string_view method;
        RequestHandler handler;
    };

    static const std::array<RequestHandlerEntry, 4> legacy_request_handlers;
    static const std::array<RequestHandlerEntry, 3> modern_request_handlers;

    /**
     * @brief Finds the handler of a request method in the method table of an era.
     *
     * @return Null when the era does not have the method.
     */
    static RequestHandler find_request_handler(ProtocolEra era, std::string_view method);

    /**
     * @brief Sends the result of a request, which ends its exchange.
     */
    void send_result(const InboundRequest& inbound_request, nlohmann::json result) const;

    /**
     * @brief Returns the encoder of the era of a request.
     */
    const std::shared_ptr<const ResultEncoder>&
    find_result_encoder(const InboundRequest& inbound_request) const;

    /**
     * @brief Sends an error that the protocol found in a request. Its era decides the status.
     */
    static void send_protocol_error(
        const InboundRequest& inbound_request,
        JsonRpc::ErrorCode error_code,
        const std::string& error_message
    );

    /**
     * @brief Sends an error that a method handler found in a request. The status stays OK.
     */
    static void send_error(
        const InboundRequest& inbound_request,
        JsonRpc::ErrorCode error_code,
        const std::string& error_message
    );

    std::shared_ptr<PendingRequest> initialize(const InboundRequest& inbound_request);
    std::shared_ptr<PendingRequest> discover(const InboundRequest& inbound_request);
    std::shared_ptr<PendingRequest> ping(const InboundRequest& inbound_request);
    std::shared_ptr<PendingRequest> list_tools(const InboundRequest& inbound_request);
    std::shared_ptr<PendingRequest> call_tool(const InboundRequest& inbound_request);

    std::shared_ptr<PendingRequest> follow_tool_operation(
        const InboundRequest& inbound_request,
        std::shared_ptr<ToolOperation> tool_operation,
        bool is_starter
    );
    std::shared_ptr<PendingRequest>
    get_operation_status(const InboundRequest& inbound_request, const nlohmann::json& arguments);
    void cancel_operation(const InboundRequest& inbound_request, const nlohmann::json& arguments);
    void cancel_request(const nlohmann::json& params);

    ServerInfo m_server_info;
    ServerOptions m_options;
    const ToolRegistry& m_tool_registry;
    IToolExecutor& m_tool_executor;

    /// Tools of the server itself. They work with the tool operations and need no executor.
    Tool m_operation_status_tool;
    Tool m_cancel_operation_tool;

    ToolOperationRegistry m_tool_operation_registry;

    const std::shared_ptr<const ResultEncoder> m_legacy_result_encoder;
    const std::shared_ptr<const ResultEncoder> m_modern_result_encoder;

    std::mutex m_pending_requests_mutex;
    /// By the serialized id of the request, used to find the request that a client cancels.
    std::multimap<std::string, std::weak_ptr<PendingRequest>> m_pending_requests;
};

} // namespace Slic3r::Biz::Mcp
