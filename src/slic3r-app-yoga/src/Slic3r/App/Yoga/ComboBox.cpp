#include "Slic3r/App/Yoga/ComboBox.hpp"

#include "Slic3r/App/Yoga/ContextPopup.hpp"
#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/ImGuiUtils.hpp"
#include "Slic3r/App/Yoga/InputText.hpp"
#include "Slic3r/App/Yoga/RectangleButton.hpp"
#include "Slic3r/App/Yoga/ScrollArea.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/Tooltip.hpp"
#include "Slic3r/App/Yoga/Validator.hpp"

#include <imgui_internal.h>

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Slic3r::App::Yoga {

static ItemPtr make_text_item(const std::string& text)
{
    auto item = std::make_unique<Text>(text);
    item->set_wrap_mode(Text::WrapMode::WrapElide);
    item->set_flex_grow(1);
    return item;
}

ComboBox::ComboBox(const std::string& name)
{
    m_label_color = m_theme->color_imgui(Platform::Color::Text);
    set_object_name(name.empty() ? "ComboBox" : name);
    set_min_width(50);

    m_main = emplace_back<RectangleButton>();
    m_main->set_object_name("ComboBoxMain");
    m_main->set_flex_grow(1);
    m_main->set_allow_overlap(true);
    m_main->set_content_padding(0.f);
    m_main->set_content_gap(0);
    m_main->set_content_justify_content(YGJustifyFlexStart);
    m_main->set_content_align_items(YGAlignCenter);
    m_main->set_background_color_checked(
        m_theme->color_imgui(Platform::Color::Button, Platform::ColorGroup::Hovered)
    );
    m_main->callbacks().action = [this]() { open_list(); };

    m_main_content = m_main->emplace_back<Item>();
    m_main_content->set_flex_grow(1);
    m_main_content->set_align_items(YGAlignCenter);

    m_label = m_main_content->emplace_back<Text>(std::string{});
    m_label->set_wrap_mode(Text::WrapMode::WrapElide);
    m_label->set_flex_grow(1);

    m_input = m_main->emplace_back<InputText>("ComboBoxInput");
    m_input->set_flags(ImGuiInputTextFlags_AutoSelectAll);
    m_input->set_flex_grow(1);
    m_input->set_self_align(YGAlignStretch);
    m_input->set_visible(false);
    m_input->callbacks().focus_gained = [this]()
    {
        if (m_validator) {
            m_input->set_text(m_validator->string_without_unit());
            if (ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetItemID())) {
                state->ReloadUserBufAndSelectAll();
            }
        }
    };
    m_input->callbacks().text_edited = [this]()
    {
        if (m_input->text() == m_current_label) {
            return;
        }
        m_edited = true;
        if (m_validator) {
            m_input->set_text(m_validator->process(m_input->text()));
        }
        if (m_callbacks.text_edited) {
            m_callbacks.text_edited();
        }
    };
    m_input->callbacks().focus_lost = [this]()
    {
        if (!std::exchange(m_edited, false)) {
            m_input->set_text(m_current_label);
        }
    };

    m_caret = m_main->emplace_back<Icon>(Render::Icon::CaretDown);
    m_caret->set_width(16_fpx);
    m_caret->set_height(16_fpx);
    m_caret->set_flex_shrink(0);
    m_caret->set_margin(Margins{4_fpx, 0});
    m_caret->set_tint(m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled));

    m_popup = emplace_back<ContextPopup>("ComboBoxPopup");
    m_popup->content_item()->set_orientation(Orientation::Vertical);
    m_popup->set_padding({2_fpx, 2_fpx});
    m_popup->set_offset(2);
    m_popup->set_position(Position::Bottom);
    m_popup->set_align_start(true);
    m_popup->callbacks().opened = [this]()
    {
        m_list_open = true;
        m_main->set_checked(true);
    };
    m_popup->callbacks().closed = [this]()
    {
        m_list_open = false;
        m_main->set_checked(false);
        clear_list();
    };

    m_list = m_popup->emplace_back<ScrollArea>("ComboBoxList");
    m_list->set_orientation(Orientation::Vertical);
    m_list->set_child_flags(ImGuiChildFlags_NavFlattened);

    m_tooltip = emplace_back<Tooltip>(this, std::string{}, std::string{});
}

