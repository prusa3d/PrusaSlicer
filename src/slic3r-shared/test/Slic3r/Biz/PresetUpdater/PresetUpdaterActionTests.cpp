#include "Slic3r/Biz/PresetUpdater/PresetUpdaterTestFixture.hpp"

#include "Slic3r/Biz/PresetUpdater/PresetUpdaterProcessStatus.hpp"
#include "Slic3r/Biz/PresetUpdater/PresetUpdaterStaging.hpp"
#include "Slic3r/Biz/PresetUpdater/PresetUpdaterUtils.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Exception.hpp"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <vector>

using namespace Slic3r::Biz;
using namespace Slic3r::Biz::PresetUpdater::TestSupport;
using namespace std::chrono_literals;
namespace fs = boost::filesystem;

TEST_CASE("PresetUpdater performs a new-vendor install", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);
    CHECK(listener.reconfigurations()->new_vendors().front().recommended_version == Slic3r::Semver{1, 0, 0});

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(reconfigurations, true);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK(listener.performed());

    const fs::path installed_vendor_dir = fx.installed_path / k_repo_name / k_vendor_name;
    CHECK(fs::exists(installed_vendor_dir / "vendor.yaml"));
    CHECK(fs::exists(installed_vendor_dir / "printer.yaml"));
    CHECK(fs::exists(fx.installed_path / k_repo_name / (k_vendor_name + ".idx")));
    CHECK(read_file(installed_vendor_dir / "vendor.yaml").find("1.0.0") != std::string::npos);

    listener.reset();
    fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    CHECK(listener.reconfigurations()->empty());
}

TEST_CASE("PresetUpdater lists sources and persists selection", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().list_repositories(true);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.repos().size() == 1);
    const auto& info = listener.repos().front();
    CHECK(info.descriptor.id == k_repo_name);
    CHECK(info.selected);
    const std::string uuid = info.descriptor.uuid;

    PresetUpdater::SharedPresetUpdaterRepositoryInfoVector desired;
    desired.push_back(PresetUpdater::SharedPresetUpdaterRepositoryInfo{info.descriptor, false});

    listener.reset();
    fx.interactor().apply_repository_selection(desired);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.repos().size() == 1);
    CHECK_FALSE(listener.repos().front().selected);

    const std::string manifest = read_file(fx.shared_runtime_path / "RepositoryManifest.json");
    CHECK(manifest.find("\"selected\":false") != std::string::npos);
    CHECK(manifest.find(uuid) != std::string::npos);
}

TEST_CASE("PresetUpdater refreshes sources from the server", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().list_repositories(true, true);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.repos().size() == 1);
    CHECK(listener.repos().front().descriptor.id == k_repo_name);
}

TEST_CASE("PresetUpdater adds and removes a local repository", "[preset_updater]")
{
    Fixture fx;

    CaptureListener listener(fx.interactor());

    const fs::path local_zip = fx.resources_profile_path / "local_repo.zip";
    REQUIRE(fs::exists(local_zip));

    fx.interactor().add_local_repository(local_zip);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    std::string local_uuid;
    for (const auto& repo : listener.repos()) {
        if (!repo.descriptor.unzipped_data_path.empty()) {
            local_uuid = repo.descriptor.uuid;
        }
    }
    REQUIRE_FALSE(local_uuid.empty());
    CHECK(fs::exists(fx.data_dir / "local_repositories" / local_uuid));

    listener.reset();
    fx.interactor().remove_local_repository(local_uuid);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    for (const auto& repo : listener.repos()) {
        CHECK(repo.descriptor.uuid != local_uuid);
    }
    CHECK_FALSE(fs::exists(fx.data_dir / "local_repositories" / local_uuid));
}

TEST_CASE("PresetUpdater refuses a local repository with entries pointing outside", "[preset_updater]")
{
    Fixture fx;

    CaptureListener listener(fx.interactor());

    // The archive is extracted into data_dir/local_repositories/<uuid>, two levels below data_dir.
    const std::string manifest = R"({"name": "Evil", "id": "evil", "url": "https://example.com/"})";
    const std::string payload  = "payload";
    const fs::path local_zip   = fx.data_dir / "zip_slip.zip";
    {
        Algorithms::ZipArchive writer =
            Algorithms::ZipArchive::open(local_zip.string(), Algorithms::ZipArchive::Mode::Write);
        REQUIRE(writer.is_open());
        REQUIRE(writer.add_entry("manifest.json", manifest.data(), manifest.size()));
        REQUIRE(writer.add_entry("../../zip_slip.txt", payload.data(), payload.size()));
    }

    fx.interactor().add_local_repository(local_zip);
    REQUIRE(fx.wait(listener));
    CHECK(listener.got_error());
    CHECK_FALSE(fs::exists(fx.data_dir / "zip_slip.txt"));
    CHECK(fs::is_empty(fx.data_dir / "local_repositories"));
}

TEST_CASE("PresetUpdater fetches no vendor data while only checking", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    // The whole point of a check: it learns what each source offers without pulling the offers
    // down. Anything beyond the index archive is data the user has not asked for yet.
    std::vector<std::string> requested;
    std::mutex requested_mutex;
    fx.set_mutator([&requested, &requested_mutex](const std::string& url, std::string&, unsigned&) {
        std::lock_guard<std::mutex> lock(requested_mutex);
        requested.push_back(url);
    });

    CaptureListener listener(fx.interactor());
    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    // The vendor is not installed, so before this change its whole bundle would have been fetched.
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE_FALSE(listener.reconfigurations()->new_vendors().empty());

    std::lock_guard<std::mutex> lock(requested_mutex);
    for (const std::string& url : requested) {
        INFO("unexpected request during a check: " << url);
        CHECK((url.ends_with("vendor_indices.zip") || url.ends_with("v2/repos")));
    }
}

TEST_CASE("PresetUpdater verifies downloaded file hashes", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");
    fx.set_mutator([](const std::string& url, std::string& body, unsigned&) {
        if (url.ends_with("printer.yaml")) {
            body += "\n# corrupted by test\n";
        }
    });

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const auto reconfigurations = *listener.reconfigurations();
    const fs::path installed_printer =
        fx.installed_path / k_repo_name / k_vendor_name / "printer.yaml";

    SECTION("a corrupted file is rejected and nothing is installed")
    {
        listener.reset();
        fx.interactor().perform_reconfigurations(reconfigurations, true);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        CHECK_FALSE(listener.warnings().empty());
        CHECK_FALSE(fs::exists(installed_printer));
        CHECK(fs::is_empty(Slic3r::updater_staging_dir()));
    }

    SECTION("ignore_hash accepts it")
    {
        listener.reset();
        fx.interactor().perform_reconfigurations(
            reconfigurations, true, PresetUpdater::ReconfigurationType::All, true
        );
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        CHECK(listener.performed());
        CHECK(fs::exists(installed_printer));
    }
}

