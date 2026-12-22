#include "Slic3r/App/Mcp/SlicingToolGroup.hpp"

#include <fmt/format.h>

#include "BedLookup.hpp"
#include "Slic3r/App/DisplayStrings.hpp"
#include "Slic3r/Biz/Mcp/ToolOperation.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Slicing/SlicingInteractor.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "libslic3r/SLAResult.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolOperation;
using Biz::Mcp::ToolParameter;
using Biz::Mcp::ToolProgress;
using Biz::Slicing::StatusCode;

namespace {

constexpr double full_progress = 100.0;

// The statistics hold the resin in cubic millimeters, the result gives it in milliliters.
constexpr double cubic_millimeters_per_milliliter = 1000.0;

nlohmann::json statistics_to_json(const Domain::FullPrintStatistics& statistics)
{
    nlohmann::json result                  = nlohmann::json::object();
    result["estimated_print_time_seconds"] = statistics.normal_mode_time.time;
    if (statistics.silent_mode_time.has_value()) {
        result["estimated_silent_print_time_seconds"] = statistics.silent_mode_time->time;
    }

    result["filament_used_mm"]  = statistics.total_used_filament_mm;
    result["filament_used_g"]   = statistics.total_used_filament_g;
    result["filament_cost"]     = statistics.total_filament_cost;
    result["tool_change_count"] = statistics.total_toolchanges;
    return result;
}

nlohmann::json sla_result_to_json(const Biz::Slicing::SLAResult& sla_result)
{
    const Domain::SLA::PrintStatistics& statistics = *sla_result.export_data->print_statistics;
    const double resin_volume = statistics.objects_used_material + statistics.support_used_material;

    nlohmann::json result                  = nlohmann::json::object();
    result["estimated_print_time_seconds"] = statistics.estimated_print_time;
    result["resin_used_ml"]                = resin_volume / cubic_millimeters_per_milliliter;
    result["layer_count"]                  = sla_result.heights.size();
    result["fits_bed"]                     = sla_result.contained_in_bed;
    return result;
}

/**
 * @brief Writes the statistics of a bed that is_bed_sliced reports as sliced.
 */
nlohmann::json
sliced_bed_to_json(Biz::ProjectInteractor& project_interactor, const Domain::SlicingId slicing_id)
{
    if (is_sla_bed(project_interactor, slicing_id)) {
        return sla_result_to_json(
            project_interactor.sla_result_cache().get_result(slicing_id)->get()
        );
    }

    const Biz::FDMResultRef result = *project_interactor.fdm_result_cache().get_result(slicing_id);
    return statistics_to_json(std::get<Domain::FullPrintStatistics>(result.get().print_statistics));
}

} // namespace

SlicingToolGroup::SlicingToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor),
    m_status_cache_listener_scope(project_interactor.status_cache(), *this),
    m_result_cache_listener_scope(project_interactor.fdm_result_cache(), *this),
    m_sla_result_cache_listener_scope(project_interactor.sla_result_cache(), *this)
{}

void SlicingToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "slice",
            .title = "Slice bed",
            .description =
                "Slices a bed of the selected project and waits until it is done. Returns the "
                "estimated print time, the used filament or resin and the warnings. When the bed "
                "is already sliced, it returns the result at once. Slicing can take minutes. "
                "It can be stopped with cancel_operation.",
            .parameters  = {make_bed_id_parameter()},
            .annotations = {.idempotent_hint = true},
            .handler =
                [this](
                    const nlohmann::json& arguments,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { slice(arguments, tool_operation); },
        }
    );
}

void SlicingToolGroup::on_status_cache_status_code_changed(const Domain::SlicingId slicing_id)
{
    update_pending_slices(slicing_id);
}

void SlicingToolGroup::on_status_cache_progress_changed(const Domain::SlicingId slicing_id)
{
    const std::optional<Biz::Slicing::Status> status =
        m_project_interactor.status_cache().get_status(slicing_id);
    if (!status.has_value() || !status->progress.has_value()) {
        return;
    }

    const ToolProgress progress{
        .progress = status->progress->progress.value,
        .total    = full_progress,
        .message  = App::to_display_string(status->progress->progress_info),
    };
    for (const PendingSlice& pending_slice : m_pending_slices) {
        if (pending_slice.slicing_id == slicing_id) {
            pending_slice.tool_operation->report_progress(progress);
        }
    }
}

void SlicingToolGroup::on_fdm_result_cache_changed(const Domain::SlicingId slicing_id)
{
    update_pending_slices(slicing_id);
}

void SlicingToolGroup::on_sla_result_cache_changed(const Domain::SlicingId& slicing_id)
{
    update_pending_slices(slicing_id);
}

