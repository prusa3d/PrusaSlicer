#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz::Mcp {

using ToolOperationId = std::uint64_t;

struct ToolProgress
{
    double progress{0.0};
    std::optional<double> total;
    std::string message;
};

/**
 * @brief Follows one tool operation. It is called from the thread of the tool and must not block.
 */
class IToolOperationObserver
{
public:
    virtual ~IToolOperationObserver() = default;

    virtual void on_tool_operation_progress(const ToolProgress& progress)  = 0;
    virtual void on_tool_operation_completed(const CallToolResult& result) = 0;
};

/**
 * @brief State of a tool operation at the moment an observer subscribed to it.
 */
struct ToolOperationSnapshot
{
    std::optional<ToolProgress> latest_progress;
    /// Set when the operation was already completed.
    std::optional<CallToolResult> result;
};

/**
 * @brief One operation of a tool, independent of the request that started it. It is thread safe.
 */
class ToolOperation
{
public:
    using Clock = std::chrono::steady_clock;

    ToolOperation(ToolOperationId id, std::string tool_name);

    ToolOperationId id() const
    {
        return m_id;
    }

    const std::string& tool_name() const
    {
        return m_tool_name;
    }

    void report_progress(ToolProgress progress);

    /**
     * @brief Delivers the result. Only the first result is used.
     *
     * @return False when the operation was already completed.
     */
    bool complete(CallToolResult result);

    /**
     * @brief Sets what stops the operation of the tool. It runs once on the cancelling thread.
     */
    void set_cancellation_handler(std::function<void()> cancellation_handler);

    bool is_cancellation_requested() const;
    bool is_completed() const;
    std::optional<Clock::time_point> completion_time() const;

    /**
     * @brief Marks the operation as running.
     *
     * @return False when the operation must not start any more.
     */
    bool try_start();

    /**
     * @brief Completes an operation whose tool did not start yet.
     *
     * @return False when the tool already started.
     */
    bool complete_if_not_started(CallToolResult result);

    /**
     * @brief Completes an operation whose tool did not start yet as cancelled. Thread safe.
     *
     * @return False when the tool already started, so only its cancellation handler can stop it.
     */
    bool cancel_if_not_started();

    /**
     * @brief Asks the tool to stop. An operation that did not start yet is completed with an error.
     */
    void cancel();

    ToolOperationSnapshot subscribe(std::weak_ptr<IToolOperationObserver> observer);

private:
    enum class State
    {
        Queued,
        Running,
        Completed
    };

    using Observers = std::vector<std::weak_ptr<IToolOperationObserver>>;

    /**
     * @brief Stores the result. The mutex must be locked.
     *
     * @return Observers to notify after the mutex is unlocked.
     */
    Observers complete_locked(CallToolResult&& result);

    const ToolOperationId m_id;
    const std::string m_tool_name;

    mutable std::mutex m_mutex;
    State m_state{State::Queued};
    bool m_is_cancellation_requested{false};
    std::function<void()> m_cancellation_handler;
    std::optional<ToolProgress> m_latest_progress;
    std::optional<CallToolResult> m_result;
    std::optional<Clock::time_point> m_completion_time;
    Observers m_observers;
};

} // namespace Slic3r::Biz::Mcp
