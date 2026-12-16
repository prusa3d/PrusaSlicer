#include "Slic3r/Biz/Utils/PathComponent.hpp"

#include <algorithm>
#include <cstddef>

namespace Slic3r::Biz::Utils {

namespace {

bool is_ascii_alnum(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

} // namespace

bool is_safe_path_component(std::string_view token)
{
    constexpr std::size_t max_len = 128;
    if (token.empty() || token.size() > max_len) {
        return false;
    }
    if (!is_ascii_alnum(token.front()) || token.back() == '.') {
        return false;
    }
    return std::ranges::all_of(token, [](char c) {
        return is_ascii_alnum(c) || c == '.' || c == '_' || c == '-' || c == '+';
    });
}

} // namespace Slic3r::Biz::Utils
