#include "Slic3r/App/ColorDropdown.hpp"
#include "Slic3r/App/ExtruderIcon.hpp"
#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/Biz/I18N.hpp"

#include <algorithm>

using Slic3r::Biz::ProjectInteractor;
using Slic3r::Domain::ColorRGB;
using Slic3r::Domain::ColorRGBA;
using Slic3r::Domain::SelectionId;
using Slic3r::Domain::VirtualExtruder;
using Slic3r::Domain::Preset::SelectedPreset;

using Slic3r::Biz::Algorithms::VirtualExtruder::effective_color;

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

static std::vector<std::pair<ColorRGBA, std::string>> get_material_colors(
    const ProjectInteractor& project_interactor,
    const std::vector<ColorRGB>& slot_colors
)
{
    const Slic3r::Biz::Preset::PresetInteractor& preset_interactor{
        project_interactor.preset_interactor()
    };

    std::vector<ColorRGBA> colors;
    colors.reserve(slot_colors.size());
    std::ranges::transform(
        slot_colors,
        std::back_inserter(colors),
        [](const Domain::ColorRGB& color)
        { return Domain::ColorRGBA{color.r(), color.g(), color.b(), 1.0f}; }
    );

    std::vector<std::string> names;
    const auto& selected{preset_interactor.selected_printer_preset()};
    names.reserve(selected.materials.size());
    for (const auto& material : selected.materials) {
        names.push_back(std::string{material.short_name()});
    }

    std::vector<std::pair<Domain::ColorRGBA, std::string>> result{};

    std::size_t count{std::min(names.size(), colors.size())};
    for (std::size_t i{}; i < count; ++i) {
        result.push_back({colors[i], names[i]});
    }
    return result;
}

static std::string get_virtual_extruder_name(
    const SelectedPreset& selected_preset,
    const VirtualExtruder& virtual_extruder
)
{
    const bool is_gradient         = virtual_extruder.type() == VirtualExtruder::Type::Gradient;
    const unsigned int extruder_id = is_gradient ?
        virtual_extruder.gradient->stops.front().extruder_id :
        virtual_extruder.components.front().extruder_id;

    ASSERT(extruder_id >= 1 && extruder_id <= selected_preset.materials.size());
    return "[V] " + std::string{selected_preset.materials[extruder_id - 1].short_name()};
}

ColorDropdown::ColorDropdown(
    ProjectInteractor& project_interactor,
    bool with_default,
    bool with_numbers,
    bool with_virtual
) :
    Yoga::ComboBox("ColorDropdown"),
    m_project_interactor{project_interactor},
    m_with_default{with_default},
    m_with_numbers{with_numbers},
    m_with_virtual{with_virtual}
{
    m_project_interactor.project_settings_interactor().add_listener<Biz::IColorsChangedListener>(
        this
    );
    m_project_interactor.preset_interactor().add_listener<Biz::Preset::IPresetChangedListener>(
        this
    );
    m_project_interactor.extruder_interactor().add_listener<IVirtualExtrudersChangedListener>(this);

    set_item_factory(
        [this](int index, bool) { return make_entry(static_cast<std::size_t>(index)); }
    );
    callbacks().selection_changed = [this](int index)
    {
        m_current_index = static_cast<std::size_t>(index);
        show_current_index();
        on_color_selected(*m_current_index);
    };

    m_default_colors = {m_theme->color(Platform::Color::Text)};

    m_is_extruder_enabled = [this](int extruder_id)
    {
        return m_project_interactor.extruder_interactor().is_extruder_enabled(
            m_project_interactor.selected_project_id(),
            m_project_interactor.selected_config_container_id(),
            extruder_id
        );
    };

    this->reload_items();
}

ColorDropdown::~ColorDropdown()
{
    m_project_interactor.project_settings_interactor().remove_listener<Biz::IColorsChangedListener>(
        this
    );
    m_project_interactor.preset_interactor().remove_listener<Biz::Preset::IPresetChangedListener>(
        this
    );
    m_project_interactor.extruder_interactor().remove_listener<IVirtualExtrudersChangedListener>(
        this
    );
}

