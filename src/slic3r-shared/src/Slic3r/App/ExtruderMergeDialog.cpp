#include "Slic3r/App/ExtruderMergeDialog.hpp"

#include "Slic3r/App/ColorDropdown.hpp"
#include "Slic3r/App/ExtruderIcon.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/WarningPanel.hpp"
#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/Text.hpp"

#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/Preset/SelectedPresetConfigPack.hpp"

#include <fmt/format.h>
#include <fmt/ranges.h>

#include <algorithm>
#include <ranges>
#include <set>

using namespace Slic3r::App::Yoga;
using Slic3r::Biz::ExtruderUsage;

namespace Slic3r::App {

namespace {

constexpr Unit ICON_SIZE    = 16_fpx;
constexpr Unit COLUMN_WIDTH = 200_fpx;

std::string material_type(const Domain::Preset::SelectedPreset& preset, unsigned int extruder_id)
{
    const Domain::Preset::SelectedPresetConfigPack config_pack(preset);
    if (extruder_id > config_pack.filament_size()) {
        return {};
    }
    const Domain::ConfigItem* type =
        config_pack.get_filament(extruder_id - 1).items.find("filament_type");
    return type != nullptr ? type->get<std::string>() : std::string{};
}

std::string usage_text(
    const Domain::Project& project,
    const Domain::ConfigBox& print,
    const ExtruderUsage& usage
)
{
    const auto object_name = [&](size_t object_id)
    { return project.find_object_by_id(object_id)->name; };

    const auto features =
        usage.features
        | std::views::transform(
            [&](const std::string& key) { return Biz::_u8(print.items.opt(key).def().label); }
        );
    const auto objects =
        usage.objects
        | std::views::transform(
            [&](const Domain::ElementRef& ref)
            {
                return ref.has_volume() ?
                    object_name(ref.object_id)
                        + " / "
                        + project.find_volume_by_id(ref.object_id, ref.volume_id)->name :
                    object_name(ref.object_id);
            }
        );
    const auto height_ranges =
        usage.height_ranges
        | std::views::transform(
            [&](const Biz::HeightRangeRef& ref)
            {
                return fmt::format(
                    "{} ({:g} - {:g} mm)",
                    object_name(ref.object_id),
                    ref.range.first,
                    ref.range.second
                );
            }
        );
    const auto beds =
        usage.tool_change_beds
        | std::views::transform(
            [&](const Domain::BedRef& ref)
            {
                return fmt::format(
                    // TRN {} is the number of the bed, e.g. "1".
                    fmt::runtime(Biz::_u8L("Bed {}")),
                    project.find_bed_instance_by_id(ref.instance_id)->label()
                );
            }
        );

    std::vector<std::string> painted;
    std::set<size_t> painted_ids;
    for (const Domain::ElementRef& ref : usage.painted_volumes) {
        if (painted_ids.insert(ref.object_id).second) {
            painted.push_back(object_name(ref.object_id));
        }
    }

    std::vector<std::string> lines;
    const auto add_line = [&](const std::string& format, const auto& names)
    {
        if (!std::ranges::empty(names)) {
            lines.push_back(fmt::format(fmt::runtime(format), fmt::join(names, ", ")));
        }
    };
    // TRN {} is a list of print settings, e.g. "Perimeter extruder, Infill extruder"
    add_line(Biz::_u8L("Used as: {}"), features);
    // TRN {} is a list of object and part names
    add_line(Biz::_u8L("Objects: {}"), objects);
    // TRN {} is a list of objects with their height ranges
    add_line(Biz::_u8L("Height ranges: {}"), height_ranges);
    // TRN {} is a list of names of painted objects
    add_line(Biz::_u8L("Painting: {}"), painted);
    // TRN {} is a list of bed names
    add_line(Biz::_u8L("Tool changes: {}"), beds);
    // TRN {} is a list of numbers of virtual extruders
    add_line(Biz::_u8L("Affected virtual extruders: {}"), usage.virtual_extruders);

    return fmt::format("{}", fmt::join(lines, "\n"));
}

} // namespace

ExtruderMergeDialog::ExtruderMergeDialog(
    Biz::ProjectInteractor& project_interactor,
    const std::vector<Biz::ExtruderUsage>& usages,
    const std::vector<bool>& enabled,
    Done done,
    Navigator& navigator
) :
    Dialog({Biz::_u8L("Merge extruders")}, "ExtruderMergeDialog"),
    m_project_interactor(project_interactor),
    m_navigator(navigator),
    m_done(std::move(done)),
    m_reopen(navigator.current_modal_dialog())
{
    content_item()->set_modal(true);
    content_item()->set_width(520_fpx);

    content()->set_orientation(Orientation::Vertical);
    content()->set_gap(10_fpx);

    Text* intro = content()->emplace_back<Text>(Biz::_u8L(
        "Disabled extruders are still used. Choose the extruder that takes over their work."
    ));
    intro->set_wrap_mode(Text::WrapMode::Wrap);

    for (const ExtruderUsage& usage : usages) {
        add_separator();
        add_row(usage, enabled);
    }

    add_separator();

    Item* controls = content()->emplace_back<Item>();
    controls->set_padding(5_fpx);
    controls->set_gap(5_fpx);
    controls->set_justify_content(YGJustifyFlexEnd);

    LayoutButton* cancel_button = controls->emplace_back<LayoutButton>(Biz::_u8L("Cancel"));
    cancel_button->set_object_name("CancelMergeButton");
    cancel_button->callbacks().action = [this] { close_action(); };

    LayoutButton* confirm_button = controls->emplace_back<LayoutButton>(Biz::_u8L("Confirm"));
    confirm_button->set_object_name("ConfirmMergeButton");
    confirm_button->set_background_color(Platform::Color::AccentPrimary);
    confirm_button->set_label_font_type(Render::ImguiFontType::Bold);
    confirm_button->callbacks().action = [this]
    {
        m_navigator.set_modal_dialog(ModalDialog::None);
        m_done(m_targets);
    };
}

void ExtruderMergeDialog::add_row(const ExtruderUsage& usage, const std::vector<bool>& enabled)
{
    const Domain::Preset::SelectedPreset& preset =
        m_project_interactor.preset_interactor().selected_printer_preset();
    const std::vector<Domain::ColorRGB> colors =
        m_project_interactor.project_settings_interactor().get_colors(
            m_project_interactor.selected_project_id(),
            m_project_interactor.selected_config_container_id()
        );
    const unsigned int extruder_id = usage.extruder_id;
    const size_t slot_index        = extruder_id - 1;

    Item* row = content()->emplace_back<Item>();
    row->set_object_name("ExtruderMergeRow");
    row->set_orientation(Orientation::Vertical);
    row->set_gap(8_fpx);
    row->set_padding(5_fpx);

    Item* header = row->emplace_back<Item>();
    header->set_gap(10_fpx);
    header->set_align_items(YGAlignCenter);

    Item* source = header->emplace_back<Item>();
    source->set_flex_grow(1);
    source->set_width(COLUMN_WIDTH);
    source->set_gap(6_fpx);
    source->set_align_items(YGAlignCenter);

    ExtruderIcon* icon = source->emplace_back<ExtruderIcon>();
    icon->set_width(ICON_SIZE);
    icon->set_flex_shrink(0);
    icon->set_extruder_index(extruder_id);
    if (slot_index < colors.size()) {
        const Domain::ColorRGB& color = colors[slot_index];
        icon->set_extruder_color({color.r(), color.g(), color.b()});
    }

    Text* name = source->emplace_back<Text>(
        slot_index < preset.materials.size() ?
            std::string{preset.materials[slot_index].short_name()} :
            std::string{}
    );
    name->set_wrap_mode(Text::WrapMode::WrapElide);
    name->set_flex_grow(1);

    Icon* arrow = header->emplace_back<Icon>(Render::Icon::ArrowRight);
    arrow->set_width(ICON_SIZE);
    arrow->set_height(ICON_SIZE);
    arrow->set_flex_shrink(0);

    ColorDropdown* target =
        header->emplace_back<ColorDropdown>(m_project_interactor, false, true, false);
    target->set_object_name("ExtruderMergeTarget");
    target->set_flex_grow(1);
    target->set_width(COLUMN_WIDTH);
    target->set_extruder_enabled_fn(
        [enabled](int id)
        { return id >= 1 && static_cast<size_t>(id) <= enabled.size() && enabled[id - 1]; }
    );

    Text* text = row->emplace_back<Text>(
        usage_text(m_project_interactor.selected_project(), preset.print.config_box(), usage)
    );
    text->set_wrap_mode(Text::WrapMode::Wrap);

    WarningPanel* warning = row->emplace_back<WarningPanel>(Platform::Color::Warning);
    warning->set_flex_shrink(0);

    const std::string source_type = material_type(preset, extruder_id);
    const auto select_target = [this, extruder_id, warning, source_type](unsigned int target_id)
    {
        m_targets[extruder_id] = target_id;

        const std::string target_type = material_type(
            m_project_interactor.preset_interactor().selected_printer_preset(),
            target_id
        );
        warning->set_visible(source_type != target_type);
        warning->set_warning(
            Biz::_u8L("Different material type"),
            fmt::format(
                fmt::runtime(
                    Biz::_u8L(
                        // TRN 1st {} is the material type of the disabled extruder, 2nd {} the one
                        // of the extruder taking over, e.g. "PLA" and "PETG"
                        "{} will be printed with {}. Different materials usually need different "
                        "temperatures and may not stick to each other."
                    )
                ),
                source_type,
                target_type
            )
        );
    };
    target->on_color_selected = [target, select_target](std::size_t index)
    { select_target(static_cast<unsigned int>(target->extruder_id_at(index))); };

    const auto first_enabled =
        static_cast<unsigned int>(std::ranges::find(enabled, true) - enabled.begin() + 1);
    target->set_current_index(target->index_of_extruder_id(static_cast<int>(first_enabled)));
    select_target(first_enabled);
}

void ExtruderMergeDialog::close_action()
{
    m_navigator.set_modal_dialog(m_reopen);
}

} // namespace Slic3r::App
