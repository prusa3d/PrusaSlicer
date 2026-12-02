#include <limits>
#include <numbers>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "Slic3r/App/Mcp/SceneToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Mcp/ViewToolGroup.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Platform/AnimationManager.hpp"
#include "Slic3r/App/Scene/Camera.hpp"
#include "Slic3r/App/Scene/CameraTargetAnimation.hpp"
#include "Slic3r/App/Scene/CameraTrackballController.hpp"
#include "Slic3r/App/Scene/IViewControl.hpp"
#include "Slic3r/Domain/Image.hpp"

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Slic3r::App::Navigator;
using Slic3r::App::Mcp::SceneToolGroup;
using Slic3r::App::Mcp::ViewToolDependencies;
using Slic3r::App::Mcp::ViewToolGroup;
using Slic3r::App::Render::ModuleType;
using Slic3r::Biz::Mcp::CallToolResult;
using Slic3r::Biz::Mcp::ImageContent;

namespace {

/**
 * @brief A 3D view that has a camera and draws an empty image of half the width in height.
 */
struct FakeViewControl final : Slic3r::App::Scene::IViewControl
{
    FakeViewControl()
    {
        camera.set_viewport(Slic3r::App::Render::Rect{0, 0, 800, 600});
    }

    std::optional<Slic3r::App::Scene::ViewCamera> view_camera() override
    {
        return Slic3r::App::Scene::ViewCamera{camera, trackball, animation_manager};
    }

    tl::expected<Slic3r::Domain::Image, std::string>
    render_view_image(const int longer_edge) override
    {
        ++rendered_image_count;
        if (does_image_renderer_fail) {
            return tl::unexpected(std::string("The view shows nothing yet."));
        }

        return Slic3r::Domain::
            Image(Slic3r::Domain::PixelFormat::RGBA8, longer_edge, longer_edge / 2);
    }

    Slic3r::App::Scene::Camera camera;
    Slic3r::App::Scene::CameraTrackballController trackball{camera};
    Slic3r::App::Platform::AnimationManager animation_manager;
    bool does_image_renderer_fail{false};
    int rendered_image_count{0};
};

/**
 * @brief The view tools with a window whose frames the tests control.
 */
struct ViewToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    ViewToolGroupFixture()
    {
        scene_tool_group.register_tools(tool_registry);
        view_tool_group.register_tools(tool_registry);
    }

    /**
     * @brief Draws a frame of the window as the window does when a tool asks for it.
     *
     * @return Whether the frame was drawn.
     */
    bool render_frame()
    {
        ++render_frame_call_count;
        if (render_frame_call_count <= render_frame_calls_without_frame) {
            return false;
        }

        // As the canvas, the frame switches to the next view at its end.
        if (next_view_type.has_value()) {
            shown_view_type = *next_view_type;
            next_view_type  = std::nullopt;
        }

        return true;
    }

    bool set_camera_moves_camera(const nlohmann::json& arguments)
    {
        const Slic3r::App::Scene::Transform model_before = plater_view_control.camera.model();
        const double zoom_before                         = plater_view_control.camera.zoom();
        call_tool("set_camera", arguments);
        return !plater_view_control.camera.model().isApprox(model_before)
            || plater_view_control.camera.zoom() != zoom_before;
    }

    /// It has no render modules, as in an application that did not finish its start.
    Navigator navigator;
    FakeViewControl plater_view_control;
    FakeViewControl preview_view_control;
    ModuleType shown_view_type{ModuleType::Undef};
    /// The view that the window switches to at the end of the next drawn frame.
    std::optional<ModuleType> next_view_type;
    /// The first calls of render_frame draw nothing, as when the GPU is still busy.
    int render_frame_calls_without_frame{0};
    int render_frame_call_count{0};
    SceneToolGroup scene_tool_group{project_interactor};
    ViewToolGroup view_tool_group{ViewToolDependencies{
        .project_interactor   = project_interactor,
        .navigator            = navigator,
        .shown_view_type      = [this]() { return shown_view_type; },
        .plater_view_control  = plater_view_control,
        .preview_view_control = preview_view_control,
        .render_frame         = [this]() { return render_frame(); },
    }};
};

} // namespace

TEST_CASE_METHOD(ViewToolGroupFixture, "MCP view tools need a drawn view", "[Mcp]")
{
    CHECK(call_tool("get_camera").is_error);
    CHECK(call_tool("set_camera", {{"direction", "top"}}).is_error);
    CHECK(call_tool("capture_view").is_error);
}

