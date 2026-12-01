///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "PolylineStitcher.hpp"

#include "ExtrusionLine.hpp"
#include "Slic3r/Biz/Algorithms/PolygonsPointIndex.hpp"
#include "libslic3r/Polygon.hpp"

namespace Slic3r::Athena {

struct ExtrusionJunction;

using Slic3r::Biz::Algorithms::PathsPointIndex;

template<>
bool PolylineStitcher<VariableWidthLines, ExtrusionLine, ExtrusionJunction>::canReverse(
    const PathsPointIndex<VariableWidthLines> &ppi)
{
    return (*ppi.polygons)[ppi.poly_idx].is_odd;
}

template<>
bool PolylineStitcher<Polygons, Polygon, Point>::canReverse(const PathsPointIndex<Polygons> &)
{
    return true;
}

template<>
bool PolylineStitcher<VariableWidthLines, ExtrusionLine, ExtrusionJunction>::canConnect(
    const ExtrusionLine &a, const ExtrusionLine &b)
{
    return a.is_odd == b.is_odd;
}

template<>
bool PolylineStitcher<Polygons, Polygon, Point>::canConnect(const Polygon &, const Polygon &)
{
    return true;
}

template<>
bool PolylineStitcher<VariableWidthLines, ExtrusionLine, ExtrusionJunction>::isOdd(const ExtrusionLine &line)
{
    return line.is_odd;
}

template<>
bool PolylineStitcher<Polygons, Polygon, Point>::isOdd(const Polygon &)
{
    return false;
}

} // namespace Slic3r::Athena
