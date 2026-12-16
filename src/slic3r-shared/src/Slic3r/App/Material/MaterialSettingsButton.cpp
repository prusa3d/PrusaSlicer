#include <algorithm>
#include <cctype>
#include "Slic3r/App/Material/MaterialSettingsButton.hpp"

#include "Slic3r/App/StatusIndicator.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/ToggleButton.hpp"
#include "Slic3r/App/Yoga/ColorPickerButton.hpp"
#include "Slic3r/App/Yoga/Separator.hpp"
#include "Slic3r/App/Yoga/ButtonGroup.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"

#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Algorithms/Color.hpp"
#include "Slic3r/Biz/OverridableConfigBoxObservableList.hpp"

using namespace Slic3r::Biz;
using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

MaterialSettingsButton::MaterialSettingsButton(
    size_t index,
    const Biz::Preset::PresetItemObservableList& state,
    std::weak_ptr<ButtonGroup> button_group,
    FnIndexClicked on_cog_clicked,
    FnIndexClicked on_nozzle_clicked,
    FnEnabledChanged on_enabled_changed,
    Biz::ProjectInteractor& project_interactor
) :
    RectangleButton(),
    Biz::DataObserver<Biz::Preset::PresetItemObservableList>(index, state),
    m_colors_changed_listener_scope(project_interactor.project_settings_interactor(), *this),
    m_physical_printer_changed_listener_scope(
        project_interactor.physical_printer_interactor(),
        *this
    ),
    m_button_group(button_group),
    m_on_cog_clicked(on_cog_clicked),
    m_on_nozzle_clicked(on_nozzle_clicked),
    m_on_enabled_changed(on_enabled_changed),
    m_project_interactor(project_interactor)
{
    set_object_name("MaterialSettingsButton");

    constexpr Unit height = 26_fpx;

    set_checkable(static_cast<bool>(m_on_cog_clicked));
    set_flex_shrink(0);
    set_allow_overlap(true);
    set_min_height(height);

    // invalidate vertical padding to use whole button height for separators
    set_content_padding({5_fpx, 0.f, 0.f, 0.f});

    m_enabled_toggle = emplace_back<ToggleButton>();
    m_enabled_toggle->set_object_name("ExtruderEnabledToggle");
    m_enabled_toggle->set_self_align(YGAlignCenter);
    m_enabled_toggle->set_visible(false);
    m_enabled_toggle->callbacks().checked_changed = [this](bool checked)
    { m_on_enabled_changed(m_index, checked); };

    Text* text_index = emplace_back<Text>(std::to_string(index + 1));
    text_index->set_self_align(YGAlignCenter);
    text_index->set_min_width(10_fpx);
    text_index->set_align({AlignH::Center, AlignV::Center});

    emplace_back<Separator>(Orientation::Vertical)
        ->set_fill(m_theme->color_imgui(Platform::Color::WindowBg));

    m_color_marker = emplace_back<ColorPickerButton>();
    m_color_marker->set_height(16_fpx);
    m_color_marker->set_width(16_fpx);
    m_color_marker->set_rounding(8);
    m_color_marker->set_background_border_width(1);
    m_color_marker->set_self_align(YGAlignCenter);
    m_color_marker->set_delayed_update(true);
    m_color_marker->callbacks().color_edited = [this](const ImColor& color)
    {
        m_project_interactor.project_settings_interactor().set_color_from_user(
            m_project_interactor.selected_project_id(),
            m_project_interactor.selected_config_container_id(),
            m_index,
            Biz::Algorithms::Color::encode_color({color.Value.x, color.Value.y, color.Value.z})
        );
    };

    Item* material_column = emplace_back<Item>();
    material_column->set_flex_grow(1);
    material_column->set_gap(content_gap());

    Item* name_column = material_column->emplace_back<Item>();
    name_column->set_flex_grow(1);
    name_column->set_gap(5_fpx);
    name_column->set_orientation(Orientation::Vertical);
    name_column->set_justify_content(YGJustifyCenter);
    name_column->set_padding(Paddings{4_fpx, 2_fpx});

    m_spool_name = name_column->emplace_back<Text>(std::string{});
    m_spool_name->set_wrap_mode(Text::WrapMode::WrapElide);
    m_spool_name->set_width_percent(100);

    m_material_name = name_column->emplace_back<Text>(std::string{});
    m_material_name->set_wrap_mode(Text::WrapMode::WrapElide);
    m_material_name->set_width_percent(100);

    m_cog_btn = material_column->emplace_back<
        LayoutButton>(std::string{}, Render::Icon::Cog, Biz::_u8L("Show material settings"));
    m_cog_btn->set_self_align(YGAlignCenter);
    m_cog_btn->set_margin(-2_fpx);
    m_cog_btn->set_width(height);
    m_cog_btn->set_height(height);
    m_cog_btn->set_background_color(m_theme->color_imgui(Platform::Color::Transparent));
    m_cog_btn->callbacks().action = [this]()
    {
        if (!this->checked()) {
            this->set_checked(true);
        }
        m_on_cog_clicked(m_index);
    };
    update_cog_visibility();

    m_cog_btn->callbacks().hovered_changed = [this](bool) { update_cog_visibility(); };

    m_material_status = material_column->emplace_back<StatusIndicator>();
    m_material_status->set_right(-content_gap());

    emplace_back<Separator>(Orientation::Vertical)
        ->set_fill(m_theme->color_imgui(Platform::Color::WindowBg));

    m_nozzle_btn =
        emplace_back<LayoutButton>(std::string{}, Render::Icon::None, _u8L("Change nozzle size"));
    m_nozzle_btn->set_margin({-content_gap(), 0, 0, 0});
    m_nozzle_btn->set_draw_flags(ImDrawFlags_RoundCornersRight);
    m_nozzle_btn->set_content_padding({5_fpx, 0.f});
    m_nozzle_btn->set_content_align_items(YGAlignCenter);
    m_nozzle_btn->callbacks().action = [this]()
    {
        if (m_nozzle_changeable && m_on_nozzle_clicked) {
            m_on_nozzle_clicked(m_index);
        }
    };
    update_nozzle_button_state();

    m_nozzle_status = m_nozzle_btn->emplace_back<StatusIndicator>();

    on_data_update();

    set_extruder_state(
        false,
        project_interactor.preset_interactor().selected_printer_preset().is_extruder_enabled(index)
    );

    if (checkable()) {
        m_button_group.lock()->insert_button(this);
    }

    project_interactor.preset_interactor().add_listener<Preset::IPresetChangedListener>(this);
}

