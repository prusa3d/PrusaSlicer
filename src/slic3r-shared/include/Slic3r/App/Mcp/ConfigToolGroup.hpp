#pragma once

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools that describe the print options and read and change their values
 * in the selected presets of the selected printer group.
 */
class ConfigToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit ConfigToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult search_options(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult get_config(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult set_config(const nlohmann::json& arguments) const;

    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace Slic3r::App::Mcp
