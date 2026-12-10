#include "Slic3r/Biz/Preset/PresetSelectionConfig.hpp"

#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"

#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/FullConfigSLA.hpp"
#include "Slic3r/Assert.hpp"

#include <algorithm>

namespace Slic3r::Biz::Preset {

Domain::ConfigPack SelectedPresetPtrs::config() const
{
    if (printer->kind == Domain::Preset::PresetKind::FdmPrinter) {
        Domain::ConfigPackFDM config;
        config.printer = std::get<Domain::PrinterSettings>(printer->values);
        config.print   = std::get<Domain::PrintSettings>(print->values);
        config.tool.resize(tools.size());
        for (size_t i = 0, n = tools.size(); i < n; i++)
            config.tool[i] = std::get<Domain::ToolPrintSettings>(tools[i]->values);

        config.filament.resize(materials.size());
        for (size_t i = 0, n = materials.size(); i < n; i++)
            config.filament[i] = std::get<Domain::FilamentSettings>(materials[i]->values);

        return config;
    } else {
        ASSERT(printer->kind == Domain::Preset::PresetKind::SlaPrinter);
        Domain::ConfigPackSLA config;
        config.sla_printer_settings = std::get<Domain::SLAPrinterSettings>(printer->values);
        config.sla_print_settings   = std::get<Domain::SLAPrintSettings>(print->values);
        ASSERT(materials.size() == 1);
        config.sla_material_settings =
            std::get<Domain::SLAMaterialSettings>(materials.at(0)->values);

        return config;
    }
}

PresetSelectionNames SelectedPresetPtrs::names() const
{
    const auto name = [](const auto& preset)
    { return PresetSelectionNames::PresetName{std::string{preset.short_name()}, preset.origin}; };

    PresetSelectionNames names = {.printer = name(*printer), .print = name(*print)};
    for (const auto* tool : tools)
        names.tools.emplace_back(name(*tool));
    for (const auto* material : materials)
        names.materials.emplace_back(name(*material));

    return names;
}

SelectedPresetPtrs get_presets_by_ids(
    const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets,
    const RuntimePresets& runtime,
    const SelectedPresetIds& ids
)
{
    SelectedPresetPtrs presets{
        .printer = find_in_view(
            PrinterPresetProjectView{evaluated_presets, runtime, ids.hw_config_id},
            ids.printer_id
        ),
        .print = find_in_view(
            PrintPresetProjectView{evaluated_presets, runtime, ids.hw_config_id, ids.printer_id},
            ids.print_id
        )
    };
    ASSERT(presets.printer != nullptr, std::tuple{ids.hw_config_id, ids.printer_id});
    ASSERT(presets.print != nullptr, std::tuple{ids.hw_config_id, ids.printer_id, ids.print_id});

    static const Domain::Preset::EvaluatedToolPrintPreset::Preset no_tool_print{
        .kind = Domain::Preset::PresetKind::FdmToolPrint
    };
    for (size_t tool_index = 0, n = ids.tool_ids.size(); tool_index < n; ++tool_index) {
        if (ids.tool_ids[tool_index].empty()) {
            presets.tools.emplace_back(&no_tool_print);
            continue;
        }
        const ToolPrintPresetProjectView view{
            evaluated_presets, runtime, ids.hw_config_id, ids.printer_id, ids.print_id, tool_index
        };
        presets.tools.emplace_back(find_in_view(view, ids.tool_ids[tool_index]));
        ASSERT(presets.tools.back() != nullptr, ids.tool_ids[tool_index]);
    }

    for (size_t slot_index = 0, n = ids.material_ids.size(); slot_index < n; ++slot_index) {
        const MaterialPresetProjectView view{
            evaluated_presets, runtime, ids.hw_config_id, ids.printer_id, ids.print_id, slot_index
        };
        presets.materials.emplace_back(find_in_view(view, ids.material_ids[slot_index]));
        ASSERT(presets.materials.back() != nullptr, ids.material_ids[slot_index]);
    }

    return presets;
}

void filter_diff_keys(const Domain::ConfigBox& cbox, std::vector<std::string>& diff_keys)
{
    std::erase_if(
        diff_keys,
        [&cbox](const std::string& key)
        { return cbox.find(key).item->def().category == Domain::ConfigItemDef::Category::Hidden; }
    );
}

static std::vector<std::string>
config_pack_diff(const Domain::ConfigPack& a, const Domain::ConfigPack& b)
{
    const Domain::BoxOrBoxesVector boxes_a{
        std::visit([](const auto& pack) { return Domain::as_boxes(pack); }, a)
    };
    const Domain::BoxOrBoxesVector boxes_b{
        std::visit([](const auto& pack) { return Domain::as_boxes(pack); }, b)
    };

    ASSERT(boxes_a.size() == boxes_b.size());

    std::vector<std::string> result;
    for (std::size_t outter_index{}; outter_index < boxes_a.size(); ++outter_index) {
        const auto& box_or_boxes_a{boxes_a[outter_index]};
        const auto& box_or_boxes_b{boxes_b[outter_index]};
        std::visit(
            Domain::overloaded{
                [&](const Domain::BoxRef& box_ref_a)
                {
                    ASSERT(std::holds_alternative<Domain::BoxRef>(box_or_boxes_b));
                    const auto& box_ref_b{std::get<Domain::BoxRef>(box_or_boxes_b)};
                    std::vector<std::string> diff_keys{box_ref_a.get().diff_keys(box_ref_b.get())};
                    filter_diff_keys(box_ref_a.get(), diff_keys);
                    result.insert(result.end(), diff_keys.begin(), diff_keys.end());
                },
                [&](const Domain::BoxRefs& box_refs_a)
                {
                    ASSERT(std::holds_alternative<Domain::BoxRefs>(box_or_boxes_b));
                    const auto& box_refs_b{std::get<Domain::BoxRefs>(box_or_boxes_b)};
                    for (std::size_t inner_index{}; inner_index < box_refs_a.size();
                         ++inner_index) {
                        const Domain::BoxRef& box_ref_a{box_refs_a[inner_index]};
                        const Domain::BoxRef& box_ref_b{box_refs_b[inner_index]};
                        std::vector<std::string> diff_keys{
                            box_ref_a.get().diff_keys(box_ref_b.get())
                        };
                        filter_diff_keys(box_ref_a.get(), diff_keys);
                        result.insert(result.end(), diff_keys.begin(), diff_keys.end());
                    }
                },
                [&](const Domain::NamedBoxRefs& named_box_refs_a)
                {
                    ASSERT(std::holds_alternative<Domain::NamedBoxRefs>(box_or_boxes_b));
                    const auto& named_box_refs_b{std::get<Domain::NamedBoxRefs>(box_or_boxes_b)};
                    ASSERT(named_box_refs_a.size() == named_box_refs_b.size());
                    for (std::size_t inner_index{}; inner_index < named_box_refs_a.size();
                         ++inner_index) {
                        const auto& [name_a, box_ref_a]{named_box_refs_a[inner_index]};
                        const auto& [name_b, box_ref_b]{named_box_refs_b[inner_index]};
                        ASSERT(name_a == name_b);
                        std::vector<std::string> diff_keys{
                            box_ref_a.get().diff_keys(box_ref_b.get())
                        };
                        filter_diff_keys(box_ref_a.get(), diff_keys);
                        result.insert(result.end(), diff_keys.begin(), diff_keys.end());
                    }
                }
            },
            box_or_boxes_a
        );
    }

    std::ranges::sort(result);
    const auto [first, last]{std::ranges::unique(result)};
    result.erase(first, last);

    return result;
}

std::vector<std::string> dirty_options(
    const Domain::ConfigPack& config_original,
    const Domain::ConfigPack& config_selected
)
{
    const auto has_macro_overrides = [](const Domain::ConfigPack& config)
    { return std::visit([](const auto& pack) { return !pack.macro_overrides.empty(); }, config); };
    if (!has_macro_overrides(config_original) && !has_macro_overrides(config_selected))
        return config_pack_diff(config_original, config_selected);

    // Copy only when there are macro overrides to ignore.
    const auto without_macro_overrides = [](Domain::ConfigPack config)
    {
        std::visit([](auto& pack) { pack.macro_overrides = {}; }, config);
        return config;
    };
    return config_pack_diff(
        without_macro_overrides(config_original),
        without_macro_overrides(config_selected)
    );
}

} // namespace Slic3r::Biz::Preset
