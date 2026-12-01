///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "LimitedBeadingStrategy.hpp"

#include <Slic3r/Log.hpp>
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <utility>

#include "BeadingStrategy.hpp"
#include "libslic3r/Point.hpp"

namespace Slic3r::Athena {

std::string LimitedBeadingStrategy::toString() const
{
    return std::string("LimitedBeadingStrategy+") + parent->toString();
}

coord_t LimitedBeadingStrategy::getTransitioningLength(coord_t lower_bead_count) const
{
    return parent->getTransitioningLength(lower_bead_count);
}

float LimitedBeadingStrategy::getTransitionAnchorPos(coord_t lower_bead_count) const
{
    return parent->getTransitionAnchorPos(lower_bead_count);
}

LimitedBeadingStrategy::LimitedBeadingStrategy(const coord_t max_bead_count, BeadingStrategyPtr parent, int layer_id)
    : BeadingStrategy(*parent)
    , max_bead_count(max_bead_count)
    , parent(std::move(parent))
    , debug_layer_id(layer_id)
{
    if (max_bead_count % 2 == 1)
        SPDLOG_WARN("LimitedBeadingStrategy with odd bead count is odd indeed!");
}

LimitedBeadingStrategy::Beading LimitedBeadingStrategy::compute(coord_t thickness, coord_t bead_count) const
{
    if (bead_count <= max_bead_count) {
        Beading ret = parent->compute(thickness, bead_count);
        bead_count  = static_cast<coord_t>(ret.toolpath_locations.size());

        if (bead_count % 2 == 0 && bead_count == max_bead_count && max_bead_count > 0) {
            const coord_t innermost_toolpath_location = ret.toolpath_locations[max_bead_count / 2 - 1];
            const coord_t innermost_toolpath_width    = ret.bead_widths[max_bead_count / 2 - 1];

            const size_t         insert_pos = max_bead_count / 2;
            std::vector<coord_t> new_locations;
            std::vector<coord_t> new_widths;
            new_locations.reserve(ret.toolpath_locations.size() + 1);
            new_widths.reserve(ret.bead_widths.size() + 1);

            new_locations.insert(new_locations.end(), ret.toolpath_locations.begin(), ret.toolpath_locations.begin() + insert_pos);
            new_widths.insert(new_widths.end(), ret.bead_widths.begin(), ret.bead_widths.begin() + insert_pos);

            coord_t marker_location = innermost_toolpath_location + innermost_toolpath_width / 2;
            if (marker_location > ret.toolpath_locations[insert_pos])
                marker_location = (innermost_toolpath_location + ret.toolpath_locations[insert_pos]) / 2;
            new_locations.push_back(marker_location);
            new_widths.push_back(0);

            new_locations.insert(new_locations.end(), ret.toolpath_locations.begin() + insert_pos, ret.toolpath_locations.end());
            new_widths.insert(new_widths.end(), ret.bead_widths.begin() + insert_pos, ret.bead_widths.end());

            ret.toolpath_locations.swap(new_locations);
            ret.bead_widths.swap(new_widths);
        }
        return ret;
    }

    assert(bead_count == max_bead_count + 1);
    if (bead_count != max_bead_count + 1)
        SPDLOG_WARN("Too many beads! {} != {}", bead_count, max_bead_count + 1);

    const coord_t optimal_thickness = parent->getOptimalThickness(max_bead_count);
    Beading       ret               = parent->compute(optimal_thickness, max_bead_count);
    bead_count                      = static_cast<coord_t>(ret.toolpath_locations.size());
    ret.left_over += thickness - ret.total_thickness;
    ret.total_thickness = thickness;

    if (bead_count == 0)
        return ret;

    if (bead_count % 2 == 1) {
        ret.toolpath_locations[bead_count / 2] = thickness / 2;
        ret.bead_widths[bead_count / 2]        = thickness - optimal_thickness;
    }
    for (coord_t bead_idx = 0; bead_idx < (bead_count + 1) / 2; ++bead_idx)
        ret.toolpath_locations[bead_count - 1 - bead_idx] = thickness - ret.toolpath_locations[bead_idx];

    const size_t  first_insert_pos = max_bead_count / 2;
    const coord_t first_location   = ret.toolpath_locations[first_insert_pos - 1]
                                   + ret.bead_widths[first_insert_pos - 1] / 2;

    const size_t opposite_bead   = std::min(first_insert_pos, size_t(bead_count - 1));
    coord_t      second_location = ret.toolpath_locations[opposite_bead] - ret.bead_widths[opposite_bead] / 2;
    if (second_location < first_location)
        second_location = first_location;

    std::vector<coord_t> new_locations;
    std::vector<coord_t> new_widths;
    new_locations.reserve(ret.toolpath_locations.size() + 2);
    new_widths.reserve(ret.bead_widths.size() + 2);

    new_locations.insert(new_locations.end(), ret.toolpath_locations.begin(), ret.toolpath_locations.begin() + first_insert_pos);
    new_widths.insert(new_widths.end(), ret.bead_widths.begin(), ret.bead_widths.begin() + first_insert_pos);

    new_locations.push_back(first_location);
    new_widths.push_back(0);

    new_locations.insert(new_locations.end(), ret.toolpath_locations.begin() + first_insert_pos, ret.toolpath_locations.begin() + opposite_bead);
    new_widths.insert(new_widths.end(), ret.bead_widths.begin() + first_insert_pos, ret.bead_widths.begin() + opposite_bead);

    new_locations.push_back(second_location);
    new_widths.push_back(0);

    new_locations.insert(new_locations.end(), ret.toolpath_locations.begin() + opposite_bead, ret.toolpath_locations.end());
    new_widths.insert(new_widths.end(), ret.bead_widths.begin() + opposite_bead, ret.bead_widths.end());

    ret.toolpath_locations.swap(new_locations);
    ret.bead_widths.swap(new_widths);

    return ret;
}

coord_t LimitedBeadingStrategy::getOptimalThickness(coord_t bead_count) const
{
    if (bead_count <= max_bead_count)
        return parent->getOptimalThickness(bead_count);
    assert(false);
    return scaled<coord_t>(1000.);
}

coord_t LimitedBeadingStrategy::getTransitionThickness(coord_t lower_bead_count) const
{
    if (lower_bead_count < max_bead_count)
        return parent->getTransitionThickness(lower_bead_count);
    if (lower_bead_count == max_bead_count)
        return parent->getOptimalThickness(lower_bead_count + 1) - scaled<coord_t>(0.01);
    assert(false);
    return scaled<coord_t>(900.);
}

coord_t LimitedBeadingStrategy::getOptimalBeadCount(coord_t thickness) const
{
    const coord_t parent_bead_count = parent->getOptimalBeadCount(thickness);
    if (parent_bead_count <= max_bead_count)
        return parent_bead_count;
    if (parent_bead_count == max_bead_count + 1) {
        const coord_t optimal_thickness = parent->getOptimalThickness(max_bead_count + 1);
        return (thickness < optimal_thickness - scaled<coord_t>(0.01)) ? max_bead_count : (max_bead_count + 1);
    }
    return max_bead_count + 1;
}

} // namespace Slic3r::Athena