TEST_CASE("PresetUpdater refuses a vendor whose data disagrees with its index", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");
    fx.set_mutator([](const std::string& url, std::string& body, unsigned&) {
        if (!url.ends_with("vendor.yaml")) {
            return;
        }
        const std::string declared = "version: 1.0.0";
        if (const auto at = body.find(declared); at != std::string::npos) {
            body.replace(at, declared.size(), "version: 1.0.1");
        }
    });

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(
        reconfigurations, true, PresetUpdater::ReconfigurationType::All, true
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    REQUIRE_FALSE(listener.warnings().empty());
    CHECK(
        listener.warnings().front().reason
        == PresetUpdater::PresetUpdaterReason::DataInconsistent
    );
    CHECK_FALSE(fs::exists(fx.installed_path / k_repo_name / k_vendor_name / "vendor.yaml"));
    CHECK(fs::is_empty(Slic3r::updater_staging_dir()));
}

TEST_CASE("PresetUpdater classifies multiple vendors in one repository", "[preset_updater]")
{
    Fixture fx;
    fx.put_resources("100");
    copy_dir_content_local(
        fx.resources_profile_path / "second_vendor" / k_repo_name,
        fx.resources_repo_path
    );
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());

    const auto& new_vendors = listener.reconfigurations()->new_vendors();
    REQUIRE(new_vendors.size() == 2);

    std::vector<std::string> ids;
    for (const auto& reconf : new_vendors) {
        ids.push_back(reconf.vendor_id);
    }
    CHECK(std::find(ids.begin(), ids.end(), k_vendor_name) != ids.end());
    CHECK(std::find(ids.begin(), ids.end(), k_second_vendor) != ids.end());
}

TEST_CASE("PresetUpdater installs reconfigurations over an installed vendor", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    std::string target_version;

    SECTION("regular update raises the installed version")
    {
        fx.put_installed("100");
        fx.put_server("101");
        fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        REQUIRE(listener.reconfigurations()->regular_updates().size() == 1);
        CHECK(listener.reconfigurations()->regular_updates().front().recommended_version == Slic3r::Semver{1, 0, 1});
        target_version = "1.0.1";
    }

    SECTION("forced update replaces an app-incompatible installed version")
    {
        fx.put_installed("200");
        fx.put_server("201");
        fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        REQUIRE(listener.reconfigurations()->forced_updates().size() == 1);
        CHECK(listener.reconfigurations()->forced_updates().front().recommended_version == Slic3r::Semver{2, 0, 1});
        target_version = "2.0.1";
    }

    SECTION("forced downgrade replaces an app-incompatible newer installed version")
    {
        fx.put_installed("301");
        fx.put_server("300");
        fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        REQUIRE(listener.reconfigurations()->forced_downgrades().size() == 1);
        CHECK(listener.reconfigurations()->forced_downgrades().front().recommended_version == Slic3r::Semver{3, 0, 0});
        target_version = "3.0.0";
    }

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(reconfigurations, true);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK(listener.performed());

    const fs::path installed_vendor_dir = fx.installed_path / k_repo_name / k_vendor_name;
    REQUIRE(fs::exists(installed_vendor_dir / "vendor.yaml"));
    CHECK(fs::exists(fx.installed_path / k_repo_name / (k_vendor_name + ".idx")));
    CHECK(read_file(installed_vendor_dir / "vendor.yaml").find(target_version) != std::string::npos);

    listener.reset();
    fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    CHECK(listener.reconfigurations()->empty());
}

TEST_CASE("PresetUpdater checks forced reconfigurations of installed profiles", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    SECTION("an app-compatible installed vendor needs no forced reconfiguration")
    {
        fx.put_installed("100");
        fx.interactor().check_forced_reconfigurations();
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        CHECK(listener.reconfigurations()->empty());
    }

    SECTION("an app-incompatible newer installed vendor is a forced downgrade")
    {
        fx.put_installed("301");
        fx.interactor().check_forced_reconfigurations();
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        REQUIRE(listener.reconfigurations()->forced_downgrades().size() == 1);
        CHECK(listener.reconfigurations()->forced_downgrades().front().recommended_version == Slic3r::Semver{3, 0, 0});
        CHECK(listener.reconfigurations()->regular_updates().empty());
        CHECK(listener.reconfigurations()->forced_updates().empty());
        CHECK(listener.reconfigurations()->new_vendors().empty());
    }

    SECTION("a deselected source is checked, because its presets are installed all the same")
    {
        fx.put_installed("301");
        deselect_every_source(fx.shared_runtime_path / "RepositoryManifest.json");
        fx.interactor().check_forced_reconfigurations();
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        REQUIRE(listener.reconfigurations()->forced_downgrades().size() == 1);
        CHECK(listener.reconfigurations()->forced_downgrades().front().vendor_repo_id == k_repo_name);
    }

    SECTION("presets of a source no repository offers are skipped without complaint")
    {
        fx.put_installed_as("vanished_repo", "301");
        fx.interactor().check_forced_reconfigurations();
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        CHECK(listener.reconfigurations()->empty());
        CHECK(listener.warnings().empty());
    }

    SECTION("an unreadable index does not silence the other sources")
    {
        fx.put_installed("301");
        add_source_to_manifest(fx.shared_runtime_path / "RepositoryManifest.json", "broken_repo");

        const fs::path broken = fx.installed_path / "broken_repo";
        fs::create_directories(broken);
        {
            boost::nowide::ofstream file(broken / "Garbage.idx");
            file << "this is not an index";
        }

        fx.interactor().check_forced_reconfigurations();
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        REQUIRE(listener.reconfigurations()->forced_downgrades().size() == 1);
        CHECK(listener.reconfigurations()->forced_downgrades().front().vendor_repo_id == k_repo_name);
    }
}

