#include "Slic3r/App/Mcp/ViewToolGroup.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <string_view>
#include <utility>

#include <fmt/format.h>

#include "Slic3r/App/Platform/AnimationManager.hpp"
#include "Slic3r/App/Scene/Camera.hpp"
#include "Slic3r/App/Scene/CameraHelper.hpp"
#include "Slic3r/App/Scene/CameraTrackballController.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ImageUtils.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "ToolJsonUtils.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;
using Render::ModuleType;

namespace {

constexpr const char* view_plater  = "plater";
constexpr const char* view_preview = "preview";

constexpr const char* zoom_to_bed       = "bed";
constexpr const char* zoom_to_objects   = "objects";
constexpr const char* zoom_to_selection = "selection";

constexpr int smallest_image_edge = 256;
constexpr int largest_image_edge  = 2048;
constexpr int default_image_edge  = 1024;

constexpr double degrees_per_radian = 180. / std::numbers::pi;

// A switch of the view needs two frames. A call may draw no frame while the GPU is still busy
// with the previous one, so more calls are allowed.
constexpr int max_render_frame_calls = 10;

/**
 * @brief A view direction that has a name in the menu of the application.
 */
struct NamedDirection
{
    std::string_view name;
    /// The azimuth of the camera trackball in radians.
    double azimuth;
    /// The zenith angle of the camera trackball in radians.
    double zenith;
};

constexpr std::array<NamedDirection, 7> named_directions{{
    {"default", Scene::DEFAULT_AZIMUTH, Scene::DEFAULT_ZENITH},
    {"top", std::numbers::pi / 2., std::numbers::pi},
    {"bottom", std::numbers::pi / 2., 0.},
    {"front", std::numbers::pi / 2., std::numbers::pi / 2.},
    {"rear", -std::numbers::pi / 2., std::numbers::pi / 2.},
    {"left", 0., std::numbers::pi / 2.},
    {"right", std::numbers::pi, std::numbers::pi / 2.},
}};

const char* view_name_of(const ModuleType view_type)
{
    return view_type == ModuleType::Preview ? view_preview : view_plater;
}

std::string make_no_frame_message(const ModuleType view_type)
{
    return fmt::
        format("The window of the application drew no frame of the {}.", view_name_of(view_type));
}

/**
 * @brief Rounds an angle to three decimals, so that the client does not see the rounding errors.
 */
double round_angle(const double angle_deg)
{
    return std::round(angle_deg * 1000.) / 1000.;
}

/**
 * @brief Tells a client where the camera of a view is and how it looks.
 */
nlohmann::json camera_to_json(const ModuleType view_type, const Scene::ViewCamera& view_camera)
{
    const bool is_perspective =
        view_camera.camera.cam_projection().type() == Scene::CameraProjectionType::Perspective;

    nlohmann::json camera = nlohmann::json::object();
    camera["view"]        = view_name_of(view_type);
    camera["azimuth_deg"] = round_angle(view_camera.trackball.azimuth() * degrees_per_radian);
    // The trackball measures its zenith angle from the direction straight up.
    camera["elevation_deg"] =
        round_angle(view_camera.trackball.zenith() * degrees_per_radian - 90.);
    camera["target"]     = vector_to_json(view_camera.trackball.target());
    camera["zoom"]       = view_camera.camera.zoom();
    camera["projection"] = is_perspective ? "perspective" : "orthographic";
    return camera;
}

/**
 * @brief Finds the box in world coordinates that the camera should show after zoom_to.
 *
 * @return The box or a message for the client.
 */
tl::expected<Domain::BoundingBox3d, std::string>
find_zoom_box(Biz::ProjectInteractor& project_interactor, const std::string& zoom_to)
{
    const Biz::Scene::SceneInteractor& scene_interactor = project_interactor.scene_interactor();
    const Domain::Project& project                      = project_interactor.selected_project();

    if (zoom_to == zoom_to_selection) {
        Domain::BoundingBox3d selection_box;
        for (const Domain::ElementRef& element : scene_interactor.object_selection().elements) {
            const Domain::ModelObject* object = project.find_object_by_id(element.object_id);
            const Domain::ModelInstance* instance =
                project.find_instance_by_id(element.object_id, element.instance_id);
            if (object != nullptr && instance != nullptr) {
                selection_box = Biz::Algorithms::BoundingBox::merge(
                    selection_box,
                    Biz::Algorithms::ModelObject::instance_bounding_box(*object, *instance)
                );
            }
        }

        if (!selection_box.defined) {
            return tl::unexpected(std::string("No object is selected."));
        }

        return selection_box;
    }

    if (scene_interactor.bed_selection().empty()) {
        return tl::unexpected(std::string("No bed is selected."));
    }

    const Domain::BedRef bed_ref = scene_interactor.bed_selection().last_selected_bed();
    if (zoom_to == zoom_to_objects) {
        Domain::BoundingBox3d objects_box;
        for (const Domain::ModelObject* object : project.model().objects) {
            for (const Domain::ModelInstance* instance : object->instances) {
                if (instance->get_last_bed() == bed_ref) {
                    objects_box = Biz::Algorithms::BoundingBox::merge(
                        objects_box,
                        Biz::Algorithms::ModelObject::instance_bounding_box(*object, *instance)
                    );
                }
            }
        }

        if (!objects_box.defined) {
            return tl::unexpected(std::string("The selected bed has no objects."));
        }

        return objects_box;
    }

    const Domain::ConfigContainer* config_container =
        project.find_config_container(bed_ref.config_container_id);
    const Domain::BedInstance* bed_instance = project.find_bed_instance_by_id(bed_ref.instance_id);
    if (config_container == nullptr || bed_instance == nullptr) {
        return tl::unexpected(std::string("The selected bed was not found."));
    }

    const Domain::BoundingBox2d& bed_contour = config_container->bed().contour_aabb();
    const Domain::Vec3d bed_offset           = bed_instance->transformation.get_offset();
    return Domain::BoundingBox3d{
        Domain::Vec3d(bed_contour.min.x(), bed_contour.min.y(), 0.) + bed_offset,
        Domain::Vec3d(bed_contour.max.x(), bed_contour.max.y(), 0.) + bed_offset,
        true
    };
}

/**
 * @brief Makes the result of capture_view from the image that the view drew.
 */
CallToolResult make_captured_view_result(
    const ModuleType view_type,
    const tl::expected<Domain::Image, std::string>& image
)
{
    if (!image.has_value()) {
        return CallToolResult::error(image.error());
    }

    const std::optional<std::vector<uint8_t>> png_bytes =
        Biz::Algorithms::ImageUtils::encode_png(*image);
    if (!png_bytes.has_value()) {
        return CallToolResult::error("The image of the view could not be encoded.");
    }

    nlohmann::json captured_view = nlohmann::json::object();
    captured_view["view"]        = view_name_of(view_type);
    captured_view["width"]       = image->width();
    captured_view["height"]      = image->height();
    CallToolResult result        = CallToolResult::success(captured_view);
    result.content.push_back(
        Biz::Mcp::ImageContent{
            .bytes     = std::string(png_bytes->begin(), png_bytes->end()),
            .mime_type = "image/png",
        }
    );
    return result;
}

} // namespace

