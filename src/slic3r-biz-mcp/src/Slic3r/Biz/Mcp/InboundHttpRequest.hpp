#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace Slic3r::Biz::Mcp {

// The names of the standard request headers of the modern era.
constexpr std::string_view protocol_version_header_name = "MCP-Protocol-Version";
constexpr std::string_view mcp_method_header_name       = "Mcp-Method";
constexpr std::string_view mcp_name_header_name         = "Mcp-Name";

/**
 * @brief What the HTTP layer read from one POST request before anyone looked into its body.
 */
struct InboundHttpRequest
{
    /// The text of the body as it came, not parsed yet.
    std::string_view body;
    /// False when the client can get only the response and no notifications before it.
    bool accepts_event_stream{false};
    /// The standard request headers of the modern era. Not set when the client did not send them.
    std::optional<std::string> protocol_version_header;
    std::optional<std::string> mcp_method_header;
    /// Names the tool of a tool call. The client may send it encoded as base64.
    std::optional<std::string> mcp_name_header;
    /// Set when the client sent the header more than once. Only its first value is kept above.
    bool is_protocol_version_header_repeated{false};
    bool is_mcp_method_header_repeated{false};
    bool is_mcp_name_header_repeated{false};
};

} // namespace Slic3r::Biz::Mcp
