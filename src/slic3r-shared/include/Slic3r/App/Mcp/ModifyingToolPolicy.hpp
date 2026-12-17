#pragma once

#include "Slic3r/App/Mcp/IModifyingToolPolicy.hpp"

namespace Slic3r::Biz::Platform {
class IRenderRequestHandler;
} // namespace Slic3r::Biz::Platform

namespace Slic3r::App {
class Navigator;
} // namespace Slic3r::App

namespace Slic3r::App::Mcp {

/**
 * @brief Refuses changes while a modal dialog is open and shows the changes to the user.
 */
class ModifyingToolPolicy final : public IModifyingToolPolicy
{
public:
    ModifyingToolPolicy(
        const Navigator& navigator,
        Biz::Platform::IRenderRequestHandler& render_request_handler
    );

    std::optional<std::string> find_reason_to_refuse() const override;
    void on_tool_handler_finished() override;

private:
    const Navigator& m_navigator;
    Biz::Platform::IRenderRequestHandler& m_render_request_handler;
};

} // namespace Slic3r::App::Mcp