void SlicingToolGroup::
    slice(const nlohmann::json& arguments, const std::shared_ptr<ToolOperation>& tool_operation)
{
    const tl::expected<Domain::SlicingId, std::string> found_slicing_id =
        find_bed_slicing_id(m_project_interactor, arguments);
    if (!found_slicing_id.has_value()) {
        tool_operation->complete(CallToolResult::error(found_slicing_id.error()));
        return;
    }

    const Domain::SlicingId slicing_id = *found_slicing_id;
    const std::optional<Biz::Slicing::Status> status =
        m_project_interactor.status_cache().get_status(slicing_id);

    PendingSlice pending_slice{
        .slicing_id       = slicing_id,
        .tool_operation   = tool_operation,
        .was_slicing_seen = status->code != StatusCode::Modified,
    };
    if (std::optional<CallToolResult> final_result = find_final_result(pending_slice)) {
        tool_operation->complete(std::move(*final_result));
        return;
    }

    if (status->code == StatusCode::Modified) {
        m_project_interactor.slicing_interactor().slice_bed(slicing_id);
        tool_operation->set_cancellation_handler(
            [this, slicing_id]() { cancel_slicing(slicing_id); }
        );
    } else {
        // Only the operation that started the slicing may stop it.
        tool_operation->set_cancellation_handler(
            [this, weak_tool_operation = std::weak_ptr<ToolOperation>(tool_operation)]()
            {
                if (const std::shared_ptr<ToolOperation> cancelled_tool_operation =
                        weak_tool_operation.lock())
                {
                    stop_waiting_for_slicing(*cancelled_tool_operation);
                }
            }
        );
    }

    m_pending_slices.push_back(std::move(pending_slice));
}

void SlicingToolGroup::cancel_slicing(const Domain::SlicingId slicing_id)
{
    m_project_interactor.slicing_interactor().stop_slicing_bed(slicing_id);

    // A bed that only waited in the queue gets no notification, so its operations end here.
    for (const PendingSlice& pending_slice : m_pending_slices) {
        if (pending_slice.slicing_id == slicing_id && !pending_slice.was_slicing_seen) {
            pending_slice.tool_operation->complete(CallToolResult::error("Slicing was cancelled."));
        }
    }

    std::erase_if(
        m_pending_slices,
        [](const PendingSlice& pending_slice)
        { return pending_slice.tool_operation->is_completed(); }
    );
}

void SlicingToolGroup::stop_waiting_for_slicing(ToolOperation& tool_operation)
{
    tool_operation.complete(CallToolResult::error("Slicing was cancelled."));
    std::erase_if(
        m_pending_slices,
        [](const PendingSlice& pending_slice)
        { return pending_slice.tool_operation->is_completed(); }
    );
}

void SlicingToolGroup::update_pending_slices(const Domain::SlicingId slicing_id)
{
    const std::optional<Biz::Slicing::Status> status =
        m_project_interactor.status_cache().get_status(slicing_id);
    const bool is_slicing = status.has_value()
        && (status->code == StatusCode::Running || status->code == StatusCode::Updating);

    for (PendingSlice& pending_slice : m_pending_slices) {
        if (pending_slice.slicing_id != slicing_id) {
            continue;
        }

        pending_slice.was_slicing_seen = pending_slice.was_slicing_seen || is_slicing;
        if (std::optional<CallToolResult> final_result = find_final_result(pending_slice)) {
            pending_slice.tool_operation->complete(std::move(*final_result));
        }
    }

    // Also removes the operations completed from outside, for example when the server stopped.
    std::erase_if(
        m_pending_slices,
        [](const PendingSlice& pending_slice)
        { return pending_slice.tool_operation->is_completed(); }
    );
}

std::optional<CallToolResult>
SlicingToolGroup::find_final_result(const PendingSlice& pending_slice) const
{
    const Domain::SlicingId slicing_id = pending_slice.slicing_id;
    const std::optional<Biz::Slicing::Status> status =
        m_project_interactor.status_cache().get_status(slicing_id);
    if (!m_project_interactor.project_exists(slicing_id.project_id)
        || !status.has_value()
        || status->code == StatusCode::Removed)
    {
        return CallToolResult::error("The bed was removed.");
    }

    const Domain::Project& project = m_project_interactor.project(slicing_id.project_id);
    switch (status->code) {
    case StatusCode::Finished: {
        if (!is_bed_sliced(m_project_interactor, slicing_id)) {
            // The result with the G-code or the layer files arrives in its own notification.
            return std::nullopt;
        }

        nlohmann::json warnings = nlohmann::json::array();
        for (const Biz::Slicing::Warning& warning : status->warrnings) {
            warnings.push_back(App::to_display_string(warning, project));
        }

        nlohmann::json sliced_bed = sliced_bed_to_json(m_project_interactor, slicing_id);
        sliced_bed["status"]      = "finished";
        sliced_bed["bed_id"]      = slicing_id.bed_instance_id;
        sliced_bed["warnings"]    = std::move(warnings);
        return CallToolResult::success(sliced_bed);
    }
    case StatusCode::Empty:
        return CallToolResult::error(
            "The bed has no printable object, so there is nothing to slice."
        );
    case StatusCode::InvalidData: {
        std::string message = "The bed can not be sliced.";
        for (const Biz::Slicing::Error& error : status->errors) {
            message += " " + App::to_display_string(error, project);
        }

        return CallToolResult::error(std::move(message));
    }
    case StatusCode::Modified:
        if (!pending_slice.was_slicing_seen) {
            return std::nullopt;
        }

        return CallToolResult::error(
            pending_slice.tool_operation->is_cancellation_requested() ?
                "Slicing was cancelled." :
                "Slicing was interrupted because the project changed. Call slice again."
        );
    case StatusCode::Running:
    case StatusCode::Updating:
    case StatusCode::Stopping:
    case StatusCode::Removed:
        return std::nullopt;
    }

    return std::nullopt;
}

} // namespace Slic3r::App::Mcp