TEST_CASE("PresetUpdater offers to remove unusable presets no source can replace", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    fx.put_installed("301");

    SECTION("a check that is not told about the source reports nothing for it")
    {
        deselect_every_source(fx.shared_runtime_path / "RepositoryManifest.json");
        fx.put_server("300");
        fx.interactor().sync_indices_and_reconfiguration_check(
            true, PresetUpdater::VerboseStyle::NoProgress,
            PresetUpdater::SourceListSync::UseStored
        );
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        CHECK(listener.reconfigurations()->empty());
    }

    SECTION("a required deselected source is never fetched, so removal is the only offer")
    {
        deselect_every_source(fx.shared_runtime_path / "RepositoryManifest.json");
        fx.put_server("300");
        fx.interactor().sync_indices_and_reconfiguration_check(
            true, PresetUpdater::VerboseStyle::NoProgress,
            PresetUpdater::SourceListSync::UseStored, {k_repo_name}
        );
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());

        CHECK_FALSE(fs::exists(fx.staged_path / k_repo_name / k_vendor_name));
        CHECK_FALSE(fs::exists(fx.staged_path / k_repo_name / (k_vendor_name + ".idx")));
        CHECK(listener.reconfigurations()->forced_downgrades().empty());
        REQUIRE(listener.reconfigurations()->removals().size() == 1);
        const auto& removal = listener.reconfigurations()->removals().front();
        CHECK(removal.vendor_repo_id == k_repo_name);
        CHECK(removal.vendor_id == k_vendor_name);
        CHECK(removal.current_version == Slic3r::Semver{3, 0, 1});

        const auto reconfigurations = *listener.reconfigurations();
        listener.reset();
        fx.interactor().perform_reconfigurations(reconfigurations, true);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        CHECK(listener.performed());

        CHECK_FALSE(fs::exists(fx.installed_path / k_repo_name / k_vendor_name));
        CHECK_FALSE(fs::exists(fx.installed_path / k_repo_name / (k_vendor_name + ".idx")));
    }

    SECTION("a selected source that can stage nothing is offered the same removal")
    {
        fx.interactor().sync_indices_and_reconfiguration_check(
            false, PresetUpdater::VerboseStyle::NoProgress,
            PresetUpdater::SourceListSync::UseStored
        );
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        REQUIRE(listener.reconfigurations()->removals().size() == 1);
        CHECK(listener.reconfigurations()->removals().front().vendor_id == k_vendor_name);
    }

    SECTION("a source whose sync failed is left alone until it can be reached")
    {
        fx.interactor().sync_indices_and_reconfiguration_check(
            true, PresetUpdater::VerboseStyle::NoProgress,
            PresetUpdater::SourceListSync::UseStored
        );
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        CHECK(listener.reconfigurations()->removals().empty());
        CHECK(fs::exists(fx.installed_path / k_repo_name / k_vendor_name));
    }
}

TEST_CASE("PresetUpdater does not offer removal while the presets are usable", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    fx.put_installed("100");
    deselect_every_source(fx.shared_runtime_path / "RepositoryManifest.json");

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress,
        PresetUpdater::SourceListSync::UseStored, {k_repo_name}
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    CHECK(listener.reconfigurations()->empty());
}

TEST_CASE("PresetUpdater drops what a source staged once it is switched off", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    fx.put_installed("301");
    fx.put_server("300");

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress,
        PresetUpdater::SourceListSync::UseStored, {k_repo_name}
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->forced_downgrades().size() == 1);
    REQUIRE(fs::exists(fx.staged_path / k_repo_name / (k_vendor_name + ".idx")));

    deselect_every_source(fx.shared_runtime_path / "RepositoryManifest.json");
    listener.reset();

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress,
        PresetUpdater::SourceListSync::UseStored, {k_repo_name}
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());

    CHECK_FALSE(fs::exists(fx.staged_path / k_repo_name / (k_vendor_name + ".idx")));
    CHECK(listener.reconfigurations()->forced_downgrades().empty());
    REQUIRE(listener.reconfigurations()->removals().size() == 1);
    CHECK(listener.reconfigurations()->removals().front().vendor_id == k_vendor_name);
}

TEST_CASE("PresetUpdater drops the staged index of a vendor its source stopped offering", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    fx.put_server("100");
    fs::create_directories(fx.staged_path / k_repo_name);
    fs::copy_file(
        fx.resources_profile_path / "resource100" / k_repo_name / (k_vendor_name + ".idx"),
        fx.staged_path / k_repo_name / "GhostVendor.idx"
    );

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    CHECK_FALSE(fs::exists(fx.staged_path / k_repo_name / "GhostVendor.idx"));
    CHECK(fs::exists(fx.staged_path / k_repo_name / (k_vendor_name + ".idx")));
    REQUIRE(listener.reconfigurations().has_value());
    CHECK(listener.reconfigurations()->new_vendors().size() == 1);
}

TEST_CASE("PresetUpdater leaves a private source alone while nobody is logged in", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    fx.put_server("100");
    add_source_to_manifest(
        fx.shared_runtime_path / "RepositoryManifest.json", "secret_repo", "developer"
    );
    fx.put_installed_as("secret_repo", "100");
    fs::create_directories(fx.staged_path / "secret_repo");
    fs::copy_file(
        fx.resources_profile_path / "resource100" / k_repo_name / (k_vendor_name + ".idx"),
        fx.staged_path / "secret_repo" / (k_vendor_name + ".idx")
    );

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    CHECK_FALSE(fs::exists(fx.staged_path / "secret_repo"));
    CHECK(listener.warnings().empty());
    REQUIRE(listener.reconfigurations().has_value());

    const auto& up_to_date = listener.reconfigurations()->up_to_date();
    REQUIRE(up_to_date.size() == 1);
    CHECK(up_to_date.front().vendor_id == k_vendor_name);
    CHECK(up_to_date.front().vendor_repo_id == "secret_repo");

    for (const PresetUpdater::VendorReconfiguration& offered :
         listener.reconfigurations()->new_vendors()) {
        CHECK(offered.vendor_repo_id != "secret_repo");
    }
}

TEST_CASE("PresetUpdater drops staged files of sources it does not know", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    fx.put_server("100");
    fs::create_directories(fx.staged_path / "vanished_repo");
    fs::copy_file(
        fx.resources_profile_path / "resource100" / k_repo_name / (k_vendor_name + ".idx"),
        fx.staged_path / "vanished_repo" / (k_vendor_name + ".idx")
    );

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    CHECK_FALSE(fs::exists(fx.staged_path / "vanished_repo"));
    CHECK(fs::exists(fx.staged_path / k_repo_name / (k_vendor_name + ".idx")));
}


