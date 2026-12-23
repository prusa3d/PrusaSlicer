#include <algorithm>
#include <cmath>
#include <utility>

#include "Slic3r/App/Lua/PluginDialog.hpp"

#include "Slic3r/App/Imgui/DoubleSlider.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/Yoga/InputTextField.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/SliderWithInput.hpp"
#include "Slic3r/App/Yoga/ToggleButton.hpp"
#include "Slic3r/App/Yoga/Validator.hpp"
#include "Slic3r/Biz/I18N.hpp"

namespace Slic3r::App::Lua {

namespace {

class StringControl : public Details::IParamControl
{
public:
    StringControl(const PluginParamDef& param_def, std::optional<PluginParamValue> init_value) :
        m_param_def(param_def), m_init_value(std::move(init_value))
    {}

    PluginParamValue value() const override
    {
        return m_textfield->text();
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        std::string val;
        if (m_init_value.has_value()) {
            val = std::get<std::string>(m_init_value.value());
        } else {
            val = std::visit(
                []<typename T>(const T& val) -> std::string
                {
                    if constexpr (std::is_same_v<T, std::string>) {
                        return val;
                    }
                    return "";
                },
                m_param_def.default_value.value_or("")
            );
        }
        m_textfield = parent.emplace_back<Yoga::InputTextField>();
        m_textfield->set_text(val);
        return *m_textfield;
    }
private:
    const PluginParamDef& m_param_def;
    std::optional<PluginParamValue> m_init_value;
    Yoga::InputTextField* m_textfield{nullptr};
};

class BoolControl : public Details::IParamControl
{
public:
    BoolControl(const PluginParamDef& param_def, std::optional<PluginParamValue> init_value) :
        m_param_def(param_def),
        m_init_value(std::move(init_value))
    {}

    PluginParamValue value() const override
    {
        return m_toggle_button->checked();
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        m_toggle_button = parent.emplace_back<Yoga::ToggleButton>(m_param_def.label);
        bool val{false};
        if (m_init_value.has_value()) {
            val = std::get<bool>(m_init_value.value());
        } else {
            val = std::visit(
                []<typename T>(const T& val) -> bool
                {
                    if constexpr (std::is_same_v<T, bool>) {
                        return val;
                    }
                    return false;
                },
                m_param_def.default_value.value_or(false)
            );
        }
        m_toggle_button->set_checked(val);
        return *m_toggle_button;
    }
private:
    const PluginParamDef& m_param_def;
    std::optional<PluginParamValue> m_init_value;
    Yoga::ToggleButton* m_toggle_button{nullptr};
};

template <typename ValidatorType, typename NumType>
class NumberControl : public Details::IParamControl
{
public:
    NumberControl(
        const PluginParamDef& param_def,
        std::optional<PluginParamValue> init_value
    ) :
        m_param_def(param_def),
        m_init_value(std::move(init_value))
    {}

    PluginParamValue value() const override
    {
        return static_cast<ValidatorType*>(m_textfield->validator())->value();
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        std::string s_val;
        if (m_init_value.has_value()) {
            if (auto* v = std::get_if<double>(&m_init_value.value())) {
                s_val = std::to_string(*v);
            } else if (auto* v = std::get_if<int>(&m_init_value.value())) {
                s_val = std::to_string(*v);
            }
        } else {
            s_val = std::visit(
                []<typename T>(const T& val) -> std::string
                {
                    if constexpr (std::is_same_v<T, std::string>) {
                        return val;
                    }
                    if constexpr (std::is_integral_v<T> || std::is_floating_point_v<T>) {
                        return std::to_string(val);
                    }
                    return "0";
                },
                m_param_def.default_value.value_or("0")
            );
        }
        m_textfield = parent.emplace_back<Yoga::InputTextField>();
        auto validator = std::make_unique<ValidatorType>();

        m_textfield->set_validator(std::move(validator));
        m_textfield->set_text(s_val);
        return *m_textfield;
    }
private:
    const PluginParamDef& m_param_def;
    std::optional<PluginParamValue> m_init_value;
    Yoga::InputTextField* m_textfield{nullptr};
};

/// Number of decimals needed to write the value, six at most.
int decimals(double value)
{
    constexpr int max_decimals = 6;
    int count                  = 0;
    for (; count < max_decimals; ++count) {
        const double scaled = value * std::pow(10., count);
        if (std::abs(scaled - std::round(scaled)) < 1e-6) {
            break;
        }
    }
    return count;
}

/// Number limited by `PluginParamDef::range`.
class SliderControl : public Details::IParamControl
{
public:
    SliderControl(
        const PluginParamDef& param_def,
        const std::optional<PluginParamValue>& init_value
    ) :
        m_range(param_def.range.value()),
        m_is_int(param_def.type == "int"),
        m_decimals(std::max(decimals(m_range.min), decimals(m_range.step))),
        m_init_value(m_range.min)
    {
        if (init_value.has_value()) {
            if (const auto* v = std::get_if<double>(&init_value.value())) {
                m_init_value = *v;
            } else if (const auto* v = std::get_if<int>(&init_value.value())) {
                m_init_value = *v;
            }
        }
    }

