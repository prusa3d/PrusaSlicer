#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/MultiMaterialSegmentation.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/libslic3r.h"
#include "test_data.hpp"

using namespace Slic3r;
using Domain::Percentage;
using Domain::TriangleSelector::TriangleStateType;
using Test::TestConfig;

namespace {

static double area_mm2(const ExPolygons &polys)
{
    double a = 0.0;
    for (const ExPolygon &ex : polys)
        a += Slic3r::Biz::Algorithms::ExPolygon::area(ex);
    return a * unscale<double>(1.0) * unscale<double>(1.0);
}

static Domain::TriangleMesh make_box_mesh(double sx, double sy, double sz, double ox = 0.0, double oy = 0.0, double oz = 0.0)
{
    indexed_triangle_set its = Biz::Algorithms::TriangleMesh::its_make_cube(sx, sy, sz);
    for (stl_vertex &v : its.vertices) {
        v.x() += float(ox);
        v.y() += float(oy);
        v.z() += float(oz);
    }
    return Biz::Algorithms::TriangleMesh::construct(std::move(its));
}

// Builds a closed 2D-extruded prism mesh from a CCW 2D polygon in mm (Z in [0, height]).
static Domain::TriangleMesh make_prism_mesh(const std::vector<Vec2d> &ring, double height)
{
    const size_t n = ring.size();
    indexed_triangle_set its;
    its.vertices.reserve(2 * n + 2);
    Vec2d center(0.0, 0.0);
    for (const Vec2d &p : ring)
        center += p;
    center /= double(n);

    for (const Vec2d &p : ring)
        its.vertices.emplace_back(float(p.x()), float(p.y()), 0.f);
    for (const Vec2d &p : ring)
        its.vertices.emplace_back(float(p.x()), float(p.y()), float(height));
    const int bot_c = int(2 * n);
    const int top_c = int(2 * n + 1);
    its.vertices.emplace_back(float(center.x()), float(center.y()), 0.f);
    its.vertices.emplace_back(float(center.x()), float(center.y()), float(height));

    for (size_t i = 0; i < n; ++i) {
        const int i0 = int(i);
        const int i1 = int((i + 1) % n);
        const int t0 = int(n + i);
        const int t1 = int(n + (i + 1) % n);
        its.indices.push_back({bot_c, i1, i0});
        its.indices.push_back({top_c, t0, t1});
        its.indices.push_back({i0, i1, t1});
        its.indices.push_back({i0, t1, t0});
    }
    return Biz::Algorithms::TriangleMesh::construct(std::move(its));
}

// Helper: slices `mesh` with painted facets through full PrintObject::slice()
// (which runs apply_mm_segmentation()) and returns per-layer, per-0-based-extruder ExPolygons.
static std::vector<std::vector<ExPolygons>> run_mm_segmentation(
    Domain::TriangleMesh mesh,
    const TestConfig &config,
    const std::function<TriangleStateType(const indexed_triangle_set &, int)> &paint_fn,
    int volume_extruder = 1)
{
    Domain::Model model;
    Print print;
    std::vector<Domain::TriangleMesh> meshes;
    meshes.emplace_back(std::move(mesh));
    Test::init_print(std::move(meshes), print, model, config);

    Domain::ModelObject *obj = model.objects.front();
    Domain::ModelVolume *vol = obj->volumes.front();
    if (volume_extruder > 1) {
        vol->volume_settings.overrides.set("extruder", volume_extruder);
    }

    Biz::Algorithms::TriangleSelector selector{vol->mesh()};
    const indexed_triangle_set &its = vol->mesh().its;
    for (int f = 0; f < int(its.indices.size()); ++f) {
        const TriangleStateType st = paint_fn(its, f);
        if (st != TriangleStateType::NONE)
            selector.set_facet(f, st);
    }
    vol->mm_segmentation_facets.set_data(selector.serialize());

    // Re-apply model with painted facets and run full PrintObject::slice() (includes apply_mm_segmentation).
    Print print2;
    const auto preset_metadata = Test::create_dummy_selected_preset_metadata(config.hw_config);
    const auto gcode_metadata  = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
    Domain::Bed model_bed;
    Domain::BedInstance bed_instance{model_bed};
    for (Domain::ModelObject *o : model.objects)
        for (Domain::ModelInstance *inst : o->instances)
            bed_instance.model_instances.push_back(inst);
    const auto result = print2.update(
        model,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(gcode_metadata, preset_metadata, config));
    REQUIRE_FALSE(std::holds_alternative<Biz::Slicing::ApplyStatus::InvalidData>(result.status));
    REQUIRE(print2.objects().size() == 1);
    PrintObject *po = const_cast<PrintObject *>(print2.objects().front());
    po->slice();

    const size_t num_ext = std::max<size_t>(size_t(config.hw_config.material_slot_count()), 4);
    std::vector<std::vector<ExPolygons>> out(po->layers().size(), std::vector<ExPolygons>(num_ext));
    for (size_t z = 0; z < po->layers().size(); ++z) {
        for (const LayerRegion *lr : po->layers()[z]->regions()) {
            if (lr->slices().empty())
                continue;
            const int ext_1based = lr->region().config().get<int>("perimeter_extruder");
            if (ext_1based >= 1 && size_t(ext_1based) <= num_ext) {
                for (const Surface &surf : lr->slices().surfaces)
                    out[z][size_t(ext_1based - 1)].push_back(surf.expolygon);
            }
        }
    }
    return out;
}

static Vec3f facet_normal(const indexed_triangle_set &its, int f)
{
    const auto &tri = its.indices[f];
    const Vec3f a = its.vertices[tri[0]];
    const Vec3f b = its.vertices[tri[1]];
    const Vec3f c = its.vertices[tri[2]];
    Vec3f n = (b - a).cross(c - a);
    const float len = n.norm();
    return len > 1e-6f ? Vec3f(n / len) : Vec3f(Vec3f::Zero());
}

static Vec3f facet_centroid(const indexed_triangle_set &its, int f)
{
    const auto &tri = its.indices[f];
    return (its.vertices[tri[0]] + its.vertices[tri[1]] + its.vertices[tri[2]]) / 3.f;
}

} // namespace