TEST_CASE("PresetUpdater cleans up staged files and keeps installed profiles", "[preset_updater]")
{
    Fixture fx;
    fx.put_installed("100");
    fx.put_staged("100");

    const fs::path stray = fx.staged_path / "stray.tmp";
    {
        boost::nowide::ofstream f(stray);
        f << "leftover";
    }

    const fs::path abandoned_job = Slic3r::updater_staging_dir() / "abandoned";
    const fs::path running_job   = Slic3r::updater_staging_dir() / "running";
    for (const fs::path& job : {abandoned_job, running_job}) {
        fs::create_directories(job / k_repo_name / k_vendor_name);
        boost::nowide::ofstream f(job / k_repo_name / k_vendor_name / "partial.ini");
        f << "half a download";
    }
    const std::time_t days_ago = std::time(nullptr) - 3 * 24 * 60 * 60;
    for (const fs::path& path : {
             abandoned_job / k_repo_name / k_vendor_name / "partial.ini",
             abandoned_job / k_repo_name / k_vendor_name,
             abandoned_job / k_repo_name,
             abandoned_job
         }) {
        fs::last_write_time(path, days_ago);
    }

    REQUIRE(fs::exists(fx.staged_path / k_repo_name));
    REQUIRE(fs::exists(stray));

    CaptureListener listener(fx.interactor());

    fx.interactor().cleanup_update_sync();
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    CHECK_FALSE(fs::exists(fx.staged_path / k_repo_name));
    CHECK_FALSE(fs::exists(stray));
    CHECK(fs::is_empty(fx.staged_path));
    CHECK_FALSE(fs::exists(abandoned_job));
    CHECK(fs::exists(running_job / k_repo_name / k_vendor_name / "partial.ini"));

    const fs::path installed_vendor_dir = fx.installed_path / k_repo_name / k_vendor_name;
    CHECK(fs::exists(installed_vendor_dir / "vendor.yaml"));
    CHECK(fs::exists(fx.installed_path / k_repo_name / (k_vendor_name + ".idx")));
}

TEST_CASE("PresetUpdater stays off the network when the app config forbids it", "[preset_updater]")
{
    Fixture fx;
    // The server offers 1.0.1, what came with the installation only 1.0.0. Anything the check
    // reports above 1.0.0 could only have been downloaded.
    fx.put_resources("100");
    fx.put_server("101");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        false, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    // A source that is deliberately not contacted is not a source that failed.
    CHECK(listener.warnings().empty());
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);
    CHECK(
        listener.reconfigurations()->new_vendors().front().recommended_version
        == Slic3r::Semver{1, 0, 0}
    );

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(reconfigurations, true);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK(listener.performed());

    const fs::path installed_vendor_dir = fx.installed_path / k_repo_name / k_vendor_name;
    CHECK(fs::exists(installed_vendor_dir / "vendor.yaml"));
    CHECK(read_file(installed_vendor_dir / "vendor.yaml").find("1.0.0") != std::string::npos);
}

TEST_CASE("PresetUpdater performs a forced update from resources when the network is forbidden", "[preset_updater]")
{
    Fixture fx;
    fx.put_installed("200");
    fx.put_resources("201");
    fx.put_server("201");

    const fs::path staged_repo = fx.staged_path / k_repo_name;
    fs::create_directories(staged_repo);
    {
        boost::nowide::ofstream file(staged_repo / (k_vendor_name + ".idx"));
        file << "min_slic3r_version = 3.0.0-alpha0\n"
                "2.0.2 Left over by an online check\n"
                "2.0.1 Test\n"
                "max_slic3r_version = 2.9.9-alpha0\n"
                "min_slic3r_version = 2.9.9-alpha0\n"
                "2.0.0 Initial release\n";
    }
    copy_index_tree(fx.resources_profile_path / "second_vendor", fx.staged_path);
    REQUIRE(fs::exists(staged_repo / (k_second_vendor + ".idx")));

    std::vector<std::string> requested;
    std::mutex requested_mutex;
    fx.set_mutator([&requested, &requested_mutex](const std::string& url, std::string&, unsigned&) {
        std::lock_guard<std::mutex> lock(requested_mutex);
        requested.push_back(url);
    });

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        false, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK(listener.warnings().empty());
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->forced_updates().size() == 1);
    CHECK(
        listener.reconfigurations()->forced_updates().front().recommended_version
        == Slic3r::Semver{2, 0, 1}
    );
    CHECK(listener.reconfigurations()->new_vendors().empty());
    CHECK_FALSE(fs::exists(staged_repo / (k_second_vendor + ".idx")));

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(reconfigurations, false);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK(listener.performed());
    CHECK(listener.warnings().empty());

    for (const auto& report : listener.vendor_progress()) {
        CHECK(report.step == PresetUpdater::PresetUpdaterStep::Installing);
    }

    const fs::path installed_vendor_dir = fx.installed_path / k_repo_name / k_vendor_name;
    REQUIRE(fs::exists(installed_vendor_dir / "vendor.yaml"));
    CHECK(read_file(installed_vendor_dir / "vendor.yaml").find("2.0.1") != std::string::npos);

    std::lock_guard<std::mutex> lock(requested_mutex);
    CHECK(requested.empty());
}

