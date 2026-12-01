///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "RedistributeBeadingStrategy.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <utility>

#include "BeadingStrategy.hpp"

namespace Slic3r::Athena {

RedistributeBeadingStrategy::RedistributeBeadingStrategy(const coord_t      ext_perimeter_spacing,
                                                         const coord_t      ext_perimeter_width,
                                                         BeadingStrategyPtr parent,
                                                         int                layer_id)
    : BeadingStrategy(*parent)
    , parent(std::move(parent))
    , ext_perimeter_spacing(ext_perimeter_spacing)
    , ext_perimeter_width(ext_perimeter_width)
    , ext_to_first_internal_spacing(0)
    , innermost_spacing(0)
    , max_bead_count(0)
    , debug_layer_id(layer_id)
{
    name = "RedistributeBeadingStrategy";
}

RedistributeBeadingStrategy::RedistributeBeadingStrategy(const coord_t      ext_perimeter_spacing,
                                                         const coord_t      ext_perimeter_width,
                                                         const coord_t      ext_to_first_internal_spacing,
                                                         BeadingStrategyPtr parent,
                                                         int                layer_id)
    : BeadingStrategy(*parent)
    , parent(std::move(parent))
    , ext_perimeter_spacing(ext_perimeter_spacing)
    , ext_perimeter_width(ext_perimeter_width)
    , ext_to_first_internal_spacing(ext_to_first_internal_spacing)
    , innermost_spacing(0)
    , max_bead_count(0)
    , debug_layer_id(layer_id)
{
    name = "RedistributeBeadingStrategy+FirstInternalOverride";
}

RedistributeBeadingStrategy::RedistributeBeadingStrategy(const coord_t      ext_perimeter_spacing,
                                                         const coord_t      ext_perimeter_width,
                                                         const coord_t      ext_to_first_internal_spacing,
                                                         const coord_t      innermost_spacing,
                                                         const coord_t      max_bead_count,
                                                         BeadingStrategyPtr parent,
                                                         int                layer_id)
    : BeadingStrategy(*parent)
    , parent(std::move(parent))
    , ext_perimeter_spacing(ext_perimeter_spacing)
    , ext_perimeter_width(ext_perimeter_width)
    , ext_to_first_internal_spacing(ext_to_first_internal_spacing)
    , innermost_spacing(innermost_spacing)
    , max_bead_count(max_bead_count)
    , debug_layer_id(layer_id)
{
    name = "RedistributeBeadingStrategy+FirstInternalOverride+InnermostSpacing";
}

coord_t RedistributeBeadingStrategy::getOptimalThickness(coord_t bead_count) const
{
    const coord_t inner_bead_count = std::max(static_cast<coord_t>(0), bead_count - 2);
    const coord_t outer_bead_count = bead_count - inner_bead_count;

    int64_t thickness = static_cast<int64_t>(parent->getOptimalThickness(inner_bead_count))
                      + static_cast<int64_t>(ext_perimeter_spacing) * static_cast<int64_t>(outer_bead_count);

    if (innermost_spacing > 0 && inner_bead_count > 0)
        thickness += static_cast<int64_t>(innermost_spacing) - static_cast<int64_t>(bead_spacing);

    constexpr int64_t cap = static_cast<int64_t>(std::numeric_limits<coord_t>::max() / 2);
    return static_cast<coord_t>(std::clamp<int64_t>(thickness, 0, cap));
}

coord_t RedistributeBeadingStrategy::singleBeadUpperBoundary() const
{
    coord_t boundary = coord_t((1.0 + parent->getSplitMiddleThreshold()) * ext_perimeter_spacing);
    if (bead_spacing >= extrusion_width && nozzle_diameter > 0 && innermost_spacing <= 0) {
        const coord_t nozzle_boundary = std::max(coord_t(int64_t(nozzle_diameter) * 4 / 3),
                                                 coord_t(bead_spacing * 0.5) + 1);
        boundary = std::min(boundary, nozzle_boundary);
    }
    return boundary;
}

coord_t RedistributeBeadingStrategy::getTransitionThickness(coord_t lower_bead_count) const
{
    switch (lower_bead_count) {
    case 0:  return static_cast<coord_t>(bead_spacing * 0.5);
    case 1:  return singleBeadUpperBoundary();
    default: {
        const int64_t val = static_cast<int64_t>(parent->getTransitionThickness(lower_bead_count - 2))
                          + 2 * static_cast<int64_t>(ext_perimeter_spacing);
        constexpr int64_t cap = static_cast<int64_t>(std::numeric_limits<coord_t>::max() / 2);
        return static_cast<coord_t>(std::clamp<int64_t>(val, 0, cap));
    }
    }
}

coord_t RedistributeBeadingStrategy::getOptimalBeadCount(coord_t thickness) const
{
    if (thickness < bead_spacing * 0.5)
        return 0;
    if (thickness <= 2 * ext_perimeter_spacing)
        return thickness > singleBeadUpperBoundary() ? 2 : 1;

    return parent->getOptimalBeadCount(thickness - 2 * ext_perimeter_spacing) + 2;
}

coord_t RedistributeBeadingStrategy::getTransitioningLength(coord_t lower_bead_count) const
{
    return parent->getTransitioningLength(lower_bead_count);
}

float RedistributeBeadingStrategy::getTransitionAnchorPos(coord_t lower_bead_count) const
{
    return parent->getTransitionAnchorPos(lower_bead_count);
}

std::string RedistributeBeadingStrategy::toString() const
{
    return std::string("RedistributeBeadingStrategy+") + parent->toString();
}

BeadingStrategy::Beading RedistributeBeadingStrategy::compute(coord_t thickness, coord_t bead_count) const
{
    Beading ret;

    if (bead_count == 0 || thickness < bead_spacing * 0.5) {
        ret.left_over       = thickness;
        ret.total_thickness = thickness;
        return ret;
    }

    if (ext_to_first_internal_spacing > 0 && bead_count >= 2) {
        if (bead_count == 2) {
            if (innermost_spacing > 0 && thickness >= 2 * ext_perimeter_spacing) {
                ret.bead_widths.push_back(ext_perimeter_width);
                ret.toolpath_locations.push_back(ext_perimeter_spacing / 2);
                ret.bead_widths.push_back(ext_perimeter_width);
                ret.toolpath_locations.push_back(thickness - ext_perimeter_spacing / 2);
                ret.left_over                   = thickness - 2 * ext_perimeter_spacing;
                ret.total_thickness             = thickness;
                ret.preserve_innermost_position = true;
                return ret;
            }

            const coord_t half_thickness = thickness / 2;
            coord_t       bead_w         = ext_perimeter_width;
            if (half_thickness < ext_perimeter_spacing)
                bead_w = coord_t(double(half_thickness) * double(ext_perimeter_width) / double(ext_perimeter_spacing));
            bead_w = std::min(bead_w, ext_perimeter_width);

            ret.bead_widths.push_back(bead_w);
            ret.toolpath_locations.push_back(half_thickness / 2);
            ret.bead_widths.push_back(bead_w);
            ret.toolpath_locations.push_back(thickness - half_thickness / 2);
            ret.left_over       = (half_thickness >= ext_perimeter_spacing) ? (thickness - 2 * ext_perimeter_spacing) : 0;
            ret.total_thickness = thickness;
            if (innermost_spacing > 0)
                ret.preserve_innermost_position = true;
            return ret;
        }

        const coord_t custom_spacing = ext_to_first_internal_spacing;

        ret.bead_widths.push_back(ext_perimeter_width);
        ret.toolpath_locations.push_back(ext_perimeter_spacing / 2);

        ret.bead_widths.push_back(extrusion_width);
        ret.toolpath_locations.push_back(custom_spacing + ext_perimeter_spacing / 2);

        const coord_t inner_bead_count = bead_count - 2;
        if (inner_bead_count > 0) {
            Beading spacing_reference = parent->compute(
                static_cast<coord_t>(std::min<int64_t>(
                    static_cast<int64_t>(bead_spacing) * static_cast<int64_t>(inner_bead_count),
                    std::numeric_limits<coord_t>::max() / 2)),
                inner_bead_count);

            coord_t internal_spacing = bead_spacing;
            if (spacing_reference.toolpath_locations.size() >= 2)
                internal_spacing = spacing_reference.toolpath_locations[1] - spacing_reference.toolpath_locations[0];

            const coord_t requested_innermost_index = (max_bead_count > 2) ? (max_bead_count - 3) : -1;
            const coord_t actual_innermost_inner_index =
                (requested_innermost_index >= 0 && requested_innermost_index < inner_bead_count)
                    ? requested_innermost_index
                    : ((inner_bead_count > 0) ? (inner_bead_count - 1) : -1);
            const bool use_custom_innermost = (innermost_spacing > 0 && actual_innermost_inner_index >= 0);

            coord_t current_position = custom_spacing + ext_perimeter_spacing / 2;
            for (coord_t i = 0; i < inner_bead_count; ++i) {
                coord_t spacing_to_use = internal_spacing;
                if (use_custom_innermost && i == actual_innermost_inner_index)
                    spacing_to_use = innermost_spacing;

                current_position += spacing_to_use;
                ret.bead_widths.push_back(extrusion_width);
                ret.toolpath_locations.push_back(current_position);
            }
        }

        coord_t accumulated_spacing = 0;
        if (!ret.toolpath_locations.empty())
            accumulated_spacing = ret.toolpath_locations.back() + ret.toolpath_locations.front();
        ret.left_over = thickness - accumulated_spacing;

        if (innermost_spacing > 0)
            ret.preserve_innermost_position = true;
    } else {
        if (bead_count == 2) {
            const coord_t half_thickness = thickness / 2;
            coord_t       bead_w         = ext_perimeter_width;
            if (half_thickness < ext_perimeter_spacing)
                bead_w = coord_t(double(half_thickness) * double(ext_perimeter_width) / double(ext_perimeter_spacing));
            bead_w = std::min(bead_w, ext_perimeter_width);

            ret.bead_widths.push_back(bead_w);
            ret.toolpath_locations.push_back(half_thickness / 2);
            ret.bead_widths.push_back(bead_w);
            ret.toolpath_locations.push_back(thickness - half_thickness / 2);
            ret.left_over       = (half_thickness >= ext_perimeter_spacing) ? (thickness - 2 * ext_perimeter_spacing) : 0;
            ret.total_thickness = thickness;
            return ret;
        }

        const coord_t inner_bead_count = bead_count - 2;
        const coord_t inner_thickness  = thickness - 2 * ext_perimeter_spacing;
        if (inner_bead_count > 0 && inner_thickness > 0) {
            ret = parent->compute(inner_thickness, inner_bead_count);
            for (auto &toolpath_location : ret.toolpath_locations)
                toolpath_location += ext_perimeter_spacing;
        } else {
            ret.left_over = thickness - (bead_count * ext_perimeter_spacing);
        }

        const coord_t actual_outer_spacing =
            (bead_count <= 1) ? thickness : std::min(thickness / 2, ext_perimeter_spacing);

        {
            std::vector<coord_t> new_widths;
            std::vector<coord_t> new_locations;
            new_widths.reserve(ret.bead_widths.size() + (bead_count > 1 ? 2 : 1));
            new_locations.reserve(ret.toolpath_locations.size() + (bead_count > 1 ? 2 : 1));

            new_widths.push_back(ext_perimeter_width);
            new_locations.push_back(actual_outer_spacing / 2);

            new_widths.insert(new_widths.end(), ret.bead_widths.begin(), ret.bead_widths.end());
            new_locations.insert(new_locations.end(), ret.toolpath_locations.begin(), ret.toolpath_locations.end());

            if (bead_count > 1) {
                new_widths.push_back(ext_perimeter_width);
                new_locations.push_back(thickness - actual_outer_spacing / 2);
            }

            ret.bead_widths.swap(new_widths);
            ret.toolpath_locations.swap(new_locations);
        }
    }

    ret.total_thickness = thickness;
    return ret;
}

} // namespace Slic3r::Athena
