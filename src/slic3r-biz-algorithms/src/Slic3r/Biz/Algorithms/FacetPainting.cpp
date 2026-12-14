#include "Slic3r/Biz/Algorithms/FacetPainting.hpp"

#include <cmath>
#include <memory>
#include <numbers>

#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/BoundingBox.hpp"

namespace Slic3r::Biz::Algorithms::FacetPainting {

using Domain::Transform3d;
using Domain::Vec3d;
using Domain::Vec3f;

namespace {

// Far below the 0.1 mm that a band is painted to, and above the rounding error of heights.
constexpr double band_tolerance = 1e-3;
// A tolerance of the cosine of an angle, about one thousandth of a degree near 45 degrees.
constexpr double angle_tolerance = 1e-5;

} // namespace

void paint_all_facets(TriangleSelector& selector, const TriangleStateType state)
{
    // Removes all painting and all splits of the facets.
    selector.reset();
    if (state == TriangleStateType::NONE) {
        return;
    }

    const int facet_count = static_cast<int>(selector.triangles().size());
    for (int facet_index = 0; facet_index < facet_count; ++facet_index) {
        selector.set_facet(facet_index, state);
    }
}

void paint_facets_by_normal(
    TriangleSelector& selector,
    const indexed_triangle_set& its,
    const Transform3d& world_transform,
    const Vec3d& world_direction,
    const double maximal_angle_deg,
    const TriangleStateType state
)
{
    // A normal does not move to world coordinates as a point does. It needs the inverse transposed
    // matrix, otherwise the angle is wrong for an object that is scaled differently in each axis.
    const Eigen::Matrix3d normal_to_world = world_transform.linear().inverse().transpose();
    const Vec3d direction                 = world_direction.normalized();
    // The tolerance takes also a facet whose normal is exactly at the largest angle.
    const double smallest_dot_product =
        std::cos(maximal_angle_deg * std::numbers::pi / 180.) - angle_tolerance;

    const int facet_count = static_cast<int>(its.indices.size());
    for (int facet_index = 0; facet_index < facet_count; ++facet_index) {
        const Vec3d world_normal =
            (normal_to_world * TriangleMesh::its_face_normal(its, facet_index).cast<double>())
                .normalized();
        if (world_normal.dot(direction) >= smallest_dot_product) {
            selector.set_facet(facet_index, state);
        }
    }
}

void paint_height_band(
    TriangleSelector& selector,
    const Transform3d& world_transform,
    const double world_z_min,
    const double world_z_max,
    const TriangleStateType state,
    const bool split_facets
)
{
    if (selector.triangles().empty()) {
        return;
    }

    // The cursor compares heights in single precision. A face that lies exactly on an edge
    // of the band, as the bottom of an object on the bed does, would be in or out by a
    // rounding error. So the band is made a little wider on both sides.
    const double band_bottom = world_z_min - band_tolerance;
    const double band_top    = world_z_max + band_tolerance;

    // The cursor takes the band as a point of the mesh in the middle of the band
    // and the thickness of the band. It measures both in world coordinates.
    const Vec3d band_middle{0., 0., (band_bottom + band_top) / 2.};
    const Vec3f mesh_point_in_band_middle = (world_transform.inverse() * band_middle).cast<float>();
    std::unique_ptr<TriangleSelector::Cursor> band_cursor = std::make_unique<
        TriangleSelector::HeightRange>(
        mesh_point_in_band_middle,
        Domain::BoundingBox3d{},
        static_cast<float>(band_top - band_bottom),
        world_transform,
        TriangleSelector::ClippingPlane{}
    );

    Transform3d world_transform_without_offset = world_transform;
    world_transform_without_offset.translation().setZero();
    // The band cursor looks at every facet of the mesh, the start facet only has to exist.
    constexpr int start_facet_index = 0;
    selector.select_patch(
        start_facet_index,
        std::move(band_cursor),
        state,
        world_transform_without_offset,
        split_facets
    );
}

bool set_painting(Domain::FacetsAnnotation& annotation, const TriangleSelector& selector)
{
    Domain::TriangleSelector::TriangleSplittingData painting = selector.serialize();
    // The flags of the used states are left out of the comparison. A volume that was never
    // painted has none of them set, while a selector without painting sets the one of NONE.
    const Domain::TriangleSelector::TriangleSplittingData& stored_painting = annotation.get_data();
    if (painting.triangles_to_split == stored_painting.triangles_to_split
        && painting.bitstream == stored_painting.bitstream)
    {
        return false;
    }

    return annotation.set_data(std::move(painting));
}

} // namespace Slic3r::Biz::Algorithms::FacetPainting