    PluginParamValue value() const override
    {
        if (m_is_int) {
            return static_cast<int>(std::lround(m_slider->value()));
        }
        // The slider adds up steps, the rounding makes 1.5 of 1.5000000000000002.
        const double scale = std::pow(10., m_decimals);
        return std::round(m_slider->value() * scale) / scale;
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        m_slider = parent.emplace_back<Yoga::SliderWithInput>(m_range.unit);
        m_slider->set_input_width(60.);
        m_slider->set_begin_value(m_range.min);
        m_slider->set_end_value(m_range.max);
        m_slider->set_step(m_range.step);
        m_slider->set_validator_precision(m_decimals);
        m_slider->set_range_labels_visible(m_range.show_range);
        m_slider->set_value(m_init_value);
        return *m_slider;
    }
private:
    PluginParamRange m_range;
    bool m_is_int;
    int m_decimals;
    double m_init_value;
    Yoga::SliderWithInput* m_slider{nullptr};
};

template <typename ValueT>
class ComboBoxControl : public Details::IParamControl
{
public:
    using Labels = std::vector<std::string>;
    using Values = std::vector<ValueT>;

    ComboBoxControl(
        const PluginParamDef& param_def,
        Values  allowed_values,
        Labels labels,
        const std::optional<PluginParamValue>& init_value
    ) :
        m_param_def(param_def),
        m_values(std::move(allowed_values)),
        m_labels(std::move(labels))
    {
        std::optional<PluginParamValue> val = init_value.has_value() ? init_value.value() : param_def.default_value;
        if (val.has_value()) {
            if (auto it = std::ranges::find(m_values, std::get<ValueT>(val.value())); it != m_values.end()) {
                m_init_index = std::distance(m_values.begin(), it);
            }
        }
    }

