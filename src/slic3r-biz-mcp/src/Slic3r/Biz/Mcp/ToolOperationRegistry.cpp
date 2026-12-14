#include "Slic3r/Biz/Mcp/ToolOperationRegistry.hpp"

#include <algorithm>
#include <chrono>

namespace Slic3r::Biz::Mcp {

namespace {

constexpr std::size_t max_completed_operation_count = 16;
constexpr std::chrono::minutes completed_operation_retention{10};

} // namespace

std::shared_ptr<ToolOperation>
ToolOperationRegistry::create_tool_operation(const std::string& tool_name)
{
    const std::scoped_lock lock(m_mutex);
    remove_expired_tool_operations();

    const ToolOperationId tool_operation_id = m_next_tool_operation_id++;
    std::shared_ptr<ToolOperation> tool_operation =
        std::make_shared<ToolOperation>(tool_operation_id, tool_name);
    m_tool_operations.emplace(tool_operation_id, tool_operation);
    return tool_operation;
}

std::shared_ptr<ToolOperation>
ToolOperationRegistry::find_tool_operation(const ToolOperationId id) const
{
    const std::scoped_lock lock(m_mutex);
    const auto tool_operation_iterator = m_tool_operations.find(id);
    return tool_operation_iterator != m_tool_operations.end() ?
        tool_operation_iterator->second :
        nullptr;
}

std::vector<std::shared_ptr<ToolOperation>>
ToolOperationRegistry::find_running_tool_operations() const
{
    const std::scoped_lock lock(m_mutex);
    std::vector<std::shared_ptr<ToolOperation>> running_tool_operations;
    for (const auto& [tool_operation_id, tool_operation] : m_tool_operations) {
        if (!tool_operation->is_completed()) {
            running_tool_operations.push_back(tool_operation);
        }
    }

    return running_tool_operations;
}

void ToolOperationRegistry::remove_expired_tool_operations()
{
    const ToolOperation::Clock::time_point now = ToolOperation::Clock::now();
    std::erase_if(
        m_tool_operations,
        [now](const std::pair<const ToolOperationId, std::shared_ptr<ToolOperation>>& entry)
        {
            const std::optional<ToolOperation::Clock::time_point> completion_time =
                entry.second->completion_time();
            return completion_time.has_value()
                && now - *completion_time >= completed_operation_retention;
        }
    );

    // The map is ordered by id, so the oldest completed operations go first.
    std::size_t completed_operation_count = static_cast<std::size_t>(std::ranges::count_if(
        m_tool_operations,
        [](const std::pair<const ToolOperationId, std::shared_ptr<ToolOperation>>& entry)
        { return entry.second->is_completed(); }
    ));
    for (auto tool_operation_iterator = m_tool_operations.begin();
         tool_operation_iterator != m_tool_operations.end()
         && completed_operation_count > max_completed_operation_count;)
    {
        if (tool_operation_iterator->second->is_completed()) {
            tool_operation_iterator = m_tool_operations.erase(tool_operation_iterator);
            --completed_operation_count;
        } else {
            ++tool_operation_iterator;
        }
    }
}

} // namespace Slic3r::Biz::Mcp
