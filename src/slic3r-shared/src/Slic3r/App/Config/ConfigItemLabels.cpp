#include "Slic3r/App/Config/ConfigItemLabels.hpp"

#include "Slic3r/App/Yoga/Text.hpp"

#include "Slic3r/Biz/I18N.hpp"

namespace Slic3r::App {

ConfigItemLabels::ConfigItemLabels(
    size_t index,
    const Domain::ConfigItem& data,
    Biz::IConfigBoxSetter& cb_setter,
    std::vector<size_t> cbi_index
) :
    ConfigItemControl(index, data, cb_setter, cbi_index)
{
    set_orientation(Yoga::Orientation::Horizontal);
    set_gap(5);

    on_data_update();
}

void ConfigItemLabels::on_data_update()
{
    std::vector<std::string> labels = m_state->get<std::vector<std::string>>();
    if (m_labels == labels) {
        return;
    }
    m_labels = std::move(labels);

    while (object_count() > 0) {
        remove(get_object(0));
    }
    for (const std::string& label : m_labels) {
        Yoga::Text* text = emplace_back<Yoga::Text>(Biz::_u8(label), Render::ImguiFontType::Bold);
        text->set_flex_grow(1);
        text->set_width(0);
    }
}

} // namespace Slic3r::App
