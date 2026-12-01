///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_PRECISE_WALLS_HPP
#define SLIC3R_ATHENA_PRECISE_WALLS_HPP

#include <cmath>
#include <vector>

#include "Slic3r/Domain/Types.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/libslic3r.h"

namespace Slic3r::Athena {

struct ExtrusionLine;
using VariableWidthLines = std::vector<ExtrusionLine>;

class PreciseWalls
{
public:
    static coord_t calculate_external_spacing(const Flow                      &ext_flow,
                                              const Flow                      &int_flow,
                                              const Domain::FloatOrPercentage &overlap);

    static coord_t calculate_perimeter_spacing(const Flow                      &flow,
                                               const Domain::FloatOrPercentage &overlap);

    static constexpr double get_standard_overlap_percent()
    {
        return (1.0 - 0.25 * M_PI) * 50.0;
    }

    static void enforce_exact_widths(std::vector<VariableWidthLines> &perimeters,
                                     coord_t                          ext_width,
                                     coord_t                          int_width,
                                     coord_t                          snap_precision = 10000);

    static Domain::FloatOrPercentage get_effective_external_overlap(const Domain::FloatOrPercentage &user_overlap,
                                                                    int                              perimeter_count);

    static Domain::FloatOrPercentage get_effective_perimeter_overlap(const Domain::FloatOrPercentage &user_overlap,
                                                                     int                              perimeter_count);

private:
    static float apply_overlap(float width, float height, const Domain::FloatOrPercentage &overlap);
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_PRECISE_WALLS_HPP
