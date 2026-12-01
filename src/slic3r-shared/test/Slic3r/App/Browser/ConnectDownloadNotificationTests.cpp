#include "Slic3r/App/Browser/AbstractConnectPageLogic.hpp"
#include "Slic3r/Biz/FileDownloader/FileDownloaderJobData.hpp"

#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/path.hpp>

#include <chrono>
#include <optional>
#include <string>

using Slic3r::App::Browser::WebNotificationContent;
using Slic3r::App::Browser::download_ended_notification;
using Slic3r::Biz::FileDownloader::FileDownloaderJobProgressPayload;
using Slic3r::Biz::Platform::JobManager::Progress;
using Slic3r::Domain::JobStatus;

namespace {

const std::string REQUESTED_FILE_NAME = "part.bgcode";

Progress download_progress(JobStatus status)
{
    Progress progress{.status = status};
    progress.progress_detail.payload = FileDownloaderJobProgressPayload{
        .filename   = "part(1).bgcode",
        .final_path = boost::filesystem::path("downloads") / "part(1).bgcode",
    };
    return progress;
}

} // namespace

TEST_CASE("A running Connect download has no end notification", "[connect-download-notification]")
{
    CHECK_FALSE(download_ended_notification(download_progress(JobStatus::Started), REQUESTED_FILE_NAME));
}

TEST_CASE("A finished Connect download shows where the file is", "[connect-download-notification]")
{
    const Progress progress = download_progress(JobStatus::Finished);

    const std::optional<WebNotificationContent> ended =
        download_ended_notification(progress, REQUESTED_FILE_NAME);

    REQUIRE(ended);
    CHECK(ended->text == (boost::filesystem::path("downloads") / "part(1).bgcode").string());
    CHECK(ended->timeout > std::chrono::seconds(0));
}

TEST_CASE("A failed Connect download stays shown with the requested file name", "[connect-download-notification]")
{
    const std::optional<WebNotificationContent> finished =
        download_ended_notification(download_progress(JobStatus::Finished), REQUESTED_FILE_NAME);
    const std::optional<WebNotificationContent> failed =
        download_ended_notification(download_progress(JobStatus::Failed), REQUESTED_FILE_NAME);

    REQUIRE(finished);
    REQUIRE(failed);
    CHECK(failed->header != finished->header);
    CHECK(failed->text == REQUESTED_FILE_NAME);
    CHECK(failed->timeout == std::chrono::seconds(0));
}

TEST_CASE("A Connect download job that ended without downloading anything failed", "[connect-download-notification]")
{
    const std::optional<WebNotificationContent> finished =
        download_ended_notification(download_progress(JobStatus::Finished), REQUESTED_FILE_NAME);
    const std::optional<WebNotificationContent> refused =
        download_ended_notification(Progress{.status = JobStatus::Finished}, REQUESTED_FILE_NAME);

    REQUIRE(finished);
    REQUIRE(refused);
    CHECK(refused->header != finished->header);
    CHECK(refused->text == REQUESTED_FILE_NAME);
}
