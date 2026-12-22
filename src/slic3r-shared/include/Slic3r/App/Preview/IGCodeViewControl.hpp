#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "Slic3r/App/libvgcode/Types.hpp"
#include "Slic3r/Biz/libpgcode/Types.hpp"
#include "Slic3r/Domain/GCodeExtrusionRole.hpp"

namespace Slic3r::App::Preview {

/**
 * @brief Tells whether the G-code view of the preview can be read and changed now.
 */
enum class GCodeViewStatus
{
    /// The view can be read and changed.
    Ready,
    /// The preview was not shown yet, so it has no viewer.
    NotInitialized,
    /// The selected bed belongs to a printer whose preview has no toolpaths.
    NotFdm,
    /// The viewer has no toolpaths of the selected bed.
    Empty,
    /// The toolpaths are older than the project. The legend and the toolbar are hidden.
    Outdated,
};

/**
 * @brief The layers of the loaded G-code and the part of them that the view shows.
 */
struct GCodeViewLayers
{
    /// The height of every layer above the bed in millimeters. The index is the layer.
    std::vector<float> layer_zs;
    std::size_t first_shown_layer{0};
    std::size_t last_shown_layer{0};
    /// The lock of the layer slider that keeps both ends on one layer.
    bool is_one_layer_mode{false};
};

/**
 * @brief The moves that the horizontal slider walks through and the part that the view shows. A
 * step is a position of the slider and stands for one line of the G-code that moves the tool. The
 * move indices point into the moves of the slicing result.
 */
struct GCodeViewMoves
{
    std::size_t step_count{0};
    std::size_t first_shown_step{0};
    std::size_t last_shown_step{0};
    std::size_t first_reachable_move{0};
    std::size_t last_reachable_move{0};
    /// The move under the tool marker.
    std::size_t last_shown_move{0};
    /// The slider covers only the top shown layer and has one thumb.
    bool covers_only_top_layer{false};
};

/**
 * @brief Everything that the G-code view of the preview shows for the selected bed.
 */
struct GCodeViewState
{
    /// The other members are filled only with the status Ready.
    GCodeViewStatus status{GCodeViewStatus::NotInitialized};
    libvgcode::ViewType view_type{libvgcode::ViewType::FeatureType};
    std::vector<libvgcode::ViewType> available_view_types;
    GCodeViewLayers layers;
    GCodeViewMoves moves;
    std::vector<Biz::libpgcode::OptionType> available_options;
    std::vector<Biz::libpgcode::OptionType> shown_options;
    std::vector<Domain::GCodeExtrusionRole> available_roles;
    std::vector<Domain::GCodeExtrusionRole> shown_roles;
    bool are_shells_shown{false};
};

/**
 * @brief Reads and changes what the G-code view of the preview shows for the selected bed, as the
 * user does with the sliders, the legend and the toolbar, and the widgets follow every change. It
 * runs on the main thread. A function that changes the view returns false and changes nothing when
 * the status is not Ready or when a value is outside of what gcode_view_state tells.
 */
class IGCodeViewControl
{
public:
    virtual ~IGCodeViewControl() = default;

    /**
     * @brief Returns what the view shows now.
     */
    virtual GCodeViewState gcode_view_state() const = 0;

    /**
     * @brief Shows the layers between two layers, both included. The shown moves go back to all
     * moves of the shown layers, and the one layer mode of the layer slider ends when the layers
     * differ.
     */
    [[nodiscard]] virtual bool
    show_gcode_layers(std::size_t first_layer, std::size_t last_layer) = 0;

    /**
     * @brief Shows the moves between two steps of the horizontal slider, both included. The first
     * step must be 0 while the slider covers only the top layer.
     */
    [[nodiscard]] virtual bool
    show_gcode_move_steps(std::size_t first_step, std::size_t last_step) = 0;

    /**
     * @brief Finds the last step that is at or before a line of the G-code.
     *
     * @param gcode_line The number of the line, the first line is 1.
     * @return Nothing when the line is before the first step or the view is not ready.
     */
    virtual std::optional<std::size_t> find_gcode_move_step(std::uint32_t gcode_line) const = 0;

    /**
     * @brief Colors the toolpaths by another property. The view keeps the type for the bed when it
     * is sliced again, as after a choice of the user in the legend.
     */
    [[nodiscard]] virtual bool set_gcode_view_type(libvgcode::ViewType view_type) = 0;

    /**
     * @brief Shows or hides an option of the toolbar, for example the travels. Unlike a click on
     * the button of the toolbar it does not save the choice in the settings of the application.
     */
    [[nodiscard]] virtual bool
    set_gcode_option_shown(Biz::libpgcode::OptionType option, bool is_shown) = 0;

    /**
     * @brief Shows or hides the extrusions of a role.
     */
    [[nodiscard]] virtual bool
    set_gcode_role_shown(Domain::GCodeExtrusionRole role, bool is_shown) = 0;

    /**
     * @brief Shows or hides the transparent shells of the objects.
     */
    [[nodiscard]] virtual bool set_shells_shown(bool are_shown) = 0;
};

} // namespace Slic3r::App::Preview
