#pragma once

#include <atomic>
#include <memory>

#include "Slic3r/Biz/Mcp/IToolExecutor.hpp"

namespace Slic3r::Biz::Platform {
class IMainThreadDispatcher;
} // namespace Slic3r::Biz::Platform

namespace Slic3r::App::Mcp {

class IModifyingToolPolicy;

/**
 * @brief Runs the tool handlers on the main thread. The calling thread never waits for them.
 */
class MainThreadToolExecutor final : public Biz::Mcp::IToolExecutor
{
public:
    MainThreadToolExecutor(
        Biz::Platform::IMainThreadDispatcher& main_thread_dispatcher,
        IModifyingToolPolicy& modifying_tool_policy
    );

    void start_tool_operation(
        const Biz::Mcp::Tool& tool,
        nlohmann::json arguments,
        std::shared_ptr<Biz::Mcp::ToolOperation> tool_operation
    ) override;

    void cancel_tool_operation(std::shared_ptr<Biz::Mcp::ToolOperation> tool_operation) override;

    /**
     * @brief Stops the queued tool operations from running. Call it before the tools are destroyed.
     */
    void stop();

    /**
     * @brief Runs tools again after stop().
     */
    void resume();

private:
    Biz::Platform::IMainThreadDispatcher& m_main_thread_dispatcher;
    IModifyingToolPolicy& m_modifying_tool_policy;
    /// Shared with functions queued for the main thread that can run after the executor is gone.
    std::shared_ptr<std::atomic<bool>> m_is_stopped;
};

} // namespace Slic3r::App::Mcp
