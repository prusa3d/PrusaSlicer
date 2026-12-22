#pragma once

#include "Slic3r/Domain/Image.hpp"
#include "Slic3r/App/Scene/Scene.hpp"
#include "Slic3r/Domain/Color.hpp"
#include "Slic3r/Domain/SelectionId.hpp"
#include "Slic3r/Domain/Size.hpp"

#include <optional>
#include <string>

#include <tl/expected.hpp>

namespace Slic3r::App::Render {
class Device;
} // namespace Slic3r::App::Render

namespace Slic3r::Domain {
struct BedRef;
struct BedInstance;
class Project;
class ModelObject;
} // namespace Slic3r::Domain

namespace Slic3r::App::Plater {

struct ThumbnailRendererParams
{
    const Scene::Scene& scene;
    std::optional<Eigen::AlignedBox3d> zoom_aabb;
    Domain::PixelFormat pixel_format{Domain::PixelFormat::RGBA8};
    Domain::Sizes sizes;
    /// The customizer to draw the scene with. Without it the scene is drawn the plain way.
    Scene::ISceneRenderCustomizer* render_customizer{nullptr};
};

class ThumbnailRenderer
{
public:
    explicit ThumbnailRenderer(Render::Device& device) : m_device(device) {}

    [[nodiscard]] Domain::Images generate_thumbnails(const ThumbnailRendererParams& params, Scene::Camera& camera);
    [[nodiscard]] Domain::Images generate_bed_thumbnails(
        const ThumbnailRendererParams& params,
        const Domain::Project& project,
        Domain::SelectionId bed_instance_id,
        bool bed_instance_with_error,
        Scene::CameraProjectionType camera_type
    );
    [[nodiscard]] Domain::Images generate_object_thumbnails(
        const Domain::ModelObject& object,
        const Domain::Sizes& sizes,
        Scene::CameraProjectionType camera_type,
        std::optional<Domain::ColorRGBA> color = std::nullopt
    );
    [[nodiscard]] Domain::Images generate_3mf_thumbnails(
        const ThumbnailRendererParams& params,
        const Domain::Project& project,
        Scene::CameraProjectionType camera_type
    );
    [[nodiscard]] Domain::Images generate_gcode_thumbnails(
        const ThumbnailRendererParams& params,
        const Domain::Project& project,
        Domain::SelectionId bed_instance_id,
        Scene::CameraProjectionType camera_type
    );
    /**
     * @brief Draws what a 3D view shows into an opaque image with the camera and the aspect ratio
     * of the view. The image has a camera of its own, so the camera of the view does not change.
     * Call it while the GL context of the window is current, as it is right after a frame.
     *
     * @param render_customizer The customizer that the view draws its scene with.
     * @param longer_edge The length of the longer edge of the image in pixels.
     * @return The image, or a message that tells why the view can not be drawn.
     */
    [[nodiscard]] tl::expected<Domain::Image, std::string> generate_view_image(
        const Scene::Scene& scene,
        Scene::ISceneRenderCustomizer& render_customizer,
        int longer_edge
    );

private:
    Render::Device& m_device;
};

} // namespace Slic3r::App::Plater
