#pragma once

#include <string>
#include <vector>

namespace Slic3r::Biz::Preset {

/**
 * Material (filament) type per material slot, which is preferred when material presets are
 * selected after a printer switch (e.g. materials loaded in a Connect printer).
 * Empty type means no preference for the slot.
 */
using PreferredMaterialTypes = std::vector<std::string>;

/// Material loaded in a material slot of a Connect printer. Empty values mean unknown.
struct ConnectMaterial
{
    std::string type;
    /// MatDB uuid of the material
    std::string uuid;
    /// "#RRGGBB" (alpha dropped)
    std::string color;
};

using ConnectMaterials = std::vector<ConnectMaterial>;

} // namespace Slic3r::Biz::Preset
