#pragma once

#include "Slic3r/Domain/BedRef.hpp"
#include "Slic3r/Domain/ElementRef.hpp"
#include "Slic3r/Domain/LayerHeightProfile.hpp"

#include <map>
#include <string>
#include <vector>

namespace Slic3r::Biz {

struct HeightRangeRef
{
    size_t object_id{};
    Domain::LayerHeightRange range;

    bool operator==(const HeightRangeRef&) const = default;
};

/**
 * @brief Where a printer group of a project refers to one extruder that is being disabled.
 */
struct ExtruderUsage
{
    unsigned int extruder_id{}; ///< 1-based
    std::vector<std::string> features; ///< config keys, e.g. "infill_extruder"
    Domain::ElementRefs objects; ///< objects (volume_id 0) and parts assigned to it
    std::vector<HeightRangeRef> height_ranges;
    Domain::ElementRefs painted_volumes;
    Domain::BedRefs tool_change_beds;
    std::vector<unsigned int> virtual_extruders; ///< mixes containing it, re-pointed by the merge
};

/// Disabled extruder -> the enabled one taking over, 1-based.
using ExtruderTargets = std::map<unsigned int, unsigned int>;

} // namespace Slic3r::Biz
