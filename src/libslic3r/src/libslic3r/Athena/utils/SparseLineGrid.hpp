///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2018 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_UTILS_SPARSE_LINE_GRID_HPP
#define SLIC3R_ATHENA_UTILS_SPARSE_LINE_GRID_HPP

#include <cassert>
#include <functional>
#include <vector>

#include "SparseGrid.hpp"

namespace Slic3r::Athena {

template<class ElemT, class Locator>
class SparseLineGrid : public SparseGrid<ElemT>
{
public:
    using Elem = ElemT;

    SparseLineGrid(coord_t cell_size, size_t elem_reserve = 0U, float max_load_factor = 1.0f);

    void insert(const Elem &elem);

protected:
    using GridPoint = typename SparseGrid<ElemT>::GridPoint;
    Locator m_locator;
};

template<class ElemT, class Locator>
SparseLineGrid<ElemT, Locator>::SparseLineGrid(coord_t cell_size, size_t elem_reserve, float max_load_factor)
    : SparseGrid<ElemT>(cell_size, elem_reserve, max_load_factor)
{
}

template<class ElemT, class Locator>
void SparseLineGrid<ElemT, Locator>::insert(const Elem &elem)
{
    const std::pair<Point, Point> line = m_locator(elem);
    using GridMap                      = std::unordered_multimap<GridPoint, Elem, Domain::PointHash>;
    std::function<bool(GridMap *, const GridPoint)> process_cell_func_ = [&elem](GridMap *m_grid, const GridPoint grid_loc) {
        m_grid->emplace(grid_loc, elem);
        return true;
    };
    using namespace std::placeholders;
    GridMap                             *m_grid = &(this->m_grid);
    std::function<bool(const GridPoint)> process_cell_func(std::bind(process_cell_func_, m_grid, _1));

    SparseGrid<ElemT>::processLineCells(line, process_cell_func);
}

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_UTILS_SPARSE_LINE_GRID_HPP
