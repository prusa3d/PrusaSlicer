#pragma once

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {
class Navigator;
} // namespace Slic3r::App

namespace Slic3r::App::Mcp {

/**
 * @brief Tools that tell a client what is currently open in the application.
 */
class StateToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    StateToolGroup(Biz::ProjectInteractor& project_interactor, const Navigator& navigator);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult get_state() const;
    Biz::Mcp::CallToolResult get_objects(const nlohmann::json& arguments) const;

    Biz::ProjectInteractor& m_project_interactor;
    const Navigator& m_navigator;
};

} // namespace Slic3r::App::Mcp
