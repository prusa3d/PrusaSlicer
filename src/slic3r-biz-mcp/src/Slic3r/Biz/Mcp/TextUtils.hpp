#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace Slic3r::Biz::Mcp {

// An untrusted text that an error message or a log line repeats keeps at most this many bytes.
constexpr std::size_t max_echoed_text_size = 100;

// Ends an untrusted text that was cut.
constexpr std::string_view echoed_text_cut_mark = "...[cut]";

/**
 * @brief Cuts an untrusted text that an answer repeats, never inside a UTF-8 sequence.
 *
 * @return The text itself when it is short enough, otherwise its start and the cut mark.
 */
std::string shorten_echoed_text(std::string_view untrusted_text);

/**
 * @brief Makes an untrusted text fit for one line of the log, cut and quoted with escapes.
 */
std::string make_loggable_text(std::string_view untrusted_text);

} // namespace Slic3r::Biz::Mcp
