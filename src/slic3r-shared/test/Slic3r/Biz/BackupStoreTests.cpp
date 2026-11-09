#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/BackupStore.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <chrono>
#include <ctime>
#include <thread>

#ifndef _WIN32
#include <unistd.h>
#endif

using Slic3r::Biz::BackupStore;
using Slic3r::Biz::IBackupStoreListener;
using Slic3r::Biz::ProjectInteractor;
using Slic3r::Biz::Preset::IO::BundlePaths;

namespace fs = boost::filesystem;

namespace {

struct BackupListener : IBackupStoreListener
{
    void on_crashed_projects_detected(const std::vector<fs::path>& crashed) override { crashed_projects = crashed; }
    void on_backup_failed(const std::string&) override { ++failures; }

    std::vector<fs::path> crashed_projects;
    int failures = 0;
};

struct BackupStoreFixture
{
    BackupStoreFixture()
    {
        Slic3r::set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        Slic3r::set_data_dir(temp.path().string());
        fs::create_directories(backup_dir);
        project_interactor.new_project();
        backup_store.add_listener<IBackupStoreListener>(&listener);
    }

    ~BackupStoreFixture()
    {
        backup_store.remove_listener<IBackupStoreListener>(&listener);
        Slic3r::set_data_dir(Tests::get_datadir().string());
    }

    template <typename Predicate>
    bool wait_until(Predicate predicate)
    {
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - start < std::chrono::seconds(10)) {
            dispatcher.dispatch_enqueued();
            if (predicate()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }

    std::size_t count_files(const std::string& extension) const
    {
        std::size_t count = 0;
        for (const fs::directory_entry& entry : fs::directory_iterator(backup_dir)) {
            count += entry.path().extension() == extension;
        }
        return count;
    }

    void touch(const std::string& name, std::time_t modified)
    {
        boost::nowide::ofstream{(backup_dir / name).string()} << "x";
        fs::last_write_time(backup_dir / name, modified);
    }

    Tests::TestTempDir temp;
    fs::path backup_dir{temp.path() / "backup_projects"};

    Slic3r::Domain::Workbench workbench;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    BackupStore& backup_store{project_interactor.backup_store()};
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
    BackupListener listener;
};

} // namespace

TEST_CASE_METHOD(BackupStoreFixture, "Unsaved project is backed up, saving removes the backup", "[BackupStore]")
{
    const auto id = project_interactor.selected_project_id();

    backup_store.invalidate_backup(id);
    REQUIRE(wait_until([&] { return count_files(".3mf") == 1; }));
    CHECK(count_files(".part") == 0);

    backup_store.remove_backup(id);
    REQUIRE(wait_until([&] { return count_files(".3mf") == 0; }));
}

TEST_CASE_METHOD(BackupStoreFixture, "Closing an unsaved project removes its backup", "[BackupStore]")
{
    const auto id = project_interactor.selected_project_id();

    backup_store.invalidate_backup(id);
    REQUIRE(wait_until([&] { return count_files(".3mf") == 1; }));

    project_interactor.remove_project(id);
    REQUIRE(wait_until([&] { return count_files(".3mf") == 0; }));
    CHECK_FALSE(backup_store.is_project_unsaved(id));
}

TEST_CASE_METHOD(BackupStoreFixture, "Crash scan reports dead backups and removes stale parts", "[BackupStore]")
{
    const std::time_t now = std::time(nullptr);
    touch("zzzzzz_aaaaaa_crashed.3mf", now);
    touch("zzzzzz_bbbbbb_old.3mf.part", now - 2 * 60 * 60);
    touch("zzzzzz_cccccc_fresh.3mf.part", now);

    backup_store.scan_for_crashes();

    REQUIRE(listener.crashed_projects.size() == 1);
    CHECK(listener.crashed_projects.front().filename() == "zzzzzz_aaaaaa_crashed.3mf");
    CHECK_FALSE(fs::exists(backup_dir / "zzzzzz_bbbbbb_old.3mf.part"));
    CHECK(fs::exists(backup_dir / "zzzzzz_cccccc_fresh.3mf.part"));
}

#ifndef _WIN32
TEST_CASE_METHOD(BackupStoreFixture, "Failed backup is reported and retried", "[BackupStore]")
{
    if (geteuid() == 0) {
        SKIP("root ignores directory permissions");
    }
    const auto id = project_interactor.selected_project_id();

    fs::permissions(backup_dir, fs::owner_read | fs::owner_exe);
    backup_store.invalidate_backup(id);
    REQUIRE(wait_until([&] { return listener.failures == 1; }));

    fs::permissions(backup_dir, fs::owner_all);
    backup_store.invalidate_backup(id);
    REQUIRE(wait_until([&] { return count_files(".3mf") == 1; }));
    CHECK(listener.failures == 1);
}
#endif
