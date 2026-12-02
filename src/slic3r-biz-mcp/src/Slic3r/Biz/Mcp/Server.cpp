#include "Slic3r/Biz/Mcp/Server.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <vector>

#include <fmt/format.h>

#include "InboundClassification.hpp"
#include "JsonRpc.hpp"
#include "ResultEncoder.hpp"
#include "Slic3r/Assert.hpp"
#include "Slic3r/Biz/Mcp/IToolExecutor.hpp"
#include "Slic3r/Biz/Mcp/ProtocolVersion.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "TextUtils.hpp"

namespace Slic3r::Biz::Mcp {

namespace {

constexpr const char* operation_id_parameter_name = "operation_id";

ToolParameters make_operation_id_parameters()
{
    return ToolParameters{ToolParameter{
        .name         = operation_id_parameter_name,
        .description  = "Id of the operation, as returned by the tool that started it.",
        .value_schema = integer_value(1),
        .required     = true,
    }};
}

nlohmann::json make_capabilities()
{
    nlohmann::json capabilities = nlohmann::json::object();
    capabilities["tools"]       = nlohmann::json::object();
    return capabilities;
}

} // namespace

Server::Server(
    ServerInfo server_info,
    ServerOptions options,
    const ToolRegistry& tool_registry,
    IToolExecutor& tool_executor
) :
    m_server_info(std::move(server_info)),
    m_options(std::move(options)),
    m_tool_registry(tool_registry),
    m_tool_executor(tool_executor),
    m_operation_status_tool{
        .name  = "get_operation_status",
        .title = "Get operation status",
        .description =
            "Waits for an operation that a previous tool call left running and returns its result. "
            "Use it when a tool answered with the status running and an operation_id. "
            "It answers with the status running again when the operation needs more time. "
            "The result of a finished operation is kept for 10 minutes, and only for the 16 "
            "operations that finished last.",
        .parameters  = make_operation_id_parameters(),
        .annotations = {.read_only_hint = true, .idempotent_hint = true},
    },
    m_cancel_operation_tool{
        .name  = "cancel_operation",
        .title = "Cancel operation",
        .description =
            "Asks a running operation to stop, for example slicing. "
            "The operation ends shortly after and its result says that it was cancelled.",
        .parameters  = make_operation_id_parameters(),
        .annotations = {.idempotent_hint = true},
    },
    m_legacy_result_encoder(std::make_shared<const ResultEncoder>(ResultEncoder::make_legacy())),
    m_modern_result_encoder(
        std::make_shared<const ResultEncoder>(ResultEncoder::make_modern(m_server_info))
    )
{}

void Server::handle_notification(const JsonRpcNotification& notification)
{
    // The server keeps no state of a client, so the other notifications need no action.
    if (notification.method == "notifications/cancelled" && notification.params.is_object()) {
        cancel_request(notification.params);
    }
}

std::shared_ptr<PendingRequest> Server::handle_request(
    const JsonRpcRequest& request,
    const TransportContext& transport_context,
    const std::shared_ptr<IResponseSink>& response_sink
)
{
    const InboundRequest inbound_request{
        .request           = request,
        .transport_context = transport_context,
        .response_sink     = response_sink,
    };
    if (!request.params.is_object()) {
        send_protocol_error(
            inbound_request,
            JsonRpc::ErrorCode::InvalidParams,
            "Params must be an object"
        );
        return nullptr;
    }

    const RequestHandler request_handler =
        find_request_handler(transport_context.classification.era, request.method);
    if (request_handler == nullptr) {
        send_protocol_error(
            inbound_request,
            JsonRpc::ErrorCode::MethodNotFound,
            fmt::format("Method not found: {}", shorten_echoed_text(request.method))
        );
        return nullptr;
    }

    return (this->*request_handler)(inbound_request);
}

void Server::abort_tool_operations(const std::string& reason)
{
    for (const std::shared_ptr<ToolOperation>& tool_operation :
         m_tool_operation_registry.find_running_tool_operations())
    {
        tool_operation->complete(CallToolResult::error(reason));
    }
}

const std::array<Server::RequestHandlerEntry, 4> Server::legacy_request_handlers{{
    {.method = "initialize", .handler = &Server::initialize},
    {.method = "ping", .handler = &Server::ping},
    {.method = "tools/list", .handler = &Server::list_tools},
    {.method = "tools/call", .handler = &Server::call_tool},
}};

// The modern era has no handshake and no ping. Its clients ask server/discover instead.
const std::array<Server::RequestHandlerEntry, 3> Server::modern_request_handlers{{
    {.method = "server/discover", .handler = &Server::discover},
    {.method = "tools/list", .handler = &Server::list_tools},
    {.method = "tools/call", .handler = &Server::call_tool},
}};

Server::RequestHandler
Server::find_request_handler(const ProtocolEra era, const std::string_view method)
{
    const std::span<const RequestHandlerEntry> request_handlers = era == ProtocolEra::Modern ?
        std::span<const RequestHandlerEntry>(modern_request_handlers) :
        std::span<const RequestHandlerEntry>(legacy_request_handlers);
    const auto entry_iterator =
        std::ranges::find(request_handlers, method, &RequestHandlerEntry::method);
    return entry_iterator != request_handlers.end() ? entry_iterator->handler : nullptr;
}

void Server::send_result(const InboundRequest& inbound_request, nlohmann::json result) const
{
    inbound_request.response_sink->send_response(
        JsonRpc::make_result_response(
            inbound_request.request.id,
            find_result_encoder(inbound_request)
                ->encode_result(inbound_request.request.method, std::move(result))
        )
    );
}

const std::shared_ptr<const ResultEncoder>&
Server::find_result_encoder(const InboundRequest& inbound_request) const
{
    return inbound_request.transport_context.classification.era == ProtocolEra::Modern ?
        m_modern_result_encoder :
        m_legacy_result_encoder;
}

void Server::send_protocol_error(
    const InboundRequest& inbound_request,
    const JsonRpc::ErrorCode error_code,
    const std::string& error_message
)
{
    inbound_request.response_sink->send_response(
        JsonRpc::make_error_response(
            protocol_error_status(inbound_request.transport_context.classification.era, error_code),
            inbound_request.request.id,
            error_code,
            error_message
        )
    );
}

void Server::send_error(
    const InboundRequest& inbound_request,
    const JsonRpc::ErrorCode error_code,
    const std::string& error_message
)
{
    inbound_request.response_sink->send_response(
        JsonRpc::make_error_response(
            ResponseStatus::Ok,
            inbound_request.request.id,
            error_code,
            error_message
        )
    );
}

std::shared_ptr<PendingRequest> Server::initialize(const InboundRequest& inbound_request)
{
    const std::optional<std::string> requested_version =
        JsonRpc::find_string(inbound_request.request.params, "protocolVersion");
    const bool is_requested_version_supported =
        requested_version.has_value() && is_legacy_protocol_version_supported(*requested_version);

    nlohmann::json result     = nlohmann::json::object();
    result["protocolVersion"] = is_requested_version_supported ?
        *requested_version :
        std::string(legacy_protocol_versions.front());
    result["capabilities"]    = make_capabilities();
    result["serverInfo"]      = make_server_identity(m_server_info);
    if (!m_options.instructions.empty()) {
        result["instructions"] = m_options.instructions;
    }

    send_result(inbound_request, std::move(result));
    return nullptr;
}

std::shared_ptr<PendingRequest> Server::discover(const InboundRequest& inbound_request)
{
    // The identity of the server comes in the metadata that every modern result has.
    nlohmann::json result       = nlohmann::json::object();
    result["supportedVersions"] = make_supported_modern_versions();
    result["capabilities"]      = make_capabilities();
    if (!m_options.instructions.empty()) {
        result["instructions"] = m_options.instructions;
    }

    send_result(inbound_request, std::move(result));
    return nullptr;
}

std::shared_ptr<PendingRequest> Server::ping(const InboundRequest& inbound_request)
{
    send_result(inbound_request, nlohmann::json::object());
    return nullptr;
}

std::shared_ptr<PendingRequest> Server::list_tools(const InboundRequest& inbound_request)
{
    ASSERT(m_tool_registry.find_tool(m_operation_status_tool.name) == nullptr);
    ASSERT(m_tool_registry.find_tool(m_cancel_operation_tool.name) == nullptr);

    std::vector<const Tool*> listed_tools{&m_operation_status_tool, &m_cancel_operation_tool};
    for (const auto& [tool_name, tool] : m_tool_registry.tools()) {
        listed_tools.push_back(&tool);
    }

    // Always in the same order, so that a client can cache the list.
    std::ranges::sort(listed_tools, {}, &Tool::name);

    nlohmann::json tools = nlohmann::json::array();
    for (const Tool* tool : listed_tools) {
        nlohmann::json annotations     = nlohmann::json::object();
        annotations["readOnlyHint"]    = tool->annotations.read_only_hint;
        annotations["destructiveHint"] = tool->annotations.destructive_hint;
        annotations["idempotentHint"]  = tool->annotations.idempotent_hint;
        annotations["openWorldHint"]   = tool->annotations.open_world_hint;

        nlohmann::json tool_definition = nlohmann::json::object();
        tool_definition["name"]        = tool->name;
        tool_definition["title"]       = tool->title;
        tool_definition["description"] = tool->description;
        tool_definition["inputSchema"] = build_input_schema(tool->parameters);
        tool_definition["annotations"] = std::move(annotations);
        tools.push_back(std::move(tool_definition));
    }

    nlohmann::json result = nlohmann::json::object();
    result["tools"]       = std::move(tools);
    send_result(inbound_request, std::move(result));
    return nullptr;
}

std::shared_ptr<PendingRequest> Server::call_tool(const InboundRequest& inbound_request)
{
    const nlohmann::json& params = inbound_request.request.params;

    const std::optional<std::string> tool_name = JsonRpc::find_string(params, "name");
    if (!tool_name.has_value()) {
        send_error(inbound_request, JsonRpc::ErrorCode::InvalidParams, "Missing tool name");
        return nullptr;
    }

    const bool is_operation_status_tool = *tool_name == m_operation_status_tool.name;
    const bool is_cancel_operation_tool = *tool_name == m_cancel_operation_tool.name;
    const Tool* tool                    = is_operation_status_tool ?
                           &m_operation_status_tool :
                           is_cancel_operation_tool ?
                           &m_cancel_operation_tool :
                           m_tool_registry.find_tool(*tool_name);
    if (tool == nullptr) {
        send_error(
            inbound_request,
            JsonRpc::ErrorCode::InvalidParams,
            fmt::format("Unknown tool: {}", shorten_echoed_text(*tool_name))
        );
        return nullptr;
    }

    // A reference and not a copy, because a copy of a client value recurses as deep as it nests.
    const nlohmann::json empty_arguments                    = nlohmann::json::object();
    const nlohmann::json::const_iterator arguments_iterator = params.find("arguments");
    const nlohmann::json& arguments =
        arguments_iterator != params.end() ? *arguments_iterator : empty_arguments;
    if (!arguments.is_object()) {
        send_error(
            inbound_request,
            JsonRpc::ErrorCode::InvalidParams,
            "Tool arguments must be an object"
        );
        return nullptr;
    }

    // Reported as a tool result, so that the model sees the message and can fix the call.
    tl::expected<nlohmann::json, std::string> validated_arguments =
        validate_arguments(tool->parameters, arguments);
    if (!validated_arguments.has_value()) {
        send_result(
            inbound_request,
            JsonRpc::
                make_call_tool_result(CallToolResult::error(std::move(validated_arguments.error())))
        );
        return nullptr;
    }

    if (is_operation_status_tool) {
        return get_operation_status(inbound_request, *validated_arguments);
    }

    if (is_cancel_operation_tool) {
        cancel_operation(inbound_request, *validated_arguments);
        return nullptr;
    }

    std::shared_ptr<ToolOperation> tool_operation =
        m_tool_operation_registry.create_tool_operation(tool->name);
    std::shared_ptr<PendingRequest> pending_request =
        follow_tool_operation(inbound_request, tool_operation, true);
    m_tool_executor
        .start_tool_operation(*tool, std::move(*validated_arguments), std::move(tool_operation));
    return pending_request;
}

std::shared_ptr<PendingRequest> Server::follow_tool_operation(
    const InboundRequest& inbound_request,
    std::shared_ptr<ToolOperation> tool_operation,
    const bool is_starter
)
{
    std::optional<nlohmann::json> progress_token;
    if (inbound_request.transport_context.accepts_notifications) {
        const nlohmann::json::const_iterator meta_iterator =
            inbound_request.request.params.find("_meta");
        if (meta_iterator != inbound_request.request.params.end() && meta_iterator->is_object()) {
            const nlohmann::json::const_iterator token_iterator =
                meta_iterator->find("progressToken");
            if (token_iterator != meta_iterator->end()
                && (token_iterator->is_string() || token_iterator->is_number_integer()))
            {
                progress_token = *token_iterator;
            }
        }
    }

    std::shared_ptr<PendingRequest> pending_request = std::make_shared<PendingRequest>(
        inbound_request.request.id,
        std::move(progress_token),
        std::move(tool_operation),
        is_starter,
        find_result_encoder(inbound_request),
        m_tool_executor,
        inbound_request.response_sink
    );

    {
        const std::scoped_lock lock(m_pending_requests_mutex);
        std::erase_if(
            m_pending_requests,
            [](const std::pair<const std::string, std::weak_ptr<PendingRequest>>& entry)
            { return entry.second.expired(); }
        );
        m_pending_requests.emplace(JsonRpc::serialize(inbound_request.request.id), pending_request);
    }

    pending_request->follow_tool_operation();
    return pending_request;
}

std::shared_ptr<PendingRequest>
Server::get_operation_status(const InboundRequest& inbound_request, const nlohmann::json& arguments)
{
    std::shared_ptr<ToolOperation> tool_operation = m_tool_operation_registry.find_tool_operation(
        arguments.at(operation_id_parameter_name).get<ToolOperationId>()
    );
    if (tool_operation == nullptr) {
        send_result(
            inbound_request,
            JsonRpc::make_call_tool_result(
                CallToolResult::error(
                    "Unknown operation id. "
                    "The result of a finished operation is kept only for a limited time."
                )
            )
        );
        return nullptr;
    }

    return follow_tool_operation(inbound_request, std::move(tool_operation), false);
}

void
Server::cancel_operation(const InboundRequest& inbound_request, const nlohmann::json& arguments)
{
    std::shared_ptr<ToolOperation> tool_operation = m_tool_operation_registry.find_tool_operation(
        arguments.at(operation_id_parameter_name).get<ToolOperationId>()
    );
    if (tool_operation == nullptr || tool_operation->is_completed()) {
        send_result(
            inbound_request,
            JsonRpc::make_call_tool_result(
                CallToolResult::error("There is no running operation with this id.")
            )
        );
        return;
    }

    m_tool_executor.cancel_tool_operation(std::move(tool_operation));

    nlohmann::json state = nlohmann::json::object();
    state["status"]      = "cancellation_requested";
    send_result(inbound_request, JsonRpc::make_call_tool_result(CallToolResult::success(state)));
}

void Server::cancel_request(const nlohmann::json& params)
{
    // Only an id that a request can have names a waiting request.
    const nlohmann::json::const_iterator request_id_iterator = params.find("requestId");
    if (request_id_iterator == params.end()
        || !(request_id_iterator->is_string() || request_id_iterator->is_number_integer()))
    {
        return;
    }

    std::vector<std::shared_ptr<PendingRequest>> cancelled_requests;
    {
        const std::scoped_lock lock(m_pending_requests_mutex);
        const auto [first_iterator, last_iterator] =
            m_pending_requests.equal_range(JsonRpc::serialize(*request_id_iterator));
        for (auto request_iterator = first_iterator; request_iterator != last_iterator;
             ++request_iterator)
        {
            if (std::shared_ptr<PendingRequest> pending_request = request_iterator->second.lock()) {
                cancelled_requests.push_back(std::move(pending_request));
            }
        }

        // Clients choose the ids on their own, so two clients can use the same one. Then it is
        // not known which request is meant and the protocol allows to ignore the notification.
        if (cancelled_requests.size() != 1) {
            return;
        }

        m_pending_requests.erase(first_iterator, last_iterator);
    }

    cancelled_requests.front()->cancel();
}

} // namespace Slic3r::Biz::Mcp
