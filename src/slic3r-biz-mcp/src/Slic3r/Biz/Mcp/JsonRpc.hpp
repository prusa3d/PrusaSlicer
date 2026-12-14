#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>
#include <tl/expected.hpp>

#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/JsonRpcMessage.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz::Mcp::JsonRpc {

/**
 * @brief The first four codes come from JSON-RPC 2.0, the last two from MCP revision 2026-07-28.
 */
enum class ErrorCode : int
{
    ParseError     = -32700,
    InvalidRequest = -32600,
    MethodNotFound = -32601,
    InvalidParams  = -32602,
    /// The headers of a request of the modern era do not agree with its body.
    HeaderMismatch             = -32020,
    UnsupportedProtocolVersion = -32022
};

// A message whose arrays and objects nest deeper is refused like a text that is not JSON.
constexpr std::size_t max_message_depth = 128;

/**
 * @brief Reads a member of an object that must be a string.
 *
 * @return Nothing when the member is missing or is not a string.
 */
std::optional<std::string> find_string(const nlohmann::json& object, std::string_view key);

/**
 * @brief Tells why a text is not a valid protocol message, with what the answer to it needs.
 */
struct InvalidMessage
{
    ErrorCode error_code;
    std::string error_message;
    /// The id of a message with a method and an id of a valid type. Null for any other message.
    nlohmann::json readable_request_id;
    /// The params of the message, which tell its era. Null when it has none.
    nlohmann::json params;
};

/**
 * @brief Reads one protocol message and checks its form.
 *
 * @return The message, or what is wrong with a text that is not a valid message.
 */
tl::expected<JsonRpcMessage, InvalidMessage> parse_message(std::string_view text);

std::string serialize(const nlohmann::json& message);

/**
 * @brief Makes the response with an error.
 *
 * @param error_data More about the error for the client. Left out of the response when it is null.
 */
Response make_error_response(
    ResponseStatus status,
    const nlohmann::json& request_id,
    ErrorCode error_code,
    const std::string& error_message,
    const nlohmann::json& error_data = nullptr
);

Response make_result_response(const nlohmann::json& request_id, nlohmann::json result);

/**
 * @brief Makes the result of a tools/call request with the content blocks of the protocol.
 */
nlohmann::json make_call_tool_result(const CallToolResult& call_tool_result);

std::string make_notification(const std::string& method, nlohmann::json params);

} // namespace Slic3r::Biz::Mcp::JsonRpc
