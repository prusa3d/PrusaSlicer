#include "Slic3r/Biz/Algorithms/FacetPainting.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/Model.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace Slic3r;
using namespace Slic3r::Biz::Algorithms;
using Domain::BoundingBox3d;
using Domain::FacetsAnnotationKind;
using Domain::Transform3d;
using Domain::Vec3d;
using Domain::TriangleSelector::TriangleStateType;

namespace {

constexpr double cube_edge = 20.;

struct PaintedCube
{
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    Domain::ModelVolume* volume =
        ModelObject::add_volume(object, TriangleMesh::make_cube(cube_edge, cube_edge, cube_edge));
    TriangleSelector selector{volume->mesh()};
    const Transform3d world_transform = Transform3d::Identity();

    /**
     * @brief Counts the facets of the mesh with the normal that have the state and are not split.
     */
    int count_whole_facets(const Vec3d& mesh_normal, const TriangleStateType state) const
    {
        const indexed_triangle_set& its = volume->mesh().its;
        const int facet_count           = static_cast<int>(its.indices.size());
        int whole_facet_count           = 0;
        for (int facet_index = 0; facet_index < facet_count; ++facet_index) {
            const Vec3d facet_normal =
                TriangleMesh::its_face_normal(its, facet_index).cast<double>();
            const TriangleSelector::Triangle& facet = selector.triangles()[facet_index];
            if (facet_normal.dot(mesh_normal) > 0.999
                && !facet.is_split()
                && facet.get_state() == state)
            {
                ++whole_facet_count;
            }
        }

        return whole_facet_count;
    }
};

} // namespace

TEST_CASE_METHOD(
    PaintedCube,
    "All facets are painted with one state",
    "[algorithms][facet-painting]"
)
{
    FacetPainting::paint_all_facets(selector, TriangleStateType::ENFORCER);

    CHECK(selector.num_facets(TriangleStateType::ENFORCER) == 12);
    CHECK_FALSE(selector.has_facets(TriangleStateType::NONE));

    SECTION("the state NONE removes the painting")
    {
        FacetPainting::paint_all_facets(selector, TriangleStateType::NONE);

        CHECK_FALSE(selector.has_facets(TriangleStateType::ENFORCER));
        CHECK(selector.num_facets(TriangleStateType::NONE) == 12);
    }
}

TEST_CASE_METHOD(
    PaintedCube,
    "Facets are painted by the direction of their normal",
    "[algorithms][facet-painting]"
)
{
    const indexed_triangle_set& its = volume->mesh().its;

    SECTION("the facets that point down")
    {
        FacetPainting::paint_facets_by_normal(
            selector,
            its,
            world_transform,
            -Vec3d::UnitZ(),
            30.,
            TriangleStateType::BLOCKER
        );

        CHECK(selector.num_facets(TriangleStateType::BLOCKER) == 2);
        CHECK(count_whole_facets(-Vec3d::UnitZ(), TriangleStateType::BLOCKER) == 2);
    }

    SECTION("a facet exactly at the largest angle is taken")
    {
        const std::vector<std::pair<double, int>> angles_and_triangle_counts{
            {0., 2},
            {90., 10},
            {180., 12},
        };
        for (const auto& [angle, triangle_count] : angles_and_triangle_counts) {
            selector.reset();
            FacetPainting::paint_facets_by_normal(
                selector,
                its,
                world_transform,
                -Vec3d::UnitZ(),
                angle,
                TriangleStateType::BLOCKER
            );
            INFO(angle);
            CHECK(selector.num_facets(TriangleStateType::BLOCKER) == triangle_count);
        }
    }

    SECTION("the angle is measured in world coordinates for a mesh scaled in one axis")
    {
        // The cube is tilted by 30 degrees and then stretched three times in Z. Its two
        // faces that look down are then 60 and about 79 degrees from the direction down.
        Transform3d stretched_transform = Transform3d::Identity();
        stretched_transform.scale(Vec3d(1., 1., 3.));
        stretched_transform.rotate(Eigen::AngleAxisd(std::numbers::pi / 6., Vec3d::UnitX()));

        const std::vector<std::pair<double, int>> angles_and_triangle_counts{
            {55., 0},
            {65., 2},
            {85., 4},
        };
        for (const auto& [angle, triangle_count] : angles_and_triangle_counts) {
            selector.reset();
            FacetPainting::paint_facets_by_normal(
                selector,
                its,
                stretched_transform,
                -Vec3d::UnitZ(),
                angle,
                TriangleStateType::BLOCKER
            );
            INFO(angle);
            CHECK(selector.num_facets(TriangleStateType::BLOCKER) == triangle_count);
        }
    }

    SECTION("an angle above 90 degrees takes the sides too")
    {
        FacetPainting::paint_facets_by_normal(
            selector,
            its,
            world_transform,
            -Vec3d::UnitZ(),
            100.,
            TriangleStateType::BLOCKER
        );

        CHECK(selector.num_facets(TriangleStateType::BLOCKER) == 10);
    }

    SECTION("the direction is in world coordinates, also for a rotated mesh")
    {
        // The mesh lies on its side, so its face with the normal along the negative Y axis
        // points down.
        Transform3d rotated_transform = Transform3d::Identity();
        rotated_transform.rotate(Eigen::AngleAxisd(std::numbers::pi / 2., Vec3d::UnitX()));

        FacetPainting::paint_facets_by_normal(
            selector,
            its,
            rotated_transform,
            -Vec3d::UnitZ(),
            30.,
            TriangleStateType::BLOCKER
        );

        CHECK(selector.num_facets(TriangleStateType::BLOCKER) == 2);
        CHECK(count_whole_facets(-Vec3d::UnitY(), TriangleStateType::BLOCKER) == 2);
    }
}

