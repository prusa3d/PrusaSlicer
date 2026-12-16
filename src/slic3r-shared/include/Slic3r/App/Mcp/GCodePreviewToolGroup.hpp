#pragma once

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools that tell what the G-code of a sliced bed contains.
 */
class GCodePreviewToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit GCodePreviewToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult get_gcode_layers(const nlohmann::json& arguments) const;

    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace Slic3r::App::Mcp
