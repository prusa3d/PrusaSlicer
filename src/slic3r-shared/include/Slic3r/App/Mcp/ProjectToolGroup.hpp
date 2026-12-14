#pragma once

#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"

namespace Slic3r::App {
class ProjectSaver;
} // namespace Slic3r::App

namespace Slic3r::App::Mcp {

/**
 * @brief Tools that create, open and save projects and import models. It lives on the main thread
 * and the loading jobs complete its operations, so an operation ends also after the group is gone.
 */
class ProjectToolGroup final :
    public Biz::Mcp::IToolGroup,
    public Biz::IProjectsChangedListener,
    public Biz::Platform::JobManager::IJobManagerStatusChangedListener
{
public:
    ProjectToolGroup(
        Biz::ProjectInteractor& project_interactor,
        ProjectSaver& project_saver,
        Biz::Platform::JobManager::JobManager& job_manager
    );

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

    void on_project_load_failed(const std::string& error) override;
    void on_job_manager_status_changed(
        const Biz::Platform::JobManager::JobManagerStatus& job_manager_status
    ) override;

private:
    /**
     * @brief An operation of open_project that waits until the file is loaded in the background.
     */
    struct PendingProjectOpen;

    /**
     * @brief An operation of open_project or import_models and the loading job that it waits for.
     */
    struct LoadingJob
    {
        std::string job_name;
        std::shared_ptr<Biz::Mcp::ToolOperation> tool_operation;
    };

    Biz::Mcp::CallToolResult new_project() const;
    void open_project(
        const nlohmann::json& arguments,
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation
    );
    void import_models(
        const nlohmann::json& arguments,
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation
    );
    Biz::Mcp::CallToolResult save_project(const nlohmann::json& arguments) const;

    /**
     * @brief Reports the progress of the loading job to the operation and stops the job when the
     * operation is cancelled.
     */
    void follow_loading_job(
        const std::string& job_name,
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation
    );

    Biz::ProjectInteractor& m_project_interactor;
    ProjectSaver& m_project_saver;
    Biz::Platform::JobManager::JobManager& m_job_manager;
    /// Only one project is opened at a time, because the reason of a failure reaches the group
    /// through a listener that can not tell two loads apart.
    std::shared_ptr<PendingProjectOpen> m_pending_project_open;
    std::vector<LoadingJob> m_loading_jobs;

    Biz::ListenerScope<Biz::IProjectsChangedListener, Biz::ProjectInteractor, ProjectToolGroup>
        m_projects_changed_listener_scope;
    Biz::ListenerScope<
        Biz::Platform::JobManager::IJobManagerStatusChangedListener,
        Biz::Platform::JobManager::JobManager,
        ProjectToolGroup>
        m_job_manager_listener_scope;
};

} // namespace Slic3r::App::Mcp
