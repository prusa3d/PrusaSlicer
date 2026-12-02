#pragma once

#include <map>
#include <string>
#include <string_view>

#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz::Mcp {

/**
 * @brief Holds the tools offered to the clients. Fill it before the server starts to use it.
 */
class ToolRegistry
{
public:
    /// Ordered by name, so the clients always get the tools in the same order.
    using ToolsMap = std::map<std::string, Tool, std::less<>>;

    void register_tool(Tool tool);

    const Tool* find_tool(std::string_view name) const;

    const ToolsMap& tools() const
    {
        return m_tools;
    }

private:
    ToolsMap m_tools;
};

} // namespace Slic3r::Biz::Mcp