TEST_CASE("PresetUpdater still checks local sources when the network is forbidden", "[preset_updater]")
{
    Fixture fx;

    CaptureListener listener(fx.interactor());

    const fs::path local_zip = fx.resources_profile_path / "local_repo.zip";
    REQUIRE(fs::exists(local_zip));

    fx.interactor().add_local_repository(local_zip);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    listener.reset();
    fx.interactor().sync_indices_and_reconfiguration_check(
        false, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    CHECK(fs::exists(fx.staged_path / "local_test_repo" / (k_vendor_name + ".idx")));
    CHECK(
        std::any_of(
            listener.reconfigurations()->new_vendors().begin(),
            listener.reconfigurations()->new_vendors().end(),
            [](const auto& reconf) { return reconf.vendor_repo_id == "local_test_repo"; }
        )
    );
}

TEST_CASE("PresetUpdater manages local sources when the app config forbids the network", "[preset_updater]")
{
    Fixture fx;

    CaptureListener listener(fx.interactor());

    const fs::path local_zip = fx.resources_profile_path / "local_repo.zip";
    REQUIRE(fs::exists(local_zip));

    fx.interactor().add_local_repository(local_zip);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    std::string local_uuid;
    for (const auto& repo : listener.repos()) {
        if (!repo.descriptor.unzipped_data_path.empty()) {
            local_uuid = repo.descriptor.uuid;
        }
    }
    REQUIRE_FALSE(local_uuid.empty());

    listener.reset();
    fx.interactor().list_repositories(false);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK(listener.warnings().empty());
    CHECK(
        std::any_of(
            listener.repos().begin(),
            listener.repos().end(),
            [&local_uuid](const PresetUpdater::SharedPresetUpdaterRepositoryInfo& repo)
            { return repo.descriptor.uuid == local_uuid; }
        )
    );

    listener.reset();
    fx.interactor().remove_local_repository(local_uuid);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK_FALSE(fs::exists(fx.data_dir / "local_repositories" / local_uuid));
}

TEST_CASE("PresetUpdater reports an unhandled worker exception as an error", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    SECTION("a std::exception is surfaced with its message")
    {
        fx.set_mutator([](const std::string&, std::string&, unsigned&) {
            throw std::runtime_error("injected worker failure");
        });
        fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
        REQUIRE(fx.wait(listener));
        REQUIRE(listener.got_error());
        CHECK(listener.error_body().find("injected worker failure") != std::string::npos);
    }

    SECTION("a non-standard exception is surfaced as unknown")
    {
        fx.set_mutator([](const std::string&, std::string&, unsigned&) {
            throw 42;
        });
        fx.interactor().sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
        REQUIRE(fx.wait(listener));
        REQUIRE(listener.got_error());
        CHECK(listener.error_body().find("unknown exception") != std::string::npos);
    }
}

TEST_CASE("PresetUpdater cancels a running operation and stays reusable", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    std::atomic<bool> first_request_seen{false};
    fx.set_mutator([&first_request_seen](const std::string&, std::string&, unsigned&) {
        if (!first_request_seen.exchange(true)) {
            // Hold the worker inside its first network request so the main thread has a
            // deterministic window to request a stop before the post-sync checkpoint.
            std::this_thread::sleep_for(500ms);
        }
    });

    CaptureListener listener(fx.interactor());

    const PresetUpdater::JobId canceled = fx.interactor()
        .sync_indices_and_reconfiguration_check(true, PresetUpdater::VerboseStyle::NoProgress);
    std::this_thread::sleep_for(100ms);
    fx.interactor().on_notification_cancel();

    // on_notification_cancel no longer joins the worker, so the job reports Canceled once it
    // unwinds. It must never produce a payload after being canceled.
    REQUIRE(fx.wait_for_finished(listener, 1));
    CHECK(first_request_seen.load());
    CHECK(listener.state_of(canceled) == PresetUpdater::JobState::Canceled);
    CHECK_FALSE(listener.has_result());

    fx.set_mutator({});
    listener.reset();
    fx.interactor().list_repositories(true);
    REQUIRE(fx.wait(listener));
    CHECK_FALSE(listener.got_error());
    CHECK(listener.repos().size() == 1);
}

TEST_CASE("PresetUpdater leaves no staged download behind when an install is canceled", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const auto reconfigurations = *listener.reconfigurations();

    std::atomic<bool> manifest_seen{false};
    fx.set_mutator([&manifest_seen](const std::string& url, std::string&, unsigned&) {
        if (url.ends_with("manifest.json") && !manifest_seen.exchange(true)) {
            std::this_thread::sleep_for(500ms);
        }
    });

    listener.reset();
    const PresetUpdater::JobId canceled =
        fx.interactor().perform_reconfigurations(reconfigurations, true);
    REQUIRE(fx.pump([&manifest_seen]() { return manifest_seen.load(); }));
    fx.interactor().on_notification_cancel();

    REQUIRE(fx.wait_for_job(listener, canceled));
    CHECK(listener.state_of(canceled) == PresetUpdater::JobState::Canceled);
    CHECK_FALSE(fs::exists(fx.installed_path / k_repo_name / k_vendor_name / "vendor.yaml"));
    CHECK(fs::is_empty(Slic3r::updater_staging_dir()));
}

TEST_CASE("PresetUpdater reports a download then an install for a vendor", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const auto reconfigurations = *listener.reconfigurations();
    const std::string expected_version =
        reconfigurations.new_vendors().front().recommended_version.to_string();

    listener.reset();
    fx.interactor().perform_reconfigurations(reconfigurations, true);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.performed());

    const auto reports = listener.vendor_progress();
    REQUIRE(reports.size() >= 2);
    for (const auto& report : reports) {
        CHECK(report.vendor_id == k_vendor_name);
        CHECK(report.version == expected_version);
        CHECK(report.index == 1);
        CHECK(report.total == 1);
    }
    CHECK(reports.front().step == PresetUpdater::PresetUpdaterStep::Downloading);
    CHECK(reports.back().step == PresetUpdater::PresetUpdaterStep::Installing);
}

TEST_CASE("PresetUpdater installing from resources reports no download", "[preset_updater]")
{
    Fixture fx;
    fx.put_resources("100");
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(reconfigurations, true);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.performed());

    const auto reports = listener.vendor_progress();
    REQUIRE_FALSE(reports.empty());
    for (const auto& report : reports) {
        CHECK(report.step == PresetUpdater::PresetUpdaterStep::Installing);
        CHECK(report.vendor_id == k_vendor_name);
    }
}

TEST_CASE("PresetUpdater counts vendors across the passes of one job", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const PresetUpdater::PresetUpdaterReconfigurationList install_and_remove(
        {},
        {},
        {},
        {},
        listener.reconfigurations()->new_vendors(),
        {PresetUpdater::VendorReconfiguration{
            PresetUpdater::VendorReconfigurationState::RemoveVendor,
            k_second_vendor,
            k_repo_name,
            Slic3r::Semver{1, 0, 0},
            Slic3r::Semver{},
            std::string{}
        }}
    );

    listener.reset();
    fx.interactor().perform_reconfigurations(install_and_remove, true);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.performed());

    const auto reports = listener.vendor_progress();
    REQUIRE(reports.size() >= 2);
    for (const auto& report : reports) {
        CHECK(report.total == 2);
    }

    CHECK(reports.front().index == 1);
    CHECK(reports.front().vendor_id == k_vendor_name);

    CHECK(reports.back().index == 2);
    CHECK(reports.back().vendor_id == k_second_vendor);
    CHECK(reports.back().step == PresetUpdater::PresetUpdaterStep::Removing);
}

TEST_CASE("PresetUpdater leaves no empty directories behind after an install", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);
    REQUIRE(fs::exists(fx.staged_path / k_repo_name / (k_vendor_name + ".idx")));

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(reconfigurations, true);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.performed());

    CHECK(fs::is_empty(Slic3r::updater_staging_dir()));
    CHECK(fs::is_empty(fx.staged_path));
}

TEST_CASE("PresetUpdaterProcessStatus reads the access token per request", "[preset_updater]")
{
    int calls = 0;
    PresetUpdater::PresetUpdaterProcessStatus process_status(
        JThread::StopToken{},
        [](const PresetUpdater::PresetUpdaterProgress&) {},
        PresetUpdater::PresetUpdaterProcessStatus::PresetUpdaterRetryPolicy::PURP_NO_RETRY
    );

    CHECK(process_status.access_token().empty());

    process_status.set_access_token_provider([&calls](JThread::StopToken) {
        ++calls;
        return calls == 1 ? std::string{"first"} : std::string{"rotated"};
    });

    CHECK(process_status.access_token() == "first");
    CHECK(process_status.access_token() == "rotated");
    CHECK(calls == 2);
}