TEST_CASE_METHOD(ViewToolGroupFixture, "MCP get_camera tells where the camera is", "[Mcp]")
{
    shown_view_type = ModuleType::Plater;
    plater_view_control.trackball.set_target(Slic3r::Domain::Vec3d(10., 20., 5.));

    const nlohmann::json camera = call_tool_for_json("get_camera");

    CHECK(camera["view"] == "plater");
    CHECK(camera["target"] == nlohmann::json::array({10., 20., 5.}));
    CHECK_THAT(camera["azimuth_deg"].get<double>(), WithinAbs(45., 1e-9));
    CHECK_THAT(camera["elevation_deg"].get<double>(), WithinAbs(45., 1e-9));
    CHECK_THAT(camera["zoom"].get<double>(), WithinAbs(1., 1e-9));
    CHECK(camera["projection"] == "perspective");

    shown_view_type = ModuleType::Preview;
    CHECK(call_tool_for_json("get_camera")["view"] == "preview");
}

TEST_CASE_METHOD(ViewToolGroupFixture, "MCP set_camera moves the camera of the shown view", "[Mcp]")
{
    shown_view_type = ModuleType::Plater;

    SECTION("a named direction")
    {
        const nlohmann::json camera = call_tool_for_json("set_camera", {{"direction", "front"}});

        CHECK_THAT(camera["azimuth_deg"].get<double>(), WithinAbs(90., 1e-9));
        CHECK_THAT(camera["elevation_deg"].get<double>(), WithinAbs(0., 1e-9));
        CHECK(call_tool_for_json("get_camera") == camera);
    }

    SECTION("the angles")
    {
        call_tool_for_json("set_camera", {{"azimuth_deg", 30}, {"elevation_deg", 20}});
        const nlohmann::json camera = call_tool_for_json("set_camera", {{"elevation_deg", -10}});

        // The angles are rounded, so the conversion from radians leaves no trace.
        CHECK(camera["azimuth_deg"] == 30.);
        CHECK(camera["elevation_deg"] == -10.);
    }

    SECTION("the elevation of 90 degrees looks from the top")
    {
        call_tool_for_json("set_camera", {{"direction", "top"}});
        const Slic3r::App::Scene::Transform top_model = plater_view_control.camera.model();
        call_tool_for_json("set_camera", {{"direction", "front"}});

        const nlohmann::json camera =
            call_tool_for_json("set_camera", {{"azimuth_deg", 90}, {"elevation_deg", 90}});

        CHECK_THAT(camera["elevation_deg"].get<double>(), WithinAbs(90., 1e-9));
        CHECK(plater_view_control.camera.model().isApprox(top_model));
    }

    SECTION("the objects of the selected bed")
    {
        call_tool_for_json("add_shape", {{"shape", "cube"}});

        const nlohmann::json camera = call_tool_for_json("set_camera", {{"zoom_to", "objects"}});

        // The cube has the edge of 20 mm and sits on the bed.
        CHECK_THAT(camera["target"][2].get<double>(), WithinAbs(10., 1e-6));
        CHECK(camera["zoom"].get<double>() != 1.);
    }

    SECTION("the selected bed")
    {
        const nlohmann::json camera = call_tool_for_json("set_camera", {{"zoom_to", "bed"}});

        CHECK_THAT(camera["target"][2].get<double>(), WithinAbs(0., 1e-9));
    }

    SECTION("only the camera of the shown view")
    {
        shown_view_type = ModuleType::Preview;

        const nlohmann::json camera = call_tool_for_json("set_camera", {{"direction", "top"}});

        CHECK(camera["view"] == "preview");
        CHECK_THAT(preview_view_control.trackball.zenith(), WithinAbs(std::numbers::pi, 1e-9));
        CHECK_THAT(
            plater_view_control.trackball.zenith(),
            WithinAbs(Slic3r::App::Scene::DEFAULT_ZENITH, 1e-9)
        );
    }
}

TEST_CASE_METHOD(
    ViewToolGroupFixture,
    "MCP set_camera ends a running animation of the camera",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Plater;
    Slic3r::App::Platform::AnimationManager& animation_manager =
        plater_view_control.animation_manager;
    // The application centers the camera on the bed of a loaded project this way.
    animation_manager.add_animation<Slic3r::App::Scene::CameraTargetAnimation>(
        plater_view_control.trackball,
        plater_view_control.trackball.target(),
        Slic3r::Domain::Vec3d(100., 100., 0.),
        10.
    );
    // Every frame updates the animations, the first one starts them.
    animation_manager.update();

    call_tool_for_json("set_camera", {{"target", {10., 20., 0.}}});
    animation_manager.update();

    CHECK_FALSE(animation_manager.is_running());
    CHECK(plater_view_control.trackball.target().isApprox(Slic3r::Domain::Vec3d(10., 20., 0.)));
}

