#pragma once

#include "Slic3r/App/Yoga/LayoutButton.hpp"

#include "Slic3r/Biz/DataObserver.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/IPresetChangedListener.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"
#include "Slic3r/Biz/IColorsChangedListener.hpp"
#include "Slic3r/Biz/ProjectSettingsInteractor.hpp"
#include "Slic3r/Biz/PhysicalPrinter/IPhysicalPrinterChangedListener.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Yoga {
class Text;
class ColorPickerButton;
class ButtonGroup;
class ToggleButton;
} // namespace Slic3r::App::Yoga

namespace Slic3r::App {

class StatusIndicator;

class MaterialSettingsButton :
    public Yoga::RectangleButton,
    public Biz::DataObserver<Biz::Preset::PresetItemObservableList>,
    public Biz::IListSelectionChangedListener,
    public Biz::Preset::IPresetChangedListener,
    public Biz::IColorsChangedListener,
    public Biz::PhysicalPrinter::IPhysicalPrinterChangedListener
{
public:
    using FnIndexClicked   = std::function<void(size_t)>;
    using FnEnabledChanged = std::function<void(size_t index, bool enabled)>;
    MaterialSettingsButton(
        size_t index,
        const Biz::Preset::PresetItemObservableList& state,
        std::weak_ptr<Yoga::ButtonGroup> button_group,
        FnIndexClicked on_cog_clicked,
        FnIndexClicked on_nozzle_clicked,
        FnEnabledChanged on_enabled_changed,
        Biz::ProjectInteractor& project_interactor
    );
    ~MaterialSettingsButton();

    /**
     * @brief Shows the enable toggle while @p editing, otherwise hides the row of a disabled
     * extruder. A @p locked toggle cannot be changed.
     */
    void set_extruder_state(bool editing, bool enabled, bool locked);

    void on_list_selection_changed(Domain::SelectionId new_selection) override;

    void on_hw_item_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        Biz::Preset::HwItemType type
    ) override;

    void on_colors_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        const std::vector<Domain::ColorRGB>& colors
    ) override;

    void on_view_will_be_removed() override;

    void on_preset_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        Biz::Preset::PresetItemType type
    ) override;
    void on_preset_value_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        const Domain::ConfigItem& item
    ) override;
    void on_preset_bundles_reloaded() override;

    void on_selected_physical_printer_changed() override;
    void on_selected_physical_printer_updated() override;

protected:
    void on_data_update() override;
    void checked_updated_internal() override;
    void hovered_updated_internal() override;

    void set_color(const ImColor& color);
    void set_nozzle(const std::string& nozzle);
    void set_material_name(const std::string& name, bool is_modified);
    void refresh_label_color();

private:
    /** @brief Shows the name of the MatDB spool linked to the slot, hides it if none. */
    void update_spool_name();
    void update_cog_visibility();
    void update_nozzle_button_state();
    void update_status_indicators();

private:
    Biz::ListenerScope<
        Biz::IColorsChangedListener,
        Biz::ProjectSettingsInteractor,
        MaterialSettingsButton>
        m_colors_changed_listener_scope;

    Biz::ListenerScope<
        Biz::PhysicalPrinter::IPhysicalPrinterChangedListener,
        Biz::PhysicalPrinter::PhysicalPrinterInteractor,
        MaterialSettingsButton>
        m_physical_printer_changed_listener_scope;

    Yoga::ToggleButton* m_enabled_toggle{nullptr};
    Yoga::ColorPickerButton* m_color_marker{nullptr};
    Yoga::Text* m_spool_name{nullptr};
    Yoga::Text* m_material_name{nullptr};
    Yoga::LayoutButton* m_cog_btn{nullptr};
    Yoga::LayoutButton* m_nozzle_btn{nullptr};
    StatusIndicator* m_material_status{nullptr};
    StatusIndicator* m_nozzle_status{nullptr};
    std::weak_ptr<Yoga::ButtonGroup> m_button_group;
    FnIndexClicked m_on_cog_clicked;
    FnIndexClicked m_on_nozzle_clicked;
    FnEnabledChanged m_on_enabled_changed;
    Biz::ProjectInteractor& m_project_interactor;

    std::string m_material_preset_name{};
    bool m_nozzle_changeable{true};
};

} // namespace Slic3r::App
