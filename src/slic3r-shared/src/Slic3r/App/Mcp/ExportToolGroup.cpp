#include "Slic3r/App/Mcp/ExportToolGroup.hpp"

#include <algorithm>
#include <any>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/operations.hpp>
#include <fmt/format.h>

#include "BedLookup.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/Mcp/ToolOperation.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/PrintHost/PrintHostJob.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/StatusCache.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolOperation;
using Biz::Mcp::ToolParameter;
using Biz::Mcp::ToolParameters;
using Biz::Mcp::ToolProgress;

namespace {

constexpr double full_progress = 100.0;

/**
 * @brief The file that the export of a bed of one printer technology writes.
 */
struct PrintFile
{
    /// What the file holds, for the messages.
    const char* content_name;
    const char* first_extension;
    const char* second_extension;
    /// The refusal of a bed of the other printer technology.
    const char* other_technology_message;
};

constexpr PrintFile gcode_file{
    .content_name     = "G-code",
    .first_extension  = ".gcode",
    .second_extension = ".bgcode",
    .other_technology_message =
        "The bed belongs to an SLA printer, which has no G-code. Call export_sla_archive to "
        "export it.",
};

constexpr PrintFile sla_archive_file{
    .content_name     = "SLA archive",
    .first_extension  = ".sl1",
    .second_extension = ".sl1s",
    .other_technology_message =
        "The bed belongs to an FDM printer. Call export_gcode to export it.",
};

const PrintFile& print_file_of(const Domain::PrinterTechnology technology)
{
    return technology == Domain::PrinterTechnology::SLA ? sla_archive_file : gcode_file;
}

CallToolResult
make_write_error(const Domain::PrinterTechnology technology, const std::string& message)
{
    return CallToolResult::error(
        fmt::format(
            "The {} could not be written. {}",
            print_file_of(technology).content_name,
            message
        )
    );
}

ToolParameters make_export_parameters()
{
    return {
        ToolParameter{
            .name         = "path",
            .description  = "Absolute path of the file to write. Its folder must exist.",
            .value_schema = Biz::Mcp::string_value(),
            .required     = true,
        },
        make_bed_id_parameter(),
        ToolParameter{
            .name          = "overwrite",
            .description   = "Replace the file when it already exists.",
            .value_schema  = Biz::Mcp::boolean_value(),
            .default_value = false,
        },
    };
}

} // namespace

ExportToolGroup::ExportToolGroup(
    Biz::ProjectInteractor& project_interactor,
    Biz::Platform::JobManager::JobManager& job_manager
) :
    m_project_interactor(project_interactor),
    m_result_export_listener_scope(project_interactor.result_export_interactor(), *this),
    m_job_manager_listener_scope(job_manager, *this)
{}

void ExportToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "export_gcode",
            .title = "Export G-code",
            .description =
                "Writes the G-code of a sliced bed of an FDM printer to a file. The extension of "
                "the path chooses the format, .gcode for text and .bgcode for binary G-code. "
                "The bed must be sliced first with the slice tool.",
            .parameters  = make_export_parameters(),
            .annotations = {.destructive_hint = true, .idempotent_hint = true},
            .handler =
                [this](
                    const nlohmann::json& arguments,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { export_print_file(arguments, tool_operation, Domain::PrinterTechnology::FFF); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "export_sla_archive",
            .title = "Export SLA archive",
            .description =
                "Writes the archive of a sliced bed of an SLA printer to a file with the extension "
                ".sl1 or .sl1s. The settings of the printer choose the format of the layer images "
                "in it. The bed must be sliced first with the slice tool.",
            .parameters  = make_export_parameters(),
            .annotations = {.destructive_hint = true, .idempotent_hint = true},
            .handler =
                [this](
                    const nlohmann::json& arguments,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { export_print_file(arguments, tool_operation, Domain::PrinterTechnology::SLA); },
        }
    );
}

void ExportToolGroup::on_result_export_job_started(
    const boost::filesystem::path& destination_path,
    const std::size_t job_id
)
{
    for (PendingExport& pending_export : m_pending_exports) {
        if (pending_export.destination_path == destination_path) {
            pending_export.job_id = job_id;
        }
    }
}

void ExportToolGroup::on_result_export_failed(
    const boost::filesystem::path& destination_path,
    const std::string& message
)
{
    for (const PendingExport& pending_export : m_pending_exports) {
        if (pending_export.destination_path == destination_path) {
            pending_export.tool_operation->complete(
                make_write_error(pending_export.technology, message)
            );
        }
    }

    remove_completed_exports();
}

