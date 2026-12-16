#pragma once

#include <optional>
#include <string>

#include <tl/expected.hpp>

#include "Slic3r/Domain/Image.hpp"

namespace Slic3r::App::Platform {
class AnimationManager;
} // namespace Slic3r::App::Platform

namespace Slic3r::App::Scene {

class Camera;
class CameraTrackballController;

/**
 * @brief The camera of a 3D view and the trackball that moves it.
 */
struct ViewCamera
{
    Camera& camera;
    CameraTrackballController& trackball;
    /// Runs the animations that move the camera in the next frames.
    Platform::AnimationManager& animation_manager;
};

/**
 * @brief Reads and moves the camera of a 3D view and draws an image of what the view shows.
 */
class IViewControl
{
public:
    virtual ~IViewControl() = default;

    /**
     * @brief Returns the camera of the selected project.
     *
     * @return Nothing while the view has no scene, which is before it was shown for the first time.
     */
    virtual std::optional<ViewCamera> view_camera() = 0;

    /**
     * @brief Draws the scene as the last frame of the view left it into an opaque image with the
     * camera and the aspect ratio of the view. Call it right after a frame of the window.
     *
     * @param longer_edge The length of the longer edge of the image in pixels.
     * @return The image, or a message that tells why the view can not be drawn.
     */
    virtual tl::expected<Domain::Image, std::string> render_view_image(int longer_edge) = 0;
};

} // namespace Slic3r::App::Scene
