#include <catch2/catch_test_macros.hpp>
#include <catch2/trompeloeil.hpp>

#include <Slic3r/Biz/FileDownloader/FileDownloaderJob.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Network/MockHttp.hpp"
#include "Slic3r/Biz/Network/MockHttpFactory.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace Slic3r::Biz::FileDownloader;
using Slic3r::Biz::Network::IHttp;
using Slic3r::Biz::Network::MockHttp;
namespace fs = boost::filesystem;

namespace {

const std::string SERVER       = "https://connect.prusa3d.com";
const std::string FILE_URL     = SERVER + "/app/teams/1/files/x/raw";
const std::string FILE_NAME    = "part.bgcode";
const std::string FILE_CONTENT = "0123456789";
const std::string TOKEN        = "tok";

struct DownloadJobFixture
{
    DownloadJobFixture()
    {
        dest_folder = fs::temp_directory_path() / fs::unique_path("slic3r-download-%%%%-%%%%");
        fs::create_directories(dest_folder);

        Slic3r::Biz::Network::configure_http_factory_with_mock();
        Slic3r::Biz::Network::MockHttpProvider::get().set_create_fn(
            [this](IHttp::RequestMethod, const std::string& url, IHttp::RetryFn retry_fn)
            {
                auto http = std::make_unique<MockHttp>(url, std::move(retry_fn));
                requested_urls.push_back(url);

                MockHttp& mock = *http;
                expectations.push_back(NAMED_ALLOW_CALL(mock, header_mock(trompeloeil::_, trompeloeil::_))
                                           .SIDE_EFFECT(headers[_1] = _2));
                expectations.push_back(NAMED_ALLOW_CALL(mock, size_limit_mock(trompeloeil::_)));
                expectations.push_back(NAMED_ALLOW_CALL(mock, restrict_redirects_mock(trompeloeil::_)));
                expectations.push_back(NAMED_ALLOW_CALL(mock, set_range_mock(trompeloeil::_)));

                http->set_perform_override_fn(
                    [this](MockHttp* performed, const Slic3r::Biz::Network::HttpRetryOpt&)
                    {
                        if (reply_status >= 400) {
                            performed->invoke_error(std::string(), std::string(), reply_status);
                        } else {
                            performed->invoke_complete(FILE_CONTENT, reply_status);
                        }
                    }
                );
                return http;
            }
        );
    }

    ~DownloadJobFixture()
    {
        Slic3r::Biz::Network::MockHttpProvider::get().set_create_fn({});
        dispatcher.close();
        boost::system::error_code ec;
        fs::remove_all(dest_folder, ec);
    }

    FileDownloaderAuthorization authorization(const std::string& token)
    {
        return FileDownloaderAuthorization{
            .server_url           = SERVER,
            .current_access_token = [token](Slic3r::Biz::JThread::StopToken) { return token; },
            .on_unauthorized =
                [this](const std::string& refused) { refused_tokens.push_back(refused); },
        };
    }

    FileDownloaderJobData run(std::optional<FileDownloaderAuthorization> authorization)
    {
        FileDownloaderJobInput input;
        input.file_name     = FILE_NAME;
        input.file_url      = FILE_URL;
        input.authorization = std::move(authorization);
        FileDownloaderJobData data{std::move(input), 1, dest_folder, 0.0, 1.0, 1, {}};

        Slic3r::Biz::Platform::JobManager::ProgressTracker progress(
            dispatcher,
            [](Slic3r::Biz::Platform::JobManager::Progress) {}
        );
        progress.set_status_unsafe(Slic3r::Domain::JobStatus::Started);

        return perform_job(Slic3r::Biz::JThread::StopToken(), dispatcher, progress, std::move(data));
    }

