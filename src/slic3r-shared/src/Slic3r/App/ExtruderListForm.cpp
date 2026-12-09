#include "Slic3r/App/ExtruderListForm.hpp"

#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/WarningPanel.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"

#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"

#include <algorithm>

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

ExtruderListForm::ExtruderListForm(
    Biz::ProjectInteractor& project_interactor,
    Navigator& navigator,
    bool in_dialog
) :
    m_preset_changed_listener_scope(project_interactor.preset_interactor(), *this),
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
                update_validity();
            }
        },
        m_project_interactor
    });
    m_list_view->set_source_list(&m_project_interactor.preset_interactor().material_presets());
    m_list_view->set_orientation(Orientation::Vertical);
    m_list_view->set_gap(5_fpx);

    m_warning = emplace_back<WarningPanel>();
    m_warning->set_flex_shrink(0);

    Item* buttons_row = emplace_back<Item>();
    buttons_row->set_gap(5_fpx);

    m_edit_button = buttons_row->emplace_back<LayoutButton>(
        m_in_dialog ? Biz::_u8L("Cancel") : Biz::_u8L("Edit extruders")
    );
    m_edit_button->set_object_name(m_in_dialog ? "CancelExtrudersButton" : "EditExtrudersButton");
    m_edit_button->set_checkable(!m_in_dialog);
    m_edit_button->set_flex_grow(1);
    m_edit_button->callbacks().action = [this] { set_editing(!m_editing); };

    m_confirm_button = buttons_row->emplace_back<LayoutButton>(Biz::_u8L("Confirm"));
    m_confirm_button->set_object_name("ConfirmExtrudersButton");
    m_confirm_button->set_background_color(Platform::Color::AccentPrimary);
    m_confirm_button->set_label_font_type(Render::ImguiFontType::Bold);
    m_confirm_button->callbacks().action = [this] { confirm(); };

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
    m_edit_button->set_checked(editing && !m_in_dialog);
    m_edit_button->set_visible(m_in_dialog || preset.materials.size() > 1);
    m_confirm_button->set_visible(editing);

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

void ExtruderListForm::update_validity()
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
}

void ExtruderListForm::confirm()
{
    const std::vector<Biz::ExtruderUsage> usages =
        m_project_interactor.extruder_interactor().find_usages(
            m_project_interactor.selected_project_id(),
            m_project_interactor.selected_config_container_id(),
            m_edited_extruders
        );
    if (usages.empty()) {
        apply({});
        return;
    }

    m_navigator.merge_extruders(
        m_project_interactor,
        usages,
        m_edited_extruders,
        [this](const Biz::ExtruderTargets& targets)
        {
            if (m_editing) {
                apply(targets);
            }
        }
    );
}

void ExtruderListForm::apply(const Biz::ExtruderTargets& targets)
{
    m_project_interactor.extruder_interactor().merge_extruders(
        m_project_interactor.selected_project_id(),
        m_project_interactor.selected_config_container_id(),
        targets,
        m_edited_extruders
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
    on_config_container_selection_changed(project_id, config_container_id);
}

} // namespace Slic3r::App