MaterialSettingsButton::~MaterialSettingsButton()
{
    if (!m_button_group.expired()) {
        m_button_group.lock()->remove_button(this);
    }
}

void MaterialSettingsButton::set_extruder_state(bool editing, bool enabled)
{
    m_enabled_toggle->set_visible(editing);
    m_enabled_toggle->set_checked(enabled);
    set_visible(editing || enabled);
}

void MaterialSettingsButton::set_color(const ImColor& color)
{
    m_color_marker->set_color(color);
}

void MaterialSettingsButton::set_nozzle(const std::string& nozzle)
{
    m_nozzle_btn->set_label(nozzle);
}

void MaterialSettingsButton::on_data_update()
{
    on_list_selection_changed(m_state->selected_index());
}

void MaterialSettingsButton::on_list_selection_changed(Domain::SelectionId new_selection)
{
    const_cast<Biz::Preset::PresetItemObservableList*>(m_state)
        ->add_listener<Biz::IListSelectionChangedListener>(this);

    const Biz::Preset::PresetItem& preset_item = m_state->items().at(new_selection);

    const auto& preset_interactor = m_project_interactor.preset_interactor();
    auto& selected_preset         = preset_interactor.selected_printer_preset();
    bool is_modified_preset       = preset_interactor.is_tool_material_preset_selected_and_dirty(
        preset_item.hw_printer_config_id,
        selected_preset.printer.id,
        selected_preset.print.id,
        preset_item.id,
        m_index
    );

    m_material_preset_name = preset_item.ui_preset_name();
    set_material_name(m_material_preset_name, is_modified_preset);
    update_spool_name();

    const std::vector<Domain::ColorRGB> colors =
        m_project_interactor.project_settings_interactor().get_colors(
            m_project_interactor.selected_project_id(),
            m_project_interactor.selected_config_container_id()
        );
    if (m_index < colors.size()) {
        const Domain::ColorRGB& color = colors[m_index];
        set_color({color.r(), color.g(), color.b()});
    } else {
        set_color(m_theme->color_imgui(Platform::Color::AccentPrimary));
    }

    const auto& hw_config =
        m_project_interactor.preset_interactor().selected_printer_preset().hw_config;
    auto mat_it           = Domain::Preset::MaterialIterator::from_slot_index(hw_config, m_index);
    const auto tool_index = mat_it.tool_index();
    const Biz::Preset::ToolConfigItemObservableList& tool_config_item_ol =
        m_project_interactor.preset_interactor().tool_items().at(tool_index);
    set_nozzle(tool_config_item_ol.items().at(tool_config_item_ol.selected_index()).name);
    update_status_indicators();
}

