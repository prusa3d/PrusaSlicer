#pragma once

#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/App/Yoga/ComboBoxListViewSelection.hpp"
#include "Slic3r/Biz/DataObserver.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/App/Yoga/Validator.hpp"

namespace Slic3r::App::Yoga {
class Text;
}

namespace Slic3r::App {

class StatusIndicator;

class PrinterNozzleRow :
    public Biz::DataObserver<Biz::Preset::ToolConfigItemObservableList>,
    public Yoga::Item
{
public:
    PrinterNozzleRow(
        size_t index,
        const Biz::Preset::ToolConfigItemObservableList& data,
        Biz::WeakerPointer<Biz::Preset::ToolConfigItemCompoundObservableList> tool_observable_list
    );

    void on_data_update() override;
    void on_index_update() override;
    void on_view_will_be_reset() override;

    /// @brief Marks the nozzle a Connect printer reports for the tool, empty id for none.
    void set_reported_nozzle(const std::string& tool_id);

private:
    Yoga::ItemPtr nozzle_item(int index, bool main_item) const;

private:
    using ComboBoxTools = Yoga::ComboBoxListViewSelection<Domain::Preset::HwToolConfigDef>;

    Biz::WeakerPointer<Biz::Preset::ToolConfigItemCompoundObservableList> m_tool_observable_list;
    Yoga::Text* m_text_index   = nullptr;
    ComboBoxTools* m_combo_box = nullptr;
    StatusIndicator* m_status  = nullptr;
    std::string m_reported_nozzle;
};

} // namespace Slic3r::App
