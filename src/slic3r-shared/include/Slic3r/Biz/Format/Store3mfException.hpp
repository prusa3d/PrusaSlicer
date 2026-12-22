#pragma once

#include <stdexcept>
#include <string>

namespace Slic3r {

namespace Biz::Algorithms {
class ZipArchive;
}

/**
 * @brief Thrown by store_3mf(), what() is a translated message for the user.
 */
class Store3mfException : public std::runtime_error
{
public:
    explicit Store3mfException(const std::string& message);
    /**
     * @brief Appends the OS or miniz reason of the archive's failure to the message.
     */
    Store3mfException(const std::string& message, const Biz::Algorithms::ZipArchive& archive);
};

} // namespace Slic3r