TEST_CASE("PresetUpdater remembers that a new vendor has been offered", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);
    CHECK_FALSE(listener.reconfigurations()->new_vendors().front().acknowledged);

    listener.reset();
    const PresetUpdater::JobId acknowledge =
        fx.interactor().acknowledge_new_vendors({{k_repo_name, {k_vendor_name}}});
    REQUIRE(fx.wait_for_job(listener, acknowledge));

    const std::string manifest = read_file(fx.shared_runtime_path / "RepositoryManifest.json");
    CHECK(manifest.find("acknowledged_vendors") != std::string::npos);
    CHECK(manifest.find(k_vendor_name) != std::string::npos);

    listener.reset();
    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);
    CHECK(listener.reconfigurations()->new_vendors().front().acknowledged);
}

TEST_CASE("PresetUpdater keeps acknowledged vendors across a source list sync", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().acknowledge_new_vendors({{k_repo_name, {k_vendor_name}}});
    REQUIRE(fx.wait_for_finished(listener, 1));

    listener.reset();
    fx.interactor().list_repositories(true);
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.repos().size() == 1);

    listener.reset();
    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);
    CHECK(listener.reconfigurations()->new_vendors().front().acknowledged);
}

namespace {

using ZipEntries = std::vector<std::pair<std::string, std::string>>;

fs::path make_sentinel_dir(const Fixture& fx)
{
    const fs::path sentinel = fx.temp_dir_path / "sentinel";
    fs::create_directories(sentinel);
    boost::nowide::ofstream file(sentinel / "keep.txt", std::ios::out | std::ios::binary);
    file << "must survive";
    return sentinel;
}

fs::path write_local_repo_zip(
    const Fixture& fx,
    const std::string& zip_name,
    const nlohmann::json& manifest,
    const ZipEntries& extra_entries = {}
)
{
    const fs::path indices_zip = fx.temp_dir_path / (zip_name + ".vendor_indices.zip");
    {
        Algorithms::ZipArchive indices = Algorithms::ZipArchive::open(
            indices_zip.string(), Algorithms::ZipArchive::Mode::Write
        );
        REQUIRE(indices.is_open());
        const fs::path index_file =
            fx.resources_profile_path / "resource100" / k_repo_name / (k_vendor_name + ".idx");
        REQUIRE(indices.add_entry_file(k_vendor_name + ".idx", index_file.string()));
        REQUIRE(indices.close());
    }

    const fs::path zip_path         = fx.temp_dir_path / zip_name;
    const std::string manifest_text = manifest.dump();
    Algorithms::ZipArchive archive  = Algorithms::ZipArchive::open(
        zip_path.string(), Algorithms::ZipArchive::Mode::Write
    );
    REQUIRE(archive.is_open());
    REQUIRE(archive.add_entry("manifest.json", manifest_text.data(), manifest_text.size()));
    REQUIRE(archive.add_entry_file("vendor_indices.zip", indices_zip.string()));
    for (const auto& [name, content] : extra_entries) {
        REQUIRE(archive.add_entry(name, content.data(), content.size()));
    }
    REQUIRE(archive.close());
    return zip_path;
}

nlohmann::json local_repo_manifest(const std::string& id)
{
    return nlohmann::json{
        {"name", "Hostile Repo"},
        {"id", id},
        {"url", k_server_addr + "hostile_repo/"},
        {"index_url", k_server_addr + "hostile_repo/vendor_indices.zip"}
    };
}

void rewrite_stored_sources(
    const fs::path& manifest_path, const std::function<void(nlohmann::json&)>& change
)
{
    nlohmann::json manifest = nlohmann::json::parse(read_file(manifest_path));
    for (nlohmann::json& entry : manifest) {
        change(entry);
    }
    boost::nowide::ofstream file(manifest_path, std::ios::out | std::ios::binary | std::ios::trunc);
    file << manifest.dump();
}

void replace_in_file(const fs::path& path, const std::string& from, const std::string& to)
{
    std::string content = read_file(path);
    const size_t at     = content.find(from);
    REQUIRE(at != std::string::npos);
    content.replace(at, from.size(), to);
    boost::nowide::ofstream file(path, std::ios::out | std::ios::binary | std::ios::trunc);
    file << content;
}

bool local_repositories_dir_is_empty(const Fixture& fx)
{
    const fs::path dir = fx.data_dir / "local_repositories";
    return !fs::exists(dir) || fs::is_empty(dir);
}

bool has_warning_with_reason(
    const CaptureListener& listener, PresetUpdater::PresetUpdaterReason reason
)
{
    return std::any_of(
        listener.warnings().begin(),
        listener.warnings().end(),
        [reason](const PresetUpdater::PresetUpdaterWarning& warning)
        { return warning.reason == reason; }
    );
}

} // namespace

TEST_CASE("PresetUpdater keeps storage paths out of a local repository manifest", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    const fs::path sentinel        = make_sentinel_dir(fx);
    nlohmann::json manifest        = local_repo_manifest("hostile_repo");
    manifest["uuid"]               = "chosen-by-the-archive";
    manifest["unzipped_data_path"] = sentinel.string();
    manifest["zip_path"]           = "";

    SECTION("the source lands in its own directory and stays a local one")
    {
        const fs::path zip = write_local_repo_zip(fx, "hostile.zip", manifest);

        fx.interactor().add_local_repository(zip);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());

        const auto is_hostile = [](const PresetUpdater::SharedPresetUpdaterRepositoryInfo& repo)
        { return repo.descriptor.id == "hostile_repo"; };
        auto added = std::find_if(listener.repos().begin(), listener.repos().end(), is_hostile);
        REQUIRE(added != listener.repos().end());

        const std::string uuid = added->descriptor.uuid;
        CHECK(uuid != "chosen-by-the-archive");
        CHECK(added->descriptor.zip_path == zip);
        CHECK(added->descriptor.unzipped_data_path == fx.data_dir / "local_repositories" / uuid);
        CHECK(fs::exists(fx.data_dir / "local_repositories" / uuid / "manifest.json"));
        CHECK(fs::exists(sentinel / "keep.txt"));

        listener.reset();
        fx.interactor().list_repositories(false);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        added = std::find_if(listener.repos().begin(), listener.repos().end(), is_hostile);
        REQUIRE(added != listener.repos().end());
        CHECK(added->descriptor.uuid == uuid);
        CHECK(added->descriptor.zip_path == zip);
        CHECK(added->descriptor.unzipped_data_path == fx.data_dir / "local_repositories" / uuid);

        listener.reset();
        fx.interactor().remove_local_repository(uuid);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        CHECK_FALSE(fs::exists(fx.data_dir / "local_repositories" / uuid));
        CHECK(fs::exists(sentinel / "keep.txt"));
    }

    SECTION("a refused source removes nothing but its own directory")
    {
        manifest["id"] = "";

        fx.interactor().add_local_repository(write_local_repo_zip(fx, "hostile.zip", manifest));
        REQUIRE(fx.wait(listener));
        CHECK(listener.got_error());
        CHECK(local_repositories_dir_is_empty(fx));
        CHECK(fs::exists(sentinel / "keep.txt"));
    }
}