ComboBox::ComboBox(std::initializer_list<std::string> items, const std::string& name) :
    ComboBox(name)
{
    m_items = items;
    set_current_index(0);
}

ComboBox::~ComboBox() {}

void ComboBox::style_node()
{
    const ImGuiStyle& style = GImGui->Style;
    m_main->set_min_height(ImGui::GetTextLineHeight() + style.FramePadding.y * 2.f);
    m_main_content->set_padding(Paddings{style.FramePadding.x, 0, 0, 0});

    if (m_list_open) {
        if (m_list_dirty) {
            rebuild_list();
        }
        place_list();
    }

    Item::style_node();
}

void ComboBox::render(const Vec2f& pos, const Vec2f& size)
{
    render_item_begin(pos, size);

    const bool wheel_on = wheel_changes_value() && m_wheel_enabled && enabled() && !m_items.empty();
    const ImGuiID wheel_id = ImGui::GetID(("###" + object_name()).c_str());
    const int step         = wheel_step(wheel_id, to_im(pos), to_im(pos + size), wheel_on);
    if (step != 0) {
        const int index = wheel_index(step);
        if (index >= 0 && (index != m_current_index || overridden())) {
            set_current_index(index);
            set_style_dirty();
            if (m_callbacks.selection_changed) {
                m_callbacks.selection_changed(index);
            }
        }
    }

    render_item_end(pos, size);

    set_hovered(enabled() && (m_main->hovered() || (m_editable && m_input->hovered())));
}

Tooltip& ComboBox::tooltip()
{
    return *m_tooltip;
}

ComboBox::Callbacks& ComboBox::callbacks()
{
    return m_callbacks;
}

const std::vector<std::string>& ComboBox::items() const
{
    return m_items;
}

void ComboBox::set_items(const std::vector<std::string>& items)
{
    if (m_items != items) {
        m_items = items;
        m_item_numbers.clear();
        set_current_index(0);
        items_changed();
    }
}

void ComboBox::items_changed()
{
    m_list_dirty = true;
    update_main_item();
    set_style_dirty();
}

void ComboBox::set_item_factory(ItemFactory item_factory)
{
    m_item_factory = std::move(item_factory);
    items_changed();
}

void ComboBox::set_override_item(ItemPtr item)
{
    if (m_override_item) {
        m_main_content->remove(m_override_item);
    }
    m_override_item = item.get();
    if (item) {
        m_main_content->append(std::move(item));
    }
    update_main_item();
    update_checked_item();
}

Item* ComboBox::item_at(int index) const
{
    return index >= 0 && index < static_cast<int>(m_list_items.size()) ?
        m_list_items[index] :
        nullptr;
}

bool ComboBox::list_open() const
{
    return m_list_open;
}

int ComboBox::max_list_items() const
{
    return m_max_list_items;
}

void ComboBox::set_max_list_items(int max_list_items)
{
    m_max_list_items = max_list_items;
    set_style_dirty();
}

void ComboBox::visible_updated_internal()
{
    if (!is_visible()) {
        m_tooltip->close();
    }
}

Render::ImguiFontType ComboBox::label_font_type() const
{
    return m_label_font_type;
}

void ComboBox::set_label_font_type(Render::ImguiFontType label_font_type)
{
    m_label_font_type = label_font_type;
    update_main_item();
}

const ImColor& ComboBox::label_color() const
{
    return m_label_color;
}

void ComboBox::set_label_color(const ImColor& label_color)
{
    m_label_color = label_color;
    update_main_item();
}

const std::string& ComboBox::override_label() const
{
    return m_override_label;
}

void ComboBox::set_override_label(const std::string& override_label)
{
    m_override_label = override_label;
    update_main_item();
    update_checked_item();
}

Validator* ComboBox::validator() const
{
    return m_validator.get();
}

void ComboBox::set_validator(std::unique_ptr<Validator> validator)
{
    m_validator = std::move(validator);
}