void MaterialSettingsButton::update_spool_name()
{
    const auto& selected_preset =
        m_project_interactor.preset_interactor().selected_printer_preset();
    const std::string spool_uuid{selected_preset.material_matdb_uuid(m_index)};
    std::optional<Domain::MatDb::Material> material =
        m_project_interactor.matdb_interactor().get_material_by_uuid(spool_uuid);
    if (material.has_value()) {
        // The preset name already says "{brand} {type}", so only the color part is shown.
        std::string spool = material->name;
        const auto strip_prefix = [&spool](const std::string& prefix)
        {
            if (!prefix.empty() && spool.size() > prefix.size() + 1 && spool[prefix.size()] == ' '
                && std::equal(prefix.begin(), prefix.end(), spool.begin(), [](unsigned char a, unsigned char b)
                              { return std::tolower(a) == std::tolower(b); }))
                spool.erase(0, prefix.size() + 1);
        };
        strip_prefix(material->brand.name);
        strip_prefix(material->type.value_or(std::string{}));
        m_spool_name->set_text(spool);
    }
    m_spool_name->set_visible(material.has_value());
}

void MaterialSettingsButton::on_preset_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    Biz::Preset::PresetItemType type
)
{
    // The MatDB link may change while the material preset stays selected (e.g. dropped
    // on a printer switch), so the list selection change doesn't come.
    if (type != Biz::Preset::PresetItemType::MaterialPreset
        || m_project_interactor.selected_project_id() != project_id
        || m_project_interactor.selected_config_container_id() != config_container_id)
    {
        return;
    }
    const auto& selected_preset =
        m_project_interactor.preset_interactor().selected_printer_preset();
    // buttons of the previous printer may still be alive after a printer switch
    if (m_index < selected_preset.materials.size()) {
        update_spool_name();
        refresh_label_color();
    }
}

void MaterialSettingsButton::on_hw_item_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    Biz::Preset::HwItemType type
)
{
    if (m_project_interactor.selected_project_id() == project_id
        && m_project_interactor.selected_config_container_id() == config_container_id
        && type == Biz::Preset::HwItemType::ToolItem)
    {
        const auto& hw_config =
            m_project_interactor.preset_interactor().selected_printer_preset().hw_config;

        if (m_index >= hw_config.material_slot_count()) {
            return;
        }

        auto mat_it = Domain::Preset::MaterialIterator::from_slot_index(hw_config, m_index);
        const auto tool_index = mat_it.tool_index();
        const Biz::Preset::ToolConfigItemObservableList& tool_config_item_ol =
            m_project_interactor.preset_interactor().tool_items().at(tool_index);
        set_nozzle(tool_config_item_ol.items().at(tool_config_item_ol.selected_index()).name);
        update_status_indicators();
    }
}

void MaterialSettingsButton::on_colors_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    const std::vector<Domain::ColorRGB>& colors
)
{
    // we are only interested in the selected config container
    if (m_project_interactor.selected_config_container_id() != config_container_id) {
        return;
    }

    // May receive a notification with fewer slots than our index during
    // project switches (buttons from the old extruder count are still alive).
    // Handle this as "no color for this slot -> leave what we have".
    if (m_index >= colors.size())
        return;

    const Domain::ColorRGB& color = colors[m_index];
    set_color({color.r(), color.g(), color.b()});
}

void MaterialSettingsButton::on_view_will_be_removed()
{
    m_project_interactor.preset_interactor().remove_listener<Preset::IPresetChangedListener>(this);
}

