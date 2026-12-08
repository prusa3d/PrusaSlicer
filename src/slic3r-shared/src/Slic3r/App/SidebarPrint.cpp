#include "Slic3r/App/SidebarPrint.hpp"

#include "Slic3r/App/Yoga/RectangleButton.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/Separator.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/Yoga/RadioButton.hpp"
#include "Slic3r/App/Yoga/ScrollArea.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/PrintSettingsDialog.hpp"
#include "Slic3r/App/PrintModeDialog.hpp"

#include "Slic3r/App/Config/PrintToolFavoritesItem.hpp"
#include "Slic3r/App/Config/ToolToFeatureDialog.hpp"

#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"
#include "Slic3r/Biz/PrintToolConfigObservableList.hpp"
#include "Slic3r/Biz/PrintToolItem.hpp"

#include <Slic3r/Log.hpp>

#include <imgui/imgui.h>

using namespace Slic3r::App::Yoga;
using namespace Slic3r::App::Render;

namespace Slic3r::App {

SidebarPrint::SidebarPrint(Biz::ProjectInteractor& project_interactor, Navigator& navigator) :
    Window("SidebarPrint"),
    m_preset_changed_listener_scope(project_interactor.preset_interactor(), *this),
    m_macro_overrides_listener_scope(project_interactor.preset_interactor(), *this),
    m_project_interactor(project_interactor),
    m_navigator(navigator),
    m_dirty_extruder_assignments(std::make_shared<DirtyExtruderAssignmentFilter>()),
    m_enabled_tool_presets(std::make_shared<SidebarToolHeadRow::EnabledToolPresets>())
{
    set_transparent(true);

    m_dirty_extruder_assignments->set_filter_fn(
        [](const Biz::PrintToolItem& item, size_t)
        {
            return item.print_item->def().option_group
                    == Domain::ConfigItemDef::OptionGroup::Print_MultiMaterial_ExtruderAssignment
                && item.is_dirty();
        }
    );
    m_dirty_extruder_assignments->set_source_model(
        m_project_interactor.preset_interactor().print_tool_cbi().observable_list()
    );

    m_print_settings_dialog = emplace_back<PrintSettingsDialog>(project_interactor, m_navigator);
    m_print_mode_dialog     = emplace_back<PrintModeDialog>(project_interactor, m_navigator);

    m_tool_to_feature_dialog = emplace_back<ToolToFeatureDialog>(m_project_interactor, m_navigator);

    set_orientation(Orientation::Vertical);
    set_gap(5_fpx);

    Paddings pad = padding().source;
    pad.right    = 0;
    set_padding(pad);

    set_flex_grow(1);

    m_content_area = emplace_back<ScrollArea>();
    m_content_area->set_orientation(Orientation::Vertical);
    m_content_area->set_flex_grow(1);
    m_content_area->set_padding(Paddings(0, 0, 1_rem, 0));
    m_content_area->set_gap(5_fpx);

    m_print_settings_dialog->attach_to_item(this, Position::Left, 20_fpx);
    m_print_settings_dialog->callbacks().closed = [this]()
    { m_settings_set_btn->set_checked(false); };

    Item* layer_height_row = m_content_area->emplace_back<Item>();
    layer_height_row->set_flex_shrink(0);
    Rectangle* text_rect = layer_height_row->emplace_back<Rectangle>();
    text_rect->set_fill(m_theme->color_imgui(Platform::Color::WindowBgAlternate));
    text_rect->set_align_items(YGAlignCenter);
    text_rect->set_flags(ImDrawFlags_RoundCornersTopLeft | ImDrawFlags_RoundCornersBottomLeft);
    text_rect->set_padding(Paddings(5_fpx, 0));
    text_rect->emplace_back<Text>(Biz::_u8L("Print preset"));

    m_combo_print =
        layer_height_row->emplace_back<ComboBoxListViewSelection<Biz::Preset::PresetItem>>();
    m_combo_print->set_object_name("PrintPresetComboBox");
    m_combo_print->set_get_name_fn(
        [](const Biz::Preset::PresetItem* item) -> std::string { return item->ui_preset_name(); }
    );
    m_combo_print->set_source_list(&m_project_interactor.preset_interactor().print_presets());
    m_combo_print->set_flex_grow(1);
    m_combo_print->callbacks().selection_changed = [this](int print_index)
    {
        if (print_index >= 0) {
            auto& preset_interactor = m_project_interactor.preset_interactor();
            const size_t selected_index = preset_interactor.print_presets().selected_index();
            const std::string& preset_id =
                preset_interactor.print_presets().items().at(print_index).id;
            if (Biz::Preset::PresetSelectionCheck::
                    can_select_print_preset(preset_interactor, preset_id))
            {
                preset_interactor.select_print_preset(preset_id, true);
            } else {
                m_combo_print->set_current_index(static_cast<int>(selected_index));
            }
        }
    };
    refresh_print_combobox_label_color();

    m_settings_set_btn =
        layer_height_row->emplace_back<LayoutButton>(std::string{}, Render::Icon::Cog);
    m_settings_set_btn->set_object_name("PrintSettingsButton");
    m_settings_set_btn->set_checkable(true);
    m_settings_set_btn->set_height(24_fpx);
    m_settings_set_btn->set_self_align(YGAlignCenter);
    m_settings_set_btn->set_background_color(Platform::Color::ButtonTransparent);
    m_settings_set_btn->callbacks().action = [this]()
    {
        m_navigator.set_opened_dialog(
            m_settings_set_btn->checked() ? m_print_settings_dialog : nullptr
        );
    };

    m_tool_head_list_view = m_content_area->emplace_back<ToolHeadListView>(
        Yoga::ViewFactory<
            SidebarToolHeadRow,
            Biz::Preset::PresetItemObservableList,
            Biz::ProjectInteractor&,
            const SidebarToolHeadRow::
                EnabledToolPresets&>{m_project_interactor, *m_enabled_tool_presets.get().lock()}
    );
    m_tool_head_list_view->set_orientation(Orientation::Vertical);
    m_tool_head_list_view->set_gap(5_fpx);
    m_tool_head_list_view->set_flex_shrink(0);
    m_enabled_tool_presets->set_filter_fn(
        [this](const Biz::Preset::PresetItemObservableList&, size_t tool_index)
        {
            return m_project_interactor.preset_interactor()
                .selected_printer_preset()
                .is_extruder_enabled(tool_index);
        }
    );
    m_enabled_tool_presets->set_source_model(
        &m_project_interactor.preset_interactor().tool_presets()
    );
    m_tool_head_list_view->set_source_list(m_enabled_tool_presets.get());

    update_tools_visibility();
    refresh_tools_comboboxes_label_colors();

    create_print_extras();

    // Listen only once the button exists, as on_reset() refreshes it.
    m_dirty_extruder_assignments->add_listener<Biz::IListObserver<Biz::PrintToolItem>>(this);

    refresh_print_mode_button();
    refresh_extruder_assignment_button();
    update_extruder_assignment_visibility();

    create_favorite_params();
}

void SidebarPrint::add_separator()
{
    Separator* separator = m_content_area->emplace_back<Separator>();
    separator->set_margin(Margins(-padding().left, gap(), -padding().right, gap()));
}

void SidebarPrint::create_print_extras()
{
    add_separator();

    auto add_extras_button =
        [this](const std::string& label, Render::Icon icon, Yoga::Dialog* dialog) -> LayoutButton*
    {
        Item* wrap = m_content_area->emplace_back<Item>();
        wrap->set_orientation(Orientation::Horizontal);
        wrap->set_flex_shrink(0);

        LayoutButton* button = wrap->emplace_back<LayoutButton>(label, icon);
        button->set_content_padding(6_fpx);
        button->set_content_gap(6_fpx);
        button->set_content_justify_content(YGJustifyFlexStart);
        button->set_flex_grow(1);
        button->set_self_align(YGAlignCenter);
        button->callbacks().action = [this, dialog]
        { m_navigator.set_opened_dialog(dialog->opened() ? nullptr : dialog); };

        dialog->attach_to_item(this, Position::Left, 20_fpx);
        dialog->callbacks().opened = [button] { button->set_checked(true); };
        dialog->callbacks().closed = [button] { button->set_checked(false); };
        return button;
    };

    m_print_mode_btn = add_extras_button(
        Biz::_u8L("Print goals"),
        Render::Icon::PrintGoals,
        m_print_mode_dialog
    );
    m_print_mode_btn->set_object_name("PrintModeButton");
    m_extruder_assignment_btn = add_extras_button(
        Biz::_u8L("Extruder assignment"),
        Render::Icon::ExtruderAssignment,
        m_tool_to_feature_dialog
    );
    m_extruder_assignment_btn->set_object_name("ToolToFeatureButton");

    add_separator();
}

void SidebarPrint::create_favorite_params()
{
    m_favorite_params = m_content_area->emplace_back<PrintToolFavoritesItem>(m_project_interactor);
}

void SidebarPrint::update_tools_visibility()
{
    const bool is_multi_extruder =
        Domain::Preset::get_feature<bool>(
            m_project_interactor.preset_interactor().selected_printer_preset().hw_config.features,
            "multi_extruder"
        )
            .value_or(false);

    m_tool_head_list_view->set_visible(is_multi_extruder);
    m_enabled_tool_presets->invalidate();
}

void SidebarPrint::update_extruder_assignment_visibility()
{
    const bool visible =
        m_project_interactor.preset_interactor().selected_printer_preset().materials.size() > 1;
    if (!visible && m_tool_to_feature_dialog->opened()) {
        m_navigator.set_opened_dialog(nullptr);
    }
    m_extruder_assignment_btn->parent_item()->set_visible(visible);
}

void SidebarPrint::refresh_print_combobox_label_color()
{
    bool is_modified_preset =
        m_project_interactor.preset_interactor()
            .print_tool_cbi()
            .observable_list()
            .lock()
            ->is_dirty_print();
    m_combo_print->set_label_color(m_theme->color_imgui(
        is_modified_preset ? Platform::Color::AccentTertiary : Platform::Color::Text
    ));
}

void SidebarPrint::refresh_print_mode_button()
{
    const auto* overrides{std::get_if<Domain::MacroOverridesMapFDM>(
        &m_project_interactor.preset_interactor().selected_printer_preset().macro_overrides
    )};
    const bool active{overrides && !overrides->empty()};
    m_print_mode_btn->set_label_color(
        m_theme->color_imgui(active ? Platform::Color::AccentTertiary : Platform::Color::Text)
    );
}

void SidebarPrint::refresh_extruder_assignment_button()
{
    const bool active{m_dirty_extruder_assignments->size() > 0};
    m_extruder_assignment_btn->set_label_color(
        m_theme->color_imgui(active ? Platform::Color::AccentTertiary : Platform::Color::Text)
    );
}

void SidebarPrint::refresh_tools_comboboxes_label_colors()
{
    for (size_t row{}; row < m_tool_head_list_view->list_item_count(); row++) {
        bool is_modified_preset =
            m_project_interactor.preset_interactor()
                .print_tool_cbi()
                .observable_list()
                .lock()
                ->is_dirty_tool(m_enabled_tool_presets->map_to_source(row));
        m_tool_head_list_view->item_at(row)->combo_box()->set_label_color(m_theme->color_imgui(
            is_modified_preset ? Platform::Color::AccentTertiary : Platform::Color::Text
        ));
    }
}

PrintModeDialog& SidebarPrint::print_mode_dialog()
{
    return *m_print_mode_dialog;
}

PrintSettingsDialog& SidebarPrint::print_settings_dialog()
{
    return *m_print_settings_dialog;
}

ToolToFeatureDialog* SidebarPrint::tool_to_feature_dialog()
{
    return m_tool_to_feature_dialog;
}

void SidebarPrint::on_preset_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    Biz::Preset::PresetItemType type
)
{
    if (m_project_interactor.selected_project_id() == project_id
        && m_project_interactor.selected_config_container_id() == config_container_id)
    {
        switch (type) {
        case Biz::Preset::PresetItemType::PrinterPreset:
            update_tools_visibility();
            update_extruder_assignment_visibility();
            break;
        case Biz::Preset::PresetItemType::PrintPreset:
            refresh_print_combobox_label_color();
            break;
        case Biz::Preset::PresetItemType::ToolPrintPreset:
            refresh_tools_comboboxes_label_colors();
            break;
        case Biz::Preset::PresetItemType::MaterialPreset:
            update_extruder_assignment_visibility();
            break;
        default:
            break;
        }
    }
}

