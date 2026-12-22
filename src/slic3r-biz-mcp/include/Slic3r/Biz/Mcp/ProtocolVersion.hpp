#pragma once

#include <array>
#include <string_view>

namespace Slic3r::Biz::Mcp {

/**
 * @brief A family of protocol revisions that behave the same way on the wire.
 */
enum class ProtocolEra
{
    /// Revisions that start with the initialize handshake.
    Legacy,
    /// Revisions where every request carries the protocol version and the client capabilities.
    Modern
};

// The first one is the newest and it is offered to clients that ask for an unknown revision.
constexpr std::array<std::string_view, 2> legacy_protocol_versions{"2025-11-25", "2025-06-18"};

// The initialize handshake never offers these.
constexpr std::array<std::string_view, 1> modern_protocol_versions{"2026-07-28"};

/**
 * @brief Tells whether the server supports a protocol revision of the legacy era.
 */
bool is_legacy_protocol_version_supported(std::string_view protocol_version);

/**
 * @brief Tells whether a revision belongs to the modern era. The server need not support it.
 */
bool is_modern_protocol_version(std::string_view protocol_version);

/**
 * @brief Tells whether the server supports a protocol revision of the modern era.
 */
bool is_modern_protocol_version_supported(std::string_view protocol_version);

} // namespace Slic3r::Biz::Mcp