TEST_CASE("PresetUpdater refuses a local repository whose id is not a plain name", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    const std::vector<std::string> unsafe_ids{"../..", "..", ".", "a/b", "a\\b", "C:", "trailing."};
    for (size_t i = 0; i < unsafe_ids.size(); ++i) {
        const std::string& id = unsafe_ids[i];
        CAPTURE(id);
        listener.reset();
        fx.interactor().add_local_repository(
            write_local_repo_zip(
                fx, "unsafe_id_" + std::to_string(i) + ".zip", local_repo_manifest(id)
            )
        );
        REQUIRE(fx.wait(listener));
        CHECK(listener.got_error());
        CHECK(local_repositories_dir_is_empty(fx));
    }

    listener.reset();
    fx.interactor().list_repositories(false);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    CHECK(listener.repos().size() == 1);
}

TEST_CASE("PresetUpdater keeps an online source online whatever the server list claims", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    const fs::path sentinel = make_sentinel_dir(fx);
    std::atomic<bool> list_changed{false};
    fx.set_mutator([sentinel, &list_changed](const std::string& url, std::string& body, unsigned&) {
        if (!url.ends_with("/repos")) {
            return;
        }
        nlohmann::json sources = nlohmann::json::parse(body);
        for (nlohmann::json& source : sources) {
            source["unzipped_data_path"] = sentinel.string();
            source["zip_path"]           = (sentinel / "claimed.zip").string();
        }
        body         = sources.dump();
        list_changed = true;
    });

    CaptureListener listener(fx.interactor());

    fx.interactor().list_repositories(true, true);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(list_changed.load());
    REQUIRE(listener.repos().size() == 1);
    CHECK(listener.repos().front().descriptor.unzipped_data_path.empty());
    CHECK(listener.repos().front().descriptor.zip_path.empty());
    const std::string uuid = listener.repos().front().descriptor.uuid;

    listener.reset();
    fx.interactor().remove_local_repository(uuid);
    REQUIRE(fx.wait(listener));
    CHECK(listener.got_error());
    CHECK(fs::exists(sentinel / "keep.txt"));

    listener.reset();
    fx.interactor().list_repositories(false);
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.repos().size() == 1);
    CHECK(listener.repos().front().descriptor.unzipped_data_path.empty());
}

TEST_CASE("PresetUpdater finds a stored local source by its uuid alone", "[preset_updater]")
{
    Fixture fx;
    CaptureListener listener(fx.interactor());

    const fs::path sentinel       = make_sentinel_dir(fx);
    const fs::path stored_sources = fx.shared_runtime_path / "RepositoryManifest.json";

    fx.interactor().add_local_repository(fx.resources_profile_path / "local_repo.zip");
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    const auto is_local = [](const PresetUpdater::SharedPresetUpdaterRepositoryInfo& repo)
    { return !repo.descriptor.unzipped_data_path.empty(); };
    auto local = std::find_if(listener.repos().begin(), listener.repos().end(), is_local);
    REQUIRE(local != listener.repos().end());
    const std::string uuid = local->descriptor.uuid;

    SECTION("a stored directory path is not followed")
    {
        rewrite_stored_sources(stored_sources, [&](nlohmann::json& entry) {
            if (entry.value("uuid", "") == uuid) {
                entry["unzipped_data_path"] = sentinel.string();
            }
        });

        listener.reset();
        fx.interactor().list_repositories(false);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        local = std::find_if(listener.repos().begin(), listener.repos().end(), is_local);
        REQUIRE(local != listener.repos().end());
        CHECK(local->descriptor.unzipped_data_path == fx.data_dir / "local_repositories" / uuid);

        listener.reset();
        fx.interactor().remove_local_repository(uuid);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        CHECK_FALSE(fs::exists(fx.data_dir / "local_repositories" / uuid));
        CHECK(fs::exists(sentinel / "keep.txt"));
    }

    SECTION("a stored uuid that is not a plain name drops the source")
    {
        rewrite_stored_sources(stored_sources, [&](nlohmann::json& entry) {
            if (entry.value("uuid", "") == uuid) {
                entry["uuid"]               = "../sentinel";
                entry["unzipped_data_path"] = sentinel.string();
            }
        });

        listener.reset();
        fx.interactor().list_repositories(false);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        CHECK(std::none_of(listener.repos().begin(), listener.repos().end(), is_local));
        CHECK(fs::exists(sentinel / "keep.txt"));
    }

    SECTION("an unreadable archive path drops that source and keeps the others")
    {
        rewrite_stored_sources(stored_sources, [&](nlohmann::json& entry) {
            if (entry.value("uuid", "") == uuid) {
                entry["zip_path"] = 5;
            }
        });

        listener.reset();
        fx.interactor().list_repositories(false);
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        CHECK(std::none_of(listener.repos().begin(), listener.repos().end(), is_local));
        CHECK(
            std::any_of(
                listener.repos().begin(),
                listener.repos().end(),
                [](const PresetUpdater::SharedPresetUpdaterRepositoryInfo& repo)
                { return repo.descriptor.id == k_repo_name; }
            )
        );
        CHECK(fs::exists(stored_sources));
    }
}

TEST_CASE("PresetUpdater skips an installed vendor whose data names another vendor", "[preset_updater]")
{
    Fixture fx;
    fx.put_installed("100");
    fx.put_server("101");
    replace_in_file(
        fx.installed_path / k_repo_name / k_vendor_name / "vendor.yaml",
        "id: " + k_vendor_name,
        "id: ../../.."
    );

    CaptureListener listener(fx.interactor());

    SECTION("a check with sources offers nothing for it")
    {
        fx.interactor().sync_indices_and_reconfiguration_check(
            true, PresetUpdater::VerboseStyle::NoProgress
        );
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        CHECK(listener.reconfigurations()->empty());
        CHECK(has_warning_with_reason(listener, PresetUpdater::PresetUpdaterReason::DataInconsistent));
    }

    SECTION("a forced check offers nothing for it")
    {
        fx.interactor().check_forced_reconfigurations();
        REQUIRE(fx.wait(listener));
        REQUIRE_FALSE(listener.got_error());
        REQUIRE(listener.reconfigurations().has_value());
        CHECK(listener.reconfigurations()->empty());
        CHECK(has_warning_with_reason(listener, PresetUpdater::PresetUpdaterReason::DataInconsistent));
    }
}