void ColorDropdown::on_colors_changed(
    SelectionId project_id,
    SelectionId config_container_id,
    const std::vector<Domain::ColorRGB>& colors
)
{
    if (config_container_id != m_project_interactor.selected_config_container_id()) {
        return;
    }

    this->reload_items();
}

void ColorDropdown::on_preset_selection_changed(
    SelectionId project_id,
    SelectionId config_container_id,
    Biz::Preset::PresetItemType type
)
{
    if (config_container_id != m_project_interactor.selected_config_container_id()) {
        return;
    }

    this->reload_items();
}

void
ColorDropdown::on_virtual_extruders_changed(SelectionId project_id, SelectionId config_container_id)
{
    if (config_container_id != m_project_interactor.selected_config_container_id()) {
        return;
    }

    this->reload_items();
}

void ColorDropdown::
    on_config_container_selection_changed(SelectionId project_id, SelectionId config_container_id)
{
    if (config_container_id != m_project_interactor.selected_config_container_id()) {
        return;
    }

    this->reload_items();
}

void
ColorDropdown::on_enabled_extruders_changed(SelectionId project_id, SelectionId config_container_id)
{
    if (config_container_id != m_project_interactor.selected_config_container_id()) {
        return;
    }

    this->reload_items();
}

void ColorDropdown::reload_items()
{
    const std::optional<int> selected_extruder_id = this->selected_item_extruder_id();

    const SelectionId container_id = m_project_interactor.selected_config_container_id();

    const std::vector<ColorRGB> slot_colors =
        m_project_interactor.project_settings_interactor().get_colors(
            m_project_interactor.selected_project_id(),
            container_id
        );

    std::vector<std::pair<ColorRGBA, std::string>> items =
        get_material_colors(m_project_interactor, slot_colors);

    m_extruder_ids.clear();
    for (size_t i = 0; i < items.size(); ++i) {
        m_extruder_ids.push_back(static_cast<int>(i) + 1);
    }

    if (m_with_virtual && container_id != Domain::INVALID_ID) {
        for (const VirtualExtruder& virtual_extruder :
             m_project_interactor.selected_config_container().virtual_extruders())
        {
            const ColorRGB color =
                effective_color(virtual_extruder, slot_colors).value_or(ColorRGB::GRAY());

            items.emplace_back(
                ColorRGBA{color.r(), color.g(), color.b(), 1.f},
                get_virtual_extruder_name(
                    m_project_interactor.preset_interactor().selected_printer_preset(),
                    virtual_extruder
                )
            );
            m_extruder_ids.push_back(static_cast<int>(virtual_extruder.id));
        }
    }

    this->set_items(items);

    // Clearing the selection when the extruder is gone would make current_index() abort.
    if (selected_extruder_id.has_value()) {
        const std::optional<std::size_t> index = this->index_of_extruder_id(*selected_extruder_id);
        if (index.has_value()) {
            this->set_current_index(index);
        }
    }
}

void
ColorDropdown::set_extruder_enabled_fn(std::function<bool(int extruder_id)> is_extruder_enabled)
{
    m_is_extruder_enabled = std::move(is_extruder_enabled);
    reload();
}

void ColorDropdown::set_items(
    const std::vector<std::pair<Domain::ColorRGBA, std::string>>& material_colors
)
{
    if (material_colors.empty()) {
        return;
    }

    m_material_colors = material_colors;
    reload();
}

std::optional<int> ColorDropdown::selected_item_extruder_id() const
{
    if (!m_current_index.has_value()) {
        return std::nullopt;
    }

    const std::size_t index = *m_current_index;
    if (m_with_default && index == 0) {
        return 0;
    }

    const std::size_t position = index - (m_with_default ? 1 : 0);
    if (position >= m_extruder_ids.size()) {
        return std::nullopt;
    }

    return m_extruder_ids[position];
}

void ColorDropdown::append_default_color_of_extruder(const int extruder_id)
{
    const std::optional<std::size_t> item_index = index_of_extruder_id(extruder_id);
    if (item_index.has_value()) {
        m_default_colors.push_back(m_material_colors[*item_index - (m_with_default ? 1 : 0)].first);
    }
}

