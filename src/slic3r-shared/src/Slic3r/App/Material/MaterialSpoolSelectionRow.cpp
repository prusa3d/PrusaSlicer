#include "Slic3r/App/Material/MaterialSpoolSelectionRow.hpp"

#include "Slic3r/Biz/I18N.hpp"

#include "Slic3r/App/StatusIndicator.hpp"
#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

MaterialSpoolSelectionRow::MaterialSpoolSelectionRow(
    size_t index,
    const Biz::MatDb::MatDbItem& data,
    Biz::MatDb::MatDbInteractor& matdb_interactor,
    const size_t& material_index,
    CheckedFn checked_fn,
    CloseFn close_fn
) :
    Biz::DataObserver<Biz::MatDb::MatDbItem>(index, data),
    RectangleButton(),
    m_matdb_interactor(matdb_interactor),
    m_material_index(material_index),
    m_checked_fn(checked_fn),
    m_close_fn(close_fn)
{
    set_object_name("MaterialSpoolSelectionRow");
    set_content_gap(5_fpx);
    set_content_orientation(Orientation::Vertical);
    set_flex_shrink(0);
    set_content_padding({7_fpx, 4_fpx});
    set_checkable(true);
    set_background_color_border(m_theme->color_imgui(Platform::Color::AccentSecondary));
    set_allow_overlap(true);

    Item* top_row = emplace_back<Item>();
    top_row->set_gap(5_fpx);

    m_spool_name = top_row->emplace_back<Text>(std::string{});
    m_spool_name->set_flex_grow(1);
    m_spool_name->set_align({AlignH::Left, AlignV::Center});
    m_spool_name->set_wrap_mode(Text::WrapMode::WrapElide);

    m_favorite_icon = top_row->emplace_back<Icon>(Render::Icon::StarSolid);
    m_favorite_icon->set_width(16_fpx);
    m_favorite_icon->set_fill_mode(Icon::FillMode::PreservedAspectCentered);

    m_spool_icon = top_row->emplace_back<Icon>(Render::Icon::SpoolBig);
    m_spool_icon->set_width(64_fpx);
    m_spool_icon->set_height(32_fpx);
    m_spool_icon->set_fill_mode(Icon::FillMode::PreservedAspectCentered);

    m_loaded_text = emplace_back<Text>(Biz::_u8L("Loaded in the printer"));
    m_loaded_text->set_wrap_mode(Text::WrapMode::Wrap);
    m_loaded_text->set_text_color(m_theme->color_imgui(Platform::Color::Success));
    m_loaded_text->set_visible(false);

    const ImColor warning_color = m_theme->color_imgui(Platform::Color::Warning);
    m_warning = emplace_back<Item>();
    m_warning->set_gap(5_fpx);
    m_warning->set_align_items(YGAlignCenter);
    m_warning->set_visible(false);

    Icon* warning_icon = m_warning->emplace_back<Icon>(Render::Icon::ExclamationTriangle);
    warning_icon->set_width(16_fpx);
    warning_icon->set_height(16_fpx);
    warning_icon->set_fill_mode(Icon::FillMode::PreservedAspectCentered);
    warning_icon->set_tint(warning_color);

    m_warning_text = m_warning->emplace_back<Text>(std::string{});
    m_warning_text->set_flex_grow(1);
    m_warning_text->set_flex_shrink(1);
    m_warning_text->set_wrap_mode(Text::WrapMode::Wrap);
    m_warning_text->set_text_color(warning_color);

    m_bottom_row = emplace_back<Item>();
    m_bottom_row->set_gap(5_fpx);
    m_bottom_row->set_visible(false);
    m_bottom_row->set_align_items(YGAlignCenter);

    Text* preset = m_bottom_row->emplace_back<Text>("Preset");
    preset->set_font_type(Render::ImguiFontType::Italic);

    m_preset_combobox = m_bottom_row->emplace_back<ComboBox>("MaterialPresetCombobox");
    m_preset_combobox->set_flex_grow(1);
    m_preset_combobox->callbacks().selection_changed = [this](int) { update_warning(); };

    m_confirm_button = m_bottom_row->emplace_back<LayoutButton>(
        std::string{},
        Render::Icon::CaretRight,
        Biz::_u8L("Confirm material")
    );
    m_confirm_button->callbacks().action = [this]
    {
        if (m_state->preset_matches.empty()) {
            m_close_fn();
            return;
        }
        // Keep the dialog open when the switch was cancelled in the unsaved changes dialog,
        // so another spool or preset can be picked.
        if (m_matdb_interactor.select_material_preset(
                m_material_index,
                m_state->material,
                m_state->preset_matches.at(m_preset_combobox->current_index()).preset_id
            ))
        {
            m_close_fn();
        }
    };
    m_confirm_button->set_self_align(YGAlignStretch);
    m_confirm_button->set_checked(true);
    m_confirm_button->set_aspect_ratio(1);

    m_status = emplace_back<StatusIndicator>();

    on_data_update();
}

