#pragma once

#include <memory>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/Tool.hpp"
#include "Slic3r/Biz/Mcp/ToolOperation.hpp"

namespace Slic3r::Biz::Mcp {

/**
 * @brief Decides where the tool handlers run. The server calls it from the thread of a transport.
 */
class IToolExecutor
{
public:
    virtual ~IToolExecutor() = default;

    /**
     * @brief Runs the handler of the tool without waiting for it. The result goes to the operation.
     */
    virtual void start_tool_operation(
        const Tool& tool,
        nlohmann::json arguments,
        std::shared_ptr<ToolOperation> tool_operation
    ) = 0;

    /**
     * @brief Cancels the tool operation on the thread where its tool runs, without waiting for it.
     * An operation whose tool did not start yet must never start after this call.
     */
    virtual void cancel_tool_operation(std::shared_ptr<ToolOperation> tool_operation) = 0;
};

} // namespace Slic3r::Biz::Mcp
