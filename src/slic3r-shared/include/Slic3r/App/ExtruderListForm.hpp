#pragma once

#include "Slic3r/App/Material/MaterialSettingsButton.hpp"
#include "Slic3r/App/Yoga/ButtonGroup.hpp"
#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/App/Yoga/ListView.hpp"

#include "Slic3r/Biz/ExtruderInteractor.hpp"
#include "Slic3r/Biz/ExtruderUsage.hpp"
#include "Slic3r/Biz/IColorsChangedListener.hpp"
#include "Slic3r/Biz/IVirtualExtrudersChangedListener.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"

#include <functional>
#include <optional>
#include <vector>

namespace Slic3r::Biz {
class ProjectInteractor;
class ProjectSettingsInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {

class Navigator;
class WarningPanel;

/**
 * @brief List of the extruders with their materials and an edit mode that enables and disables
 * them and lists the virtual extruders.
 */
class ExtruderListForm :
    public Yoga::Item,
    public Biz::Preset::IPresetChangedListener,
    public Biz::IVirtualExtrudersChangedListener,
    public Biz::IColorsChangedListener
{
public:
    struct Callbacks
    {
        /// The material of the slot got checked, std::nullopt when it got unchecked.
        std::function<void(std::optional<size_t> index)> material_selected{
            [](std::optional<size_t>) {}
        };
        std::function<void(size_t index)> material_settings_requested{[](size_t) {}};
        std::function<void(size_t index)> nozzle_requested{[](size_t) {}};
        std::function<void()> color_mix_requested{[] {}};
        /// The edit mode ended: closed, confirmed or dropped by a printer change.
        std::function<void()> finished{[] {}};
    };

    /**
     * @param in_dialog The form only edits: there is no "Edit extruders", no virtual extruders,
     * and the rows do not open the material and nozzle settings. The toggles wait for "Confirm"
     * instead of applying at once.
     */
    ExtruderListForm(
        Biz::ProjectInteractor& project_interactor,
        Navigator& navigator,
        bool in_dialog = false
    );

    Callbacks& callbacks();

    /// @brief Checks the material of the slot, std::nullopt unchecks all of them.
    void select_material(std::optional<size_t> index);

    /// @brief Enters the edit mode with the extruders the project uses switched on. A running
    /// edit keeps its toggles.
    void edit_used_extruders();

    /// @brief Switches the rows between show and edit mode, dropping unconfirmed edits.
    void set_editing(bool editing);

    void set_color_mix_checked(bool checked);

    void on_preset_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        Biz::Preset::PresetItemType type
    ) override;
    void on_config_container_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) override;
    void on_enabled_extruders_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) override;
    void on_virtual_extruders_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) override;
    void on_colors_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        const std::vector<Domain::ColorRGB>& colors
    ) override;

private:
    void update_virtual_extruders();
    bool update_validity();
    void confirm();
    void apply(const Biz::ExtruderTargets& targets, const std::vector<bool>& enabled);

private:
    using MaterialListViewFactory = Yoga::ViewFactory<
        MaterialSettingsButton,
        Biz::Preset::PresetItemObservableList,
        std::weak_ptr<Yoga::ButtonGroup>,
        MaterialSettingsButton::FnIndexClicked,
        MaterialSettingsButton::FnIndexClicked,
        MaterialSettingsButton::FnEnabledChanged,
        Biz::ProjectInteractor&>;
    using MaterialListView = Yoga::ListView<
        MaterialSettingsButton,
        Biz::Preset::PresetItemObservableList,
        MaterialListViewFactory>;

    Biz::ListenerScope<
        Biz::Preset::IPresetChangedListener,
        Biz::Preset::PresetInteractor,
        ExtruderListForm>
        m_preset_changed_listener_scope;
    Biz::ListenerScope<
        Biz::IVirtualExtrudersChangedListener,
        Biz::ExtruderInteractor,
        ExtruderListForm>
        m_virtual_extruders_changed_listener_scope;
    Biz::
        ListenerScope<Biz::IColorsChangedListener, Biz::ProjectSettingsInteractor, ExtruderListForm>
            m_colors_changed_listener_scope;

    Biz::ProjectInteractor& m_project_interactor;
    Navigator& m_navigator;
    const bool m_in_dialog;
    bool m_editing{false};
    Callbacks m_callbacks;

    std::shared_ptr<Yoga::ButtonGroup> m_material_button_group;
    MaterialListView* m_list_view{nullptr};
    Yoga::Item* m_virtual_list{nullptr};
    std::vector<Yoga::Item*> m_virtual_rows;
    WarningPanel* m_warning{nullptr};
    Yoga::LayoutButton* m_color_mix_button{nullptr};
    Yoga::Item* m_buttons_row{nullptr};
    Yoga::LayoutButton* m_edit_button{nullptr};
    Yoga::LayoutButton* m_cancel_button{nullptr};
    Yoga::LayoutButton* m_confirm_button{nullptr};
    std::vector<bool> m_edited_extruders;
};

} // namespace Slic3r::App
