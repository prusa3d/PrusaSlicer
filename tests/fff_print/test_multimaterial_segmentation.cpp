#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <cmath>
#include <limits>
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
#include "libslic3r/ExtruderCandidates.hpp"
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

// Builds a closed rectangular prism subdivided along Z at each z in `zs` (ascending, >= 2 entries).
static Domain::TriangleMesh make_banded_box_mesh(double sx, double sy, const std::vector<double> &zs, double ox = 0.0, double oy = 0.0)
{
    const std::vector<Vec2d> sq{{ox, oy}, {ox + sx, oy}, {ox + sx, oy + sy}, {ox, oy + sy}};
    indexed_triangle_set its;
    for (double z : zs)
        for (const Vec2d &p : sq)
            its.vertices.emplace_back(float(p.x()), float(p.y()), float(z));
    const int bot_c = int(its.vertices.size());
    its.vertices.emplace_back(float(ox + 0.5 * sx), float(oy + 0.5 * sy), float(zs.front()));
    const int top_c = int(its.vertices.size());
    its.vertices.emplace_back(float(ox + 0.5 * sx), float(oy + 0.5 * sy), float(zs.back()));

    const int top_ring = int((zs.size() - 1) * 4);
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) % 4;
        its.indices.push_back({bot_c, j, i});
        its.indices.push_back({top_c, top_ring + i, top_ring + j});
        for (size_t b = 0; b + 1 < zs.size(); ++b) {
            const int r0 = int(b * 4);
            const int r1 = int((b + 1) * 4);
            its.indices.push_back({r0 + i, r0 + j, r1 + j});
            its.indices.push_back({r0 + i, r1 + j, r1 + i});
        }
    }
    return Biz::Algorithms::TriangleMesh::construct(std::move(its));
}

// Builds a closed two-tier stepped block: lower [0, w1]x[0, w1]x[0, z1], upper centered [o, o+w2]x[o, o+w2]x[z1, z2].
static Domain::TriangleMesh make_stepped_block_mesh(double w1, double z1, double w2, double z2)
{
    const double o = 0.5 * (w1 - w2);
    const std::vector<Vec2d> outer{{0, 0}, {w1, 0}, {w1, w1}, {0, w1}};
    const std::vector<Vec2d> inner{{o, o}, {o + w2, o}, {o + w2, o + w2}, {o, o + w2}};
    indexed_triangle_set its;
    // 0..3: outer z=0, 4..7: outer z=z1, 8..11: inner z=z1, 12..15: inner z=z2
    for (const Vec2d &p : outer) its.vertices.emplace_back(float(p.x()), float(p.y()), 0.f);
    for (const Vec2d &p : outer) its.vertices.emplace_back(float(p.x()), float(p.y()), float(z1));
    for (const Vec2d &p : inner) its.vertices.emplace_back(float(p.x()), float(p.y()), float(z1));
    for (const Vec2d &p : inner) its.vertices.emplace_back(float(p.x()), float(p.y()), float(z2));
    const int bot_c = 16;
    const int top_c = 17;
    its.vertices.emplace_back(float(0.5 * w1), float(0.5 * w1), 0.f);
    its.vertices.emplace_back(float(0.5 * w1), float(0.5 * w1), float(z2));

    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) % 4;
        // Bottom cap
        its.indices.push_back({bot_c, j, i});
        // Lower side walls
        its.indices.push_back({i, j, 4 + j});
        its.indices.push_back({i, 4 + j, 4 + i});
        // Shoulder at z=z1 (annulus between outer and inner)
        its.indices.push_back({4 + i, 4 + j, 8 + j});
        its.indices.push_back({4 + i, 8 + j, 8 + i});
        // Upper side walls
        its.indices.push_back({8 + i, 8 + j, 12 + j});
        its.indices.push_back({8 + i, 12 + j, 12 + i});
        // Top cap
        its.indices.push_back({top_c, 12 + i, 12 + j});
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

