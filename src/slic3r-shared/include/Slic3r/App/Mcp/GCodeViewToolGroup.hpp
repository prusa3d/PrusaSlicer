#pragma once

#include <functional>
#include <string>

#include <nlohmann/json.hpp>
#include <tl/expected.hpp>

#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Preview/IGCodeViewControl.hpp"
#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Parts of the application that the G-code view tools need.
 */
struct GCodeViewToolDependencies
{
    Biz::ProjectInteractor& project_interactor;
    /// Tells which view the window draws now.
    std::function<Render::ModuleType()> shown_view_type;
    Preview::IGCodeViewControl& gcode_view_control;
};

/**
 * @brief Tools that read and change what the preview shows of the G-code of the selected bed,
 * as the user does with the sliders, the legend and the toolbar.
 */
class GCodeViewToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit GCodeViewToolGroup(const GCodeViewToolDependencies& dependencies);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult get_gcode_view() const;
    Biz::Mcp::CallToolResult set_gcode_view_layers(const nlohmann::json& arguments);
    Biz::Mcp::CallToolResult set_gcode_view_moves(const nlohmann::json& arguments);
    Biz::Mcp::CallToolResult set_gcode_view_style(const nlohmann::json& arguments);

    /**
     * @brief Reads what the view shows and checks that the tools can work with it.
     *
     * @return The state with the status Ready or a message for the client.
     */
    tl::expected<Preview::GCodeViewState, std::string> find_ready_gcode_view_state() const;

    /**
     * @brief Describes what the view shows for the client, see get_gcode_view.
     */
    nlohmann::json gcode_view_to_json(const Preview::GCodeViewState& state) const;

    Biz::ProjectInteractor& m_project_interactor;
    const std::function<Render::ModuleType()> m_shown_view_type;
    Preview::IGCodeViewControl& m_gcode_view_control;
};

} // namespace Slic3r::App::Mcp
