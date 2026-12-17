#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"

#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"

namespace Slic3r::Biz::Preset {

bool PrintCoverageProjectView::covers_slot(const std::string& print_id, size_t slot_index) const
{
    if (!PresetEvaluator::needs_tool_print(m_hw_config)) {
        return true;
    }
    const ToolPrintPresetProjectView tool_prints{
        m_evaluated_presets,
        m_runtime,
        m_hw_config.id,
        m_printer_id,
        print_id,
        Domain::Preset::MaterialIterator::from_slot_index(m_hw_config, slot_index).tool_index()
    };
    return !std::ranges::empty(tool_prints.items());
}

bool PrintCoverageProjectView::
    covers(const std::string& print_id, const std::vector<bool>& enabled) const
{
    return std::ranges::all_of(
        std::views::iota(size_t{0}, m_hw_config.material_slot_count()),
        [&](size_t slot)
        {
            return !Domain::Preset::SelectedPreset::is_extruder_enabled(enabled, slot)
                || covers_slot(print_id, slot);
        }
    );
}

std::vector<bool> PrintCoverageProjectView::
    combinable(const std::vector<bool>& enabled, const std::string& preferred_print_id) const
{
    std::vector<bool> kept(m_hw_config.material_slot_count());
    const auto is_enabled = [&enabled](size_t slot)
    { return Domain::Preset::SelectedPreset::is_extruder_enabled(enabled, slot); };
    const auto none_kept        = [&kept] { return std::ranges::none_of(kept, std::identity{}); };
    const auto add_while_shared = [&](const auto& is_candidate)
    {
        for (size_t slot = 0; slot < kept.size(); ++slot) {
            if (is_candidate(slot)) {
                kept[slot] = true;
                kept[slot] = has_common_print(kept);
            }
        }
    };

    for (size_t slot = 0; slot < kept.size(); ++slot) {
        kept[slot] = is_enabled(slot) && covers_slot(preferred_print_id, slot);
    }
    if (none_kept()) {
        add_while_shared(is_enabled);
    }
    if (none_kept()) {
        add_while_shared([&none_kept](size_t) { return none_kept(); });
    }
    return kept;
}

} // namespace Slic3r::Biz::Preset
