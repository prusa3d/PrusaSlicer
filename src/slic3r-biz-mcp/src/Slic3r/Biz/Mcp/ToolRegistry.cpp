#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"

#include <algorithm>

#include "Slic3r/Assert.hpp"

namespace Slic3r::Biz::Mcp {

namespace {

constexpr size_t max_tool_name_length = 64;

bool is_valid_tool_name(const std::string_view name)
{
    return !name.empty()
        && name.size() <= max_tool_name_length
        && std::ranges::all_of(
            name,
            [](const char character)
            {
                return (character >= 'a' && character <= 'z')
                    || (character >= '0' && character <= '9')
                    || character == '_';
            }
        );
}

} // namespace

void ToolRegistry::register_tool(Tool tool)
{
    ASSERT(is_valid_tool_name(tool.name), "Invalid tool name");
    ASSERT(std::visit([](const auto& handler) { return handler != nullptr; }, tool.handler));
    ASSERT(!m_tools.contains(tool.name), "Tool with the same name is already registered");

    std::string name = tool.name;
    m_tools.emplace(std::move(name), std::move(tool));
}

const Tool* ToolRegistry::find_tool(const std::string_view name) const
{
    const ToolsMap::const_iterator tool_iterator = m_tools.find(name);
    return tool_iterator != m_tools.end() ? &tool_iterator->second : nullptr;
}

} // namespace Slic3r::Biz::Mcp
