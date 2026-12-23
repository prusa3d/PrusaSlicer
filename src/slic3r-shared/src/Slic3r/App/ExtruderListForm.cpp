#include "Slic3r/App/ExtruderListForm.hpp"

#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/WarningPanel.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/Rectangle.hpp"
#include "Slic3r/App/Yoga/Separator.hpp"
#include "Slic3r/App/Yoga/Text.hpp"

#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"

#include <fmt/ranges.h>

#include <algorithm>

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

ExtruderListForm::ExtruderListForm(
    Biz::ProjectInteractor& project_interactor,
    Navigator& navigator,
    bool in_dialog
) :
    m_preset_changed_listener_scope(project_interactor.preset_interactor(), *this),
    m_virtual_extruders_changed_listener_scope(project_interactor.extruder_interactor(), *this),
    m_colors_changed_listener_scope(project_interactor.project_settings_interactor(), *this),
    m_project_interactor(project_interactor),
    m_navigator(navigator),
    m_in_dialog(in_dialog)
{
    set_object_name("ExtruderListForm");
    set_orientation(Orientation::Vertical);
    set_gap(15_fpx);

    m_material_button_group = std::make_shared<ButtonGroup>();
    m_material_button_group->set_always_checked(false);
    m_material_button_group->callbacks().action = [this](AbstractButton* button)
    {
        m_callbacks.material_selected(
            button->checked() ? m_list_view->index_of(button) : std::nullopt
        );
    };

    MaterialSettingsButton::FnIndexClicked settings_requested;
    MaterialSettingsButton::FnIndexClicked nozzle_requested;
    if (!m_in_dialog) {
        settings_requested = [this](size_t index)
        { m_callbacks.material_settings_requested(index); };
        nozzle_requested = [this](size_t index) { m_callbacks.nozzle_requested(index); };
    }

    m_list_view = emplace_back<MaterialListView>(MaterialListViewFactory{
        std::weak_ptr<ButtonGroup>(m_material_button_group),
        settings_requested,
        nozzle_requested,
        [this](size_t index, bool enabled)
        {
            if (index < m_edited_extruders.size()) {
                m_edited_extruders[index] = enabled;
                if (update_validity() && !m_in_dialog) {
                    confirm();
                }
            }
        },
        m_project_interactor
    });
    m_list_view->set_source_list(&m_project_interactor.preset_interactor().material_presets());
    m_list_view->set_orientation(Orientation::Vertical);
    m_list_view->set_gap(5_fpx);

    m_virtual_list = emplace_back<Item>();
    m_virtual_list->set_orientation(Orientation::Vertical);
    m_virtual_list->set_gap(5_fpx);

    m_color_mix_button = m_virtual_list->emplace_back<
        LayoutButton>(Biz::_u8L("Color mix settings"), Render::Icon::Palette);
    m_color_mix_button->set_object_name("ColorMixButton");
    m_color_mix_button->set_content_justify_content(YGJustifyFlexStart);
    m_color_mix_button->callbacks().action = [this] { m_callbacks.color_mix_requested(); };

    m_warning = emplace_back<WarningPanel>();
    m_warning->set_flex_shrink(0);

    m_buttons_row = emplace_back<Item>();
    m_buttons_row->set_gap(5_fpx);
    m_buttons_row->set_justify_content(YGJustifyFlexEnd);

    m_edit_button = m_buttons_row->emplace_back<
        LayoutButton>(Biz::_u8L("Edit extruders"), Render::Icon::MultipleExtruders);
    m_edit_button->set_object_name("EditExtrudersButton");
    m_edit_button->set_flex_grow(1);
    m_edit_button->callbacks().action = [this] { set_editing(true); };

    m_cancel_button = m_buttons_row->emplace_back<LayoutButton>(
        m_in_dialog ? Biz::_u8L("Cancel") : Biz::_u8L("Done")
    );
    m_cancel_button->set_object_name("CancelExtrudersButton");
    m_cancel_button->callbacks().action = [this] { set_editing(false); };

    m_confirm_button =
        m_buttons_row->emplace_back<LayoutButton>(Biz::_u8L("Confirm"), Render::Icon::TobBarSave);
    m_confirm_button->set_object_name("ConfirmExtrudersButton");
    m_confirm_button->set_background_color(Platform::Color::AccentPrimary);
    m_confirm_button->set_label_font_type(Render::ImguiFontType::Bold);
    m_confirm_button->callbacks().action = [this] { confirm(); };
    for (LayoutButton* button : {m_cancel_button, m_confirm_button}) {
        button->set_content_padding(Paddings{16_fpx, 6_fpx});
        button->set_min_width(90_fpx);
    }

    set_editing(false);
}

