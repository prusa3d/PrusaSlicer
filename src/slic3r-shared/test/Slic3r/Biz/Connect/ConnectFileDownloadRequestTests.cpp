#include "Slic3r/Biz/Connect/ConnectFileDownloadRequest.hpp"

#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include <optional>
#include <string>

using Slic3r::Biz::Connect::ConnectFileDownloadRequest;
using Slic3r::Biz::Connect::parse_connect_file_download_request;

namespace {
const std::string CLOUD = "https://connect.prusa3d.com";
const std::string LOCAL = "http://192.168.1.10:8080/";

std::string message(const std::string& url, const std::string& name = "part.bgcode")
{
    return nlohmann::json{{"action", "REQUEST_FILE_DOWNLOAD"}, {"name", name}, {"url", url}}.dump();
}
} // namespace

TEST_CASE("A file path of the Connect page becomes a URL of its server", "[connect-download]")
{
    const std::optional<ConnectFileDownloadRequest> request =
        parse_connect_file_download_request(message("/app/teams/2523/files/TbMG./raw"), CLOUD);

    REQUIRE(request);
    CHECK(request->name == "part.bgcode");
    CHECK(request->url == "https://connect.prusa3d.com/app/teams/2523/files/TbMG./raw");
}

TEST_CASE("The query of the file path is kept", "[connect-download]")
{
    const std::optional<ConnectFileDownloadRequest> request = parse_connect_file_download_request(
        message("/api/v1/storages/usb/content?path=a%2Fpart.bgcode"),
        LOCAL
    );

    REQUIRE(request);
    CHECK(request->url == "http://192.168.1.10:8080/api/v1/storages/usb/content?path=a%2Fpart.bgcode");
}

TEST_CASE("An absolute file URL of the server is accepted", "[connect-download]")
{
    const std::optional<ConnectFileDownloadRequest> request = parse_connect_file_download_request(
        message("https://connect.prusa3d.com/app/teams/1/files/x/raw"),
        CLOUD
    );

    REQUIRE(request);
    CHECK(request->url == "https://connect.prusa3d.com/app/teams/1/files/x/raw");
}

TEST_CASE("A file outside the server of the page is refused", "[connect-download]")
{
    CHECK_FALSE(parse_connect_file_download_request(message("https://evil.example/x.bgcode"), CLOUD));
    CHECK_FALSE(parse_connect_file_download_request(message("//evil.example/x.bgcode"), CLOUD));
    CHECK_FALSE(
        parse_connect_file_download_request(message("https://connect.prusa3d.com.evil.example/x"), CLOUD)
    );
    CHECK_FALSE(
        parse_connect_file_download_request(message("https://connect.prusa3d.com@evil.example/x"), CLOUD)
    );
    CHECK_FALSE(parse_connect_file_download_request(message("http://connect.prusa3d.com/x"), CLOUD));
    CHECK_FALSE(parse_connect_file_download_request(message("file:///C:/secret.txt"), CLOUD));
    CHECK_FALSE(parse_connect_file_download_request(message("http://192.168.1.10:8081/x"), LOCAL));
}

TEST_CASE("A file outside the path prefix of the server is refused", "[connect-download]")
{
    const std::string server = "http://farm.local/connect/";

    CHECK(parse_connect_file_download_request(message("/connect/api/v1/file"), server));
    CHECK_FALSE(parse_connect_file_download_request(message("/api/v1/file"), server));
    CHECK_FALSE(parse_connect_file_download_request(message("/connect/../api/v1/file"), server));
    CHECK_FALSE(
        parse_connect_file_download_request(message("http://farm.local/connect/../api/v1/file"), server)
    );
    CHECK_FALSE(
        parse_connect_file_download_request(message("http://farm.local/connect/%2e%2e/api/v1/file"), server)
    );
    CHECK_FALSE(
        parse_connect_file_download_request(message("http://farm.local/connect/%2E./api/v1/file"), server)
    );
}

TEST_CASE("A malformed download message is refused", "[connect-download]")
{
    CHECK_FALSE(parse_connect_file_download_request("not json", CLOUD));
    CHECK_FALSE(parse_connect_file_download_request("[]", CLOUD));
    CHECK_FALSE(parse_connect_file_download_request(R"({"name":"part.bgcode"})", CLOUD));
    CHECK_FALSE(parse_connect_file_download_request(R"({"name":"part.bgcode","url":7})", CLOUD));
    CHECK_FALSE(parse_connect_file_download_request(R"({"name":7,"url":"/x"})", CLOUD));
    CHECK_FALSE(parse_connect_file_download_request(message(""), CLOUD));
}

TEST_CASE("A download message without a file name is accepted", "[connect-download]")
{
    const std::optional<ConnectFileDownloadRequest> request =
        parse_connect_file_download_request(R"({"url":"/app/teams/1/files/x/raw"})", CLOUD);

    REQUIRE(request);
    CHECK(request->name.empty());
}

TEST_CASE("No file is downloaded without a server", "[connect-download]")
{
    CHECK_FALSE(parse_connect_file_download_request(message("/app/teams/1/files/x/raw"), std::string()));
}
