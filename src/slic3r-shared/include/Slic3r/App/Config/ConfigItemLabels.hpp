#pragma once

#include "Slic3r/App/Config/ConfigItemControl.hpp"
#include "Slic3r/App/Yoga/Item.hpp"

namespace Slic3r::App {

/** @brief Read-only captions of the columns of vector config items. */
class ConfigItemLabels : public ConfigItemControl, public Yoga::Item
{
public:
    ConfigItemLabels(
        size_t index,
        const Domain::ConfigItem& data,
        Biz::IConfigBoxSetter& cb_setter,
        std::vector<size_t> cbi_index
    );

protected:
    void on_data_update() override;

private:
    std::vector<std::string> m_labels;
};

} // namespace Slic3r::App