TEST_CASE("Paint depth defaults and config registration", "[MultiMaterialSegmentation]")
{
    TestConfig cfg{4, 0.4};
    CHECK(cfg.print.items.opt("mmu_segmented_region_depth_percent").get<Percentage>().get_abs_value(100.0) == 100.0);
    CHECK(cfg.print.items.opt("mmu_segmented_region_min_walls").get<int>() == 2);
    CHECK(cfg.print.items.opt("mmu_segmented_region_smooth_transition").get<bool>() == true);
    CHECK(cfg.print.items.opt("mmu_segmented_region_base_filament").get<int>() == 0);
}

TEST_CASE("Paint depth percentage limits side paint penetration with minimum wall floor", "[MultiMaterialSegmentation]")
{
    auto paint_one_side = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        return (facet_normal(its, f).x() > 0.9f) ? TriangleStateType::Extruder2 : TriangleStateType::NONE;
    };

    TestConfig cfg_full{4, 0.4};
    cfg_full.print.items.opt("layer_height").set(0.2);
    cfg_full.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{100.});
    cfg_full.print.items.opt("mmu_segmented_region_smooth_transition").set(false);
    const auto seg_full = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_full, paint_one_side);

    TestConfig cfg_15 = cfg_full;
    cfg_15.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{15.});
    cfg_15.print.items.opt("mmu_segmented_region_min_walls").set(2);
    const auto seg_15 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_15, paint_one_side);

    TestConfig cfg_0_w2 = cfg_full;
    cfg_0_w2.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg_0_w2.print.items.opt("mmu_segmented_region_min_walls").set(2);
    const auto seg_0_w2 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_0_w2, paint_one_side);

    TestConfig cfg_0_w6 = cfg_0_w2;
    cfg_0_w6.print.items.opt("mmu_segmented_region_min_walls").set(6);
    const auto seg_0_w6 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_0_w6, paint_one_side);

    const size_t mid = seg_full.size() / 2;
    const double a_full = area_mm2(seg_full[mid][1]);
    const double a_15   = area_mm2(seg_15[mid][1]);
    const double a_0_w2 = area_mm2(seg_0_w2[mid][1]);
    const double a_0_w6 = area_mm2(seg_0_w6[mid][1]);

    CHECK(a_full > 80.0);
    CHECK(a_15 < a_full * 0.5);
    CHECK(a_0_w2 > 10.0);
    CHECK(a_0_w2 < a_15);
    CHECK(a_0_w6 > a_0_w2 * 2.0);
}