void MaterialSettingsButton::set_material_name(const std::string& name, bool is_modified)
{
    m_material_name->set_text(name);
    m_material_name->set_text_color(
        m_theme->color_imgui(is_modified ? Platform::Color::AccentTertiary : Platform::Color::Text)
    );
    set_tooltip(name);
}

void MaterialSettingsButton::refresh_label_color()
{
    const bool is_modified_preset = m_project_interactor.preset_interactor()
                                        .material_cbi_list()
                                        .at(m_index)
                                        .config_box_overridable_list()
                                        .lock()
                                        ->is_dirty();
    set_material_name(m_material_preset_name, is_modified_preset);
}

void MaterialSettingsButton::checked_updated_internal()
{
    RectangleButton::checked_updated_internal();
    update_cog_visibility();
}

void MaterialSettingsButton::hovered_updated_internal()
{
    RectangleButton::hovered_updated_internal();
    update_cog_visibility();
}

void MaterialSettingsButton::update_cog_visibility()
{
    m_cog_btn->set_visible(m_on_cog_clicked && (this->hovered() || m_cog_btn->hovered()));
}

void MaterialSettingsButton::on_selected_physical_printer_changed()
{
    update_nozzle_button_state();
    update_status_indicators();
}

void MaterialSettingsButton::on_selected_physical_printer_updated()
{
    update_status_indicators();
}

void MaterialSettingsButton::update_status_indicators()
{
    using Biz::PhysicalPrinter::ConnectMatch;
    const auto to_status = [](ConnectMatch match) -> std::optional<StatusIndicator::Status>
    {
        switch (match) {
        case ConnectMatch::Match:
            return StatusIndicator::Status::Success;
        case ConnectMatch::Mismatch:
            return StatusIndicator::Status::Warning;
        case ConnectMatch::None:
            break;
        }
        return std::nullopt;
    };

    const auto& preset = m_project_interactor.preset_interactor().selected_printer_preset();
    if (m_index >= preset.materials.size()) {
        return;
    }
    const auto tool_index =
        Domain::Preset::MaterialIterator::from_slot_index(preset.hw_config, m_index).tool_index();
    const auto* printer =
        m_project_interactor.physical_printer_interactor().selected_physical_printer_data();
    m_material_status->set_status(
        to_status(Biz::PhysicalPrinter::material_match(printer, preset, m_index))
    );
    m_nozzle_status->set_status(
        to_status(Biz::PhysicalPrinter::nozzle_match(printer, preset, tool_index))
    );
    m_nozzle_btn->set_draw_flags(
        m_nozzle_status->status().has_value() ?
            ImDrawFlags_RoundCornersBottomRight :
            ImDrawFlags_RoundCornersRight
    );
}

void MaterialSettingsButton::update_nozzle_button_state()
{
    const auto* printer =
        m_project_interactor.physical_printer_interactor().selected_physical_printer_data();
    m_nozzle_changeable = m_on_nozzle_clicked
        && !(printer != nullptr && Biz::PhysicalPrinter::has_unresolved_model(*printer));

    if (m_nozzle_changeable) {
        m_nozzle_btn->set_background_color(Platform::Color::Button);
        m_nozzle_btn->set_tooltip(_u8L("Change nozzle size"));
    } else {
        const ImColor background = m_theme->color_imgui(Platform::Color::Button);
        m_nozzle_btn->set_background_color(background, background);
        m_nozzle_btn->set_tooltip({});
    }
}

void MaterialSettingsButton::on_preset_value_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    const Domain::ConfigItem& item
)
{
    if (std::holds_alternative<Domain::FDMConfigLocation>(item.location())) {
        const auto location{std::get<Domain::FDMConfigLocation>(item.location())};
        if (location != Domain::FDMConfigLocation::Filament) {
            return;
        }
    } else if (std::holds_alternative<Domain::SLAConfigLocation>(item.location())) {
        const auto location{std::get<Domain::SLAConfigLocation>(item.location())};
        if (location != Domain::SLAConfigLocation::Material) {
            return;
        }
    }
    refresh_label_color();
}

void MaterialSettingsButton::on_preset_bundles_reloaded()
{
    refresh_label_color();
}

} // namespace Slic3r::App
