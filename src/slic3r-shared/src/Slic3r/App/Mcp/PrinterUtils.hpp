#pragma once

#include <optional>
#include <string>

#include <fmt/format.h>

#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

namespace Slic3r::App::Mcp {

/**
 * @brief Tells whether each tool of the printer has its own print settings, so that the print
 * options that a tool can override come from the presets of the tools.
 */
inline bool has_print_settings_per_tool(const Domain::Preset::HwPrinterConfig& printer_config)
{
    return Domain::Preset::get_feature<bool>(printer_config.features, "multi_extruder")
        .value_or(false);
}

/**
 * @brief Finds why an extruder number is neither a material slot of the printer, counted from 1,
 * nor a virtual extruder of the selected printer group. Numbers below 1 are left to the caller.
 */
inline std::optional<std::string>
find_extruder_error(Biz::ProjectInteractor& project_interactor, const int extruder)
{
    const std::size_t material_slot_count =
        project_interactor.preset_interactor().selected_printer_preset().materials.size();
    if (extruder > static_cast<int>(material_slot_count)
        && !Biz::Algorithms::VirtualExtruder::is_virtual_extruder(
            static_cast<unsigned int>(extruder),
            project_interactor.selected_config_container().virtual_extruders()
        ))
    {
        return fmt::format("The printer has only {} material slots.", material_slot_count);
    }

    return std::nullopt;
}

} // namespace Slic3r::App::Mcp