TEST_CASE("Paint depth defaults, registration, and min_walls normalization", "[MultiMaterialSegmentation]")
{
    TestConfig cfg{4, 0.4};
    CHECK(cfg.print.items.opt("mmu_segmented_region_depth_percent").get<Percentage>().get_abs_value(100.0) == 100.0);
    CHECK(cfg.print.items.opt("mmu_segmented_region_min_walls").get<int>() == 2);
    CHECK(cfg.print.items.opt("mmu_segmented_region_smooth_transition").get<bool>() == true);
    CHECK(cfg.print.items.opt("mmu_segmented_region_base_filament").get<int>() == 0);

    // Verify min_walls clamping (<2 -> 2, odd -> next even, >100 -> 100) in segmentation.
    auto paint_one_side = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        return (facet_normal(its, f).x() > 0.9f) ? TriangleStateType::Extruder2 : TriangleStateType::NONE;
    };
    cfg.print.items.opt("layer_height").set(0.2);
    cfg.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg.print.items.opt("mmu_segmented_region_smooth_transition").set(false);

    TestConfig cfg_0 = cfg;
    cfg_0.print.items.opt("mmu_segmented_region_min_walls").set(0);
    const auto seg_0 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 4.0), cfg_0, paint_one_side);

    TestConfig cfg_2 = cfg;
    cfg_2.print.items.opt("mmu_segmented_region_min_walls").set(2);
    const auto seg_2 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 4.0), cfg_2, paint_one_side);

    TestConfig cfg_100 = cfg;
    cfg_100.print.items.opt("mmu_segmented_region_min_walls").set(100);
    const auto seg_100 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 4.0), cfg_100, paint_one_side);

    TestConfig cfg_105 = cfg;
    cfg_105.print.items.opt("mmu_segmented_region_min_walls").set(105);
    const auto seg_105 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 4.0), cfg_105, paint_one_side);

    const size_t mid = seg_2.size() / 2;
    CHECK(std::abs(area_mm2(seg_0[mid][1]) - area_mm2(seg_2[mid][1])) < 0.5);
    CHECK(std::abs(area_mm2(seg_105[mid][1]) - area_mm2(seg_100[mid][1])) < 0.5);
}

TEST_CASE("Paint depth percentage limits side paint penetration with even wall-line floor", "[MultiMaterialSegmentation]")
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

    TestConfig cfg_0_w5 = cfg_0_w2;
    cfg_0_w5.print.items.opt("mmu_segmented_region_min_walls").set(5);
    const auto seg_0_w5 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_0_w5, paint_one_side);

    TestConfig cfg_0_w6 = cfg_0_w2;
    cfg_0_w6.print.items.opt("mmu_segmented_region_min_walls").set(6);
    const auto seg_0_w6 = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_0_w6, paint_one_side);

    const size_t mid    = seg_full.size() / 2;
    const double a_full = area_mm2(seg_full[mid][1]);
    const double a_15   = area_mm2(seg_15[mid][1]);
    const double a_0_w2 = area_mm2(seg_0_w2[mid][1]);
    const double a_0_w5 = area_mm2(seg_0_w5[mid][1]);
    const double a_0_w6 = area_mm2(seg_0_w6[mid][1]);

    CHECK(a_full > 80.0);
    CHECK(a_15 < a_full * 0.5);
    CHECK(a_0_w2 > 10.0);
    CHECK(a_0_w2 < a_15);
    CHECK(a_0_w6 > a_0_w2 * 2.0);
    // Odd min_walls=5 must normalize up to even 6.
    CHECK(std::abs(a_0_w5 - a_0_w6) < 0.5);
}