    std::string downloaded_content() const
    {
        boost::nowide::ifstream in((dest_folder / FILE_NAME).string(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    fs::path dest_folder;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    std::vector<std::unique_ptr<trompeloeil::expectation>> expectations;
    std::vector<std::string> requested_urls;
    std::map<std::string, std::string> headers;
    std::vector<std::string> refused_tokens;
    unsigned reply_status{200};
};

} // namespace

TEST_CASE_METHOD(DownloadJobFixture, "An authorized download sends the token of the account", "[FileDownloader]")
{
    const FileDownloaderJobData result = run(authorization(TOKEN));

    CHECK(result.finished);
    REQUIRE(requested_urls.size() == 1);
    CHECK(requested_urls.front() == FILE_URL);
    CHECK(headers.at("Authorization") == "Bearer " + TOKEN);
    CHECK(downloaded_content() == FILE_CONTENT);
    CHECK(refused_tokens.empty());
}

TEST_CASE_METHOD(DownloadJobFixture, "A download without authorization sends no token", "[FileDownloader]")
{
    const FileDownloaderJobData result = run(std::nullopt);

    CHECK(result.finished);
    CHECK(headers.count("Authorization") == 0);
    CHECK(downloaded_content() == FILE_CONTENT);
}

TEST_CASE_METHOD(DownloadJobFixture, "An authorized download without a token makes no request", "[FileDownloader]")
{
    CHECK_THROWS_AS(run(authorization(std::string())), FileDownloadFailed);

    CHECK(requested_urls.empty());
    CHECK(fs::is_empty(dest_folder));
}

TEST_CASE_METHOD(DownloadJobFixture, "A token refused by the server is reported", "[FileDownloader]")
{
    reply_status = 401;

    CHECK_THROWS_AS(run(authorization(TOKEN)), FileDownloadFailed);

    CHECK(refused_tokens == std::vector<std::string>{TOKEN});
    CHECK(fs::is_empty(dest_folder));
}

TEST_CASE_METHOD(DownloadJobFixture, "A failed download that is not refused reports no token", "[FileDownloader]")
{
    reply_status = 404;

    CHECK_THROWS_AS(run(authorization(TOKEN)), FileDownloadFailed);

    CHECK(refused_tokens.empty());
    CHECK(fs::is_empty(dest_folder));
}

TEST_CASE("sanitize_filename keeps plain names")
{
    CHECK(sanitize_filename("model.3mf") == "model.3mf");
    CHECK(sanitize_filename(".hidden.stl") == ".hidden.stl");
    CHECK(sanitize_filename("\xc5\xa1koda.3mf") == "\xc5\xa1koda.3mf");
}

TEST_CASE("sanitize_filename strips path components")
{
    CHECK(sanitize_filename("../../evil.txt") == "evil.txt");
    CHECK(sanitize_filename("..\\..\\AppData\\evil.bat") == "evil.bat");
    CHECK(sanitize_filename("/etc/passwd") == "passwd");
    CHECK(sanitize_filename("C:\\Windows\\evil.dll") == "evil.dll");
    CHECK(sanitize_filename("\\\\server\\share\\evil.3mf") == "evil.3mf");
}

TEST_CASE("sanitize_filename removes colons and control characters")
{
    CHECK(sanitize_filename("C:evil.3mf") == "Cevil.3mf");
    CHECK(sanitize_filename("file.3mf:stream") == "file.3mfstream");
    CHECK(sanitize_filename("na\r\nme.3mf") == "name.3mf");
}

TEST_CASE("sanitize_filename rejects names without a usable file name")
{
    CHECK(sanitize_filename("").empty());
    CHECK(sanitize_filename(".").empty());
    CHECK(sanitize_filename("..").empty());
    CHECK(sanitize_filename("...").empty());
    CHECK(sanitize_filename(".. ").empty());
    CHECK(sanitize_filename("dir/").empty());
    CHECK(sanitize_filename("dir/..").empty());
}

TEST_CASE("sanitize_filename prefixes Windows reserved device names")
{
    CHECK(sanitize_filename("COM3.gcode") == "_COM3.gcode");
    CHECK(sanitize_filename("com3.gcode") == "_com3.gcode");
    CHECK(sanitize_filename("nul") == "_nul");
    CHECK(sanitize_filename("NUL .txt") == "_NUL .txt");
    CHECK(sanitize_filename("Nul.tar.gz") == "_Nul.tar.gz");
    CHECK(sanitize_filename("conin$.3mf") == "_conin$.3mf");
    CHECK(sanitize_filename("LPT\xC2\xB9.stl") == "_LPT\xC2\xB9.stl");
    CHECK(sanitize_filename("COM10.gcode") == "COM10.gcode");
    CHECK(sanitize_filename("CONSOLE.stl") == "CONSOLE.stl");
    CHECK(sanitize_filename(".NUL") == ".NUL");
}