TEST_CASE("Fully painted layers omit hidden base core without smoothing and dome-taper with smoothing", "[MultiMaterialSegmentation]")
{
    // Bottom half (z < 6 mm) fully painted on all 4 vertical walls with Extruder 2; upper half unpainted.
    auto paint_bottom_band = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (std::abs(n.z()) < 0.5f && c.z() < 6.0f)
            return TriangleStateType::Extruder2;
        return TriangleStateType::NONE;
    };

    // Build two stacked 20x20x6 boxes combined into one closed mesh by using a subdivided box (two stacked rings).
    indexed_triangle_set its;
    auto add_band_mesh = [&]() -> Domain::TriangleMesh {
        // 20x20 prism with explicit z=0, z=6, z=12 rings so bottom half facets are cleanly separated.
        const std::vector<Vec2d> sq{{0, 0}, {20, 0}, {20, 20}, {0, 20}};
        const std::vector<double> zs{0.0, 6.0, 12.0};
        for (double z : zs)
            for (const Vec2d &p : sq)
                its.vertices.emplace_back(float(p.x()), float(p.y()), float(z));
        its.vertices.emplace_back(10.f, 10.f, 0.f);  // 12
        its.vertices.emplace_back(10.f, 10.f, 12.f); // 13
        for (int i = 0; i < 4; ++i) {
            int j = (i + 1) % 4;
            its.indices.push_back({12, j, i});
            its.indices.push_back({13, 8 + i, 8 + j});
            for (int b = 0; b < 2; ++b) {
                int r0 = b * 4;
                int r1 = (b + 1) * 4;
                its.indices.push_back({r0 + i, r0 + j, r1 + j});
                its.indices.push_back({r0 + i, r1 + j, r1 + i});
            }
        }
        return Biz::Algorithms::TriangleMesh::construct(std::move(its));
    };

    TestConfig cfg_nosmooth{4, 0.4};
    cfg_nosmooth.print.items.opt("layer_height").set(0.2);
    cfg_nosmooth.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg_nosmooth.print.items.opt("mmu_segmented_region_smooth_transition").set(false);
    const auto seg_ns = run_mm_segmentation(add_band_mesh(), cfg_nosmooth, paint_bottom_band);

    // On a fully painted bottom layer (z ~ 3mm -> layer ~15), without smoothing Extruder 2 occupies full 400 mm^2.
    CHECK(area_mm2(seg_ns[15][1]) > 395.0);

    its = indexed_triangle_set{};
    TestConfig cfg_smooth = cfg_nosmooth;
    cfg_smooth.print.items.opt("mmu_segmented_region_smooth_transition").set(true);
    const auto seg_sm = run_mm_segmentation(add_band_mesh(), cfg_smooth, paint_bottom_band);

    // Just below the z=6mm seam (layer ~28), dome smoothing carves an interior base core, tapering back toward full paint deeper down.
    CHECK(area_mm2(seg_sm[28][1]) < area_mm2(seg_ns[28][1]) - 50.0);
    CHECK(area_mm2(seg_sm[5][1]) > area_mm2(seg_sm[28][1]) + 50.0);
}

TEST_CASE("Paint base extruder overrides interior base color for dark-default painted models", "[MultiMaterialSegmentation]")
{
    // Default extruder is 3 (dark), while 3 side walls are painted Extruder 2 (skin) and 1 side wall is unpainted.
    auto paint_three_sides = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        if (std::abs(n.z()) < 0.5f && n.x() < 0.5f)
            return TriangleStateType::Extruder2;
        return TriangleStateType::NONE;
    };

    TestConfig cfg{4, 0.4};
    cfg.print.items.opt("layer_height").set(0.2);
    cfg.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg.print.items.opt("mmu_segmented_region_smooth_transition").set(false);
    cfg.print.items.opt("mmu_segmented_region_base_filament").set(2);

    const auto seg = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg, paint_three_sides, /*volume_extruder=*/3);
    const size_t mid = seg.size() / 2;
    // Extruder 2 (index 1) must occupy the vast majority of the interior core (> 300 mm^2 out of 400 mm^2).
    CHECK(area_mm2(seg[mid][1]) > 300.0);
}