void ExportToolGroup::on_job_manager_status_changed(
    const Biz::Platform::JobManager::JobManagerStatus& job_manager_status
)
{
    for (const auto& [job_name, job_progress] : job_manager_status) {
        const Biz::PrintHost::PrintHostJobProgressPayload* payload = std::any_cast<
            Biz::PrintHost::PrintHostJobProgressPayload>(&job_progress.progress_detail.payload);
        if (payload == nullptr) {
            continue;
        }

        for (const PendingExport& pending_export : m_pending_exports) {
            if (pending_export.job_id != payload->id) {
                continue;
            }

            if (job_progress.status == Domain::JobStatus::Finished) {
                boost::system::error_code size_error;
                nlohmann::json exported_file = nlohmann::json::object();
                exported_file["path"]        = pending_export.destination_path.string();
                exported_file["size_bytes"] =
                    boost::filesystem::file_size(pending_export.destination_path, size_error);
                pending_export.tool_operation->complete(CallToolResult::success(exported_file));
            } else if (job_progress.status == Domain::JobStatus::Failed) {
                pending_export.tool_operation->complete(
                    make_write_error(pending_export.technology, payload->message)
                );
            } else if (job_progress.percent.has_value()) {
                pending_export.tool_operation->report_progress(
                    ToolProgress{.progress = job_progress.percent->value, .total = full_progress}
                );
            }
        }
    }

    remove_completed_exports();
}

void ExportToolGroup::export_print_file(
    const nlohmann::json& arguments,
    const std::shared_ptr<ToolOperation>& tool_operation,
    const Domain::PrinterTechnology technology
)
{
    const PrintFile& print_file = print_file_of(technology);
    const tl::expected<Domain::SlicingId, std::string> slicing_id =
        find_bed_slicing_id(m_project_interactor, arguments);
    if (!slicing_id.has_value()) {
        tool_operation->complete(CallToolResult::error(slicing_id.error()));
        return;
    }

    if (is_sla_bed(m_project_interactor, *slicing_id)
        != (technology == Domain::PrinterTechnology::SLA))
    {
        tool_operation->complete(CallToolResult::error(print_file.other_technology_message));
        return;
    }

    const boost::filesystem::path destination_path{
        arguments.at("path").get_ref<const std::string&>()
    };
    const std::string extension = destination_path.extension().string();
    boost::system::error_code file_error;

    // The export itself asserts some of these conditions and it replaces a file without asking.
    if (!destination_path.is_absolute()) {
        tool_operation->complete(CallToolResult::error("The path must be absolute."));
        return;
    }

    if (!boost::iequals(extension, print_file.first_extension)
        && !boost::iequals(extension, print_file.second_extension))
    {
        tool_operation->complete(
            CallToolResult::error(
                fmt::format(
                    "The file must have the extension {} or {}.",
                    print_file.first_extension,
                    print_file.second_extension
                )
            )
        );
        return;
    }

    if (!boost::filesystem::is_directory(destination_path.parent_path(), file_error)) {
        tool_operation->complete(
            CallToolResult::error(
                fmt::
                    format("The folder {} does not exist.", destination_path.parent_path().string())
            )
        );
        return;
    }

    if (boost::filesystem::exists(destination_path, file_error)
        && !arguments.at("overwrite").get<bool>())
    {
        tool_operation->complete(
            CallToolResult::error(
                "The file already exists. Call the tool again with overwrite set to true "
                "to replace it."
            )
        );
        return;
    }

    if (!is_bed_sliced(m_project_interactor, *slicing_id)) {
        tool_operation->complete(
            CallToolResult::error("The bed is not sliced. Call the slice tool first.")
        );
        return;
    }

    const bool is_destination_used = std::ranges::any_of(
        m_pending_exports,
        [&destination_path](const PendingExport& pending_export)
        { return pending_export.destination_path == destination_path; }
    );
    if (is_destination_used) {
        tool_operation->complete(CallToolResult::error("Another export to this file is running."));
        return;
    }

    m_pending_exports.push_back(
        PendingExport{
            .destination_path = destination_path,
            .job_id           = std::nullopt,
            .tool_operation   = tool_operation,
            .technology       = technology,
        }
    );
    m_project_interactor.do_result_export(*slicing_id, destination_path);
}

void ExportToolGroup::remove_completed_exports()
{
    std::erase_if(
        m_pending_exports,
        [](const PendingExport& pending_export)
        { return pending_export.tool_operation->is_completed(); }
    );
}

} // namespace Slic3r::App::Mcp
