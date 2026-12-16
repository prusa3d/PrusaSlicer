#pragma once

#include "Slic3r/App/Yoga/Rectangle.hpp"

#include <imgui.h>

#include <string>
#include <vector>

namespace Slic3r::Domain {
struct VirtualExtruder;
} // namespace Slic3r::Domain

namespace Slic3r::App::ColorMix {

/// Height of one printed layer in the stripes, in logical pixels. The stripes are meant to be seen:
/// squint or step back and the eye mixes them like it mixes the layers of a print.
constexpr float LAYER_STRIPE_HEIGHT_PX = 2.f;

/// Whether swatches of virtual extruders show their layers instead of one mixed color
/// (the "virtual_extruder_layer_stripes" option of the Preferences).
bool layer_stripes_enabled();

/**
 * @brief The colors of the layers of one repetition of the blend, in print order.
 * @return Empty for a color the user chose and for gradients, which are shown as one color.
 */
std::vector<ImColor> layer_stripe_colors(
    const Domain::VirtualExtruder& virtual_extruder,
    const std::vector<std::string>& physical_colors
);

/**
 * @brief Fills the rectangle with horizontal stripes, repeating @p cycle from the top.
 * The corners are rounded by shortening the stripes there.
 */
void draw_layer_stripes(
    ImDrawList* draw_list,
    const ImVec2& min,
    const ImVec2& max,
    const std::vector<ImColor>& cycle,
    float rounding
);

/// A rectangle that shows the layers of a blend when the option is on, and its fill color otherwise.
class StripeSwatch : public Yoga::Rectangle
{
public:
    void set_stripes(std::vector<ImColor> stripes);
    /// Shows the other of the two looks, e.g. while the mouse is over the swatch.
    void set_show_other_look(bool show_other_look) { m_show_other_look = show_other_look; }

    void render(const Domain::Vec2f& pos, const Domain::Vec2f& size) override;

private:
    std::vector<ImColor> m_stripes;
    bool m_show_other_look{false};
};

} // namespace Slic3r::App::ColorMix