void ComboBox::set_default(int default_index)
{
    m_default_index = default_index;
    update_revert_button();
}

bool ComboBox::is_changed_value() const
{
    return m_current_index != m_default_index;
}

void ComboBox::reset()
{
    set_current_index(m_default_index);
    if (m_callbacks.selection_changed) {
        m_callbacks.selection_changed(m_default_index);
    }
}

bool ComboBox::editable() const
{
    return m_editable;
}

void ComboBox::set_editable(bool editable)
{
    m_editable = editable;
    m_main_content->set_visible(!editable);
    m_input->set_visible(editable);
}

std::string ComboBox::current_label() const
{
    return m_editable ? m_input->text() : m_current_label;
}

void ComboBox::set_item_numbers(std::vector<double> numbers)
{
    ASSERT(numbers.empty() || numbers.size() == m_items.size());
    m_item_numbers = std::move(numbers);
    if (m_current_index >= 0) {
        m_current_number = item_number(m_current_index);
    }
}

bool ComboBox::wheel_enabled() const
{
    return m_wheel_enabled;
}

void ComboBox::set_wheel_enabled(bool wheel_enabled)
{
    m_wheel_enabled = wheel_enabled;
}

std::optional<double> ComboBox::item_number(int index) const
{
    return index >= 0 && index < static_cast<int>(m_item_numbers.size()) ?
        std::optional(m_item_numbers[index]) :
        std::nullopt;
}

void ComboBox::set_current_label(const std::string& current_label, std::optional<double> number)
{
    ASSERT(m_editable);

    const auto index_of = [](const auto& range, const auto& item)
    {
        const auto it = std::ranges::find(range, item);
        return it == range.end() ? -1 : static_cast<int>(it - range.begin());
    };
    const int index = number ? index_of(m_item_numbers, *number) : index_of(m_items, current_label);
    if (index >= 0) {
        set_current_index(index);
        return;
    }

    m_current_index  = -1;
    m_current_number = number;
    show_label(m_validator ? m_validator->process(current_label) : current_label);
    update_revert_button();
}

void ComboBox::show_label(const std::string& label)
{
    m_current_label = label;
    m_input->set_text(label);
    update_main_item();
    update_checked_item();
}

int ComboBox::current_index() const
{
    return m_current_index;
}

void ComboBox::set_current_index(int current_index)
{
    m_current_index =
        m_items.empty() ? -1 : std::clamp(current_index, 0, static_cast<int>(m_items.size()) - 1);
    m_current_number = item_number(m_current_index);

    const std::string item = m_items.empty() ? std::string() : m_items.at(m_current_index);
    if (m_validator && m_current_number) {
        m_validator->process(fmt::format("{:.10g}", *m_current_number));
        show_label(item);
    } else {
        show_label(m_validator && !m_items.empty() ? m_validator->process(item) : item);
    }
    update_revert_button();
}

int ComboBox::wheel_index(int step) const
{
    const int last           = static_cast<int>(m_items.size()) - 1;
    const auto skip_disabled = [&](int index)
    {
        while (index >= 0 && index <= last && !item_enabled(index)) {
            index += step;
        }
        return index <= last ? index : -1;
    };
    if (overridden()) {
        return skip_disabled(step > 0 ? 0 : last);
    }
    if (!m_current_number) {
        return m_current_index >= 0 ?
            skip_disabled(std::clamp(m_current_index + step, 0, last)) :
            -1;
    }

    const auto distance = [&](double number)
    {
        const double ahead = (number - *m_current_number) * step;
        return ahead > 0. ? ahead : std::numeric_limits<double>::infinity();
    };
    const auto nearest = std::ranges::min_element(m_item_numbers, {}, distance);
    return nearest != m_item_numbers.end() && std::isfinite(distance(*nearest)) ?
        static_cast<int>(nearest - m_item_numbers.begin()) :
        -1;
}

bool ComboBox::item_enabled(int index) const
{
    return !m_item_factory || m_item_factory(index, false)->enabled();
}

bool ComboBox::overridden() const
{
    return m_override_item || !m_override_label.empty();
}

