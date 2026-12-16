#include "Slic3r/Biz/Mcp/PendingRequest.hpp"

#include "JsonRpc.hpp"
#include "ResultEncoder.hpp"
#include "Slic3r/Biz/Mcp/IToolExecutor.hpp"

namespace Slic3r::Biz::Mcp {

namespace {

// Protects the client from a flood of progress notifications.
constexpr std::chrono::milliseconds min_progress_notification_interval{250};

// Every request that waits for a tool operation is a tool call.
constexpr std::string_view call_tool_method = "tools/call";

} // namespace

PendingRequest::PendingRequest(
    nlohmann::json request_id,
    std::optional<nlohmann::json> progress_token,
    std::shared_ptr<ToolOperation> tool_operation,
    const bool is_starter,
    std::shared_ptr<const ResultEncoder> result_encoder,
    IToolExecutor& tool_executor,
    std::shared_ptr<IResponseSink> response_sink
) :
    m_request_id(std::move(request_id)),
    m_progress_token(std::move(progress_token)),
    m_tool_operation(std::move(tool_operation)),
    m_is_starter(is_starter),
    m_result_encoder(std::move(result_encoder)),
    m_tool_executor(tool_executor),
    m_response_sink(std::move(response_sink))
{}

void PendingRequest::follow_tool_operation()
{
    ToolOperationSnapshot snapshot = m_tool_operation->subscribe(weak_from_this());
    if (snapshot.result.has_value()) {
        send_call_tool_result(*snapshot.result);
        return;
    }

    const std::scoped_lock lock(m_mutex);
    if (!m_latest_progress.has_value()) {
        m_latest_progress = std::move(snapshot.latest_progress);
    }
}

bool PendingRequest::abandon_tool_operation_that_did_not_start()
{
    return m_tool_operation->complete_if_not_started(
        CallToolResult::
            error("PrusaSlicer is busy and did not start the tool in time. Try it again later.")
    );
}

void PendingRequest::answer_still_running()
{
    nlohmann::json state  = nlohmann::json::object();
    state["status"]       = "running";
    state["operation_id"] = m_tool_operation->id();
    state["tool"]         = m_tool_operation->tool_name();

    const std::scoped_lock lock(m_mutex);
    if (m_response_sink == nullptr) {
        return;
    }

    if (m_latest_progress.has_value()) {
        state["progress"] = m_latest_progress->progress;
        if (m_latest_progress->total.has_value()) {
            state["total"] = *m_latest_progress->total;
        }

        if (!m_latest_progress->message.empty()) {
            state["message"] = m_latest_progress->message;
        }
    }

    send_result_locked(CallToolResult::success(state));
}

void PendingRequest::cancel()
{
    end_exchange_and_cancel_started_operation(true);
}

void PendingRequest::on_client_disconnected()
{
    // A client of the modern era cancels a request by closing the connection.
    if (m_result_encoder->era() == ProtocolEra::Modern) {
        end_exchange_and_cancel_started_operation(false);
        return;
    }

    // The tool operation keeps running. The client did not cancel it and can attach to it again.
    detach();
}

void PendingRequest::detach()
{
    const std::scoped_lock lock(m_mutex);
    m_response_sink = nullptr;
}

void PendingRequest::on_tool_operation_progress(const ToolProgress& progress)
{
    const std::scoped_lock lock(m_mutex);
    m_latest_progress = progress;
    if (m_response_sink == nullptr || !m_progress_token.has_value()) {
        return;
    }

    // The protocol requires the progress to increase with every notification.
    const Clock::time_point now = Clock::now();
    const bool is_progress_increased =
        !m_last_notified_progress.has_value() || progress.progress > *m_last_notified_progress;
    const bool is_interval_elapsed = !m_last_notification_time.has_value()
        || now - *m_last_notification_time >= min_progress_notification_interval;
    if (!is_progress_increased || !is_interval_elapsed) {
        return;
    }

    nlohmann::json params   = nlohmann::json::object();
    params["progressToken"] = *m_progress_token;
    params["progress"]      = progress.progress;
    if (progress.total.has_value()) {
        params["total"] = *progress.total;
    }

    if (!progress.message.empty()) {
        params["message"] = progress.message;
    }

    m_response_sink->send_notification(
        JsonRpc::make_notification("notifications/progress", std::move(params))
    );
    m_last_notified_progress = progress.progress;
    m_last_notification_time = now;
}

void PendingRequest::on_tool_operation_completed(const CallToolResult& result)
{
    send_call_tool_result(result);
}

void PendingRequest::end_exchange_and_cancel_started_operation(const bool closes_exchange)
{
    {
        const std::scoped_lock lock(m_mutex);
        // The exchange already ended with the answer or without the client, so it stays as it is.
        if (m_response_sink == nullptr) {
            return;
        }

        if (closes_exchange) {
            m_response_sink->close_without_response();
        }

        m_response_sink = nullptr;
    }

    // Only after the exchange ended, because a cancellation handler can complete the operation
    // at once and its result must not reach the client.
    if (m_is_starter) {
        m_tool_executor.cancel_tool_operation(m_tool_operation);
    }
}

void PendingRequest::send_call_tool_result(const CallToolResult& result)
{
    const std::scoped_lock lock(m_mutex);
    if (m_response_sink != nullptr) {
        send_result_locked(result);
    }
}

void PendingRequest::send_result_locked(const CallToolResult& result)
{
    m_response_sink->send_response(
        JsonRpc::make_result_response(
            m_request_id,
            m_result_encoder
                ->encode_result(call_tool_method, JsonRpc::make_call_tool_result(result))
        )
    );
    m_response_sink = nullptr;
}

} // namespace Slic3r::Biz::Mcp
