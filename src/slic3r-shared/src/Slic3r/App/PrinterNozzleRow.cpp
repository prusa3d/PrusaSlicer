#include "Slic3r/App/PrinterNozzleRow.hpp"

#include "Slic3r/App/StatusIndicator.hpp"
#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/Rectangle.hpp"
#include "Slic3r/App/Yoga/Text.hpp"

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

PrinterNozzleRow::PrinterNozzleRow(
    size_t index,
    const Biz::Preset::ToolConfigItemObservableList& data,
    Biz::WeakerPointer<Biz::Preset::ToolConfigItemCompoundObservableList> tool_observable_list
) :
    Biz::DataObserver<Biz::Preset::ToolConfigItemObservableList>(index, data),
    m_tool_observable_list(tool_observable_list)
{
    Rectangle* id_background = emplace_back<Rectangle>();
    id_background->set_fill(m_theme->color_imgui(Platform::Color::WindowBgAlternate));
    id_background->set_flags(ImDrawFlags_RoundCornersTopLeft | ImDrawFlags_RoundCornersBottomLeft);
    id_background->set_align_items(YGAlignCenter);
    id_background->set_justify_content(YGJustifyCenter);
    id_background->set_width(25_fpx);

    m_text_index = id_background->emplace_back<Text>(std::string{});

    m_combo_box = emplace_back<ComboBoxTools>();
    m_combo_box->set_get_name_fn(
        [](const Domain::Preset::HwToolConfigDef* data) -> std::string { return data->name; }
    );
    m_combo_box->set_flex_grow(1);
    m_combo_box->callbacks().selection_changed = [this](int nozzle_index)
    {
        if (nozzle_index >= 0) {
            m_tool_observable_list->at(m_index).set_selected_index(nozzle_index);
        }
    };

    m_combo_box->set_item_factory(
        [this](int index, bool main_item) { return nozzle_item(index, main_item); }
    );

    m_status = emplace_back<StatusIndicator>();

    on_data_update();
    on_index_update();
}

void PrinterNozzleRow::set_reported_nozzle(const std::string& tool_id)
{
    m_reported_nozzle = tool_id;

    const auto& tools = m_tool_observable_list->at(m_index);
    if (tool_id.empty()) {
        m_status->set_status(std::nullopt);
    } else {
        m_status->set_status(
            tools.items().at(tools.selected_index()).id == tool_id ?
                StatusIndicator::Status::Success :
                StatusIndicator::Status::Warning
        );
    }
}

ItemPtr PrinterNozzleRow::nozzle_item(int index, bool main_item) const
{
    const Domain::Preset::HwToolConfigDef& tool =
        m_tool_observable_list->at(m_index).items().at(index);

    auto item = std::make_unique<Item>();
    item->set_flex_grow(1);
    item->set_align_items(YGAlignCenter);

    Text* name = item->emplace_back<Text>(tool.name);
    name->set_wrap_mode(Text::WrapMode::WrapElide);
    name->set_flex_grow(1);

    if (!main_item && tool.id == m_reported_nozzle) {
        Icon* circle = item->emplace_back<Icon>(Render::Icon::CircleFull);
        circle->set_tint(m_theme->color_imgui(Platform::Color::Success));
        circle->set_width(10_fpx);
        circle->set_height(10_fpx);
        circle->set_flex_shrink(0);
    }
    return item;
}

void PrinterNozzleRow::on_data_update()
{
    m_combo_box->set_source_list(&m_tool_observable_list->at(m_index));
}

void PrinterNozzleRow::on_index_update()
{
    m_text_index->set_text(std::to_string(m_index + 1));
}

void PrinterNozzleRow::on_view_will_be_reset()
{
    m_combo_box->set_source_list(nullptr);
}

} // namespace Slic3r::App
