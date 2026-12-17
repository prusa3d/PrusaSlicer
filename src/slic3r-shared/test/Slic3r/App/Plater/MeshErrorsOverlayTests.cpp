#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/MeshErrorsOverlay.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"

#include <algorithm>

using namespace Slic3r;

namespace TriMesh = Slic3r::Biz::Algorithms::TriangleMesh;

TEST_CASE("Open edges contrast with the color of their mesh", "[MeshErrors]")
{
    using Domain::ColorRGBA;
    using App::Plater::open_edges_color;

    SECTION("The colors of the volumes in the scene")
    {
        // The default color of a model part and the color of a selected one.
        CHECK(open_edges_color({1.0f, 0.5f, 0.0f, 1.0f}) == ColorRGBA::BLUE());
        CHECK(open_edges_color(ColorRGBA::GREEN()) == ColorRGBA::MAGENTA());
        CHECK(open_edges_color(ColorRGBA::RED()) == ColorRGBA::CYAN());
    }

    SECTION("The colors without a hue")
    {
        CHECK(open_edges_color(ColorRGBA::WHITE()) == ColorRGBA::BLACK());
        CHECK(open_edges_color(ColorRGBA::BLACK()) == ColorRGBA::WHITE());
        CHECK(open_edges_color(ColorRGBA::LIGHT_GRAY()) == ColorRGBA::BLACK());
        CHECK(open_edges_color(ColorRGBA::DARK_GRAY()) == ColorRGBA::WHITE());
        CHECK(open_edges_color(ColorRGBA::GRAY()) == ColorRGBA::BLACK());
    }

    SECTION("The lines of a transparent volume are opaque")
    {
        CHECK(open_edges_color({1.0f, 1.0f, 0.2f, 0.5f}) == ColorRGBA::BLUE());
    }
}

TEST_CASE("Open edges of a mesh as lines", "[MeshErrors]")
{
    indexed_triangle_set its = TriMesh::its_make_cube(20, 20, 20);

    SECTION("A closed mesh has no open edges")
    {
        const Domain::TriangleMesh mesh{its, TriMesh::calculate_stats(its)};
        CHECK(App::Plater::open_edges_lines(mesh).empty());
    }

    SECTION("A hole is outlined by the edges of the missing triangle")
    {
        const stl_triangle_vertex_indices missing = its.indices.back();
        its.indices.pop_back();
        const Domain::TriangleMesh mesh{its, TriMesh::calculate_stats(its)};

        const std::vector<Domain::Vec3f> lines = App::Plater::open_edges_lines(mesh);
        REQUIRE(lines.size() == 6);

        const std::vector<Domain::Vec3f> corners{
            its.vertices[missing[0]],
            its.vertices[missing[1]],
            its.vertices[missing[2]]
        };
        const auto is_corner = [&corners](const Domain::Vec3f& point)
        { return std::find(corners.begin(), corners.end(), point) != corners.end(); };
        for (size_t i = 0; i < lines.size(); i += 2) {
            CHECK(is_corner(lines[i]));
            CHECK(is_corner(lines[i + 1]));
            CHECK(lines[i] != lines[i + 1]);
        }
    }
}
