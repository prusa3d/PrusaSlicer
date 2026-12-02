#pragma once

#include <memory>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools that change the objects of the selected project.
 */
class SceneToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit SceneToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    void add_shape(
        const nlohmann::json& arguments,
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation
    ) const;
    Biz::Mcp::CallToolResult add_volume(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult transform_objects(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult delete_objects(const nlohmann::json& arguments) const;
    void set_instance_count(
        const nlohmann::json& arguments,
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation
    ) const;
    Biz::Mcp::CallToolResult undo() const;
    Biz::Mcp::CallToolResult redo() const;

    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace Slic3r::App::Mcp
