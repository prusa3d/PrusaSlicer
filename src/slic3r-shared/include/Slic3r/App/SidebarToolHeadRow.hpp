#pragma once

#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/Biz/DataObserver.hpp"
#include "Slic3r/Biz/ObservableListSortFilter.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/App/Yoga/ComboBoxListViewSelection.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Yoga {
class ButtonGroup;
class LayoutButton;
class ButtonGroup;
class Text;
} // namespace Slic3r::App::Yoga

namespace Slic3r::App {

class PrintSettingsDialog;

class SidebarToolHeadRow :
    public Biz::DataObserver<Biz::Preset::PresetItemObservableList>,
    public Yoga::Item
{
public:
    /// Tool print presets of the enabled extruders only.
    using EnabledToolPresets = Biz::ObservableListSortFilter<Biz::Preset::PresetItemObservableList>;

    explicit SidebarToolHeadRow(
        size_t index,
        const Biz::Preset::PresetItemObservableList& data,
        Biz::ProjectInteractor& project_interactor,
        const EnabledToolPresets& enabled_tool_presets
    );

    void on_view_will_be_reset() override;
    Yoga::ComboBoxListViewSelection<Biz::Preset::PresetItem>* combo_box();

protected:
    void on_data_update() override;
    void on_index_update() override;

private:
    size_t tool_index() const;

    Biz::ProjectInteractor& m_project_interactor;
    const EnabledToolPresets& m_enabled_tool_presets;
    Yoga::Text* m_label{nullptr};
    Yoga::ComboBoxListViewSelection<Biz::Preset::PresetItem>* m_combo_box{nullptr};
    Biz::Preset::PresetItemObservableList* m_last_preset_item_observable_list{nullptr};
};

} // namespace Slic3r::App
