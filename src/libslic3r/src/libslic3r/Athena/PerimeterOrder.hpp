///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_PERIMETER_ORDER_HPP
#define SLIC3R_ATHENA_PERIMETER_ORDER_HPP

#include <cstddef>
#include <limits>
#include <vector>

#include "libslic3r/Athena/utils/ExtrusionLine.hpp"
#include "libslic3r/Polygon.hpp"

namespace Slic3r::Athena::PerimeterOrder {

struct PerimeterExtrusion
{
    explicit PerimeterExtrusion(const Athena::ExtrusionLine &extrusion,
                                const double                 area,
                                const Polygon               &polygon,
                                const BoundingBox           &bbox)
        : extrusion(extrusion), area(area), polygon(polygon), bbox(bbox)
    {
    }

    Athena::ExtrusionLine              extrusion;
    double                             area = 0;
    Polygon                            polygon;
    BoundingBox                        bbox;
    std::vector<PerimeterExtrusion *>  adjacent_perimeter_extrusions;
    size_t                             depth                      = std::numeric_limits<size_t>::max();
    PerimeterExtrusion                *nearest_external_perimeter = nullptr;
    uint16_t                           group_id                   = 0; // 1-based group ID (0 = unset)

    bool is_contour() const { return extrusion.is_contour(); }
    bool is_closed() const { return extrusion.is_closed; }
    bool is_external_perimeter() const { return extrusion.is_external_perimeter(); }
};

using PerimeterExtrusions = std::vector<PerimeterExtrusion>;

PerimeterExtrusions ordered_perimeter_extrusions(const Perimeters &perimeters, bool external_perimeters_first);

} // namespace Slic3r::Athena::PerimeterOrder

#endif // SLIC3R_ATHENA_PERIMETER_ORDER_HPP
