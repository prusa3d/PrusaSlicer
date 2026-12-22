#include "TextUtils.hpp"

#include <nlohmann/json.hpp>

namespace Slic3r::Biz::Mcp {

namespace {

bool is_utf8_continuation_byte(const char byte)
{
    return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
}

} // namespace

std::string shorten_echoed_text(const std::string_view untrusted_text)
{
    if (untrusted_text.size() <= max_echoed_text_size) {
        return std::string(untrusted_text);
    }

    std::size_t cut_size = max_echoed_text_size;
    while (cut_size > 0 && is_utf8_continuation_byte(untrusted_text[cut_size])) {
        --cut_size;
    }

    return std::string(untrusted_text.substr(0, cut_size)) + std::string(echoed_text_cut_mark);
}

std::string make_loggable_text(const std::string_view untrusted_text)
{
    // The escapes of JSON keep line breaks and control characters out of the log line.
    return nlohmann::json(shorten_echoed_text(untrusted_text))
        .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace Slic3r::Biz::Mcp