void ColorDropdown::reload()
{
    reload_default_colors();

    m_items.clear();
    const std::size_t count{m_material_colors.size() + (m_with_default ? 1 : 0)};
    for (std::size_t index{}; index < count; ++index) {
        m_items.push_back(entry_text(index));
    }
    items_changed();
    show_current_index();
}

void ColorDropdown::set_current_index(std::optional<std::size_t> index)
{
    if (m_material_colors.empty()) {
        return;
    }

    m_current_index = index;
    show_current_index();
}

void ColorDropdown::show_current_index()
{
    const bool valid{m_current_index && *m_current_index < m_items.size()};
    if (valid) {
        ComboBox::set_current_index(static_cast<int>(*m_current_index));
    }
    const bool overridden{!valid && !m_material_colors.empty()};
    set_override_label(overridden ? entry_text(m_current_index) : std::string{});
    set_override_item(overridden ? make_entry(m_current_index) : nullptr);
}

void ColorDropdown::reload_default_colors()
{
    if (!m_with_default
        || m_project_interactor.selected_config_container_id() == Domain::INVALID_ID)
    {
        return;
    }

    const Biz::Scene::ObjectSelection& selection{
        m_project_interactor.scene_interactor().object_selection()};

    const Domain::ConfigPack config{
        m_project_interactor.selected_config_container().selected_preset().config()};
    const Domain::ConfigPackFDM* config_fdm{std::get_if<Domain::ConfigPackFDM>(&config)};
    if (!config_fdm) {
        return;
    }

    const std::array<std::string_view, 3> extruder_keys{
        "perimeter_extruder",
        "infill_extruder",
        "solid_infill_extruder",
    };

    m_default_colors.clear();
    if (selection.mode == Biz::Scene::SelectionMode::Volume) {
        std::set<int> object_extruders;
        if (!selection.only_single_object() || selection.empty()) {
            return;
        }
        const Domain::ModelObject* model_object{
            m_project_interactor.selected_project().find_object_by_id(
                selection.elements.front().object_id)};

        const int object_extruder{model_object->object_settings.items.opt("extruder").get<int>()};
        for (std::string_view extruder_key : extruder_keys)
        {
            const std::optional<Domain::ConfigItem> override{
                model_object->object_settings.overrides.get(std::string{extruder_key})};

            if (override) {
                object_extruders.insert(override->get<int>());
                continue;
            }
            if (object_extruder != 0) {
                object_extruders.insert(object_extruder);
                continue;
            }
            const int print_extruder{config_fdm->print.items.opt(extruder_key).get<int>()};
            ASSERT(print_extruder > 0);
            object_extruders.insert(print_extruder);
        }

        for (int extruder : object_extruders) {
            append_default_color_of_extruder(extruder);
        }
    } else {
        std::set<int> print_extruders;
        for (std::string_view extruder_key : extruder_keys)
        {
            const int extruder{config_fdm->print.items.opt(extruder_key).get<int>()};
            ASSERT(extruder > 0);
            print_extruders.insert(extruder);
        }
        for (int extruder : print_extruders) {
            append_default_color_of_extruder(extruder);
        }
    }
}

std::size_t ColorDropdown::current_index() const
{
    ASSERT(m_current_index);
    return *m_current_index;
}

int ColorDropdown::extruder_id_at(std::size_t index) const
{
    if (m_with_default && index == 0) {
        return 0;
    }

    const std::size_t position = index - (m_with_default ? 1 : 0);
    if (position < m_extruder_ids.size()) {
        return m_extruder_ids[position];
    }

    return static_cast<int>(index);
}

std::optional<std::size_t> ColorDropdown::index_of_extruder_id(int extruder_id) const
{
    if (extruder_id == 0) {
        return m_with_default ? std::optional<std::size_t>{0} : std::nullopt;
    }

    const std::size_t offset = m_with_default ? 1 : 0;
    for (std::size_t i = 0; i < m_extruder_ids.size(); ++i) {
        if (m_extruder_ids[i] == extruder_id) {
            return offset + i;
        }
    }

    return std::nullopt;
}

