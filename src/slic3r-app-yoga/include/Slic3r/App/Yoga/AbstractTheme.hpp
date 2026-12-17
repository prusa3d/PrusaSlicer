#pragma once

#include "Slic3r/App/Yoga/ThemeTypes.hpp"

struct ImColor;

namespace Slic3r::Domain {
class ColorRGBA;
}

namespace Slic3r::App::Platform {

class AbstractTheme
{
public:
    virtual ~AbstractTheme() = default;

    virtual const Domain::ColorRGBA&
    color(Color color_id, ColorGroup group_id = ColorGroup::Default) const = 0;

    virtual const ImColor&
    color_imgui(Color color_id, ColorGroup group_id = ColorGroup::Default) const = 0;

    virtual float transparent_window_alpha() const = 0;
};

} // namespace Slic3r::App::Platform