TEST_CASE("Paint depth overrides legacy max_width and ignores interlocking_depth, while interlocking_beam disables paint depth", "[MultiMaterialSegmentation]")
{
    auto paint_one_side = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        return (facet_normal(its, f).x() > 0.9f) ? TriangleStateType::Extruder2 : TriangleStateType::NONE;
    };

    TestConfig cfg_base{4, 0.4};
    cfg_base.print.items.opt("layer_height").set(0.2);
    cfg_base.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg_base.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg_base.print.items.opt("mmu_segmented_region_smooth_transition").set(false);
    const auto seg_base = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_base, paint_one_side);

    TestConfig cfg_legacy = cfg_base;
    cfg_legacy.print.items.opt("mmu_segmented_region_max_width").set(8.0);
    cfg_legacy.print.items.opt("mmu_segmented_region_interlocking_depth").set(4.0);
    const auto seg_legacy = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_legacy, paint_one_side);

    // Both even and odd layers must match cfg_base identically (legacy max_width & interlocking_depth ignored).
    const size_t even_z = 10;
    const size_t odd_z  = 11;
    CHECK(std::abs(area_mm2(seg_legacy[even_z][1]) - area_mm2(seg_base[even_z][1])) < 0.5);
    CHECK(std::abs(area_mm2(seg_legacy[odd_z][1]) - area_mm2(seg_base[odd_z][1])) < 0.5);

    // Enabling interlocking_beam disables paint depth limiting so Extruder 2 reaches deep into the center.
    TestConfig cfg_beam = cfg_base;
    cfg_beam.print.items.opt("interlocking_beam").set(true);
    const auto seg_beam = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg_beam, paint_one_side);
    CHECK(area_mm2(seg_beam[even_z][1]) > 80.0);
}

TEST_CASE("Fully painted layers omit hidden base core without smoothing and dome-taper with smoothing", "[MultiMaterialSegmentation]")
{
    auto paint_bottom_band = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (std::abs(n.z()) < 0.5f && c.z() < 6.0f)
            return TriangleStateType::Extruder2;
        return TriangleStateType::NONE;
    };

    TestConfig cfg_nosmooth{4, 0.4};
    cfg_nosmooth.print.items.opt("layer_height").set(0.2);
    cfg_nosmooth.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg_nosmooth.print.items.opt("mmu_segmented_region_smooth_transition").set(false);
    const auto seg_ns = run_mm_segmentation(make_banded_box_mesh(20.0, 20.0, {0.0, 6.0, 12.0}), cfg_nosmooth, paint_bottom_band);

    CHECK(area_mm2(seg_ns[15][1]) > 395.0);

    TestConfig cfg_smooth = cfg_nosmooth;
    cfg_smooth.print.items.opt("mmu_segmented_region_smooth_transition").set(true);
    const auto seg_sm = run_mm_segmentation(make_banded_box_mesh(20.0, 20.0, {0.0, 6.0, 12.0}), cfg_smooth, paint_bottom_band);

    CHECK(area_mm2(seg_sm[28][1]) < area_mm2(seg_ns[28][1]) - 50.0);
    CHECK(area_mm2(seg_sm[5][1]) > area_mm2(seg_sm[28][1]) + 50.0);
}

TEST_CASE("Smooth paint depth transition ramps side paint gradually at band edge", "[MultiMaterialSegmentation]")
{
    // Paint +X wall on bottom half (z < 6) with Extruder 2 at 40% depth; top half unpainted.
    auto paint_one_side_bottom = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (n.x() > 0.9f && c.z() < 6.0f)
            return TriangleStateType::Extruder2;
        return TriangleStateType::NONE;
    };

    TestConfig cfg_ns{4, 0.4};
    cfg_ns.print.items.opt("layer_height").set(0.2);
    cfg_ns.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{40.});
    cfg_ns.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg_ns.print.items.opt("mmu_segmented_region_smooth_transition").set(false);
    const auto seg_ns = run_mm_segmentation(make_banded_box_mesh(20.0, 20.0, {0.0, 6.0, 12.0}), cfg_ns, paint_one_side_bottom);

    TestConfig cfg_sm = cfg_ns;
    cfg_sm.print.items.opt("mmu_segmented_region_smooth_transition").set(true);
    const auto seg_sm = run_mm_segmentation(make_banded_box_mesh(20.0, 20.0, {0.0, 6.0, 12.0}), cfg_sm, paint_one_side_bottom);

    // Just below the z=6mm band edge (layer ~29), smoothing thins the side paint toward d_min compared to non-smooth.
    CHECK(area_mm2(seg_sm[28][1]) < area_mm2(seg_ns[28][1]) - 5.0);
    // Deeper inside the painted band (layer ~10), paint depth recovers toward the 40% target.
    CHECK(area_mm2(seg_sm[10][1]) > area_mm2(seg_sm[28][1]) + 5.0);
}

