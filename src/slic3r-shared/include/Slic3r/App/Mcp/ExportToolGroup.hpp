#pragma once

#include <memory>
#include <optional>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"
#include "Slic3r/Biz/ResultExport/IResultExportListener.hpp"
#include "Slic3r/Biz/ResultExport/ResultExportInteractor.hpp"
#include "Slic3r/Domain/PrinterTechnology.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools of the main thread that export the result of slicing to a file and complete
 * their operations from the notifications about the job that writes the file.
 */
class ExportToolGroup final :
    public Biz::Mcp::IToolGroup,
    public Biz::ResultExport::IResultExportListener,
    public Biz::Platform::JobManager::IJobManagerStatusChangedListener
{
public:
    ExportToolGroup(
        Biz::ProjectInteractor& project_interactor,
        Biz::Platform::JobManager::JobManager& job_manager
    );

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

    void on_result_export_job_started(
        const boost::filesystem::path& destination_path,
        std::size_t job_id
    ) override;
    void on_result_export_failed(
        const boost::filesystem::path& destination_path,
        const std::string& message
    ) override;
    void on_job_manager_status_changed(
        const Biz::Platform::JobManager::JobManagerStatus& job_manager_status
    ) override;

private:
    struct PendingExport
    {
        boost::filesystem::path destination_path;
        /// Set when the job that writes the file started.
        std::optional<std::size_t> job_id;
        std::shared_ptr<Biz::Mcp::ToolOperation> tool_operation;
        /// The technology of the printer, which tells what the file holds.
        Domain::PrinterTechnology technology{Domain::PrinterTechnology::FFF};
    };

    /**
     * @brief Exports a bed of a printer of the given technology, G-code for an FDM printer and
     * an SLA archive for an SLA printer.
     */
    void export_print_file(
        const nlohmann::json& arguments,
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation,
        Domain::PrinterTechnology technology
    );
    void remove_completed_exports();

    Biz::ProjectInteractor& m_project_interactor;
    std::vector<PendingExport> m_pending_exports;

    Biz::ListenerScope<
        Biz::ResultExport::IResultExportListener,
        Biz::ResultExport::ResultExportInteractor,
        ExportToolGroup>
        m_result_export_listener_scope;
    Biz::ListenerScope<
        Biz::Platform::JobManager::IJobManagerStatusChangedListener,
        Biz::Platform::JobManager::JobManager,
        ExportToolGroup>
        m_job_manager_listener_scope;
};

} // namespace Slic3r::App::Mcp
