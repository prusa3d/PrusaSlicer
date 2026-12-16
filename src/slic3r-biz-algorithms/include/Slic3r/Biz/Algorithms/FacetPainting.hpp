#pragma once

#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Domain/FacetsAnnotation.hpp"
#include "Slic3r/Domain/Types.hpp"

namespace Slic3r::Biz::Algorithms::FacetPainting {

/**
 * @brief Paints every facet of the mesh with one state.
 */
void paint_all_facets(TriangleSelector& selector, TriangleStateType state);

/**
 * @brief Paints the whole facets whose normal is within an angle from a direction, measured in
 * world coordinates also for an object that is scaled differently in each axis.
 *
 * @param its The mesh that the selector was made from.
 * @param world_transform The matrix from mesh coordinates to world coordinates.
 * @param world_direction A direction in world coordinates, it need not have the length one.
 * @param maximal_angle_deg The largest angle between the normal of a facet and the direction.
 */
void paint_facets_by_normal(
    TriangleSelector& selector,
    const indexed_triangle_set& its,
    const Domain::Transform3d& world_transform,
    const Domain::Vec3d& world_direction,
    double maximal_angle_deg,
    TriangleStateType state
);

/**
 * @brief Paints the part of the mesh between two heights in world coordinates, a face that lies
 * exactly at one of the two heights belongs to the band.
 *
 * @param world_transform The matrix from mesh coordinates to world coordinates.
 * @param split_facets True splits the triangles that cross an edge of the band, until
 * the painted area differs from the band by about 0.1 mm at most. False paints every
 * triangle that touches the band as a whole.
 */
void paint_height_band(
    TriangleSelector& selector,
    const Domain::Transform3d& world_transform,
    double world_z_min,
    double world_z_max,
    TriangleStateType state,
    bool split_facets
);

/**
 * @brief Stores the painting of the selector in the volume when it differs from the stored one.
 *
 * @return Whether the stored painting changed.
 */
bool set_painting(Domain::FacetsAnnotation& annotation, const TriangleSelector& selector);

} // namespace Slic3r::Biz::Algorithms::FacetPainting
