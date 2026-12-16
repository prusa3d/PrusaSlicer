#pragma once

#include <string>

namespace Slic3r::Biz::Utils {

/**
 * @brief Whether the file system may be accessed at the path even though the user did not pick it,
 * e.g. when it was read from a project file.
 * On Windows, merely accessing a UNC path (\\server\share) or a device path (\\?\UNC\server\share,
 * \??\UNC\server\share) may connect to a remote server and authenticate with the credentials of the user.
 * All paths starting with a (back)slash are refused there, drive paths (C:\...) and relative paths are
 * accepted. A mapped network drive is accepted too, but it is set up by the user, not by a project.
 * Always true on other platforms.
 */
bool is_local_path(const std::string& path);

} // namespace Slic3r::Biz::Utils
