#pragma once

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief The tool that changes the options that one object or one volume has of its own.
 */
class ObjectConfigToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit ObjectConfigToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult set_object_config(const nlohmann::json& arguments) const;

    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace Slic3r::App::Mcp
