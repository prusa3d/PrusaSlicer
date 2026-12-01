///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "PreciseWalls.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "libslic3r/Athena/utils/ExtrusionLine.hpp"

namespace Slic3r::Athena {

float PreciseWalls::apply_overlap(float width, float height, const Domain::FloatOrPercentage &overlap)
{
    float overlap_amount;
    if (overlap.is_percentage()) {
        const float clamped_percent = std::clamp(float(overlap.percentage().value), -150.0f, 100.0f);
        overlap_amount              = height * (clamped_percent * 2.0f / 100.0f);
    } else {
        overlap_amount = std::clamp(float(overlap.float_value()), -3.0f * width, width);
    }

    float spacing = width - overlap_amount;

    // Minimum 20% of width (max 80% positive overlap) for skeletal trapezoidation stability.
    // Negative overlap produces spacing > width (intentional gap), which is preserved.
    const float min_spacing = width * 0.20f;
    const float max_spacing = width * 4.00f;
    spacing                 = std::clamp(spacing, min_spacing, max_spacing);

    return spacing;
}

coord_t PreciseWalls::calculate_external_spacing(const Flow                      &ext_flow,
                                                 const Flow                      &int_flow,
                                                 const Domain::FloatOrPercentage &overlap)
{
    const float ext_spacing = apply_overlap(ext_flow.width(), ext_flow.height(), overlap);
    const float int_spacing = apply_overlap(int_flow.width(), int_flow.height(), overlap);
    const float avg_spacing = 0.5f * (ext_spacing + int_spacing);
    return coord_t(scale_(avg_spacing));
}

coord_t PreciseWalls::calculate_perimeter_spacing(const Flow &flow, const Domain::FloatOrPercentage &overlap)
{
    const float spacing = apply_overlap(flow.width(), flow.height(), overlap);
    return coord_t(scale_(spacing));
}

Domain::FloatOrPercentage PreciseWalls::get_effective_external_overlap(const Domain::FloatOrPercentage &user_overlap,
                                                                       int                              perimeter_count)
{
    if (perimeter_count < 2)
        return Domain::FloatOrPercentage{Domain::Percentage{get_standard_overlap_percent()}};
    if (user_overlap.is_percentage() && user_overlap.percentage().value > 80.0)
        return Domain::FloatOrPercentage{Domain::Percentage{80.0}};
    return user_overlap;
}

Domain::FloatOrPercentage PreciseWalls::get_effective_perimeter_overlap(const Domain::FloatOrPercentage &user_overlap,
                                                                        int                              perimeter_count)
{
    if (perimeter_count < 3)
        return Domain::FloatOrPercentage{Domain::Percentage{get_standard_overlap_percent()}};
    if (user_overlap.is_percentage() && user_overlap.percentage().value > 80.0)
        return Domain::FloatOrPercentage{Domain::Percentage{80.0}};
    return user_overlap;
}

void PreciseWalls::enforce_exact_widths(std::vector<VariableWidthLines> &perimeters,
                                        coord_t                          ext_width,
                                        coord_t                          int_width,
                                        coord_t                          snap_precision)
{
    const coord_t snap_threshold = snap_precision / 2;

    for (auto &perimeter_level : perimeters) {
        for (auto &extrusion_line : perimeter_level) {
            const coord_t target_width = (extrusion_line.inset_idx == 0) ? ext_width : int_width;
            for (auto &junction : extrusion_line.junctions) {
                if (std::abs(junction.w - target_width) <= snap_threshold)
                    junction.w = target_width;
            }
        }
    }
}

} // namespace Slic3r::Athena
