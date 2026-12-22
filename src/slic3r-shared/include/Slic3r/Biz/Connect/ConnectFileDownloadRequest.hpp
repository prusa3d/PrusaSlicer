#pragma once

#include <optional>
#include <string>

namespace Slic3r::Biz::Connect {

struct ConnectFileDownloadRequest
{
    std::string name;
    std::string url;
};

/**
 * @brief Reads the REQUEST_FILE_DOWNLOAD message of a Connect page. The file URL is resolved
 * against server_url, and a file that is not on that server gives nullopt.
 */
std::optional<ConnectFileDownloadRequest> parse_connect_file_download_request(
    const std::string& message_json,
    const std::string& server_url
);

} // namespace Slic3r::Biz::Connect
