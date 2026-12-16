#pragma once

#include "Slic3r/App/Yoga/RectangleButton.hpp"

#include <vector>

namespace Slic3r::App::Yoga {

class ContextPopup;
class ColorPicker;

class ColorPickerButton : public RectangleButton
{
public:
    struct Callbacks
    {
        std::function<void(const ImColor& color)> color_edited{nullptr};
    };

    ColorPickerButton(const std::string& name = {});

    Callbacks& callbacks();

    const ImColor& color() const;
    void set_color(const ImColor& color);

    ImGuiColorEditFlags flags() const;
    void set_flags(ImGuiColorEditFlags flags);

    bool delayed_update() const;
    void set_delayed_update(bool delayed);

    /// Layers to show instead of the one color, while the option for it is on. Empty for one color.
    void set_stripes(std::vector<ImColor> stripes);

    void render(const Vec2f& pos, const Vec2f& size) override;

protected:
    void on_color_edited(const ImColor& color);

    void hovered_updated_internal() override;

private:
    Callbacks m_callbacks;
    ImColor m_color             = IM_COL32_BLACK;
    ContextPopup* m_popup       = nullptr;
    ColorPicker* m_color_picker = nullptr;
    bool m_delayed_update       = false;
    std::vector<ImColor> m_stripes;
};

} // namespace Slic3r::App::Yoga