void ComboBox::select(int index)
{
    m_popup->close();
    set_current_index(index);
    if (m_callbacks.selection_changed) {
        m_callbacks.selection_changed(index);
    }
}

void ComboBox::open_list()
{
    if (m_items.empty()) {
        return;
    }
    rebuild_list();
    m_popup->open();
}

void ComboBox::rebuild_list()
{
    clear_list();

    const float padding = GImGui->Style.FramePadding.x;
    for (int index = 0; index < static_cast<int>(m_items.size()); ++index) {
        RectangleButton* item = m_list->emplace_back<RectangleButton>();
        item->set_object_name("ComboBoxItem");
        item->set_flex_shrink(0);
        item->set_min_height(m_main->height());
        item->set_content_padding(Paddings{padding, 0});
        item->set_content_justify_content(YGJustifyFlexStart);
        item->set_content_align_items(YGAlignCenter);
        item->set_background_color(Platform::Color::ButtonTransparent);
        item->set_background_color_checked(Platform::Color::Button);
        ItemPtr content =
            m_item_factory ? m_item_factory(index, false) : make_text_item(m_items[index]);
        item->set_enabled(content->enabled());
        item->append(std::move(content));
        item->callbacks().action = [this, index]() { select(index); };
        m_list_items.push_back(item);
    }
    update_checked_item();
    m_list_dirty = false;
}

void ComboBox::clear_list()
{
    for (RectangleButton* item : m_list_items) {
        m_list->remove(item);
    }
    m_list_items.clear();
}

void ComboBox::place_list()
{
    m_popup->set_width(width());
    if (m_list_items.empty()) {
        return;
    }

    const auto bottom_of = [&](size_t count)
    {
        const Item* item = m_list_items[count - 1];
        return item->top() + item->height();
    };
    const size_t count = m_list_items.size();
    const float wanted = bottom_of(
        m_max_list_items > 0 ? std::min(count, static_cast<size_t>(m_max_list_items)) : count
    );
    if (!(wanted > 0.f)) {
        return;
    }

    const float frame  = m_popup->offset() + m_popup->padding().result_vertical();
    const float top    = m_main->get_global_pos().y();
    const float below  = m_size_info.viewport_size_y - top - m_main->height() - frame;
    const float above  = top - frame;
    const bool down    = wanted <= below || below >= above;
    const float height = std::min(wanted, down ? below : above);

    m_popup->set_position(down ? Position::Bottom : Position::Top);
    m_list->set_max_height(height);
    m_list->set_padding(
        Paddings{0, 0, height < bottom_of(count) ? GImGui->Style.ScrollbarSize : 0.f, 0}
    );
}

void ComboBox::update_main_item()
{
    if (m_factory_item) {
        m_main_content->remove(m_factory_item);
        m_factory_item = nullptr;
    }
    const bool has_current =
        m_current_index >= 0 && m_current_index < static_cast<int>(m_items.size());
    if (m_item_factory && !overridden() && has_current) {
        ItemPtr item   = m_item_factory(m_current_index, true);
        m_factory_item = item.get();
        m_main_content->append(std::move(item));
    }

    m_label->set_visible(!m_factory_item && !m_override_item);
    m_label->set_text(m_override_label.empty() ? m_current_label : m_override_label);
    m_label->set_font_type(m_label_font_type);
    m_label->set_text_color(m_label_color);
    m_input->set_override_label(m_override_label);
    m_input->set_font_type(m_label_font_type);
}

void ComboBox::update_checked_item()
{
    for (int index = 0; index < static_cast<int>(m_list_items.size()); ++index) {
        m_list_items[index]->set_checked(!overridden() && index == m_current_index);
    }
}

void ComboBox::set_hovered(bool hovered)
{
    if (m_hovered == hovered) {
        return;
    }
    m_hovered = hovered;
    m_caret->set_tint(m_theme->color_imgui(
        Platform::Color::Text,
        hovered ? Platform::ColorGroup::Default : Platform::ColorGroup::Disabled
    ));
    if (!m_tooltip->text().empty()) {
        hovered ? m_tooltip->open() : m_tooltip->close();
    }
}

} // namespace Slic3r::App::Yoga