ViewToolGroup::ViewToolGroup(const ViewToolDependencies& dependencies) :
    m_project_interactor(dependencies.project_interactor),
    m_navigator(dependencies.navigator),
    m_shown_view_type(dependencies.shown_view_type),
    m_plater_view_control(dependencies.plater_view_control),
    m_preview_view_control(dependencies.preview_view_control),
    m_render_frame(dependencies.render_frame)
{}

void ViewToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "switch_view",
            .title = "Switch view",
            .description =
                "Shows the plater or the preview in the window of the application, as the "
                "user does with the tabs. The plater shows the objects on the beds. The "
                "preview shows the toolpaths of the selected bed after it was sliced, or the "
                "sliced objects with their supports for an SLA printer, and "
                "before that only the objects. The call ends when the view is drawn and fails at "
                "once when the window of the application draws no frame. With the automatic "
                "slicing of the preview switched on, a switch to the preview starts the slicing "
                "of a bed that is not sliced.",
            .parameters  = {ToolParameter{
                 .name         = "view",
                 .description  = "The view to show.",
                 .value_schema = Biz::Mcp::enumeration_value({view_plater, view_preview}),
                 .required     = true,
            }},
            .annotations = {.idempotent_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return switch_view(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "get_camera",
            .title = "Get camera",
            .description =
                "Tells which view the window shows and where its camera is. The camera looks "
                "at the point target. The angle azimuth_deg is the horizontal direction in "
                "which the camera looks, 0 along the axis X and 90 along the axis Y, which is "
                "the view from the front. The angle elevation_deg tells how high above the "
                "horizon the camera is, 90 looks straight down. The projection is a setting "
                "of the application and the tools do not change it.",
            .annotations = {.read_only_hint = true},
            .handler     = [this](const nlohmann::json&) { return get_camera(); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "set_camera",
            .title = "Set camera",
            .description =
                "Moves the camera of the view that the window shows. The user sees the "
                "change. A direction or the angles turn the camera around its target, see "
                "get_camera for the angles. zoom_to aims the camera at the selected bed, at "
                "the objects on it or at the selected objects and zooms so that they fill the "
                "view. Returns the new state of the camera. The plater and the preview have "
                "their own cameras, and a switch of the view carries the camera over.",
            .parameters =
                {ToolParameter{
                     .name        = "direction",
                     .description = "A view direction with a name. It can not be given "
                                    "together with the angles.",
                     .value_schema =
                         Biz::Mcp::enumeration_value(collect_item_names(named_directions)),
                 },
                 ToolParameter{
                     .name         = "azimuth_deg",
                     .description  = "The horizontal direction in which the camera looks, in "
                                     "degrees.",
                     .value_schema = Biz::Mcp::number_value(-360., 360.),
                 },
                 ToolParameter{
                     .name         = "elevation_deg",
                     .description  = "The height of the camera above the horizon in degrees. "
                                     "90 looks straight down and -90 straight up.",
                     .value_schema = Biz::Mcp::number_value(-90., 90.),
                 },
                 ToolParameter{
                     .name         = "target",
                     .description  = "The point in the world that the camera looks at, in "
                                     "millimeters.",
                     .value_schema = Biz::Mcp::array_value(Biz::Mcp::number_value(), 3, 3),
                 },
                 ToolParameter{
                     .name         = "zoom_to",
                     .description  = "What the camera should show whole. It can not be given "
                                     "together with target.",
                     .value_schema = Biz::Mcp::
                         enumeration_value({zoom_to_bed, zoom_to_objects, zoom_to_selection}),
                 },
                 ToolParameter{
                     .name         = "zoom_factor",
                     .description  = "Multiplies the zoom. A value above 1 zooms in. It is "
                                     "applied after zoom_to.",
                     .value_schema = Biz::Mcp::number_value(0.01, 100.),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return set_camera(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "capture_view",
            .title = "Capture view",
            .description =
                "Returns an image of the 3D scene that the window shows, with the camera of "
                "the user. The image has the aspect ratio of the window and does not show the "
                "side panels and toolbars. Call switch_view first to choose between the "
                "plater and the preview, and set_camera to choose what is seen. An open dialog "
                "of the application is not part of the image. The call fails at once when the "
                "window of the application draws no frame.",
            .parameters  = {ToolParameter{
                 .name          = "max_edge",
                 .description   = "The length of the longer edge of the image in pixels.",
                 .value_schema  = Biz::Mcp::integer_value(smallest_image_edge, largest_image_edge),
                 .default_value = default_image_edge,
            }},
            .annotations = {.read_only_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return capture_view(arguments); },
        }
    );
}

CallToolResult ViewToolGroup::switch_view(const nlohmann::json& arguments)
{
    const bool shows_preview   = arguments.at("view").get_ref<const std::string&>() == view_preview;
    const ModuleType view_type = shows_preview ? ModuleType::Preview : ModuleType::Plater;

    if (!m_navigator.has_modules()) {
        return CallToolResult::error("The views of the application are not ready yet.");
    }

    // The preview takes the bed to show from the selection and can not live without it.
    if (shows_preview && m_project_interactor.scene_interactor().bed_selection().empty()) {
        return CallToolResult::error("No bed is selected, so the preview has nothing to show.");
    }

    const bool was_view_shown = m_shown_view_type() == view_type;
    nlohmann::json shown_view = nlohmann::json::object();
    shown_view["view"]        = view_name_of(view_type);
    shown_view["changed"]     = !was_view_shown;
    // A navigation made before this call may still wait for its frame, so it is replaced.
    m_navigator.ensure_module_type(view_type);
    if (was_view_shown) {
        return CallToolResult::success(shown_view);
    }

    if (render_frames_until_view_drawn() != view_type) {
        return CallToolResult::error(make_no_frame_message(view_type));
    }

    return CallToolResult::success(shown_view);
}

CallToolResult ViewToolGroup::get_camera() const
{
    const tl::expected<Scene::ViewCamera, std::string> view_camera = find_shown_view_camera();
    if (!view_camera.has_value()) {
        return CallToolResult::error(view_camera.error());
    }

    return CallToolResult::success(camera_to_json(m_shown_view_type(), *view_camera));
}

CallToolResult ViewToolGroup::set_camera(const nlohmann::json& arguments)
{
    const tl::expected<Scene::ViewCamera, std::string> view_camera = find_shown_view_camera();
    if (!view_camera.has_value()) {
        return CallToolResult::error(view_camera.error());
    }

    const bool has_direction = arguments.contains("direction");
    const bool has_angle = arguments.contains("azimuth_deg") || arguments.contains("elevation_deg");
    const bool has_target      = arguments.contains("target");
    const bool has_zoom_to     = arguments.contains("zoom_to");
    const bool has_zoom_factor = arguments.contains("zoom_factor");
    if (!has_direction && !has_angle && !has_target && !has_zoom_to && !has_zoom_factor) {
        return CallToolResult::error(
            "Give at least one of direction, azimuth_deg, elevation_deg, target, zoom_to and "
            "zoom_factor."
        );
    }

    if (has_direction && has_angle) {
        return CallToolResult::error(
            "The argument direction sets both angles, so azimuth_deg and elevation_deg can not "
            "be given with it."
        );
    }

    if (has_target && has_zoom_to) {
        return CallToolResult::error(
            "The argument zoom_to aims the camera by itself, so target can not be given with it."
        );
    }

    // The box is found before the camera moves, so that a refused call changes nothing.
    std::optional<Domain::BoundingBox3d> zoom_box;
    if (has_zoom_to) {
        tl::expected<Domain::BoundingBox3d, std::string> found_zoom_box = find_zoom_box(
            m_project_interactor,
            arguments.at("zoom_to").get_ref<const std::string&>()
        );
        if (!found_zoom_box.has_value()) {
            return CallToolResult::error(found_zoom_box.error());
        }

        zoom_box = *found_zoom_box;
    }

    // A running animation, such as the one that centers the camera on a loaded project, would
    // move the camera again in the next frames.
    view_camera->animation_manager.terminate_all();
    Scene::CameraTrackballController& trackball = view_camera->trackball;
    if (has_direction || has_angle) {
        double azimuth = trackball.azimuth();
        double zenith  = trackball.zenith();
        if (has_direction) {
            const std::string& direction_name =
                arguments.at("direction").get_ref<const std::string&>();
            const std::array<NamedDirection, 7>::const_iterator direction =
                std::ranges::find(named_directions, direction_name, &NamedDirection::name);
            azimuth = direction->azimuth;
            zenith  = direction->zenith;
        }

        if (arguments.contains("azimuth_deg")) {
            azimuth = arguments.at("azimuth_deg").get<double>() / degrees_per_radian;
        }

        if (arguments.contains("elevation_deg")) {
            zenith = (arguments.at("elevation_deg").get<double>() + 90.) / degrees_per_radian;
        }

        trackball.set_azimuth_and_zenith(azimuth, zenith);
    }

    if (has_target) {
        trackball.set_target(vector_from_json(arguments.at("target")));
        trackball.synchronize_pivot_with_target();
    }

    if (zoom_box.has_value()) {
        trackball.set_target(Biz::Algorithms::BoundingBox::center(*zoom_box));
        trackball.synchronize_pivot_with_target();
        Scene::zoom_to_box(view_camera->camera, Eigen::AlignedBox3d(zoom_box->min, zoom_box->max));
    }

    if (has_zoom_factor) {
        trackball.set_zoom(view_camera->camera.zoom() * arguments.at("zoom_factor").get<double>());
    }

    return CallToolResult::success(camera_to_json(m_shown_view_type(), *view_camera));
}

CallToolResult ViewToolGroup::capture_view(const nlohmann::json& arguments)
{
    const tl::expected<ModuleType, std::string> shown_view_type = find_shown_view();
    if (!shown_view_type.has_value()) {
        return CallToolResult::error(shown_view_type.error());
    }

    // The frame brings what the view draws up to date with the changes made before this call.
    const std::optional<ModuleType> drawn_view_type = render_frames_until_view_drawn();
    if (!drawn_view_type.has_value()) {
        return CallToolResult::error(make_no_frame_message(*shown_view_type));
    }

    return make_captured_view_result(
        *drawn_view_type,
        view_control_of(*drawn_view_type).render_view_image(arguments.at("max_edge").get<int>())
    );
}

tl::expected<ModuleType, std::string> ViewToolGroup::find_shown_view() const
{
    const ModuleType shown_view_type = m_shown_view_type();
    if (shown_view_type == ModuleType::Undef) {
        return tl::unexpected(
            std::string("The window of the application did not draw a view yet.")
        );
    }

    return shown_view_type;
}

tl::expected<Scene::ViewCamera, std::string> ViewToolGroup::find_shown_view_camera() const
{
    const tl::expected<ModuleType, std::string> view_type = find_shown_view();
    if (!view_type.has_value()) {
        return tl::unexpected(view_type.error());
    }

    const std::optional<Scene::ViewCamera> view_camera = view_control_of(*view_type).view_camera();
    if (!view_camera.has_value()) {
        return tl::unexpected(std::string("The shown view has no camera yet."));
    }

    return *view_camera;
}

Scene::IViewControl& ViewToolGroup::view_control_of(const ModuleType view_type) const
{
    return view_type == ModuleType::Preview ? m_preview_view_control : m_plater_view_control;
}

std::optional<ModuleType> ViewToolGroup::render_frames_until_view_drawn()
{
    for (int call_count = 0; call_count < max_render_frame_calls; ++call_count) {
        const ModuleType view_type_before = m_shown_view_type();
        const bool is_frame_drawn         = m_render_frame();
        // A navigation changes the shown view at the end of a frame that still drew the view
        // that the window leaves.
        if (is_frame_drawn
            && view_type_before != ModuleType::Undef
            && m_shown_view_type() == view_type_before)
        {
            return view_type_before;
        }
    }

    return std::nullopt;
}

} // namespace Slic3r::App::Mcp
