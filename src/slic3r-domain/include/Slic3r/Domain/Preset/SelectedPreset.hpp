#pragma once
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "Slic3r/Domain/Preset/EvaluatedPreset.hpp"

namespace Slic3r::Domain::Preset {

using EvaluatedPresetMetadatas = std::vector<EvaluatedPresetMetadata>;
using MatDbUuids = std::vector<std::string>;

struct SelectedPresetMetadata
{
    HwPrinterConfig hw_config;
    EvaluatedPresetMetadata printer;
    EvaluatedPresetMetadata print;
    EvaluatedPresetMetadatas tools;
    EvaluatedPresetMetadatas materials;
    MatDbUuids material_matdb_uuids;
    std::vector<bool> enabled_extruders;
};

struct SelectedPreset
{
    HwPrinterConfig hw_config;
    EvaluatedPrinterPreset::Preset printer;
    EvaluatedPrintPreset::Preset print;
    std::vector<EvaluatedToolPrintPreset::Preset> tools;
    std::vector<EvaluatedMaterialPreset::Preset> materials;
    MatDbUuids material_matdb_uuids;
    /// Enabled material slots; empty means the default, only the first one.
    std::vector<bool> enabled_extruders;
    MacroOverridesMap macro_overrides;

    PrinterTechnology technology() const
    {
        return hw_config.technology;
    }

    [[nodiscard]] std::string bed_model() const;
    [[nodiscard]] std::string bed_texture() const;

    ConfigPack config() const;

    void set_material_matdb_uuid(size_t slot_index, std::string_view material_matdb_uuid);
    std::string_view material_matdb_uuid(size_t slot_index) const;

    bool is_extruder_enabled(size_t slot_index) const
    {
        return is_extruder_enabled(enabled_extruders, slot_index);
    }

    /// @brief Tells whether @p slot_index is on in @p enabled, where empty means only the first.
    static bool is_extruder_enabled(const std::vector<bool>& enabled, size_t slot_index);

    /// @brief Tells whether some material slot of the tool is enabled.
    bool is_tool_enabled(size_t tool_index) const;

    /// @brief False for a tool whose nozzle has no tool-print preset under the print preset; its
    /// entry in tools then only follows the print preset.
    bool has_tool_print_preset(size_t tool_index) const
    {
        return !tools.at(tool_index).id.empty();
    }

    /// @brief Fits the enabled extruders to @p slot_count, keeping at least one enabled.
    void resize_enabled_extruders(size_t slot_count);

    static SelectedPreset make(const SelectedPresetMetadata& metadata, const ConfigPack& config);
    SelectedPresetMetadata metadata() const;
};

}
