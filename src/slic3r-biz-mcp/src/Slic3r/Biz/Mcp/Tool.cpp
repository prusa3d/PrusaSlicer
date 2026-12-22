#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz::Mcp {

CallToolResult CallToolResult::success(const nlohmann::json& value)
{
    CallToolResult result;
    // Text from the application may contain invalid bytes and dump() throws on them by default.
    result.content.push_back(
        TextContent{.text = value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)}
    );
    return result;
}

CallToolResult CallToolResult::error(std::string message)
{
    CallToolResult result{.is_error = true};
    result.content.push_back(TextContent{.text = std::move(message)});
    return result;
}

} // namespace Slic3r::Biz::Mcp