TEST_CASE("Vertically adjacent painted colors smooth independently while preserving zero-base stacks", "[MultiMaterialSegmentation]")
{
    // Bottom half (z < 6): +X painted Extruder 2, other 3 sides unpainted (base core exists).
    // Top half (z > 6): +X painted Extruder 3, other 3 sides unpainted.
    auto paint_two_colors_side = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (n.x() > 0.9f)
            return c.z() < 6.0f ? TriangleStateType::Extruder2 : TriangleStateType::Extruder3;
        return TriangleStateType::NONE;
    };

    TestConfig cfg_ns{4, 0.4};
    cfg_ns.print.items.opt("layer_height").set(0.2);
    cfg_ns.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{40.});
    cfg_ns.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg_ns.print.items.opt("mmu_segmented_region_smooth_transition").set(false);
    const auto seg_ns = run_mm_segmentation(make_banded_box_mesh(20.0, 20.0, {0.0, 6.0, 12.0}), cfg_ns, paint_two_colors_side);

    TestConfig cfg_sm = cfg_ns;
    cfg_sm.print.items.opt("mmu_segmented_region_smooth_transition").set(true);
    const auto seg_sm = run_mm_segmentation(make_banded_box_mesh(20.0, 20.0, {0.0, 6.0, 12.0}), cfg_sm, paint_two_colors_side);

    // Near the z=6mm color seam, Extruder 2 below (layer 28) and Extruder 3 above (layer 31) both thin toward d_min.
    CHECK(area_mm2(seg_sm[28][1]) < area_mm2(seg_ns[28][1]) - 5.0);
    CHECK(area_mm2(seg_sm[31][2]) < area_mm2(seg_ns[31][2]) - 5.0);

    // Zero-base stack: all 4 walls painted Extruder 2 below z=6 and Extruder 3 above z=6 (no base anywhere).
    auto paint_zero_base_stack = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (std::abs(n.z()) < 0.5f)
            return c.z() < 6.0f ? TriangleStateType::Extruder2 : TriangleStateType::Extruder3;
        return TriangleStateType::NONE;
    };
    const auto seg_zero = run_mm_segmentation(make_banded_box_mesh(20.0, 20.0, {0.0, 6.0, 12.0}), cfg_sm, paint_zero_base_stack);
    // No hidden Extruder 1 (index 0) base core should be injected on either side of the seam.
    CHECK(area_mm2(seg_zero[28][0]) < 1.0);
    CHECK(area_mm2(seg_zero[31][0]) < 1.0);
}

TEST_CASE("Step-contraction same_color_step_shield protects fully painted upper stage", "[MultiMaterialSegmentation]")
{
    // Lower tier 20x20x6: unpainted side walls, shoulder top at z=6 painted Extruder 2.
    // Upper tier 12x12 from z=6 to z=12: all 4 vertical walls painted Extruder 2 (fully painted upper stage!).
    auto paint_step = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (n.z() > 0.9f && c.z() < 7.0f)
            return TriangleStateType::Extruder2; // shoulder at z=6
        if (std::abs(n.z()) < 0.5f && c.z() > 6.0f)
            return TriangleStateType::Extruder2; // all upper walls
        return TriangleStateType::NONE;
    };

    TestConfig cfg{4, 0.4};
    cfg.print.items.opt("layer_height").set(0.2);
    cfg.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg.print.items.opt("mmu_segmented_region_smooth_transition").set(true);

    const auto seg = run_mm_segmentation(make_stepped_block_mesh(20.0, 6.0, 12.0, 12.0), cfg, paint_step);
    // First upper-tier layer above z=6 (around layer 31): same_color_step_shield (Fix #3) must prevent
    // the lower-tier base core from punching through the upper tier's same-color walls.
    const size_t upper_z = 32;
    REQUIRE(upper_z < seg.size());
    // Upper tier area is 12*12 = 144 mm^2; Extruder 2 must dominate it without base core bleeding through.
    CHECK(area_mm2(seg[upper_z][1]) > 130.0);
    CHECK(area_mm2(seg[upper_z][0]) < 15.0);
}

