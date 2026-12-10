#include "Slic3r/Domain/Preset/SelectedPreset.hpp"

#include <algorithm>
#include <functional>

namespace Slic3r::Domain::Preset {
std::string SelectedPreset::bed_model() const
{
    return hw_config.visual.bed_model.value_or(std::string());
}

std::string SelectedPreset::bed_texture() const
{
    return hw_config.visual.bed_texture.value_or(std::string());
}

ConfigPack SelectedPreset::config() const
{
    if (printer.kind == PresetKind::FdmPrinter) {
        ConfigPackFDM config;
        config.printer = std::get<PrinterSettings>(printer.values);
        config.print   = std::get<PrintSettings>(print.values);
        config.tool.resize(tools.size());
        for (size_t i = 0, n = tools.size(); i < n; i++)
            config.tool[i] = std::get<ToolPrintSettings>(tools[i].values);

        config.filament.resize(materials.size());
        for (size_t i = 0, n = materials.size(); i < n; i++)
            config.filament[i] = std::get<FilamentSettings>(materials[i].values);
        config.macro_overrides = std::get<MacroOverridesMapFDM>(macro_overrides);
        return config;
    }
    if (printer.kind == PresetKind::SlaPrinter) {
        ConfigPackSLA config;
        config.sla_printer_settings = std::get<SLAPrinterSettings>(printer.values);
        config.sla_print_settings   = std::get<SLAPrintSettings>(print.values);
        ASSERT(materials.size() == 1);
        config.sla_material_settings = std::get<SLAMaterialSettings>(materials.at(0).values);
        config.macro_overrides = std::get<MacroOverridesMapSLA>(macro_overrides);
        return config;
    }

    PANIC("Unsupported technology");
}

void
SelectedPreset::set_material_matdb_uuid(size_t slot_index, std::string_view material_matdb_uuid)
{
    ASSERT(slot_index < materials.size());

    if (material_matdb_uuids.empty()) {
        material_matdb_uuids.resize(materials.size());
    } else {
        ASSERT(material_matdb_uuids.size() == materials.size());
    }

    material_matdb_uuids.at(slot_index) = material_matdb_uuid;
}

std::string_view SelectedPreset::material_matdb_uuid(size_t slot_index) const
{
    if (material_matdb_uuids.empty()) {
        return {};
    }
    return material_matdb_uuids.at(slot_index);
}

bool SelectedPreset::is_extruder_enabled(const std::vector<bool>& enabled, size_t slot_index)
{
    if (enabled.empty()) {
        return slot_index == 0;
    }
    return slot_index < enabled.size() && enabled[slot_index];
}

bool SelectedPreset::is_tool_enabled(size_t tool_index) const
{
    size_t slot_index = 0;
    for (const auto& slot : MaterialIterator{hw_config}) {
        if (is_extruder_enabled(slot_index++) && slot.tool_index() == tool_index) {
            return true;
        }
    }
    return false;
}

void SelectedPreset::resize_enabled_extruders(size_t slot_count)
{
    enabled_extruders.resize(slot_count);
    if (std::ranges::none_of(enabled_extruders, std::identity{})) {
        enabled_extruders.clear();
    }
}

SelectedPreset SelectedPreset::make(const SelectedPresetMetadata& metadata, const ConfigPack& config)
{
    return std::visit(
        overloaded{
            [&](const ConfigPackFDM& typed_config) -> SelectedPreset {
                ASSERT(metadata.hw_config.technology == PrinterTechnology::FFF);

                SelectedPreset ret{
                    .hw_config = metadata.hw_config,
                    .printer   = EvaluatedPrinterPreset::Preset::make(
                        PresetKind::FdmPrinter,
                        metadata.printer,
                        typed_config.printer
                    ),
                    .print = EvaluatedPrintPreset::Preset::make(
                        PresetKind::FdmPrint,
                        metadata.print,
                        typed_config.print
                    ),
                    .macro_overrides = typed_config.macro_overrides,
                };

                ASSERT(metadata.hw_config.tools.size() == metadata.tools.size());
                ASSERT(typed_config.tool.size() == metadata.tools.size());
                ret.tools.reserve(metadata.tools.size());
                for (size_t i = 0, n = metadata.tools.size(); i < n; i++) {
                    const auto& t  = metadata.tools.at(i);
                    const auto& tc = typed_config.tool.at(i);
                    ret.tools.emplace_back(
                        EvaluatedToolPrintPreset::Preset::make(PresetKind::FdmToolPrint, t, tc)
                    );
                }

                ASSERT(typed_config.filament.size() == metadata.materials.size());
                ret.materials.reserve(metadata.materials.size());
                for (size_t i = 0, n = metadata.materials.size(); i < n; i++) {
                    const auto& t  = metadata.materials.at(i);
                    const auto& tc = typed_config.filament.at(i);
                    ret.materials.emplace_back(
                        EvaluatedMaterialPreset::Preset::make(PresetKind::FdmMaterial, t, tc)
                    );
                }

                ret.material_matdb_uuids = metadata.material_matdb_uuids;
                ret.enabled_extruders    = metadata.enabled_extruders;
                ret.resize_enabled_extruders(ret.materials.size());

                return ret;
            },
            [&](const ConfigPackSLA& typed_config) -> SelectedPreset {
                ASSERT(metadata.hw_config.technology == PrinterTechnology::SLA);
                ASSERT(1 == metadata.materials.size());
                return {
                    .hw_config = metadata.hw_config,
                    .printer   = EvaluatedPrinterPreset::Preset::make(
                        PresetKind::SlaPrinter,
                        metadata.printer,
                        typed_config.sla_printer_settings
                    ),
                    .print = EvaluatedPrintPreset::Preset::make(
                        PresetKind::SlaPrint,
                        metadata.print,
                        typed_config.sla_print_settings
                    ),
                    .materials = {{EvaluatedMaterialPreset::Preset::make(
                        PresetKind::SlaMaterial,
                        metadata.materials.at(0),
                        typed_config.sla_material_settings
                    )}},
                    .material_matdb_uuids = metadata.material_matdb_uuids,
                    .macro_overrides = typed_config.macro_overrides,
                };
            },
        },
        config
    );
}

SelectedPresetMetadata SelectedPreset::metadata() const
{
    SelectedPresetMetadata ret{
        .hw_config            = hw_config,
        .printer              = printer.metadata(),
        .print                = print.metadata(),
        .material_matdb_uuids = material_matdb_uuids,
        .enabled_extruders    = enabled_extruders
    };

    for (const auto& tool : tools)
        ret.tools.emplace_back(tool.metadata());
    for (const auto& material : materials)
        ret.materials.emplace_back(material.metadata());

    return ret;
}

} // namespace Slic3r::Domain::Preset
