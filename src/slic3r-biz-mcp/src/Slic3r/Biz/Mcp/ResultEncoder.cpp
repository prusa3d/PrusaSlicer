#include "ResultEncoder.hpp"

#include "Slic3r/Biz/Mcp/ServerInfo.hpp"

namespace Slic3r::Biz::Mcp {

namespace {

constexpr std::string_view server_info_meta_key = "io.modelcontextprotocol/serverInfo";

} // namespace

nlohmann::json make_server_identity(const ServerInfo& server_info)
{
    nlohmann::json server_identity = nlohmann::json::object();
    server_identity["name"]        = server_info.name;
    server_identity["title"]       = server_info.title;
    server_identity["version"]     = server_info.version;
    return server_identity;
}

ResultEncoder ResultEncoder::make_legacy()
{
    return ResultEncoder{ProtocolEra::Legacy, nullptr};
}

ResultEncoder ResultEncoder::make_modern(const ServerInfo& server_info)
{
    return ResultEncoder{ProtocolEra::Modern, make_server_identity(server_info)};
}

ResultEncoder::ResultEncoder(const ProtocolEra era, nlohmann::json server_info) :
    m_era(era),
    m_server_info(std::move(server_info))
{}

nlohmann::json
ResultEncoder::encode_result(const std::string_view method, nlohmann::json result) const
{
    if (m_era == ProtocolEra::Legacy) {
        return result;
    }

    // The server never asks the client for more input, so every result is complete.
    result["resultType"] = "complete";
    if (method == "tools/list" || method == "server/discover") {
        // The client may keep the list for no time and only for itself.
        result["ttlMs"]      = 0;
        result["cacheScope"] = "private";
    }

    nlohmann::json& meta = result["_meta"];
    if (!meta.is_object()) {
        meta = nlohmann::json::object();
    }

    meta[std::string(server_info_meta_key)] = m_server_info;
    return result;
}

} // namespace Slic3r::Biz::Mcp
