#pragma once

#include <functional>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>
#include <tl/expected.hpp>

#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Scene/IViewControl.hpp"
#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Parts of the application that show the 3D views, as the view tools need them.
 */
struct ViewToolDependencies
{
    Biz::ProjectInteractor& project_interactor;
    Navigator& navigator;
    /// Tells which view the window draws now.
    std::function<Render::ModuleType()> shown_view_type;
    Scene::IViewControl& plater_view_control;
    Scene::IViewControl& preview_view_control;
    /// Draws a frame of the window at once and returns false while the window can not draw.
    std::function<bool()> render_frame;
};

/**
 * @brief Tools that switch between the plater and the preview, read and move the camera and
 * return an image of what the shown view draws.
 */
class ViewToolGroup final : public Biz::Mcp::IToolGroup
{
public:
    explicit ViewToolGroup(const ViewToolDependencies& dependencies);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

private:
    Biz::Mcp::CallToolResult switch_view(const nlohmann::json& arguments);
    Biz::Mcp::CallToolResult get_camera() const;
    Biz::Mcp::CallToolResult set_camera(const nlohmann::json& arguments);
    Biz::Mcp::CallToolResult capture_view(const nlohmann::json& arguments);

    /**
     * @brief Finds the view that the window shows.
     *
     * @return The view or a message for the client.
     */
    tl::expected<Render::ModuleType, std::string> find_shown_view() const;

    /**
     * @brief Finds the camera of the view that is shown now.
     *
     * @return The camera or a message for the client.
     */
    tl::expected<Scene::ViewCamera, std::string> find_shown_view_camera() const;

    /**
     * @brief Returns the control of the plater or of the preview.
     */
    Scene::IViewControl& view_control_of(Render::ModuleType view_type) const;

    /**
     * @brief Draws frames of the window until one frame shows the same view at its start and end.
     *
     * @return The view of that frame, or nothing when the window drew no such frame.
     */
    std::optional<Render::ModuleType> render_frames_until_view_drawn();

    Biz::ProjectInteractor& m_project_interactor;
    Navigator& m_navigator;
    const std::function<Render::ModuleType()> m_shown_view_type;
    Scene::IViewControl& m_plater_view_control;
    Scene::IViewControl& m_preview_view_control;
    const std::function<bool()> m_render_frame;
};

} // namespace Slic3r::App::Mcp
