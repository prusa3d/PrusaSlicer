#pragma once

#include <string_view>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/ProtocolVersion.hpp"

namespace Slic3r::Biz::Mcp {

struct ServerInfo;

/**
 * @brief Makes the identity of the server that the handshake and every modern result carry.
 */
nlohmann::json make_server_identity(const ServerInfo& server_info);

/**
 * @brief Gives a result the form that one protocol era puts on the wire.
 */
class ResultEncoder
{
public:
    /**
     * @brief Creates the encoder of the legacy era, which sends a result as the server made it.
     */
    static ResultEncoder make_legacy();

    /**
     * @brief Creates the encoder of the modern era.
     *
     * @param server_info Added to every result, so that the client knows who answered.
     */
    static ResultEncoder make_modern(const ServerInfo& server_info);

    ProtocolEra era() const
    {
        return m_era;
    }

    /**
     * @brief Adds what the era requires in a result of the given method.
     */
    nlohmann::json encode_result(std::string_view method, nlohmann::json result) const;

private:
    ResultEncoder(ProtocolEra era, nlohmann::json server_info);

    ProtocolEra m_era;
    /// Null in the legacy era.
    nlohmann::json m_server_info;
};

} // namespace Slic3r::Biz::Mcp