TEST_CASE("Paint base extruder override works for painted slot, dedicated unpainted slot, and ExtruderCandidates", "[MultiMaterialSegmentation]")
{
    // Default extruder is 3 (dark), while 3 side walls are painted Extruder 2 and 1 side wall is unpainted.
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

    // Case A: base_filament = 2 (already-painted slot)
    cfg.print.items.opt("mmu_segmented_region_base_filament").set(2);
    const auto seg_painted = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg, paint_three_sides, /*volume_extruder=*/3);
    const size_t mid = seg_painted.size() / 2;
    CHECK(area_mm2(seg_painted[mid][1]) > 300.0);

    // Case B: base_filament = 4 (dedicated unpainted filler slot not used on surface!)
    cfg.print.items.opt("mmu_segmented_region_base_filament").set(4);
    const auto seg_filler = run_mm_segmentation(make_box_mesh(20.0, 20.0, 6.0), cfg, paint_three_sides, /*volume_extruder=*/3);
    // Extruder 4 (index 3) must fill the interior core (> 250 mm^2 out of 400 mm^2).
    CHECK(area_mm2(seg_filler[mid][3]) > 250.0);

    // Case C: Verify get_extruder_candidates includes dedicated base_filament slot 4 (0-based index 3).
    Domain::Model model;
    Print print;
    std::vector<Domain::TriangleMesh> meshes;
    meshes.emplace_back(make_box_mesh(20.0, 20.0, 6.0));
    Test::init_print(std::move(meshes), print, model, cfg);
    Domain::ModelVolume *vol = model.objects.front()->volumes.front();
    Biz::Algorithms::TriangleSelector selector{vol->mesh()};
    for (int f = 0; f < int(vol->mesh().its.indices.size()); ++f) {
        if (auto st = paint_three_sides(vol->mesh().its, f); st != TriangleStateType::NONE)
            selector.set_facet(f, st);
    }
    vol->mm_segmentation_facets.set_data(selector.serialize());
    Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    bed_instance.model_instances.push_back(model.objects.front()->instances.front());
    const auto cands = Biz::Slicing::get_extruder_candidates(model, cfg, bed_instance, {});
    CHECK(std::find(cands.begin(), cands.end(), 3u) != cands.end());
}

