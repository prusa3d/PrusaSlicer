///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_MIN_WALL_LENGTH_HPP
#define SLIC3R_ATHENA_MIN_WALL_LENGTH_HPP

#include "libslic3r/libslic3r.h"

namespace Slic3r::Athena {

struct MinWallLength
{
    bool   percent       = true;
    double value         = 50.;
    bool   surface_layer = false;

    coord_t threshold(coord_t min_width) const
    {
        if (surface_layer)
            return min_width / 2;
        if (percent)
            return coord_t(double(min_width) * value / 100.);
        return coord_t(value);
    }
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_MIN_WALL_LENGTH_HPP
