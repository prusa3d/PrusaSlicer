#include "Slic3r/App/ColorMix/LayerStripes.hpp"

#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/ColorMix/ColorMixUtils.hpp"
#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/Domain/VirtualExtruder.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace Slic3r::App::ColorMix {

bool layer_stripes_enabled()
{
    return AppServices::instance().app_config().get<bool>("virtual_extruder_layer_stripes");
}

std::vector<ImColor> layer_stripe_colors(
    const Domain::VirtualExtruder& virtual_extruder,
    const std::vector<std::string>& physical_colors
)
{
    std::vector<ImColor> colors;
    if (virtual_extruder.type() == Domain::VirtualExtruder::Type::Gradient) {
        return colors;
    }
    if (virtual_extruder.color.has_value()) {
        // Saving a project stores the computed color too, so it only counts as picked by the user when it differs.
        const auto lower = [](std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
            return text;
        };
        if (lower(*virtual_extruder.color) != lower(effective_color_hex(virtual_extruder, physical_colors))) {
            return colors;
        }
    }

    const std::vector<unsigned int> sequence =
        Biz::Algorithms::VirtualExtruder::build_sequence(virtual_extruder);
    colors.reserve(sequence.size());
    for (const unsigned int slot : sequence) {
        colors.push_back(physical_slot_color(physical_colors, slot));
    }
    return colors;
}

void draw_layer_stripes(
    ImDrawList* draw_list,
    const ImVec2& min,
    const ImVec2& max,
    const std::vector<ImColor>& cycle,
    const float rounding
)
{
    if (draw_list == nullptr || cycle.empty() || max.x <= min.x || max.y <= min.y) {
        return;
    }

    // Whole device pixels, so the stripes keep an even height on scaled screens.
    const float stripe_height = std::max(1.f, Yoga::Object::pixel_round(LAYER_STRIPE_HEIGHT_PX * Yoga::Object::scale_factor()));
    const float radius        = std::min({rounding, (max.x - min.x) / 2.f, (max.y - min.y) / 2.f});

    // How far a stripe has to stay away from the left and right edge when it is dy below the top or above the bottom.
    const auto inset_at = [radius](const float dy)
    {
        if (radius <= 0.f || dy >= radius) {
            return 0.f;
        }
        const float d = radius - dy;
        return radius - std::sqrt(std::max(0.f, radius * radius - d * d));
    };

    size_t index = 0;
    for (float top = min.y; top < max.y; top += stripe_height, ++index) {
        const float bottom = std::min(top + stripe_height, max.y);
        // The edge of the stripe that is nearest to the border decides how far in it starts.
        const float inset = std::max(inset_at(top - min.y), inset_at(max.y - bottom));
        draw_list->AddRectFilled(
            ImVec2(min.x + inset, top),
            ImVec2(max.x - inset, bottom),
            cycle[index % cycle.size()]
        );
    }
}

void StripeSwatch::set_stripes(std::vector<ImColor> stripes)
{
    m_stripes = std::move(stripes);
}

void StripeSwatch::render(const Domain::Vec2f& pos, const Domain::Vec2f& size)
{
    if (m_stripes.empty() || layer_stripes_enabled() == m_show_other_look) {
        Rectangle::render(pos, size);
        return;
    }

    render_item_begin(pos, size);

    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const ImVec2 min(pos.x(), pos.y());
    const ImVec2 max(pos.x() + size.x(), pos.y() + size.y());
    draw_layer_stripes(draw_list, min, max, m_stripes, rounding());
    if (border_width() > 0) {
        draw_list->AddRect(min, max, border_color(), rounding(), flags(), border_width());
    }

    render_item_end(pos, size);
}

} // namespace Slic3r::App::ColorMix