TEST_CASE("Local Voronoi MAT paint depth preserves base core across thin necks of wide dumbbells", "[MultiMaterialSegmentation]")
{
    // Build a dumbbell in XY: left bulb centered (-22, 0) R=16, right bulb (+22, 0) R=16,
    // connected by a narrow neck of half-width 2.5 mm (full width 5 mm) across x in [-10, 10].
    std::vector<Vec2d> ring;
    const double R = 16.0;
    const double neck_y = 2.5;
    const double cx = 22.0;
    const double theta0 = std::asin(neck_y / R);
    const int arc_pts = 28;
    // Right bulb CCW from +theta0 to 2*pi - theta0
    for (int i = 0; i <= arc_pts; ++i) {
        double a = theta0 + (2.0 * std::numbers::pi - 2.0 * theta0) * (double(i) / arc_pts);
        ring.emplace_back(cx + R * std::cos(a), R * std::sin(a));
    }
    // Left bulb CCW from -theta0 to -(2*pi - theta0) -> actually from pi - theta0 around to pi + theta0
    // Connect bottom neck from right bulb (-theta0) to left bulb (pi + theta0) -> wait CCW:
    // Right bulb CCW goes from -theta0 -> +pi/2 -> ... wait!
    // Let's trace CCW cleanly:
    ring.clear();
    // 1. Right bulb: angle from -theta0 counter-clockwise through 0 to +theta0? No, that's the short side!
    // Long outer arc of right bulb goes CCW from -(pi - theta0) through 0 to +(pi - theta0).
    const double phi = std::asin(neck_y / R);
    for (int i = 0; i <= arc_pts; ++i) {
        double a = -(std::numbers::pi - phi) + (2.0 * (std::numbers::pi - phi)) * (double(i) / arc_pts);
        ring.emplace_back(cx + R * std::cos(a), R * std::sin(a));
    }
    // 2. Top neck edge goes from right bulb top-left to left bulb top-right, then left bulb outer arc CCW from phi to 2*pi - phi.
    for (int i = 0; i <= arc_pts; ++i) {
        double a = phi + (2.0 * std::numbers::pi - 2.0 * phi) * (double(i) / arc_pts);
        ring.emplace_back(-cx + R * std::cos(a), R * std::sin(a));
    }

    // Paint the entire neck side walls (|x| < 10) with Extruder 2 while bulbs remain unpainted (Extruder 1).
    auto paint_neck = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (std::abs(n.z()) < 0.5f && std::abs(c.x()) < 10.0f)
            return TriangleStateType::Extruder2;
        return TriangleStateType::NONE;
    };

    TestConfig cfg{4, 0.4};
    cfg.print.items.opt("layer_height").set(0.2);
    // 20% of R=16 is 3.2 mm > neck half-width 2.5 mm! Uniform global-R_max would sever the neck core completely;
    // local Voronoi MAT keeps the neck floored at d_min (~0.86 mm), leaving a continuous base core across x = 0.
    cfg.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{20.});
    cfg.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg.print.items.opt("mmu_segmented_region_smooth_transition").set(false);

    const auto seg = run_mm_segmentation(make_prism_mesh(ring, 4.0), cfg, paint_neck);
    const size_t mid = seg.size() / 2;

    // Check that the center of the neck is NOT covered by Extruder 2 (index 1) — i.e., base core survives!
    coord_t min_x = std::numeric_limits<coord_t>::max();
    coord_t max_x = std::numeric_limits<coord_t>::min();
    coord_t min_y = std::numeric_limits<coord_t>::max();
    coord_t max_y = std::numeric_limits<coord_t>::min();
    bool has_any = false;
    for (const ExPolygons &ext_polys : seg[mid]) {
        for (const ExPolygon &ex : ext_polys) {
            const BoundingBox bb = get_extents(ex);
            if (!bb.defined)
                continue;
            has_any = true;
            min_x = std::min(min_x, bb.min.x());
            max_x = std::max(max_x, bb.max.x());
            min_y = std::min(min_y, bb.min.y());
            max_y = std::max(max_y, bb.max.y());
        }
    }
    REQUIRE(has_any);
    const Point neck_center((min_x + max_x) / 2, (min_y + max_y) / 2);
    bool neck_center_painted = false;
    for (const ExPolygon &ex : seg[mid][1]) {
        if (Slic3r::Biz::Algorithms::ExPolygon::contains(ex, neck_center)) {
            neck_center_painted = true;
            break;
        }
    }
    CHECK_FALSE(neck_center_painted);
    // Also verify Extruder 1 (base) actually covers the neck center!
    bool neck_center_base = false;
    for (const ExPolygon &ex : seg[mid][0]) {
        if (Slic3r::Biz::Algorithms::ExPolygon::contains(ex, neck_center)) {
            neck_center_base = true;
            break;
        }
    }
    CHECK(neck_center_base);
}
