///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2021 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_UTILS_SQUARE_GRID_HPP
#define SLIC3R_ATHENA_UTILS_SQUARE_GRID_HPP

#include <cassert>
#include <cinttypes>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "libslic3r/Point.hpp"
#include "libslic3r/libslic3r.h"

namespace Slic3r::Athena {

class SquareGrid
{
public:
    SquareGrid(const coord_t cell_size);

    coord_t getCellSize() const;

    using GridPoint    = Point;
    using grid_coord_t = coord_t;

    bool processLineCells(const std::pair<Point, Point> line, const std::function<bool(GridPoint)> &process_cell_func);
    bool processLineCells(const std::pair<Point, Point> line, const std::function<bool(GridPoint)> &process_cell_func) const;
    bool processNearby(const Point &query_pt, coord_t radius, const std::function<bool(const GridPoint &)> &process_func) const;

    GridPoint    toGridPoint(const Domain::Vec2big &point) const;
    grid_coord_t toGridCoord(const int64_t &coord) const;
    coord_t      toLowerCoord(const grid_coord_t &grid_coord) const;

protected:
    coord_t      cell_size;
    grid_coord_t nonzeroSign(grid_coord_t z) const;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_UTILS_SQUARE_GRID_HPP