struct Label
{
    std::vector<Domain::ColorRGBA> colors;
    std::string name;
    bool hollow{};
    std::optional<size_t> index;
};

static Label get_label(
    std::optional<std::size_t> index,
    bool with_default,
    bool with_numbers,
    const std::vector<std::pair<Domain::ColorRGBA, std::string>>& material_colors,
    const std::vector<Domain::ColorRGBA>& default_colors,
    const std::string& default_text
)
{
    if (!index) {
        return {
            .colors  = {Domain::ColorRGBA::WHITE()},
            .name   = Biz::_u8L("Mixed"),
            .hollow = true,
        };
    }

    const Label unkown_label{
        .colors = {Domain::ColorRGBA::RED()},
        .name  = fmt::format(
            // TRN {} is the number of an extruder that does not exist in the current printer
            fmt::runtime(Biz::_u8L("Invalid extruder ({})")),
            with_default ? *index : *index + 1
        ),
        .hollow = true,
    };

    if (with_default) {
        if (index == 0) {
            return {
                .colors = default_colors,
                .name   = default_text,
                .hollow = false,
            };
        } else {
            ASSERT(index > 0);
            if (*index - 1 >= material_colors.size()) {
                return unkown_label;
            } else {
                const auto& [color, name]{material_colors[*index - 1]};
                return {
                    .colors = {color},
                    .name  = name,
                    .index = with_numbers ? index : std::nullopt
                };
            }
        }
    } else {
        if (index >= material_colors.size()) {
            return unkown_label;
        } else {
            const auto& [color, name]{material_colors[*index]};
            return {
                .colors = {color},
                .name  = name,
                .index = with_numbers ? std::optional{*index + 1} : std::nullopt
            };
        }
    }
}

Yoga::ItemPtr ColorDropdown::make_entry(std::optional<std::size_t> index)
{
    const Label label{get_label(
        index,
        m_with_default,
        m_with_numbers,
        m_material_colors,
        m_default_colors,
        get_default_text()
    )};

    std::vector<ImColor> colors;
    for (const Domain::ColorRGBA& color : label.colors) {
        colors.emplace_back(color.r_uchar(), color.g_uchar(), color.b_uchar(), color.a_uchar());
    }
    if (colors.empty()) {
        colors.push_back(m_theme->color_imgui(Platform::Color::Text));
    }

    auto entry{std::make_unique<Yoga::Item>()};
    const int extruder_id{index ? extruder_id_at(*index) : 0};
    entry->set_enabled(extruder_id == 0 || m_is_extruder_enabled(extruder_id));
    entry->set_flex_grow(1);
    entry->set_align_items(YGAlignCenter);
    entry->set_gap(6_fpx);

    ExtruderIcon* swatch{entry->emplace_back<ExtruderIcon>()};
    swatch->set_width(label.index ? 16_fpx : 14_fpx);
    swatch->set_flex_shrink(0);
    if (label.hollow) {
        swatch->set_invalid();
    } else {
        swatch->set_extruders_colors(colors);
    }
    if (label.index) {
        swatch->set_extruder_index(*label.index);
    } else {
        swatch->set_extruder_index_visible(false);
    }

    Yoga::Text* name{entry->emplace_back<Yoga::Text>(label.name)};
    name->set_wrap_mode(Yoga::Text::WrapMode::WrapElide);
    name->set_flex_grow(1);

    return entry;
}

std::string ColorDropdown::entry_text(std::optional<std::size_t> index)
{
    const Label label{get_label(
        index,
        m_with_default,
        m_with_numbers,
        m_material_colors,
        m_default_colors,
        get_default_text()
    )};
    return label.index ? fmt::format("{} {}", *label.index, label.name) : label.name;
}

std::string ColorDropdown::get_default_text()
{
    if (m_project_interactor.scene_interactor().object_selection().mode
        == Biz::Scene::SelectionMode::Volume)
    {
        return Biz::_u8L("Inherit from object");
    }
    return Biz::_u8L("Inherit from settings");
}

} // namespace Slic3r::App
