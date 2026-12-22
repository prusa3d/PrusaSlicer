#pragma once

#include <string>

#include "Slic3r/Biz/Mcp/ProtocolVersion.hpp"

namespace Slic3r::Biz::Mcp {

/**
 * @brief The era that an inbound request belongs to and the revision that it names.
 */
struct MessageClassification
{
    ProtocolEra era{ProtocolEra::Legacy};
    /// Empty for a request of the legacy era, which names no revision. The HTTP entry checks it and
    /// names it in its refusals. The server does not need it.
    std::string revision;
};

/**
 * @brief What a transport tells the server about the request it passes to it.
 */
struct TransportContext
{
    /// False when the client can get only the response and no notifications before it.
    bool accepts_notifications{false};
    /// Decided by the transport. The server only reads it.
    MessageClassification classification;
};

} // namespace Slic3r::Biz::Mcp
