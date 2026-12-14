#pragma once

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools for the height ranges of an object, which give their own values of print options
 * to the part of the object between two heights above its bottom.
 */
class HeightRangeToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit HeightRangeToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult add_height_range(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult set_height_range(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult move_height_range(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult delete_height_ranges(const nlohmann::json& arguments) const;

    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace Slic3r::App::Mcp
