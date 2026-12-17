#include "Slic3r/App/Mcp/ProjectToolGroup.hpp"

#include <any>
#include <vector>

#include <boost/filesystem/operations.hpp>
#include <fmt/format.h>

#include "RecordingDialogProvider.hpp"
#include "Slic3r/App/ProjectSaver.hpp"
#include "Slic3r/Biz/ArrangeInteractor.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/FileOpen/FileLoadJob.hpp"
#include "Slic3r/Biz/Mcp/ToolOperation.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Mcp {

using Biz::FileOpen::FileLoadResult;
using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolOperation;
using Biz::Mcp::ToolParameter;
using Biz::Mcp::ToolProgress;

namespace {

constexpr double full_progress = 100.0;

/**
 * @brief Finds what is wrong with a file that a tool should read.
 */
std::optional<std::string> find_input_file_error(const boost::filesystem::path& file_path)
{
    boost::system::error_code file_error;
    if (!file_path.is_absolute()) {
        return fmt::format("The path {} must be absolute.", file_path.string());
    }

    if (!boost::filesystem::is_regular_file(file_path, file_error)) {
        return fmt::format("The file {} does not exist.", file_path.string());
    }

    return std::nullopt;
}

nlohmann::json project_to_json(const Biz::ProjectInteractor& project_interactor)
{
    const Domain::Project& project = project_interactor.selected_project();

    nlohmann::json opened_project = nlohmann::json::object();
    opened_project["project_id"]  = project_interactor.selected_project_id();
    opened_project["name"]        = project.file_name();
    opened_project["file_path"]   = project.loaded_file_path().string();
    return opened_project;
}

/**
 * @brief Tells how far a loading job is, in the words of the loading dialog of the application.
 */
ToolProgress make_loading_progress(const Biz::Platform::JobManager::Progress& job_progress)
{
    ToolProgress
        progress{.progress = job_progress.percent->value * full_progress, .total = full_progress};
    const Biz::FileOpen::FileLoadProgressPayload* payload = std::any_cast<
        Biz::FileOpen::FileLoadProgressPayload>(&job_progress.progress_detail.payload);
    const Biz::FileOpen::FileLoadStage stage =
        static_cast<Biz::FileOpen::FileLoadStage>(job_progress.progress_detail.info);
    if (payload == nullptr) {
        progress.message = "Loading";
    } else if (stage == Biz::FileOpen::FileLoadStage::Reading) {
        progress.message = fmt::format("Reading {}", payload->file_name);
    } else if (stage == Biz::FileOpen::FileLoadStage::Converting) {
        progress.message = fmt::format("Processing {}", payload->file_name);
    } else if (payload->file_name.empty()) {
        progress.message = "Adding the models to the scene";
    } else {
        progress.message = fmt::format("Adding {} to the scene", payload->file_name);
    }

    return progress;
}

/**
 * @brief Completes an operation of import_models when its loading job ends.
 */
void complete_import(
    Biz::ArrangeInteractor& arrange_interactor,
    const std::shared_ptr<ToolOperation>& tool_operation,
    std::vector<RecordedMessage> messages,
    const FileLoadResult load_result,
    const Domain::ElementRefs& added_instances
)
{
    if (load_result == FileLoadResult::Cancelled) {
        tool_operation->complete(CallToolResult::error("The loading of the models was cancelled."));
        return;
    }

    if (load_result == FileLoadResult::Failed) {
        std::string error_text = "No model could be loaded from the files.";
        for (const RecordedMessage& message : messages) {
            error_text += " " + message.text;
        }

        tool_operation->complete(CallToolResult::error(std::move(error_text)));
        return;
    }

    // The arrangement runs in the background and takes the undo snapshot when it finishes.
    arrange_interactor.run_when_added_arranged(
        [tool_operation, messages = std::move(messages), added_instances]()
        {
            nlohmann::json object_ids = nlohmann::json::array();
            for (const Domain::ElementRef& instance : added_instances) {
                object_ids.push_back(instance.object_id);
            }

            nlohmann::json imported_models = nlohmann::json::object();
            imported_models["object_ids"]  = std::move(object_ids);
            if (!messages.empty()) {
                imported_models["messages"] = messages_to_json(messages);
            }

            tool_operation->complete(CallToolResult::success(imported_models));
        }
    );
}

} // namespace