TEST_CASE("Multi-island flat top cap does not flood unrelated islands and bevel regions stay disjoint", "[MultiMaterialSegmentation]")
{
    // Two disconnected 20x20x8 towers separated by 10 mm in X:
    // Tower A at x in [0, 20]: top face (z=8) painted Extruder 2, +X side painted Extruder 2.
    // Tower B at x in [30, 50]: only +X side painted Extruder 2, NO top painting!
    indexed_triangle_set its_a = Biz::Algorithms::TriangleMesh::its_make_cube(20.0, 20.0, 8.0);
    indexed_triangle_set its_b = Biz::Algorithms::TriangleMesh::its_make_cube(20.0, 20.0, 8.0);
    for (stl_vertex &v : its_b.vertices)
        v.x() += 30.f;
    const int base_v = int(its_a.vertices.size());
    for (const stl_vertex &v : its_b.vertices)
        its_a.vertices.push_back(v);
    for (const stl_triangle_vertex_indices &tri : its_b.indices)
        its_a.indices.push_back({tri[0] + base_v, tri[1] + base_v, tri[2] + base_v});

    auto paint_towers = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (c.x() < 25.0f && n.z() > 0.9f)
            return TriangleStateType::Extruder2; // Tower A top cap
        if (n.x() > 0.9f)
            return TriangleStateType::Extruder2; // +X side on both towers
        return TriangleStateType::NONE;
    };

    TestConfig cfg{4, 0.4};
    cfg.print.items.opt("layer_height").set(0.2);
    cfg.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg.print.items.opt("mmu_segmented_region_smooth_transition").set(true);

    const auto seg = run_mm_segmentation(Biz::Algorithms::TriangleMesh::construct(std::move(its_a)), cfg, paint_towers);
    REQUIRE(seg.size() >= 35);

    // Check layer just below top solid layers (~layer 34):
    // Tower B center (x ~ 40, y ~ 10 in centered object coords -> compute from bounding box) must remain Extruder 1 (base),
    // NOT flooded by Tower A's top cap bevel!
    const size_t check_z = seg.size() - 6;
    coord_t min_x = std::numeric_limits<coord_t>::max();
    coord_t max_x = std::numeric_limits<coord_t>::min();
    coord_t min_y = std::numeric_limits<coord_t>::max();
    coord_t max_y = std::numeric_limits<coord_t>::min();
    for (const ExPolygons &ext_polys : seg[check_z]) {
        for (const ExPolygon &ex : ext_polys) {
            const BoundingBox bb = get_extents(ex);
            if (!bb.defined) continue;
            min_x = std::min(min_x, bb.min.x());
            max_x = std::max(max_x, bb.max.x());
            min_y = std::min(min_y, bb.min.y());
            max_y = std::max(max_y, bb.max.y());
        }
    }
    // Tower B spans the right 20mm of the 50mm total X extent -> center is at min_x + 40/50 * (max_x - min_x).
    const Point tower_b_center(min_x + coord_t(0.8 * double(max_x - min_x)), (min_y + max_y) / 2);
    bool b_center_is_ext2 = false;
    bool b_center_is_ext1 = false;
    for (const ExPolygon &ex : seg[check_z][1])
        if (Biz::Algorithms::ExPolygon::contains(ex, tower_b_center))
            b_center_is_ext2 = true;
    for (const ExPolygon &ex : seg[check_z][0])
        if (Biz::Algorithms::ExPolygon::contains(ex, tower_b_center))
            b_center_is_ext1 = true;

    CHECK_FALSE(b_center_is_ext2);
    CHECK(b_center_is_ext1);

    // Verify pairwise disjointness between Extruder 1 and Extruder 2 on the beveled layer.
    const ExPolygons overlap = intersection_ex(seg[check_z][0], seg[check_z][1]);
    CHECK(area_mm2(overlap) < 0.05);
}

TEST_CASE("Local Voronoi MAT paint depth preserves base core across thin necks of wide dumbbells", "[MultiMaterialSegmentation]")
{
    // Build a dumbbell in XY: left bulb centered (-22, 0) R=16, right bulb (+22, 0) R=16,
    // connected by a narrow neck of half-width 2.5 mm (full width 5 mm) across x in [-10, 10].
    std::vector<Vec2d> ring;
    const double R = 16.0;
    const double neck_y = 2.5;
    const double cx = 22.0;
    const int arc_pts = 28;
    const double phi = std::asin(neck_y / R);
    for (int i = 0; i <= arc_pts; ++i) {
        double a = -(std::numbers::pi - phi) + (2.0 * (std::numbers::pi - phi)) * (double(i) / arc_pts);
        ring.emplace_back(cx + R * std::cos(a), R * std::sin(a));
    }
    for (int i = 0; i <= arc_pts; ++i) {
        double a = phi + (2.0 * std::numbers::pi - 2.0 * phi) * (double(i) / arc_pts);
        ring.emplace_back(-cx + R * std::cos(a), R * std::sin(a));
    }

    auto paint_neck = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (std::abs(n.z()) < 0.5f && std::abs(c.x()) < 10.0f)
            return TriangleStateType::Extruder2;
        return TriangleStateType::NONE;
    };

    TestConfig cfg{4, 0.4};
    cfg.print.items.opt("layer_height").set(0.2);
    cfg.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{20.});
    cfg.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg.print.items.opt("mmu_segmented_region_smooth_transition").set(false);

    const auto seg = run_mm_segmentation(make_prism_mesh(ring, 4.0), cfg, paint_neck);
    const size_t mid = seg.size() / 2;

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
    bool neck_center_base = false;
    for (const ExPolygon &ex : seg[mid][0]) {
        if (Slic3r::Biz::Algorithms::ExPolygon::contains(ex, neck_center)) {
            neck_center_base = true;
            break;
        }
    }
    CHECK(neck_center_base);
}