void SidebarPrint::on_preset_value_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    const Domain::ConfigItem& item
)
{
    if (std::holds_alternative<Domain::FDMConfigLocation>(item.location())) {
        const auto location{std::get<Domain::FDMConfigLocation>(item.location())};
        if (location == Domain::FDMConfigLocation::Print) {
            refresh_print_combobox_label_color();
        } else if (location == Domain::FDMConfigLocation::Tool) {
            refresh_tools_comboboxes_label_colors();
        }
    } else if (std::holds_alternative<Domain::SLAConfigLocation>(item.location())) {
        const auto location{std::get<Domain::SLAConfigLocation>(item.location())};
        if (location == Domain::SLAConfigLocation::Print) {
            refresh_print_combobox_label_color();
        }
    }
}

void SidebarPrint::on_preset_bundles_reloaded()
{
    refresh_print_combobox_label_color();
    refresh_tools_comboboxes_label_colors();
}

void SidebarPrint::on_config_container_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    if (m_project_interactor.selected_project_id() == project_id
        && m_project_interactor.selected_config_container_id() == config_container_id)
    {
        update_tools_visibility();
        update_extruder_assignment_visibility();
        refresh_print_mode_button();
    }
}

void SidebarPrint::on_enabled_extruders_changed(Domain::SelectionId, Domain::SelectionId)
{
    m_enabled_tool_presets->invalidate();
    refresh_tools_comboboxes_label_colors();
}

void SidebarPrint::on_macro_overrides_changed()
{
    refresh_print_mode_button();
}

void SidebarPrint::on_reset()
{
    refresh_extruder_assignment_button();
}

} // namespace Slic3r::App