struct ProjectToolGroup::PendingProjectOpen
{
    /**
     * @brief Completes the operation when the load of the project ends.
     */
    void
    complete(const Biz::ProjectInteractor& project_interactor, const FileLoadResult load_result)
    {
        const std::vector<RecordedMessage> messages = dialog_provider.take_messages();
        if (load_result == FileLoadResult::Cancelled) {
            tool_operation->complete(
                CallToolResult::error("The loading of the project was cancelled.")
            );
            return;
        }

        if (load_result == FileLoadResult::Failed) {
            std::string error_text = "The project could not be opened.";
            if (!failure.empty()) {
                error_text += " " + failure;
            }

            for (const RecordedMessage& message : messages) {
                error_text += " " + message.text;
            }

            tool_operation->complete(CallToolResult::error(std::move(error_text)));
            return;
        }

        // The load selected the project that it added.
        nlohmann::json opened_project = project_to_json(project_interactor);
        if (!messages.empty()) {
            opened_project["messages"] = messages_to_json(messages);
        }

        tool_operation->complete(CallToolResult::success(opened_project));
    }

    std::shared_ptr<ToolOperation> tool_operation;
    /// Gets what the application would tell the user in dialogs while it loads the file.
    RecordingDialogProvider dialog_provider;
    /// Why the load failed. The interactor tells it only to its listeners.
    std::string failure;
};

ProjectToolGroup::ProjectToolGroup(
    Biz::ProjectInteractor& project_interactor,
    ProjectSaver& project_saver,
    Biz::Platform::JobManager::JobManager& job_manager
) :
    m_project_interactor(project_interactor),
    m_project_saver(project_saver),
    m_job_manager(job_manager),
    m_projects_changed_listener_scope(project_interactor, *this),
    m_job_manager_listener_scope(job_manager, *this)
{}

void ProjectToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name        = "new_project",
            .title       = "New project",
            .description = "Creates an empty project and selects it. "
                           "The other open projects stay open.",
            .handler     = [this](const nlohmann::json&) { return new_project(); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "open_project",
            .title = "Open project",
            .description =
                "Opens a project from a 3MF file and selects it. It replaces the selected "
                "project when that one is empty, otherwise the project is added. "
                "The result has in messages what the application would tell the user in a "
                "dialog, for example that the file has no settings and only its models were "
                "loaded. "
                "Use import_models to add the models of a file to the selected project. "
                "The loading of a large project can be stopped with cancel_operation.",
            .parameters = {ToolParameter{
                .name         = "path",
                .description  = "Absolute path of the 3MF project file.",
                .value_schema = Biz::Mcp::string_value(),
                .required     = true,
            }},
            .handler =
                [this](
                    const nlohmann::json& arguments,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { open_project(arguments, tool_operation); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "import_models",
            .title = "Import models",
            .description =
                "Adds the models from STL, OBJ, STEP or 3MF files to the selected bed of the "
                "selected project and arranges them. The settings stored in a 3MF file are not "
                "used. Returns the ids of the new objects. The result has in messages what the "
                "application would tell or ask the user in a dialog, for example which file "
                "could not be loaded or that a model seems to be in meters or in inches. "
                "Such a model is imported as it is unless convert_units is true. "
                "The loading of large files can be stopped with cancel_operation.",
            .parameters =
                {ToolParameter{
                     .name         = "paths",
                     .description  = "Absolute paths of the model files.",
                     .value_schema = Biz::Mcp::array_value(Biz::Mcp::string_value(), 1),
                     .required     = true,
                 },
                 ToolParameter{
                     .name          = "convert_units",
                     .description   = "Recalculate to millimeters every model that is so small "
                                      "that it seems to be in meters or in inches.",
                     .value_schema  = Biz::Mcp::boolean_value(),
                     .default_value = false,
                 },
                 ToolParameter{
                     .name = "merge_into_one_object",
                     .description =
                         "Only for a printer with several material slots and "
                         "several files, none of them a 3MF file. Make one object "
                         "with one part for each file instead of separate objects.",
                     .value_schema  = Biz::Mcp::boolean_value(),
                     .default_value = false,
                 }},
            .handler =
                [this](
                    const nlohmann::json& arguments,
                    const std::shared_ptr<ToolOperation>& tool_operation
                ) { import_models(arguments, tool_operation); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "save_project",
            .title = "Save project",
            .description =
                "Saves the selected project to a 3MF file with its objects and settings. "
                "Without a path it saves to the file that the project was opened from. "
                "The SVG files of the shapes in the project are stored with their local paths.",
            .parameters =
                {ToolParameter{
                     .name         = "path",
                     .description  = "Absolute path of the 3MF file. Its folder must exist.",
                     .value_schema = Biz::Mcp::string_value(),
                 },
                 ToolParameter{
                     .name          = "overwrite",
                     .description   = "Replace another file when it already exists at the path.",
                     .value_schema  = Biz::Mcp::boolean_value(),
                     .default_value = false,
                 }},
            .annotations = {.destructive_hint = true, .idempotent_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return save_project(arguments); },
        }
    );
}

void ProjectToolGroup::on_project_load_failed(const std::string& error)
{
    // The interactor tells the reason only to its listeners, just before it ends the failed load.
    if (m_pending_project_open != nullptr) {
        m_pending_project_open->failure = error;
    }
}

void ProjectToolGroup::on_job_manager_status_changed(
    const Biz::Platform::JobManager::JobManagerStatus& job_manager_status
)
{
    std::erase_if(
        m_loading_jobs,
        [](const LoadingJob& loading_job) { return loading_job.tool_operation->is_completed(); }
    );
    for (const LoadingJob& loading_job : m_loading_jobs) {
        const Biz::Platform::JobManager::JobManagerStatus::const_iterator job_status =
            job_manager_status.find(loading_job.job_name);
        if (job_status != job_manager_status.end()
            && job_status->second.status == Domain::JobStatus::Started
            && job_status->second.percent.has_value())
        {
            loading_job.tool_operation->report_progress(make_loading_progress(job_status->second));
        }
    }
}

CallToolResult ProjectToolGroup::new_project() const
{
    m_project_interactor.new_project();
    return CallToolResult::success(project_to_json(m_project_interactor));
}

void ProjectToolGroup::open_project(
    const nlohmann::json& arguments,
    const std::shared_ptr<ToolOperation>& tool_operation
)
{
    const boost::filesystem::path file_path{arguments.at("path").get_ref<const std::string&>()};
    if (std::optional<std::string> file_error = find_input_file_error(file_path)) {
        tool_operation->complete(CallToolResult::error(std::move(*file_error)));
        return;
    }

    if (!Biz::FileLoadingLogic::is_project_file(file_path.string())) {
        tool_operation->complete(
            CallToolResult::error(
                "The file is not a project. Use import_models to add its models to a project."
            )
        );
        return;
    }

    if (m_pending_project_open != nullptr
        && !m_pending_project_open->tool_operation->is_completed())
    {
        tool_operation->complete(CallToolResult::error("Another project is being opened."));
        return;
    }

    m_pending_project_open                 = std::make_shared<PendingProjectOpen>();
    m_pending_project_open->tool_operation = tool_operation;
    // The job owns the callback, so the callback keeps the provider alive for as long as the job
    // can call it. The callback does not use the group, which may be destroyed before the job ends.
    const std::string job_name = m_project_interactor.load_project(
        file_path,
        Biz::EmptyProjectAction::Replace,
        false,
        [&project_interactor  = m_project_interactor,
         pending_project_open = m_pending_project_open](const FileLoadResult load_result)
        { pending_project_open->complete(project_interactor, load_result); },
        &m_pending_project_open->dialog_provider
    );
    follow_loading_job(job_name, tool_operation);
}

void ProjectToolGroup::import_models(
    const nlohmann::json& arguments,
    const std::shared_ptr<ToolOperation>& tool_operation
)
{
    std::vector<boost::filesystem::path> file_paths;
    for (const nlohmann::json& path_value : arguments.at("paths")) {
        file_paths.emplace_back(path_value.get_ref<const std::string&>());
        if (std::optional<std::string> file_error = find_input_file_error(file_paths.back())) {
            tool_operation->complete(CallToolResult::error(std::move(*file_error)));
            return;
        }
    }

    const Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    const Domain::BedRef selected_bed = scene_interactor.bed_selection().last_selected_bed();
    const Domain::ConfigContainer* config_container = scene_interactor.bed_selection().empty() ?
        nullptr :
        m_project_interactor.selected_project()
            .find_config_container(selected_bed.config_container_id);
    if (config_container == nullptr) {
        tool_operation->complete(CallToolResult::error("No bed is selected in PrusaSlicer."));
        return;
    }

    // An answer is given only when the client agrees. Otherwise the importer asks the dialog
    // provider, which records the question and leaves the model as it is.
    Biz::FileLoadingLogic::ImportOptions import_options;
    if (arguments.at("convert_units").get<bool>()) {
        import_options.convert_units = true;
    }

    if (arguments.at("merge_into_one_object").get<bool>()) {
        import_options.merge_into_one_object = true;
    }

    // The same steps as when the user adds files, only the dialogs are recorded and not shown.
    // The recorded dialog keeps the precision of the application. The job owns the callback, so
    // the callback keeps the provider alive for as long as the job can call it.
    const std::shared_ptr<RecordingDialogProvider> dialog_provider =
        std::make_shared<RecordingDialogProvider>();
    const std::string job_name = m_project_interactor.load_models_to_project(
        std::move(file_paths),
        import_options,
        [&arrange_interactor = m_project_interactor.arrange_interactor(),
         dialog_provider,
         tool_operation](
            const FileLoadResult load_result,
            const Domain::ElementRefs& added_instances
        )
        {
            complete_import(
                arrange_interactor,
                tool_operation,
                dialog_provider->take_messages(),
                load_result,
                added_instances
            );
        },
        dialog_provider.get()
    );
    follow_loading_job(job_name, tool_operation);
}

CallToolResult ProjectToolGroup::save_project(const nlohmann::json& arguments) const
{
    const Domain::SelectionId project_id = m_project_interactor.selected_project_id();
    const boost::filesystem::path& loaded_file_path =
        m_project_interactor.selected_project().loaded_file_path();
    const boost::filesystem::path file_path = arguments.contains("path") ?
        boost::filesystem::path(arguments.at("path").get_ref<const std::string&>()) :
        loaded_file_path;

    boost::system::error_code file_error;
    if (file_path.empty()) {
        return CallToolResult::error(
            "The project was not saved yet, so give the path of its file."
        );
    }

    if (!file_path.is_absolute()) {
        return CallToolResult::error("The path must be absolute.");
    }

    if (!Biz::FileLoadingLogic::is_project_file(file_path.string())) {
        return CallToolResult::error("The file must have the extension .3mf.");
    }

    if (!boost::filesystem::is_directory(file_path.parent_path(), file_error)) {
        return CallToolResult::error(
            fmt::format("The folder {} does not exist.", file_path.parent_path().string())
        );
    }

    // Saving the project to its own file is what the user does with Save.
    if (file_path != loaded_file_path
        && boost::filesystem::exists(file_path, file_error)
        && !arguments.at("overwrite").get<bool>())
    {
        return CallToolResult::error(
            "The file already exists. Call the tool again with overwrite set to true to replace it."
        );
    }

    // Without a dialog provider the application does not ask about the SVG files.
    const tl::expected<void, std::string> save_result =
        m_project_saver.save_project_to(project_id, file_path, nullptr);
    if (!save_result.has_value()) {
        return CallToolResult::error(
            fmt::format("The project was not saved. {}", save_result.error())
        );
    }

    nlohmann::json saved_project = nlohmann::json::object();
    saved_project["project_id"]  = project_id;
    saved_project["file_path"]   = file_path.string();
    return CallToolResult::success(saved_project);
}

void ProjectToolGroup::follow_loading_job(
    const std::string& job_name,
    const std::shared_ptr<ToolOperation>& tool_operation
)
{
    tool_operation->set_cancellation_handler(
        [&job_manager = m_job_manager, job_name]() { job_manager.request_job_stop(job_name); }
    );
    m_loading_jobs.push_back(LoadingJob{.job_name = job_name, .tool_operation = tool_operation});
}

} // namespace Slic3r::App::Mcp
