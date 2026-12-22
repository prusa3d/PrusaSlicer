#pragma once

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools that list the printer models and the presets of the selected printer group
 * and select one of them.
 */
class PresetToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit PresetToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult list_printer_models(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult select_printer_model(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult list_presets(const nlohmann::json& arguments) const;
    Biz::Mcp::CallToolResult select_preset(const nlohmann::json& arguments) const;

    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace Slic3r::App::Mcp
