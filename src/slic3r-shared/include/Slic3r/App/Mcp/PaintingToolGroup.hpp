#pragma once

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools that paint the surface of an object as the painting gizmos do, but select the
 * facets by a rule instead of a brush, and tell what is painted.
 */
class PaintingToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit PaintingToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult paint_facets(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult clear_painting(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult get_painting(const nlohmann::json& arguments) const;

    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace Slic3r::App::Mcp
