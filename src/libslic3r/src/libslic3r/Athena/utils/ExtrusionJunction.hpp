///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2020 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_UTILS_EXTRUSION_JUNCTION_HPP
#define SLIC3R_ATHENA_UTILS_EXTRUSION_JUNCTION_HPP

#include <vector>

#include "libslic3r/Point.hpp"

namespace Slic3r::Athena {

struct ExtrusionJunction
{
    Point   p;
    coord_t w;
    size_t  perimeter_index;

    ExtrusionJunction(const Point p, const coord_t w, const size_t perimeter_index)
        : p(p), w(w), perimeter_index(perimeter_index)
    {
    }

    bool operator==(const ExtrusionJunction &other) const
    {
        return p == other.p && w == other.w && perimeter_index == other.perimeter_index;
    }
};

inline Point operator-(const ExtrusionJunction &a, const ExtrusionJunction &b)
{
    return a.p - b.p;
}

inline const Point &make_point(const ExtrusionJunction &ej)
{
    return ej.p;
}

using LineJunctions      = std::vector<ExtrusionJunction>;
using ExtrusionJunctions = std::vector<ExtrusionJunction>;

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_UTILS_EXTRUSION_JUNCTION_HPP
