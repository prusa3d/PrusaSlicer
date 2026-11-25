#pragma once

#include <string_view>

namespace Slic3r::Biz::Utils {

/**
 * @brief True if `token` can be used as a single path component without changing the
 * directory it is joined to.
 *
 * The token must be 1 to 128 characters long, start with an ASCII letter or digit, consist
 * only of `[A-Za-z0-9._+-]` and must not end with a dot, because Windows strips a trailing
 * dot and "foo." would share a directory with "foo".
 */
bool is_safe_path_component(std::string_view token);

} // namespace Slic3r::Biz::Utils
