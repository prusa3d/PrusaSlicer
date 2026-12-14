#pragma once

#include <string>
#include <variant>

#include <nlohmann/json.hpp>

namespace Slic3r::Biz::Mcp {

/**
 * @brief A request of a client. Only its form as a protocol message is checked.
 */
struct JsonRpcRequest
{
    /// A string or an integer.
    nlohmann::json id;
    std::string method;
    /// An empty object when the request has no params.
    nlohmann::json params;
};

/**
 * @brief A message of a client that gets no response.
 */
struct JsonRpcNotification
{
    std::string method;
    /// An empty object when the notification has no params.
    nlohmann::json params;
};

// The messages that this server takes from a client. It sends no requests, so no responses come
// back to it.
using JsonRpcMessage = std::variant<JsonRpcRequest, JsonRpcNotification>;

} // namespace Slic3r::Biz::Mcp