TEST_CASE("PresetUpdater skips an index that is not named after a vendor", "[preset_updater]")
{
    Fixture fx;
    fx.put_installed("100");
    fs::copy_file(
        fx.installed_path / k_repo_name / (k_vendor_name + ".idx"),
        fx.installed_path / k_repo_name / "...idx"
    );

    CaptureListener listener(fx.interactor());

    fx.interactor().check_forced_reconfigurations();
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    CHECK(listener.reconfigurations()->empty());
    CHECK_FALSE(has_warning_with_reason(listener, PresetUpdater::PresetUpdaterReason::DataUnreadable));
}

TEST_CASE("PresetUpdater refuses a version manifest naming a file outside the vendor", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");
    fx.set_mutator([](const std::string& url, std::string& body, unsigned&) {
        if (!url.ends_with("manifest.json")) {
            return;
        }
        nlohmann::json files = nlohmann::json::parse(body);
        files.push_back(nlohmann::json{{"filename", "../escaped.yaml"}, {"filehash", "00"}});
        body = files.dump();
    });

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const auto reconfigurations = *listener.reconfigurations();

    listener.reset();
    fx.interactor().perform_reconfigurations(
        reconfigurations, true, PresetUpdater::ReconfigurationType::All, true
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    CHECK(has_warning_with_reason(listener, PresetUpdater::PresetUpdaterReason::DataCorrupted));
    CHECK_FALSE(fs::exists(fx.installed_path / k_repo_name / k_vendor_name / "vendor.yaml"));
    CHECK_FALSE(fs::exists(fx.installed_path / k_repo_name / "escaped.yaml"));
    CHECK(fs::is_empty(Slic3r::updater_staging_dir()));
}

TEST_CASE("PresetUpdater refuses a version that cannot name a directory", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    CaptureListener listener(fx.interactor());

    fx.interactor().sync_indices_and_reconfiguration_check(
        true, PresetUpdater::VerboseStyle::NoProgress
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());
    REQUIRE(listener.reconfigurations().has_value());
    REQUIRE(listener.reconfigurations()->new_vendors().size() == 1);

    const Slic3r::Semver trailing_dot_version("1.0.0+b.");
    REQUIRE(trailing_dot_version.to_string() == "1.0.0+b.");

    const PresetUpdater::PresetUpdaterReconfigurationList unusable_version(
        {},
        {},
        {},
        {},
        {PresetUpdater::VendorReconfiguration{
            PresetUpdater::VendorReconfigurationState::NewVendor,
            k_vendor_name,
            k_repo_name,
            Slic3r::Semver{},
            trailing_dot_version,
            std::string{}
        }}
    );

    listener.reset();
    fx.interactor().perform_reconfigurations(
        unusable_version, true, PresetUpdater::ReconfigurationType::All, true
    );
    REQUIRE(fx.wait(listener));
    REQUIRE_FALSE(listener.got_error());

    CHECK(has_warning_with_reason(listener, PresetUpdater::PresetUpdaterReason::IndexUnreadable));
    CHECK_FALSE(fs::exists(fx.installed_path / k_repo_name / k_vendor_name));
    CHECK(fs::is_empty(Slic3r::updater_staging_dir()));
}

TEST_CASE("PresetUpdater builds no path from a name that is not a plain one", "[preset_updater]")
{
    Fixture fx;

    const std::vector<std::string> unsafe_names{
        "", ".", "..", "../..", "a/b", "a\b", "C:", "trailing.", "with space", ".hidden"
    };
    for (const std::string& unsafe : unsafe_names) {
        CAPTURE(unsafe);
        CHECK_THROWS_AS(PresetUpdater::local_repository_dir(unsafe), Slic3r::InvalidArgument);
        CHECK_THROWS_AS(PresetUpdater::update_sync_repo_path(unsafe), Slic3r::InvalidArgument);
        CHECK_THROWS_AS(
            PresetUpdater::update_sync_index_path(unsafe, k_vendor_name), Slic3r::InvalidArgument
        );
        CHECK_THROWS_AS(
            PresetUpdater::update_sync_index_path(k_repo_name, unsafe), Slic3r::InvalidArgument
        );
        CHECK_THROWS_AS(PresetUpdater::resources_repo_path(unsafe), Slic3r::InvalidArgument);
        CHECK_THROWS_AS(PresetUpdater::local_repo_path(unsafe), Slic3r::InvalidArgument);
        CHECK_THROWS_AS(
            PresetUpdater::local_vendor_path(unsafe, k_vendor_name), Slic3r::InvalidArgument
        );
        CHECK_THROWS_AS(
            PresetUpdater::local_vendor_path(k_repo_name, unsafe), Slic3r::InvalidArgument
        );

        const PresetUpdater::StagingArea staging;
        CHECK_THROWS_AS(
            staging.vendor_path(unsafe, k_vendor_name, "1.0.0"), Slic3r::InvalidArgument
        );
        CHECK_THROWS_AS(
            staging.vendor_path(k_repo_name, unsafe, "1.0.0"), Slic3r::InvalidArgument
        );
        CHECK_THROWS_AS(
            staging.vendor_path(k_repo_name, k_vendor_name, unsafe), Slic3r::InvalidArgument
        );
    }

    CHECK_NOTHROW(PresetUpdater::local_vendor_path(k_repo_name, k_vendor_name, ".idx"));
    const PresetUpdater::StagingArea staging;
    CHECK_NOTHROW(staging.vendor_path(k_repo_name, k_vendor_name, "1.0.0-beta.1+build.7"));
}

TEST_CASE("PresetUpdater fails the job when a removal names something outside its source", "[preset_updater]")
{
    Fixture fx;
    fx.put_server("100");

    const fs::path other_repo_dir = fx.installed_path / "other_repo";
    fs::create_directories(fx.installed_path / k_repo_name);
    fs::create_directories(other_repo_dir);

    CaptureListener listener(fx.interactor());

    const PresetUpdater::PresetUpdaterReconfigurationList escaping_removal(
        {},
        {},
        {},
        {},
        {},
        {PresetUpdater::VendorReconfiguration{
            PresetUpdater::VendorReconfigurationState::RemoveVendor,
            "..",
            k_repo_name,
            Slic3r::Semver{},
            Slic3r::Semver{},
            std::string{}
        }}
    );

    fx.interactor().perform_reconfigurations(
        escaping_removal, true, PresetUpdater::ReconfigurationType::All, true
    );
    REQUIRE(fx.wait(listener));

    CHECK(listener.got_error());
    CHECK_FALSE(listener.performed());
    CHECK(listener.error_body().find("cannot be used as a directory or file name")
          != std::string::npos);
    CHECK(fs::is_directory(fx.installed_path / k_repo_name));
    CHECK(fs::is_directory(other_repo_dir));
}
