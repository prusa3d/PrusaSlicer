#pragma once

#include <optional>
#include <string>

namespace Slic3r::App::Mcp {

/**
 * @brief Rules for the tools that change something in the application.
 */
class IModifyingToolPolicy
{
public:
    virtual ~IModifyingToolPolicy() = default;

    /**
     * @brief Tells why a tool must not run now, if there is such a reason.
     */
    virtual std::optional<std::string> find_reason_to_refuse() const = 0;

    virtual void on_tool_handler_finished() = 0;
};

} // namespace Slic3r::App::Mcp
