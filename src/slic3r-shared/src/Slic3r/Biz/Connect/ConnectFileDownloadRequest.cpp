#include "Slic3r/Biz/Connect/ConnectFileDownloadRequest.hpp"

#include "Slic3r/Biz/Network/Url.hpp"
#include "Slic3r/Log.hpp"

#include <nlohmann/json.hpp>

namespace Slic3r::Biz::Connect {

std::optional<ConnectFileDownloadRequest> parse_connect_file_download_request(
    const std::string& message_json,
    const std::string& server_url
)
{
    ConnectFileDownloadRequest request;
    std::string url_reference;
    try {
        const nlohmann::json message = nlohmann::json::parse(message_json);
        if (!message.is_object()) {
            SPDLOG_ERROR("Connect file download: the message is not an object.");
            return std::nullopt;
        }
        const nlohmann::json::const_iterator url = message.find("url");
        if (url == message.end() || !url->is_string()) {
            SPDLOG_ERROR("Connect file download: the message has no file URL.");
            return std::nullopt;
        }
        url_reference = url->get<std::string>();

        const nlohmann::json::const_iterator name = message.find("name");
        if (name != message.end()) {
            if (!name->is_string()) {
                SPDLOG_ERROR("Connect file download: the file name is not a string.");
                return std::nullopt;
            }
            request.name = name->get<std::string>();
        }
    } catch (const nlohmann::json::exception& e) {
        SPDLOG_ERROR("Connect file download: could not parse the message. {}", e.what());
        return std::nullopt;
    }

    request.url = Network::resolve_url(url_reference, server_url);
    if (request.url.empty() || !Network::url_belongs_to_server(request.url, server_url)) {
        SPDLOG_ERROR(
            "Connect file download: {} is not a file of the server {}.",
            Network::url_without_query(url_reference),
            server_url
        );
        return std::nullopt;
    }
    return request;
}

} // namespace Slic3r::Biz::Connect
