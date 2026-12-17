#include "Slic3r/App/Mcp/MainThreadToolExecutor.hpp"

#include <fmt/format.h>

#include "Slic3r/App/Mcp/IModifyingToolPolicy.hpp"
#include "Slic3r/Biz/Platform/IMainThreadDispatcher.hpp"
#include "Slic3r/Log.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::AsynchronousToolHandler;
using Biz::Mcp::CallToolResult;
using Biz::Mcp::SynchronousToolHandler;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolOperation;

namespace {

void run_tool_handler(
    const Tool& tool,
    const nlohmann::json& arguments,
    const std::shared_ptr<ToolOperation>& tool_operation,
    IModifyingToolPolicy& modifying_tool_policy
)
{
    const bool is_modifying_tool = !tool.annotations.read_only_hint;
    if (is_modifying_tool) {
        if (std::optional<std::string> reason_to_refuse =
                modifying_tool_policy.find_reason_to_refuse())
        {
            tool_operation->complete(CallToolResult::error(std::move(*reason_to_refuse)));
            return;
        }
    }

    try {
        if (const SynchronousToolHandler* handler =
                std::get_if<SynchronousToolHandler>(&tool.handler))
        {
            tool_operation->complete((*handler)(arguments));
        } else {
            std::get<AsynchronousToolHandler>(tool.handler)(arguments, tool_operation);
        }
    } catch (const std::exception& exception) {
        SPDLOG_ERROR("MCP tool {} failed. {}", tool.name, exception.what());
        tool_operation->complete(
            CallToolResult::error(fmt::format("Tool {} failed. {}", tool.name, exception.what()))
        );
    }

    if (is_modifying_tool) {
        modifying_tool_policy.on_tool_handler_finished();
    }
}

} // namespace

MainThreadToolExecutor::MainThreadToolExecutor(
    Biz::Platform::IMainThreadDispatcher& main_thread_dispatcher,
    IModifyingToolPolicy& modifying_tool_policy
) :
    m_main_thread_dispatcher(main_thread_dispatcher),
    m_modifying_tool_policy(modifying_tool_policy),
    m_is_stopped(std::make_shared<std::atomic<bool>>(false))
{}

void MainThreadToolExecutor::start_tool_operation(
    const Tool& tool,
    nlohmann::json arguments,
    std::shared_ptr<ToolOperation> tool_operation
)
{
    const bool is_dispatched = m_main_thread_dispatcher.dispatch_on_main_thread(
        [is_stopped = m_is_stopped,
         &tool,
         arguments = std::move(arguments),
         tool_operation,
         &modifying_tool_policy = m_modifying_tool_policy]()
        {
            // The tool and the policy may be already destroyed when the executor is stopped.
            if (is_stopped->load() || !tool_operation->try_start()) {
                return;
            }

            run_tool_handler(tool, arguments, tool_operation, modifying_tool_policy);
        }
    );
    if (!is_dispatched) {
        tool_operation->complete(CallToolResult::error("PrusaSlicer is closing."));
    }
}

void MainThreadToolExecutor::cancel_tool_operation(std::shared_ptr<ToolOperation> tool_operation)
{
    // An operation that waits for the main thread is cancelled here and now. The cancel below would
    // run only after the start that waits in front of it, so the tool would run first.
    if (tool_operation->cancel_if_not_started()) {
        return;
    }

    // The cancellation handler of a tool works with the application, so it needs the main thread.
    m_main_thread_dispatcher.dispatch_on_main_thread(
        [is_stopped = m_is_stopped, tool_operation = std::move(tool_operation)]()
        {
            if (!is_stopped->load()) {
                tool_operation->cancel();
            }
        }
    );
}

void MainThreadToolExecutor::stop()
{
    m_is_stopped->store(true);
}

void MainThreadToolExecutor::resume()
{
    m_is_stopped->store(false);
}

} // namespace Slic3r::App::Mcp