TEST_CASE("Paint depth smoothing is capped at 32 layers", "[MultiMaterialSegmentation]")
{
    // Wide 60x60 box (r_src ~ 29 mm -> uncapped dome would be ~58 layers at 0.2 mm)
    // Bottom 12 mm (60 layers) fully painted Extruder 2; top 4 mm (20 layers) unpainted.
    auto paint_bottom_tall = [](const indexed_triangle_set &its, int f) -> TriangleStateType {
        const Vec3f n = facet_normal(its, f);
        const Vec3f c = facet_centroid(its, f);
        if (std::abs(n.z()) < 0.5f && c.z() < 12.0f)
            return TriangleStateType::Extruder2;
        return TriangleStateType::NONE;
    };

    TestConfig cfg{4, 0.4};
    cfg.print.items.opt("layer_height").set(0.2);
    cfg.print.items.opt("mmu_segmented_region_depth_percent").set(Percentage{0.});
    cfg.print.items.opt("mmu_segmented_region_min_walls").set(2);
    cfg.print.items.opt("mmu_segmented_region_smooth_transition").set(true);

    const auto seg = run_mm_segmentation(make_banded_box_mesh(60.0, 60.0, {0.0, 12.0, 16.0}), cfg, paint_bottom_tall);
    REQUIRE(seg.size() >= 75);

    // Seam is around layer 60 (z = 12 mm).
    // Just below seam (layer 58): dome smoothing carves significant base core.
    CHECK(area_mm2(seg[58][0]) > 500.0);
    // More than 32 layers below seam (layer 20, 40 layers below seam): must be completely un-carved!
    CHECK(area_mm2(seg[20][0]) < 1.0);
    CHECK(area_mm2(seg[20][1]) > 3590.0);
}

TEST_CASE("Apply rejects out-of-range and disabled mmu_segmented_region_base_filament", "[MultiMaterialSegmentation]")
{
    using Biz::Slicing::ApplyStatus::InvalidData;
    using Biz::Slicing::ErrorCode;

    Print print{};
    Domain::Model model;
    TestConfig config{3};
    Test::init_print({Test::TestMesh::cube_20x20x20}, print, model, config);

    Domain::Bed bed{};
    Domain::BedInstance bed_instance{bed};
    bed_instance.model_instances = {model.objects.front()->instances.front()};
    auto hw_config       = Test::create_dummy_hw_config(config.tool.size());
    auto preset_metadata = Test::create_dummy_selected_preset_metadata(hw_config);
    auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);

    // Out-of-range slot 4 on 3-extruder printer
    config.print.items.opt("mmu_segmented_region_base_filament").set(4);
    auto result = print.update(
        model, config, bed_instance, preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config));
    REQUIRE(std::holds_alternative<InvalidData>(result.status));
    const auto &errors = std::get<InvalidData>(result.status).errors;
    REQUIRE(errors.size() == 1);
    CHECK(errors.front().code == ErrorCode::InvalidExtruders);
    CHECK_THAT(errors.front().item_keys, Catch::Matchers::Contains(std::vector<std::string>{"mmu_segmented_region_base_filament"}));

    // Disabled tool slot 2 (0-based index 1 disabled)
    config.print.items.opt("mmu_segmented_region_base_filament").set(2);
    preset_metadata.enabled_extruders = {true, false, true};
    result = print.update(
        model, config, bed_instance, preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config));
    REQUIRE(std::holds_alternative<InvalidData>(result.status));
    CHECK(std::get<InvalidData>(result.status).errors.front().code == ErrorCode::InvalidExtruders);
    CHECK_THAT(std::get<InvalidData>(result.status).errors.front().item_keys,
               Catch::Matchers::Contains(std::vector<std::string>{"mmu_segmented_region_base_filament"}));
}