TEST_CASE_METHOD(
    PaintedCube,
    "A band between two heights is painted",
    "[algorithms][facet-painting]"
)
{
    constexpr double band_bottom = 5.;
    constexpr double band_top    = 10.;

    SECTION("with splitting the painted area is the band within the tolerance")
    {
        FacetPainting::paint_height_band(
            selector,
            world_transform,
            band_bottom,
            band_top,
            TriangleStateType::ENFORCER,
            true
        );

        // The painted area lies inside the band and misses about 0.1 mm at each edge at most.
        const BoundingBox3d painted_box =
            Domain::bounding_box(selector.get_facets(TriangleStateType::ENFORCER));
        CHECK(painted_box.min.z() >= band_bottom - 2e-3);
        CHECK(painted_box.min.z() <= band_bottom + 0.2);
        CHECK(painted_box.max.z() >= band_top - 0.2);
        CHECK(painted_box.max.z() <= band_top + 2e-3);
    }

    SECTION("without splitting every facet that touches the band is painted whole")
    {
        FacetPainting::paint_height_band(
            selector,
            world_transform,
            band_bottom,
            band_top,
            TriangleStateType::ENFORCER,
            false
        );

        CHECK(selector.num_facets(TriangleStateType::ENFORCER) == 8);
    }
}

TEST_CASE_METHOD(
    PaintedCube,
    "A face that lies on an edge of a band belongs to the band",
    "[algorithms][facet-painting]"
)
{
    // The cube lies on its side, is stretched and shifted, and its face with the normal along
    // the negative Y axis is on the bed.
    constexpr double stretch   = 1.37;
    Transform3d laid_transform = Transform3d::Identity();
    laid_transform.translate(Vec3d(5., 6., 0.));
    laid_transform.rotate(Eigen::AngleAxisd(std::numbers::pi / 2., Vec3d::UnitX()));
    laid_transform.scale(Vec3d(1., stretch, 1.));
    constexpr double world_height = stretch * cube_edge;

    SECTION("a band over the whole height paints every facet and splits none")
    {
        FacetPainting::paint_height_band(
            selector,
            laid_transform,
            0.,
            world_height,
            TriangleStateType::ENFORCER,
            true
        );

        CHECK(selector.num_facets(TriangleStateType::ENFORCER) == 12);
        CHECK_FALSE(selector.has_facets(TriangleStateType::NONE));
    }

    SECTION("a band from the bed paints the whole bottom face")
    {
        constexpr double band_top = 5.3;
        FacetPainting::paint_height_band(
            selector,
            laid_transform,
            0.,
            band_top,
            TriangleStateType::ENFORCER,
            true
        );

        CHECK(count_whole_facets(-Vec3d::UnitY(), TriangleStateType::ENFORCER) == 2);
        const BoundingBox3d painted_box = Domain::bounding_box(
            selector.get_facets(TriangleStateType::ENFORCER),
            laid_transform.cast<float>()
        );
        CHECK(std::abs(painted_box.min.z()) < 1e-4);
        CHECK(painted_box.max.z() >= band_top - 0.2);
        CHECK(painted_box.max.z() <= band_top + 2e-3);
    }
}

TEST_CASE_METHOD(
    PaintedCube,
    "A painting is stored only when it differs",
    "[algorithms][facet-painting]"
)
{
    Domain::FacetsAnnotation& annotation =
        volume->facets_annotation(FacetsAnnotationKind::FdmSupports);

    // A selector without painting is the same as a volume that was never painted.
    CHECK_FALSE(FacetPainting::set_painting(annotation, selector));
    CHECK(annotation.empty());

    FacetPainting::paint_all_facets(selector, TriangleStateType::ENFORCER);
    CHECK(FacetPainting::set_painting(annotation, selector));
    CHECK_FALSE(annotation.empty());
    CHECK_FALSE(FacetPainting::set_painting(annotation, selector));

    SECTION("a stored painting is read back by another selector")
    {
        TriangleSelector other_selector{volume->mesh()};
        other_selector.deserialize(annotation.get_data(), false);

        CHECK(other_selector.num_facets(TriangleStateType::ENFORCER) == 12);
    }
}