ExtruderListForm::Callbacks& ExtruderListForm::callbacks()
{
    return m_callbacks;
}

void ExtruderListForm::select_material(std::optional<size_t> index)
{
    if (index.has_value()) {
        m_list_view->item_at(*index)->set_checked(true);
        return;
    }
    for (AbstractButton* button : m_material_button_group->buttons()) {
        button->set_checked(false);
    }
}

void ExtruderListForm::set_editing(bool editing)
{
    const Domain::Preset::SelectedPreset& preset =
        m_project_interactor.preset_interactor().selected_printer_preset();

    m_editing = editing;
    const bool can_edit = !m_in_dialog && preset.materials.size() > 1;
    m_edit_button->set_visible(!editing && can_edit);
    m_buttons_row->set_visible(editing || can_edit);
    m_cancel_button->set_visible(editing);
    m_confirm_button->set_visible(editing && m_in_dialog);
    m_virtual_list->set_visible(editing && !m_in_dialog);
    update_virtual_extruders();

    const size_t row_count = m_list_view->list_item_count();
    m_edited_extruders.assign(row_count, false);
    for (size_t i = 0; i < row_count; ++i) {
        m_edited_extruders[i] = preset.is_extruder_enabled(i);
        m_list_view->item_at(i)->set_extruder_state(editing, m_edited_extruders[i]);
    }
    update_validity();

    if (!editing) {
        m_callbacks.finished();
    }
}

void ExtruderListForm::set_color_mix_checked(bool checked)
{
    m_color_mix_button->set_checked(checked);
}

void ExtruderListForm::update_virtual_extruders()
{
    for (Item* row : m_virtual_rows) {
        m_virtual_list->remove_later(row);
    }
    m_virtual_rows.clear();
    if (!m_editing
        || m_in_dialog
        || m_project_interactor.selected_config_container_id() == Domain::INVALID_ID)
    {
        return;
    }

    const Domain::ConfigContainer& config_container =
        m_project_interactor.selected_config_container();
    const Domain::VirtualExtruders& mixes = config_container.virtual_extruders();
    const std::vector<Domain::ColorRGB> colors =
        m_project_interactor.project_settings_interactor()
            .get_colors(m_project_interactor.selected_project_id(), config_container.id().id);
    for (const Domain::VirtualExtruder& mix : mixes) {
        using namespace Biz::Algorithms::VirtualExtruder;
        const Domain::ColorRGB color =
            effective_color(mix, colors).value_or(Domain::ColorRGB::GRAY());

        Rectangle* row = m_virtual_list->emplace_back<Rectangle>();
        row->set_object_name("VirtualExtruderRow");
        row->set_fill(m_theme->color_imgui(Platform::Color::Button));
        row->set_min_height(26_fpx);
        row->set_gap(5_fpx);
        row->set_padding(Paddings{5_fpx, 0.f, 0.f, 0.f});
        Text* number = row->emplace_back<Text>(std::to_string(mix.id));
        number->set_self_align(YGAlignCenter);
        number->set_min_width(10_fpx);
        number->set_align({AlignH::Center, AlignV::Center});
        row->emplace_back<Separator>(Orientation::Vertical)
            ->set_fill(m_theme->color_imgui(Platform::Color::WindowBg));
        Rectangle* marker = row->emplace_back<Rectangle>();
        marker->set_self_align(YGAlignCenter);
        marker->set_width(16_fpx);
        marker->set_height(16_fpx);
        marker->set_rounding(8);
        marker->set_fill(ImColor{color.r(), color.g(), color.b()});
        Text* recipe = row->emplace_back<Text>(
            fmt::format("{}", fmt::join(expand_virtual_extruders_1based({mix.id}, mixes), "+"))
        );
        recipe->set_self_align(YGAlignCenter);
        recipe->set_margin({4_fpx, 0, 0, 0});
        m_virtual_rows.push_back(row);
    }
}