    PluginParamValue value() const override
    {
        return m_values.at(m_combobox->current_index());
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        m_combobox = parent.emplace_back<Yoga::ComboBox>(m_labels);
        if (m_init_index.has_value()) {
            m_combobox->set_current_index(m_init_index.value());
        }
        return *m_combobox;
    }
private:
    const PluginParamDef& m_param_def;
    std::optional<size_t> m_init_index;
    Values m_values;
    Labels m_labels;
    Yoga::ComboBox* m_combobox{nullptr};
};

} // namespace

PluginDialog::PluginDialog(
    ProcessFunction process_function,
    const Domain::FontList& fonts,
    const std::string& default_font_name
) :
    Dialog("PluginDialog"),
    m_process_function(std::move(process_function)),
    m_fonts(fonts),
    m_default_font_name(default_font_name)
{
    append_tab("");

    this->set_closable(true);
    content_item()->set_modal(true);
    content()->set_gap(5);
}

void
PluginDialog::show_plugin(const PluginMeta& plugin_meta, const PluginParamValueMap& param_values)
{
    using namespace Yoga;

    m_meta = plugin_meta;

    m_param_controls.clear();
    while (!content()->items().empty()) {
        content()->remove(content()->get_item(0));
    }

    remove_tab(0);
    append_tab(plugin_meta.title.value_or(plugin_meta.id));

    content()->set_orientation(Orientation::Vertical);

    const float row_padding = 5.f;
    const float row_gap = 10.f;
    const Paddings button_padding(15.f, 5.f);

    for (const auto& param : plugin_meta.params) {
        auto init_it = param_values.find(param.name);
        auto init_value =
            init_it == param_values.end() ? param.default_value : std::make_optional(init_it->second);
        if (param.range.has_value()) {
            emplace_slider_param(param, init_value);
        } else if (param.type == "string") {
            emplace_string_param(param, init_value);
        } else if (param.type == "float") {
            emplace_float_param(param, init_value);
        } else if (param.type == "int") {
            emplace_int_param(param, init_value);
        } else if (param.type == "bool") {
            emplace_bool_param(param, init_value);
        } else if (param.type == "combobox") {
            emplace_combobox_param(param, param.allowed_values, init_value);
        } else if (param.type == "font") {
            std::string font_name;
            if (!init_value.has_value()) {
                font_name = m_default_font_name;
            } else if (auto* val = std::get_if<std::string>(&init_value.value())) {
                font_name = *val;
            }
            if (!font_name.empty()) {
                auto it = std::ranges::find_if(
                    m_fonts,
                    [&font_name](const auto& f) { return f.name == font_name || f.path == font_name; }
                );
                if (it != m_fonts.end()) {
                    init_value = *it;
                }
            }
            emplace_combobox_param(param, m_fonts, init_value);
        } else {
            PANIC("Unsupported param type");
        }
    }
    Item* buttons_row = content()->emplace_back<Item>();
    buttons_row->set_orientation(Orientation::Horizontal);
    buttons_row->set_flex_grow(1.f);
    buttons_row->set_padding(row_padding);
    buttons_row->set_gap(row_gap);
    buttons_row->set_justify_content(YGJustifyCenter);

    constexpr int button_height = 40;

    LayoutButton* ok_btn = buttons_row->emplace_back<LayoutButton>(Biz::_u8L("Run"));
    ok_btn->set_object_name("PluginRun");
    ok_btn->set_content_padding(button_padding);
    ok_btn->callbacks().action = [this]()
    {
        if (m_process_function) {
            PluginParamValueMap param_values;
            collect_values(param_values);
            m_process_function(m_meta.value(), param_values);
        }
        close_action();
    };
    ok_btn->set_flex_grow(2);
    ok_btn->set_background_color(Platform::Color::AccentPrimary);
    ok_btn->set_label_font_type(Render::ImguiFontType::Bold);
    ok_btn->set_min_height(button_height);


    LayoutButton* cancel_btn = buttons_row->emplace_back<LayoutButton>(Biz::_u8L("Cancel"));
    cancel_btn->set_content_padding(button_padding);
    cancel_btn->callbacks().action = [this]()
    { close_action(); };
    cancel_btn->set_flex_grow(1);
    cancel_btn->set_min_height(button_height);

    content()->set_min_width(400);

    open();
}

void PluginDialog::emplace_string_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row = emplace_row(param.label.c_str());
    auto [it, _] =
        m_param_controls.emplace(param.name, std::make_unique<StringControl>(param, default_value));
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_float_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row     = emplace_row(param.label.c_str());
    using Control = NumberControl<Yoga::DoubleValidator, double>;
    auto [it, _]  = m_param_controls.emplace(
        param.name,
        std::make_unique<Control>(param, std::move(default_value))
    );
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_int_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row     = emplace_row(param.label.c_str());
    using Control = NumberControl<Yoga::IntValidator, int>;
    auto [it, _]  = m_param_controls.emplace(
        param.name,
        std::make_unique<Control>(param, std::move(default_value))
    );
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_slider_param(
    const PluginParamDef& param,
    const std::optional<PluginParamValue>& default_value
)
{
    auto& row    = emplace_row(param.label.c_str());
    auto [it, _] =
        m_param_controls.emplace(param.name, std::make_unique<SliderControl>(param, default_value));
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_bool_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row = emplace_row();
    auto [it, _] = m_param_controls.emplace(
        param.name,
        std::make_unique<BoolControl>(param, std::move(default_value))
    );
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_combobox_param(
    const PluginParamDef& param,
    const std::vector<std::string>& allowed_values,
    const std::optional<PluginParamValue>& default_value
)
{
    auto& row = emplace_row();
    auto [it, _] = m_param_controls.emplace(
        param.name,
        std::make_unique<ComboBoxControl<std::string>>(param, allowed_values, allowed_values, default_value)
    );
    style_control(it->second->emplace_control(row));

}

void PluginDialog::emplace_combobox_param(
    const PluginParamDef& param,
    const std::vector<Domain::FontDescriptor>& allowed_values,
    const std::optional<PluginParamValue>& default_value
)
{
    auto& row = emplace_row();
    using CBC = ComboBoxControl<Domain::FontDescriptor>;
    CBC::Labels labels;
    std::ranges::transform(allowed_values, std::back_inserter(labels), [](const auto& f) { return f.name; });

    auto [it, _] = m_param_controls.emplace(
        param.name,
        std::make_unique<CBC>(param, allowed_values, labels, default_value)
    );
    style_control(it->second->emplace_control(row));

}



Yoga::Item& PluginDialog::emplace_row(const char* label)
{
    auto* row = content()->emplace_back<Yoga::Item>();
    row->set_object_name("PluginParamRow");
    row->set_orientation(Yoga::Orientation::Horizontal);
    row->set_flex_grow(1.f);
    row->set_flex_shrink(0.f);
    row->set_justify_content(YGJustifySpaceBetween);
    row->set_align_items(YGAlignCenter);

    if (label) {
        row->emplace_back<Yoga::Text>(label)->set_flex_grow(1.f);
    }

    return *row;
}

void PluginDialog::style_control(Yoga::Item& ctrl)
{
    ctrl.set_flex_grow(3);
}

void PluginDialog::collect_values(PluginParamValueMap& param_values) const
{
    for (const auto& [k, v] : m_param_controls) {
        param_values[k] = v->value();
    }
}
}