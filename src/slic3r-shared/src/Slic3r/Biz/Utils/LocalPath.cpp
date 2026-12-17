#include "Slic3r/Biz/Utils/LocalPath.hpp"

namespace Slic3r::Biz::Utils {

bool is_local_path(const std::string& path)
{
#ifdef _WIN32
    // Refuses UNC paths (\\server\share, //server/share), Win32 device paths (\\?\UNC\server\share, \\.\pipe\name),
    // NT paths (\??\UNC\server\share), which Win32 passes through unchanged, and paths rooted at the current drive
    // (\dir\file), which are of no use. Leading white space is skipped to be on the safe side.
    const size_t first = path.find_first_not_of(" \t");
    return first == std::string::npos || (path[first] != '\\' && path[first] != '/');
#else
    (void) path;
    return true;
#endif
}

} // namespace Slic3r::Biz::Utils
