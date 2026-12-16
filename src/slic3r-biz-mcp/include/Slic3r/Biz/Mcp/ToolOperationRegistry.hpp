#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "Slic3r/Biz/Mcp/ToolOperation.hpp"

namespace Slic3r::Biz::Mcp {

/**
 * @brief Keeps the running tool operations and for a while the completed ones. It is thread safe.
 */
class ToolOperationRegistry
{
public:
    std::shared_ptr<ToolOperation> create_tool_operation(const std::string& tool_name);
    std::shared_ptr<ToolOperation> find_tool_operation(ToolOperationId id) const;
    std::vector<std::shared_ptr<ToolOperation>> find_running_tool_operations() const;

private:
    void remove_expired_tool_operations();

    mutable std::mutex m_mutex;
    ToolOperationId m_next_tool_operation_id{1};
    std::map<ToolOperationId, std::shared_ptr<ToolOperation>> m_tool_operations;
};

} // namespace Slic3r::Biz::Mcp