void ExtruderListForm::edit_used_extruders()
{
    if (m_editing) {
        return;
    }
    set_editing(true);

    const std::vector<bool> used = m_project_interactor.extruder_interactor().used_extruders(
        m_project_interactor.selected_project_id(),
        m_project_interactor.selected_config_container_id()
    );
    for (size_t i = 0; i < std::min(used.size(), m_edited_extruders.size()); ++i) {
        if (used[i]) {
            m_edited_extruders[i] = true;
            m_list_view->item_at(i)->set_extruder_state(true, true);
        }
    }
    update_validity();
}

bool ExtruderListForm::update_validity()
{
    const bool any_enabled = std::ranges::any_of(m_edited_extruders, std::identity{});
    const bool valid       = any_enabled
        && m_project_interactor.preset_interactor().has_common_print_preset(m_edited_extruders);

    if (!any_enabled) {
        m_warning->set_warning(
            Biz::_u8L("No extruder enabled"),
            Biz::_u8L("Enable at least one extruder.")
        );
    } else if (!valid) {
        m_warning->set_warning(
            Biz::_u8L("Invalid combination"),
            Biz::_u8L("Selected nozzles cannot be used together on any layer height.")
        );
    }
    m_warning->set_visible(m_editing && !valid);
    m_confirm_button->set_enabled(valid);
    return valid;
}

void ExtruderListForm::confirm()
{
    const std::vector<bool> enabled        = m_edited_extruders;
    std::vector<Biz::ExtruderUsage> usages = m_project_interactor.extruder_interactor().find_usages(
        m_project_interactor.selected_project_id(),
        m_project_interactor.selected_config_container_id(),
        enabled
    );
    if (!m_in_dialog) {
        // Back to the applied state, a cancelled merge must not leave the toggles pending.
        set_editing(true);
        if (enabled == m_edited_extruders) {
            return;
        }
        // Extruders that were already disabled do not block the change of another one.
        std::erase_if(
            usages,
            [this](const Biz::ExtruderUsage& usage)
            { return !m_edited_extruders[usage.extruder_id - 1]; }
        );
    }
    if (usages.empty()) {
        apply({}, enabled);
        return;
    }

    m_navigator.merge_extruders(
        m_project_interactor,
        usages,
        enabled,
        [this, enabled](const Biz::ExtruderTargets& targets)
        {
            if (m_editing) {
                apply(targets, enabled);
            }
        }
    );
}

void ExtruderListForm::apply(const Biz::ExtruderTargets& targets, const std::vector<bool>& enabled)
{
    m_project_interactor.extruder_interactor().merge_extruders(
        m_project_interactor.selected_project_id(),
        m_project_interactor.selected_config_container_id(),
        targets,
        enabled
    );
    m_project_interactor.undo_provider().take_snapshot(Biz::UndoSnapshotType::EditExtruders);
}

void ExtruderListForm::on_preset_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    Biz::Preset::PresetItemType type
)
{
    if (type == Biz::Preset::PresetItemType::PrinterPreset) {
        on_config_container_selection_changed(project_id, config_container_id);
    }
}

void ExtruderListForm::on_config_container_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    if (m_project_interactor.selected_project_id() == project_id
        && m_project_interactor.selected_config_container_id() == config_container_id)
    {
        set_editing(false);
    }
}

void ExtruderListForm::on_enabled_extruders_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    if (m_project_interactor.selected_project_id() == project_id
        && m_project_interactor.selected_config_container_id() == config_container_id)
    {
        set_editing(m_editing && !m_in_dialog);
    }
}

void ExtruderListForm::on_virtual_extruders_changed(Domain::SelectionId, Domain::SelectionId)
{
    update_virtual_extruders();
}

void ExtruderListForm::on_colors_changed(
    Domain::SelectionId,
    Domain::SelectionId,
    const std::vector<Domain::ColorRGB>&
)
{
    update_virtual_extruders();
}

} // namespace Slic3r::App
