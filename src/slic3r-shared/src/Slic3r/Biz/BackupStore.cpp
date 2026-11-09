#include "Slic3r/Biz/BackupStore.hpp"

#include "Slic3r/Biz/Platform/TimerQueue.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"

#include "Slic3r/Log.hpp"
#include "Slic3r/Directories.hpp"

#include <ctime>
#include <functional>
#include <random>

namespace Slic3r::Biz {

namespace {
/**
 * @warning these generated ids are not guaranteed to be unique between several Slicers
 */
[[nodiscard]] std::string generate_id(std::size_t length = 6)
{
    static constexpr std::string_view chars = "abcdefghijklmnopqrstuvwxyz0123456789";

    thread_local std::mt19937 generator{std::random_device{}()};
    std::uniform_int_distribution<std::size_t> distribution{0, chars.size() - 1};

    std::string uid(length, '\0');
    for (char& c : uid) {
        c = chars[distribution(generator)];
    }

    static std::unordered_set<std::string> s_generated_ids;
    if (s_generated_ids.contains(uid)) {
        return generate_id(length);
    } else {
        s_generated_ids.insert(uid);
        return uid;
    }
}

constexpr const char* JOB_NAME = "BackupJob";

void for_each_file(const boost::filesystem::path& directory, const std::function<void(const boost::filesystem::path&)>& fn)
{
    boost::system::error_code ec;
    for (boost::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        boost::system::error_code status_ec;
        if (boost::filesystem::is_regular_file(it->path(), status_ec)) {
            fn(it->path());
        }
    }
    if (ec) {
        SPDLOG_WARN("Cannot list backup directory {}: {}", directory.string(), ec.message());
    }
}

void remove_file(const boost::filesystem::path& path)
{
    boost::system::error_code ec;
    if (!boost::filesystem::remove(path, ec)) {
        SPDLOG_WARN("Could not remove backup {}: {}", path.string(), ec ? ec.message() : "not found");
    }
}

struct BackupProjectsJobData
{
    std::string slic3r_id;
    boost::filesystem::path dest_directory;
    std::vector<std::pair<std::string, Domain::Project>> projects;
    std::vector<std::string> unsaved_project_prefixes;
};

struct WrittenBackup
{
    std::string project_uuid;
    std::string filename;
};

struct BackupProjectsJobResult
{
    std::vector<std::string> failed_project_uuids;
    std::string error;
};

BackupProjectsJobResult
perform_job(Biz::JThread::StopToken stop_token, BackupProjectsJobData&& job_data)
{
    BackupProjectsJobResult result;
    const auto fail = [&](const std::string& project_uuid, const std::string& error)
    {
        SPDLOG_WARN("Backup of project {} failed: {}", project_uuid, error);
        result.failed_project_uuids.push_back(project_uuid);
        result.error = error;
    };

    boost::system::error_code ec;
    boost::filesystem::create_directories(job_data.dest_directory, ec);
    if (ec) {
        for (const auto& [project_uuid, project] : job_data.projects) {
            fail(project_uuid, ec.message());
        }
        return result;
    }

    std::vector<WrittenBackup> written;

    for (const auto& [project_uuid, project] : job_data.projects) {
        if (stop_token.stop_requested()) {
            return result;
        }

        std::string filename = job_data.slic3r_id
            + "_"
            + project_uuid
            + "_"
            + (project.file_name().empty() ? "unnamed_project" : project.file_name());

        if (!filename.ends_with(".3mf")) {
            filename += ".3mf";
        }

        try {
            store_3mf((job_data.dest_directory / (filename + ".part")).string(), project, {});
            written.emplace_back(project_uuid, std::move(filename));
        } catch (const boost::filesystem::filesystem_error& e) {
            fail(project_uuid, e.what());
        }
    }

    // remove our backups of projects which are no longer unsaved
    for_each_file(job_data.dest_directory, [&](const boost::filesystem::path& path)
    {
        const std::string filename = path.filename().string();
        if (!filename.starts_with(job_data.slic3r_id) || filename.ends_with(".part")) {
            return;
        }

        const bool unsaved = std::ranges::any_of(
            job_data.unsaved_project_prefixes,
            [&](const std::string& unsaved_prefix) { return filename.starts_with(unsaved_prefix); }
        );
        if (!unsaved) {
            remove_file(path);
        }
    });

    for (const WrittenBackup& backup : written) {
        boost::filesystem::rename(
            job_data.dest_directory / (backup.filename + ".part"),
            job_data.dest_directory / backup.filename,
            ec
        );
        if (ec) {
            fail(backup.project_uuid, ec.message());
        }
    }

    return result;
}

} // namespace

BackupStore::BackupStore(ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor),
    m_message_content_listener_scope(
        Platform::PlatformServices::instance().app_instance_message_handler(),
        *this
    ),
    m_slic3r_uuid(generate_id())
{
    m_project_interactor.add_listener<IProjectsChangedListener>(this);

    boost::system::error_code ec;
    boost::filesystem::create_directories(backup_directory(), ec);
    if (ec) {
        SPDLOG_WARN("Cannot create backup directory {}: {}", backup_directory().string(), ec.message());
    }
}

void BackupStore::start_crash_detection()
{
    // Request backup ids from running instances
    Platform::PlatformServices::instance().app_instance_message_handler().multicast_message(
        "BACKUP_ID_REQUEST",
        std::string{}
    );

    Platform::PlatformServices::instance().timer_queue().set_timer(
        std::chrono::seconds{5}, // Grace period for everyone to send us their Backup id
        [this] { scan_for_crashes(); }
    );
}

BackupStore::~BackupStore()
{
    m_project_interactor.remove_listener<IProjectsChangedListener>(this);

    clear_backups();
}

bool BackupStore::is_project_unsaved(Domain::SelectionId project_id) const
{
    ProjectEntries::const_iterator it = std::ranges::find_if(
        m_project_entries,
        [&](const ProjectEntry& entry) { return entry.project_id == project_id; }
    );

    return it == m_project_entries.cend() ? false : it->unsaved;
}

bool BackupStore::is_any_project_unsaved() const
{
    return std::ranges::any_of(m_project_entries, &ProjectEntry::unsaved);
}

void BackupStore::remove_backup(Domain::SelectionId project_id)
{
    ProjectEntry& entry = get_or_create_entry(project_id);
    entry.invalidated   = false;
    entry.unsaved       = false;

    write_backups();

    invoke_listeners<IBackupStoreListener>([project_id](auto* l)
                                           { l->on_project_invalidation_changed(project_id); });
}

void BackupStore::invalidate_backup(Domain::SelectionId project_id)
{
    ProjectEntry& entry = get_or_create_entry(project_id);
    entry.invalidated   = true;
    entry.unsaved       = true;

    write_backups();

    invoke_listeners<IBackupStoreListener>([project_id](auto* l)
                                           { l->on_project_invalidation_changed(project_id); });
}

void BackupStore::restore_backups(
    const std::vector<std::pair<boost::filesystem::path, bool>>& projects
)
{
    std::vector<boost::filesystem::path> recovery_projects;
    recovery_projects.reserve(projects.size());
    for (const auto& [path, recover] : projects) {
        if (recover) {
            recovery_projects.push_back(path);
        } else {
            remove_file(path);
        }
    }

    if (!recovery_projects.empty()) {
        // attempt to load all selected projects for recovery
        m_project_interactor.load_projects(recovery_projects, true);
    }

    invoke_listeners<IBackupStoreListener>([](auto* l) { l->on_project_restore_completed(); });
}

void BackupStore::clear_backups()
{
    if (m_job_running) {
        Platform::JobManager::JobManager& job_manager =
            Platform::PlatformServices::instance().job_manager();
        job_manager.cancel_job(JOB_NAME);
    }

    for_each_file(backup_directory(), [&](const boost::filesystem::path& path)
    {
        if (path.filename().string().starts_with(m_slic3r_uuid)) {
            remove_file(path);
        }
    });
}

void BackupStore::write_backups()
{
    if (m_job_running) {
        m_queued_backup = true;
    } else {
        m_job_running   = true;
        m_queued_backup = false;

        BackupProjectsJobData data;
        data.slic3r_id            = m_slic3r_uuid;
        data.dest_directory       = backup_directory();
        data.projects.reserve(m_project_entries.size());

        for (ProjectEntry& entry : m_project_entries) {
            if (entry.unsaved) {
                data.unsaved_project_prefixes.emplace_back(
                    m_slic3r_uuid + "_" + entry.project_uuid
                );
                if (entry.invalidated) {
                    data.projects.emplace_back(
                        entry.project_uuid,
                        m_project_interactor.project(entry.project_id)
                    );
                    entry.invalidated = false;
                }
            }
        }

        Platform::JobManager::JobManager& job_manager =
            Platform::PlatformServices::instance().job_manager();

        job_manager.create_job(JOB_NAME, perform_job, std::move(data))
            .on_result(
                [this](const BackupProjectsJobResult& result)
                {
                    m_job_running = false;
                    for (ProjectEntry& entry : m_project_entries) {
                        if (std::ranges::find(result.failed_project_uuids, entry.project_uuid)
                            != result.failed_project_uuids.end())
                        {
                            entry.invalidated = true;
                        }
                    }
                    if (!result.error.empty()) {
                        invoke_listeners<IBackupStoreListener>(
                            [&](auto* l) { l->on_backup_failed(result.error); }
                        );
                    }
                    if (m_queued_backup) {
                        write_backups();
                    }
                }
            )
            .start();
    }
}

void BackupStore::scan_for_crashes()
{
    constexpr std::time_t STALE_PART_AGE = 60 * 60;

    std::vector<boost::filesystem::path> detected_crashes;
    for_each_file(backup_directory(), [&](const boost::filesystem::path& path)
    {
        const std::string filename = path.filename().string();
        const auto is_owner = [&](const std::string& id) { return filename.starts_with(id); };
        if (is_owner(m_slic3r_uuid) || std::ranges::any_of(m_running_slic3r_uuids, is_owner)) {
            return;
        }

        if (filename.ends_with(".3mf")) {
            detected_crashes.push_back(path);
        } else if (filename.ends_with(".part")) {
            boost::system::error_code ec;
            const std::time_t modified = boost::filesystem::last_write_time(path, ec);
            if (ec) {
                SPDLOG_WARN("Cannot read modification time of {}: {}", filename, ec.message());
            } else if (std::time(nullptr) - modified > STALE_PART_AGE) {
                SPDLOG_WARN("Removing stale backup part {}", filename);
                remove_file(path);
            }
        }
    });

    if (!detected_crashes.empty()) {
        invoke_listeners<IBackupStoreListener>(
            [&](auto* listener) { listener->on_crashed_projects_detected(detected_crashes); }
        );
    }
}

void BackupStore::on_backup_id_requested()
{
    // somebody requested backup ids, it could be us or a new arrival
    // send them ours
    Biz::Platform::PlatformServices::instance().app_instance_message_handler().multicast_message(
        "BACKUP_ID_ANSWER",
        m_slic3r_uuid
    );
}

void BackupStore::on_backup_id_provided(const std::string& id)
{
    m_running_slic3r_uuids.insert(id);
}

void BackupStore::on_project_removed(Domain::SelectionId project_id)
{
    std::erase_if(m_project_entries, [&](const ProjectEntry& entry) {
        return entry.project_id == project_id;
    });
    write_backups();
}

void BackupStore::on_project_saved(Domain::SelectionId project_id)
{
    remove_backup(project_id);
}

void BackupStore::on_project_loaded(Domain::SelectionId project_id)
{
    remove_backup(project_id);
}

boost::filesystem::path BackupStore::backup_directory()
{
    return boost::filesystem::path(Slic3r::data_dir()) / "backup_projects";
}

BackupStore::ProjectEntry& BackupStore::get_or_create_entry(Domain::SelectionId project_id)
{
    ProjectEntries::iterator it = std::ranges::find_if(
        m_project_entries,
        [&](const ProjectEntry& entry) { return entry.project_id == project_id; }
    );

    if (it == m_project_entries.end()) {
        return m_project_entries.emplace_back(project_id, generate_id());
    } else {
        return *it;
    }
}

} // namespace Slic3r::Biz
