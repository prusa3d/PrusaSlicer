#include "Slic3r/Biz/Mcp/ProtocolVersion.hpp"

#include <algorithm>

namespace Slic3r::Biz::Mcp {

namespace {

constexpr std::string_view first_modern_protocol_version = "2026-07-28";

} // namespace

bool is_legacy_protocol_version_supported(const std::string_view protocol_version)
{
    return std::ranges::find(legacy_protocol_versions, protocol_version)
        != legacy_protocol_versions.end();
}

bool is_modern_protocol_version(const std::string_view protocol_version)
{
    // Revisions are dates, so also a later revision that the server does not know is modern.
    return protocol_version >= first_modern_protocol_version;
}

bool is_modern_protocol_version_supported(const std::string_view protocol_version)
{
    return std::ranges::find(modern_protocol_versions, protocol_version)
        != modern_protocol_versions.end();
}

} // namespace Slic3r::Biz::Mcp
