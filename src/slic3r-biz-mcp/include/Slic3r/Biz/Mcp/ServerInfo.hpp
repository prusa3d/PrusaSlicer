#pragma once

#include <string>

namespace Slic3r::Biz::Mcp {

/**
 * @brief Tells the client which server answers.
 */
struct ServerInfo
{
    std::string name;
    std::string title;
    std::string version;
};

} // namespace Slic3r::Biz::Mcp
