#include "Slic3r/App/StatusIndicator.hpp"

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

StatusIndicator::StatusIndicator()
{
    set_object_name("StatusIndicator");
    set_position_type(YGPositionTypeAbsolute);
    set_top(0_fpx);
    set_right(0_fpx);
    set_width(8_fpx);
    set_height(8_fpx);
    set_visible(false);
}

void StatusIndicator::render(const Vec2f& pos, const Vec2f& size)
{
    render_item_begin(pos, size);

    const ImVec2 corner = to_im(pos) + ImVec2(size.x(), 0.f);
    ImGui::GetWindowDrawList()->AddTriangleFilled(
        to_im(pos),
        corner,
        corner + ImVec2(0.f, size.y()),
        m_theme->color_imgui(
            m_status == Status::Warning ? Platform::Color::Warning : Platform::Color::Success
        )
    );

    render_item_end(pos, size);
}

void StatusIndicator::set_status(std::optional<Status> status)
{
    m_status = status;
    set_visible(status.has_value());
}

std::optional<StatusIndicator::Status> StatusIndicator::status() const
{
    return m_status;
}

} // namespace Slic3r::App
