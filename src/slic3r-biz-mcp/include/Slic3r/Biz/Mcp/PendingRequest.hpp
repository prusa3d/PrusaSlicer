#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IResponseSink.hpp"
#include "Slic3r/Biz/Mcp/ToolOperation.hpp"

namespace Slic3r::Biz::Mcp {

class IToolExecutor;
class ResultEncoder;

/**
 * @brief A request of a client that waits for a tool operation. It is thread safe.
 */
class PendingRequest final :
    public IToolOperationObserver,
    public std::enable_shared_from_this<PendingRequest>
{
public:
    /**
     * @brief Creates a request that waits for the given tool operation.
     *
     * @param progress_token Set when the client asked for progress notifications.
     * @param is_starter True for the request that started the tool operation.
     */
    PendingRequest(
        nlohmann::json request_id,
        std::optional<nlohmann::json> progress_token,
        std::shared_ptr<ToolOperation> tool_operation,
        bool is_starter,
        std::shared_ptr<const ResultEncoder> result_encoder,
        IToolExecutor& tool_executor,
        std::shared_ptr<IResponseSink> response_sink
    );

    /**
     * @brief Starts to follow the tool operation. Call it once, right after the construction.
     */
    void follow_tool_operation();

    /**
     * @brief Answers with an error when the tool did not start yet. The tool then never starts.
     *
     * @return False when the tool already started.
     */
    bool abandon_tool_operation_that_did_not_start();

    /**
     * @brief Answers that the tool operation still runs. The client can attach to it again later.
     */
    void answer_still_running();

    /**
     * @brief Ends a request that the client cancelled and cancels the operation that it started.
     */
    void cancel();

    /**
     * @brief Tells that the client closed the connection. In the modern era it is a cancellation.
     */
    void on_client_disconnected();

    /**
     * @brief Stops using the response sink. No call of the sink runs or starts after it returns.
     */
    void detach();

    void on_tool_operation_progress(const ToolProgress& progress) override;
    void on_tool_operation_completed(const CallToolResult& result) override;

private:
    using Clock = std::chrono::steady_clock;

    /**
     * @brief Ends the exchange and then cancels the operation when this request started it.
     *
     * @param closes_exchange False when the transport has no exchange to close any more.
     */
    void end_exchange_and_cancel_started_operation(bool closes_exchange);

    void send_call_tool_result(const CallToolResult& result);

    /**
     * @brief Sends the result of the operation, which ends the exchange. The mutex must be locked.
     */
    void send_result_locked(const CallToolResult& result);

    const nlohmann::json m_request_id;
    const std::optional<nlohmann::json> m_progress_token;
    const std::shared_ptr<ToolOperation> m_tool_operation;
    const bool m_is_starter;
    /// Gives the results the form of the era of the request.
    const std::shared_ptr<const ResultEncoder> m_result_encoder;
    IToolExecutor& m_tool_executor;

    std::mutex m_mutex;
    /// Null after the exchange ended.
    std::shared_ptr<IResponseSink> m_response_sink;
    std::optional<ToolProgress> m_latest_progress;
    std::optional<double> m_last_notified_progress;
    std::optional<Clock::time_point> m_last_notification_time;
};

} // namespace Slic3r::Biz::Mcp