TEST_CASE_METHOD(
    ViewToolGroupFixture,
    "MCP set_camera refuses unclear arguments and leaves the camera as it was",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Plater;

    SECTION("no argument")
    {
        CHECK(call_tool("set_camera").is_error);
        CHECK_FALSE(set_camera_moves_camera(nlohmann::json::object()));
    }

    SECTION("a direction with an angle")
    {
        const nlohmann::json arguments = {{"direction", "top"}, {"azimuth_deg", 10}};
        CHECK(call_tool("set_camera", arguments).is_error);
        CHECK_FALSE(set_camera_moves_camera(arguments));
    }

    SECTION("a target with zoom_to")
    {
        const nlohmann::json arguments = {{"target", {1., 2., 3.}}, {"zoom_to", "bed"}};
        CHECK(call_tool("set_camera", arguments).is_error);
        CHECK_FALSE(set_camera_moves_camera(arguments));
    }

    SECTION("zoom_to the selection without a selection")
    {
        call_tool_for_json("add_shape", {{"shape", "cube"}});
        project_interactor.scene_interactor().clear_object_selection();

        const nlohmann::json arguments = {{"zoom_to", "selection"}, {"direction", "top"}};
        CHECK(call_tool("set_camera", arguments).is_error);
        CHECK_FALSE(set_camera_moves_camera(arguments));
    }

    SECTION("zoom_to the objects of an empty bed")
    {
        const nlohmann::json arguments = {{"zoom_to", "objects"}, {"zoom_factor", 2.}};
        CHECK(call_tool("set_camera", arguments).is_error);
        CHECK_FALSE(set_camera_moves_camera(arguments));
    }
}

TEST_CASE_METHOD(ViewToolGroupFixture, "MCP capture_view returns an image of the view", "[Mcp]")
{
    shown_view_type = ModuleType::Plater;

    const CallToolResult result = call_tool("capture_view", {{"max_edge", 300}});

    INFO(text_of(result));
    REQUIRE_FALSE(result.is_error);
    // The frame brings the view up to date before the image is drawn.
    CHECK(render_frame_call_count == 1);
    CHECK(plater_view_control.rendered_image_count == 1);
    CHECK(preview_view_control.rendered_image_count == 0);
    const nlohmann::json captured_view = nlohmann::json::parse(text_of(result));
    CHECK(captured_view["view"] == "plater");
    CHECK(captured_view["width"] == 300);
    CHECK(captured_view["height"] == 150);
    REQUIRE(result.content.size() == 2);
    const ImageContent* image = std::get_if<ImageContent>(&result.content.back());
    REQUIRE(image != nullptr);
    CHECK(image->mime_type == "image/png");
    CHECK(image->bytes.starts_with("\x89PNG\r\n\x1a\n"));
}

TEST_CASE_METHOD(
    ViewToolGroupFixture,
    "MCP capture_view draws more frames when the window skips some",
    "[Mcp]"
)
{
    shown_view_type                  = ModuleType::Plater;
    render_frame_calls_without_frame = 3;

    const CallToolResult result = call_tool("capture_view");

    INFO(text_of(result));
    CHECK_FALSE(result.is_error);
    CHECK(render_frame_call_count == 4);
}

TEST_CASE_METHOD(
    ViewToolGroupFixture,
    "MCP capture_view draws the view that the window shows when the view changes during the frame",
    "[Mcp]"
)
{
    shown_view_type = ModuleType::Plater;
    next_view_type  = ModuleType::Preview;

    const CallToolResult result = call_tool("capture_view");

    INFO(text_of(result));
    REQUIRE_FALSE(result.is_error);
    // The first frame still drew the plater and switched to the preview at its end.
    CHECK(render_frame_call_count == 2);
    CHECK(nlohmann::json::parse(text_of(result))["view"] == "preview");
    CHECK(plater_view_control.rendered_image_count == 0);
    CHECK(preview_view_control.rendered_image_count == 1);
}

TEST_CASE_METHOD(
    ViewToolGroupFixture,
    "MCP capture_view ends with an error when the view can not be drawn",
    "[Mcp]"
)
{
    shown_view_type                              = ModuleType::Plater;
    plater_view_control.does_image_renderer_fail = true;

    const CallToolResult result = call_tool("capture_view");

    CHECK(result.is_error);
    // Only the message and no image.
    CHECK(result.content.size() == 1);
}

TEST_CASE_METHOD(
    ViewToolGroupFixture,
    "MCP capture_view ends with an error at once when the view draws no frame",
    "[Mcp]"
)
{
    shown_view_type                  = ModuleType::Plater;
    render_frame_calls_without_frame = std::numeric_limits<int>::max();

    const CallToolResult result = call_tool("capture_view");

    CHECK(result.is_error);
    CHECK_THAT(text_of(result), ContainsSubstring("no frame of the plater"));
    CHECK(render_frame_call_count == 10);
    CHECK(plater_view_control.rendered_image_count == 0);
}

TEST_CASE_METHOD(
    ViewToolGroupFixture,
    "MCP switch_view refuses to switch before the views exist",
    "[Mcp]"
)
{
    CHECK(call_tool("switch_view", {{"view", "preview"}}).is_error);
    CHECK(call_tool("switch_view", {{"view", "plater"}}).is_error);
}