void MaterialSpoolSelectionRow::update_status_indicator()
{
    m_status->set_status(
        m_state->is_loaded ? std::optional{StatusIndicator::Status::Success} : std::nullopt
    );
    set_draw_flags(
        m_state->is_loaded ?
            ImDrawFlags_RoundCornersAll & ~ImDrawFlags_RoundCornersTopRight :
            ImDrawFlags_RoundCornersAll
    );
    m_loaded_text->set_visible(m_state->is_loaded && checked());
}

void MaterialSpoolSelectionRow::on_data_update()
{
    ImColor color = IM_COL32_WHITE;
    if (m_state->material.primary_color.has_value()) {
        Domain::ColorRGBA rgba = m_state->material.primary_color.value().native;
        color.Value.x          = rgba.r();
        color.Value.y          = rgba.g();
        color.Value.z          = rgba.b();
    } else if (!m_state->material.secondary_colors.empty()) {
        Domain::ColorRGBA rgba = m_state->material.secondary_colors.front().native;
        color.Value.x          = rgba.r();
        color.Value.y          = rgba.g();
        color.Value.z          = rgba.b();
    }

    m_spool_icon->set_tint(color);

    if (m_state->is_selected) {
        const ImColor selected_color =
            m_theme->color_imgui(Platform::Color::Button, Platform::ColorGroup::Active);
        set_background_color(selected_color);
        set_background_color_checked(selected_color);
    } else {
        set_background_color(Platform::Color::Button);
        set_background_color_checked(m_theme->color_imgui(Platform::Color::Button));
    }
    m_spool_name->set_text(m_state->material.brand.name + " " + m_state->material.name);
    m_favorite_icon->set_visible(m_state->is_favorite);

    std::vector<std::string> presets;
    std::ranges::transform(
        m_state->preset_matches,
        std::back_inserter(presets),
        [](const Biz::MatDb::PresetMatch& preset) { return preset.preset_name; }
    );
    m_preset_combobox->set_items(presets);
    m_preset_combobox->set_current_index(0);
    update_warning();
    update_status_indicator();
}

void MaterialSpoolSelectionRow::checked_updated_internal()
{
    RectangleButton::checked_updated_internal();
    set_background_border_width(checked() ? 2 : 0);
    update_warning();
    update_status_indicator();
}

void MaterialSpoolSelectionRow::update_warning()
{
    const bool has_presets = !m_state->preset_matches.empty();
    const int index = m_preset_combobox->current_index();
    const bool is_generic = index >= 0
        && static_cast<size_t>(index) < m_state->preset_matches.size()
        && m_state->preset_matches.at(index).is_generic;

    m_bottom_row->set_visible(checked() && has_presets);
    m_warning->set_visible(checked() && (!has_presets || is_generic));
    m_warning_text->set_text(
        has_presets ? Biz::_u8L("Generic profile is used.")
                    : Biz::_u8L("There is no compatible preset with this material.")
    );
}

void MaterialSpoolSelectionRow::action_internal()
{
    if (checked()) {
        m_checked_fn(m_index);
    }
}

} // namespace Slic3r::App
