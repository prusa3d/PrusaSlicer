///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "BeadingStrategy.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

#include "libslic3r/Point.hpp"

namespace Slic3r::Athena {

BeadingStrategy::BeadingStrategy(coord_t bead_spacing,
                                 coord_t extrusion_width,
                                 double  wall_split_middle_threshold,
                                 double  wall_add_middle_threshold,
                                 coord_t default_transition_length,
                                 float   transitioning_angle)
    : name("Unknown")
    , bead_spacing(bead_spacing)
    , extrusion_width(extrusion_width)
    , wall_split_middle_threshold(wall_split_middle_threshold)
    , wall_add_middle_threshold(wall_add_middle_threshold)
    , default_transition_length(default_transition_length)
    , transitioning_angle(transitioning_angle)
{
}

BeadingStrategy::BeadingStrategy(const BeadingStrategy &other)
    : name(other.name)
    , bead_spacing(other.bead_spacing)
    , extrusion_width(other.extrusion_width)
    , wall_split_middle_threshold(other.wall_split_middle_threshold)
    , wall_add_middle_threshold(other.wall_add_middle_threshold)
    , default_transition_length(other.default_transition_length)
    , transitioning_angle(other.transitioning_angle)
{
}

coord_t BeadingStrategy::getTransitioningLength(coord_t lower_bead_count) const
{
    if (lower_bead_count == 0)
        return scaled<coord_t>(0.01);
    return default_transition_length;
}

float BeadingStrategy::getTransitionAnchorPos(coord_t lower_bead_count) const
{
    const coord_t lower_optimum    = getOptimalThickness(lower_bead_count);
    const coord_t transition_point = getTransitionThickness(lower_bead_count);
    const coord_t upper_optimum    = getOptimalThickness(lower_bead_count + 1);
    if (upper_optimum == lower_optimum)
        return 0.5f;
    return 1.0f - float(transition_point - lower_optimum) / float(upper_optimum - lower_optimum);
}

std::vector<coord_t> BeadingStrategy::getNonlinearThicknesses(coord_t /*lower_bead_count*/) const
{
    return {};
}

std::string BeadingStrategy::toString() const
{
    return name;
}

double BeadingStrategy::getSplitMiddleThreshold() const
{
    return wall_split_middle_threshold;
}

double BeadingStrategy::getAddMiddleThreshold() const
{
    return wall_add_middle_threshold;
}

double BeadingStrategy::getTransitioningAngle() const
{
    return transitioning_angle;
}

coord_t BeadingStrategy::getOptimalThickness(coord_t bead_count) const
{
    const int64_t val = static_cast<int64_t>(bead_spacing) * static_cast<int64_t>(bead_count);
    constexpr int64_t cap = static_cast<int64_t>(std::numeric_limits<coord_t>::max() / 2);
    return static_cast<coord_t>(std::clamp<int64_t>(val, 0, cap));
}

coord_t BeadingStrategy::getTransitionThickness(coord_t lower_bead_count) const
{
    const coord_t lower_ideal_width  = getOptimalThickness(lower_bead_count);
    const coord_t higher_ideal_width = getOptimalThickness(lower_bead_count + 1);
    const double  threshold          = lower_bead_count % 2 == 1 ? wall_split_middle_threshold : wall_add_middle_threshold;
    return lower_ideal_width + static_cast<coord_t>(threshold * (higher_ideal_width - lower_ideal_width));
}

} // namespace Slic3r::Athena
