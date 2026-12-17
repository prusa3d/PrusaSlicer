#include "Slic3r/Biz/Mcp/ToolOperation.hpp"

namespace Slic3r::Biz::Mcp {

namespace {

void notify_completed(
    const std::vector<std::weak_ptr<IToolOperationObserver>>& observers,
    const CallToolResult& result
)
{
    for (const std::weak_ptr<IToolOperationObserver>& weak_observer : observers) {
        if (const std::shared_ptr<IToolOperationObserver> observer = weak_observer.lock()) {
            observer->on_tool_operation_completed(result);
        }
    }
}

} // namespace

ToolOperation::ToolOperation(const ToolOperationId id, std::string tool_name) :
    m_id(id),
    m_tool_name(std::move(tool_name))
{}

void ToolOperation::report_progress(ToolProgress progress)
{
    Observers observers;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_state == State::Completed) {
            return;
        }

        m_latest_progress = progress;
        observers         = m_observers;
    }

    for (const std::weak_ptr<IToolOperationObserver>& weak_observer : observers) {
        if (const std::shared_ptr<IToolOperationObserver> observer = weak_observer.lock()) {
            observer->on_tool_operation_progress(progress);
        }
    }
}

bool ToolOperation::complete(CallToolResult result)
{
    Observers observers;
    CallToolResult stored_result;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_state == State::Completed) {
            return false;
        }

        observers     = complete_locked(std::move(result));
        stored_result = *m_result;
    }

    notify_completed(observers, stored_result);
    return true;
}

void ToolOperation::set_cancellation_handler(std::function<void()> cancellation_handler)
{
    const std::scoped_lock lock(m_mutex);
    if (m_state != State::Completed) {
        m_cancellation_handler = std::move(cancellation_handler);
    }
}

bool ToolOperation::is_cancellation_requested() const
{
    const std::scoped_lock lock(m_mutex);
    return m_is_cancellation_requested;
}

bool ToolOperation::is_completed() const
{
    const std::scoped_lock lock(m_mutex);
    return m_state == State::Completed;
}

std::optional<ToolOperation::Clock::time_point> ToolOperation::completion_time() const
{
    const std::scoped_lock lock(m_mutex);
    return m_completion_time;
}

bool ToolOperation::try_start()
{
    const std::scoped_lock lock(m_mutex);
    if (m_state != State::Queued) {
        return false;
    }

    m_state = State::Running;
    return true;
}

bool ToolOperation::complete_if_not_started(CallToolResult result)
{
    Observers observers;
    CallToolResult stored_result;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_state != State::Queued) {
            return false;
        }

        observers     = complete_locked(std::move(result));
        stored_result = *m_result;
    }

    notify_completed(observers, stored_result);
    return true;
}

bool ToolOperation::cancel_if_not_started()
{
    return complete_if_not_started(
        CallToolResult::error("The operation was cancelled before it started.")
    );
}

void ToolOperation::cancel()
{
    if (cancel_if_not_started()) {
        return;
    }

    std::function<void()> cancellation_handler;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_state == State::Completed) {
            return;
        }

        m_is_cancellation_requested = true;
        // Moved out, so that it runs only once.
        cancellation_handler   = std::move(m_cancellation_handler);
        m_cancellation_handler = nullptr;
    }

    if (cancellation_handler != nullptr) {
        cancellation_handler();
    }
}

ToolOperationSnapshot ToolOperation::subscribe(std::weak_ptr<IToolOperationObserver> observer)
{
    const std::scoped_lock lock(m_mutex);
    if (m_state != State::Completed) {
        m_observers.push_back(std::move(observer));
    }

    return ToolOperationSnapshot{.latest_progress = m_latest_progress, .result = m_result};
}

ToolOperation::Observers ToolOperation::complete_locked(CallToolResult&& result)
{
    m_state                = State::Completed;
    m_result               = std::move(result);
    m_completion_time      = Clock::now();
    m_cancellation_handler = nullptr;
    return std::move(m_observers);
}

} // namespace Slic3r::Biz::Mcp
