#pragma once

namespace Slic3r::Biz::Mcp {

class ToolRegistry;

/**
 * @brief A group of related tools that the MCP server offers to its clients. It registers them
 * in a ToolRegistry.
 */
class IToolGroup
{
public:
    virtual ~IToolGroup() = default;

    virtual void register_tools(ToolRegistry& tool_registry) = 0;
};

} // namespace Slic3r::Biz::Mcp
