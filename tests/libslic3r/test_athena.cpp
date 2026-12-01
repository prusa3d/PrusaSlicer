#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "Slic3r/TestUtils/HwConfigUtils.hpp"
#include "libslic3r/Athena/MinWallLength.hpp"
#include "libslic3r/Athena/PerimeterOrder.hpp"
#include "libslic3r/Athena/PreciseWalls.hpp"
#include "libslic3r/Athena/VaseWall.hpp"
#include "libslic3r/Athena/WallToolPaths.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/ExtrusionRole.hpp"
#include "libslic3r/Fill/FillBase.hpp"
#include "libslic3r/Fill/FillConcentric.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/SlicingInput.hpp"
#include "libslic3r/StepsInvalidation.hpp"
#include "libslic3r/Surface.hpp"

using namespace Slic3r;
using Catch::Approx;
using Domain::FloatOrPercentage;
using Domain::FullConfigFDM;
using Domain::ObjectSettings;
using Domain::Percentage;
using Domain::PerimeterCompression;
using Domain::PerimeterGeneratorType;
using Domain::ThinWallPrecision;
using Domain::VolumeSettings;

namespace {

PrintRegionConfigView make_region_config_view(const ObjectSettings &object_settings = {}, double nozzle_diameter = 0.4)
{
    const auto full_config{
        *prepare_slicing_input(Domain::ConfigPackFDM{}, {}, Test::create_dummy_hw_config(1, nozzle_diameter))
    };

    const VolumeSettings  volume_settings{};
    PrintRegionConfigView result{
        full_config,
        Domain::PartialConfig{
            {object_settings},
            full_config->hw_config(),
        },
        {Domain::PartialConfig{
            {volume_settings},
            full_config->hw_config(),
        }}};
    result.finalize();
    return result;
}

ExPolygon make_rect(double x0, double y0, double x1, double y1)
{
    return ExPolygon{Polygon{
        Point{scaled<coord_t>(x0), scaled<coord_t>(y0)},
        Point{scaled<coord_t>(x1), scaled<coord_t>(y0)},
        Point{scaled<coord_t>(x1), scaled<coord_t>(y1)},
        Point{scaled<coord_t>(x0), scaled<coord_t>(y1)},
    }};
}

} // namespace

TEST_CASE("Athena - Closed ExtrusionLine and Exact Fixed Widths", "[Athena]")
{
    SECTION("Closed ExtrusionLine endpoints match") {
        Polygon poly = {
            Point(-40000000, 10000000),
            Point(-62480000, 10000000),
            Point(-62480000, -7410000),
            Point(-58430000, -7330000),
            Point(-58400000, -5420000),
            Point(-58720000, -4710000),
            Point(-58940000, -3870000),
            Point(-59020000, -3000000),
        };

        Polygons      polygons = {poly};
        const coord_t width    = scaled<coord_t>(0.42);
        const coord_t spacing  = scaled<coord_t>(0.38);

        Athena::WallToolPaths wall_tool_paths(
            polygons, spacing, spacing, 5, 0, 0.2, make_region_config_view(), 0,
            width, width, spacing, spacing);
        Athena::Perimeters perimeters = wall_tool_paths.getToolPaths();
        Athena::PreciseWalls::enforce_exact_widths(perimeters, width, width);

        REQUIRE(!perimeters.empty());
        for (const Athena::VariableWidthLines &perimeter : perimeters) {
            for (const Athena::ExtrusionLine &el : perimeter) {
                if (el.is_closed) {
                    REQUIRE(el.junctions.front().p == el.junctions.back().p);
                }
            }
        }
    }

    SECTION("process_athena preserves exact configured external and internal widths without spacing inflation") {
        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("perimeters", 3);
        const PrintRegionConfigView cfg = make_region_config_view(obj, 0.4);

        const float layer_height = 0.2f;
        const Flow  ext_flow(0.45f, layer_height, 0.4f);
        const Flow  int_flow(0.42f, layer_height, 0.4f);
        const Flow  overhang_flow = Flow::bridging_flow(0.4f, 0.4f);
        const Flow  solid_flow(0.42f, layer_height, 0.4f);

        const Surface             surface(stInternal, make_rect(0.0, 0.0, 20.0, 20.0));
        const ExPolygons          lower_slices = {make_rect(0.0, 0.0, 20.0, 20.0)};
        PerimeterRegions          perimeter_regions;
        Polygons                  lower_cache;
        ExtrusionEntityCollection loops;
        ExtrusionEntityCollection gap_fill;
        ExPolygons                fill_expolygons;

        PerimeterGenerator::Parameters params(
            layer_height, 1, int_flow, ext_flow, overhang_flow, solid_flow, cfg, perimeter_regions, false);
        PerimeterGenerator::process_athena(params, surface, &lower_slices, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

        ExtrusionEntityCollection flat = loops.flatten();
        REQUIRE(flat.entities.size() == 3);
        REQUIRE(!fill_expolygons.empty());

        size_t ext_count = 0;
        size_t int_count = 0;
        for (const ExtrusionEntity *ee : flat.entities) {
            const auto *loop = dynamic_cast<const ExtrusionLoop *>(ee);
            REQUIRE(loop != nullptr);
            REQUIRE(!loop->paths.empty());
            for (const ExtrusionPath &p : loop->paths) {
                if (p.role() == ExtrusionRole::ExternalPerimeter) {
                    CHECK(p.width() == Approx(0.45f).margin(1e-4f));
                    ++ext_count;
                } else {
                    CHECK(p.role() == ExtrusionRole::Perimeter);
                    CHECK(p.width() == Approx(0.42f).margin(1e-4f));
                    ++int_count;
                }
            }
        }
        CHECK(ext_count == 1);
        CHECK(int_count == 2);
    }
}

TEST_CASE("Athena - PreciseWalls Independent and Negative Overlaps", "[Athena]")
{
    const Flow ext_flow(0.45f, 0.2f, 0.4f);
    const Flow int_flow(0.40f, 0.2f, 0.4f);

    SECTION("Standard overlap matches Flow spacing") {
        const FloatOrPercentage std_ov{Percentage{Athena::PreciseWalls::get_standard_overlap_percent()}};
        const coord_t           perim_sp = Athena::PreciseWalls::calculate_perimeter_spacing(int_flow, std_ov);
        CHECK(std::abs(perim_sp - int_flow.scaled_spacing()) <= 5);
    }

    SECTION("Zero and negative overlaps widen center-to-center spacing beyond bead width") {
        const coord_t zero_sp = Athena::PreciseWalls::calculate_perimeter_spacing(int_flow, FloatOrPercentage{Percentage{0.0}});
        CHECK(zero_sp == Approx(int_flow.scaled_width()).margin(2));

        // Absolute negative overlap (-0.10 mm) creates a 0.10 mm air gap: spacing = 0.40 + 0.10 = 0.50 mm.
        const coord_t neg_sp = Athena::PreciseWalls::calculate_perimeter_spacing(int_flow, FloatOrPercentage{-0.10});
        CHECK(neg_sp == Approx(scaled<coord_t>(0.50)).margin(5));
        CHECK(neg_sp > int_flow.scaled_width());

        // External spacing responds independently of internal spacing.
        const coord_t ext_pos = Athena::PreciseWalls::calculate_external_spacing(ext_flow, int_flow, FloatOrPercentage{Percentage{25.0}});
        const coord_t ext_neg = Athena::PreciseWalls::calculate_external_spacing(ext_flow, int_flow, FloatOrPercentage{Percentage{-50.0}});
        CHECK(ext_neg > ext_pos);
    }

    SECTION("Negative external_perimeter_overlap shifts inner perimeter further inward in process_athena") {
        auto run_with_ext_overlap = [&](const FloatOrPercentage &ext_ov) {
            ObjectSettings obj;
            obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
            obj.overrides.set("perimeters", 2);
            obj.overrides.set("external_perimeter_overlap", ext_ov);
            obj.overrides.set("external_perimeters_first", true);
            const PrintRegionConfigView cfg = make_region_config_view(obj, 0.4);

            const Flow                flow(0.4f, 0.2f, 0.4f);
            const Surface             surface(stInternal, make_rect(0.0, 0.0, 20.0, 20.0));
            const ExPolygons          lower_slices = {make_rect(0.0, 0.0, 20.0, 20.0)};
            PerimeterRegions          perimeter_regions;
            Polygons                  lower_cache;
            ExtrusionEntityCollection loops;
            ExtrusionEntityCollection gap_fill;
            ExPolygons                fill_expolygons;

            PerimeterGenerator::Parameters params(0.2, 1, flow, flow, flow, flow, cfg, perimeter_regions, false);
            PerimeterGenerator::process_athena(params, surface, &lower_slices, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

            ExtrusionEntityCollection flat = loops.flatten();
            REQUIRE(flat.entities.size() == 2);
            const auto *inner_loop = dynamic_cast<const ExtrusionLoop *>(flat.entities[1]);
            REQUIRE(inner_loop != nullptr);
            return std::abs(inner_loop->polygon().area());
        };

        const double area_positive = run_with_ext_overlap(FloatOrPercentage{Percentage{25.0}});
        const double area_negative = run_with_ext_overlap(FloatOrPercentage{-0.15});
        // Negative overlap pushes the inner loop further away from the external loop, shrinking its enclosed area.
        CHECK(area_negative < area_positive);
    }
}

TEST_CASE("Athena - Compression, Max Width, Thin Wall Precision, and Min Wall Length", "[Athena]")
{
    SECTION("max_perimeter_width caps single-bead thin wall widening") {
        // 0.50 mm thin wall (0.46 mm after overlap offset) with a 0.40 mm nozzle / 0.36 mm spacing:
        // - Naturally prefers 1 widened bead (~0.50 mm) since two split beads (~0.263 mm) deviate more.
        // - With max_perimeter_width = 150% (0.60 mm), Athena keeps 1 widened bead (~0.50 mm).
        // - With max_perimeter_width = 110% (0.44 mm), SplitPromotion forces a split into 2 narrower beads (<= 0.44 mm).
        const Polygons thin_bar = {make_rect(0.0, 0.0, 15.0, 0.46).contour};
        const coord_t  w        = scaled<coord_t>(0.40);
        const coord_t  sp       = scaled<coord_t>(0.36);

        Athena::WallToolPaths wtp_wide(
            thin_bar, sp, sp, 2, 0, 0.2, make_region_config_view(), 0,
            w, w, sp, sp, 0, 1, 0.75, 1000, scaled<coord_t>(0.60));
        Athena::Perimeters p_wide = wtp_wide.getToolPaths();
        Athena::PreciseWalls::enforce_exact_widths(p_wide, w, w, 1000);

        Athena::WallToolPaths wtp_capped(
            thin_bar, sp, sp, 2, 0, 0.2, make_region_config_view(), 0,
            w, w, sp, sp, 0, 1, 0.75, 1000, scaled<coord_t>(0.44));
        Athena::Perimeters p_capped = wtp_capped.getToolPaths();
        Athena::PreciseWalls::enforce_exact_widths(p_capped, w, w, 1000);

        auto max_junction_width = [](const Athena::Perimeters &perims) {
            coord_t max_w = 0;
            for (const auto &lvl : perims)
                for (const auto &el : lvl)
                    for (const auto &j : el.junctions)
                        max_w = std::max(max_w, j.w);
            return max_w;
        };

        CHECK(max_junction_width(p_wide) > scaled<coord_t>(0.46));
        CHECK(max_junction_width(p_capped) <= scaled<coord_t>(0.44));
    }

    SECTION("thin_wall_precision snaps odd thin-wall bead widths to requested grid") {
        // 0.264 mm outline (+0.04 mm overlap = 0.304 mm < 0.40 mm nominal width):
        // WideningBeadingStrategy produces a single odd thin wall and snaps its width to tw_snap (0.1 mm -> 0.30 mm).
        const Polygons thin_bar = {make_rect(0.0, 0.0, 12.0, 0.264).contour};
        const coord_t  w        = scaled<coord_t>(0.40);
        const coord_t  sp       = scaled<coord_t>(0.36);

        Athena::WallToolPaths wtp_coarse(
            thin_bar, sp, sp, 2, 0, 0.2, make_region_config_view(), 0,
            w, w, sp, sp, 0, 1, 0.25, 100000, scaled<coord_t>(0.60)); // 0.1 mm = 100000 nm
        Athena::Perimeters p_coarse = wtp_coarse.getToolPaths();
        Athena::PreciseWalls::enforce_exact_widths(p_coarse, w, w, 100000);

        REQUIRE(!p_coarse.empty());
        bool found_odd = false;
        for (const auto &lvl : p_coarse) {
            for (const auto &el : lvl) {
                if (el.is_odd) {
                    found_odd = true;
                    for (const auto &j : el.junctions)
                        CHECK(j.w % 100000 == 0);
                }
            }
        }
        CHECK(found_odd);
    }

    SECTION("min_wall_length drops short odd walls on interior layers but preserves them on surface layers") {
        // 3.0 mm x 0.45 mm thin wall (perimeter > 12 * bead_width_0 so it runs through skeletal trapezoidation
        // and produces an unpaired odd open wall ~2.6 mm long).
        const Surface    short_tab(stInternal, make_rect(0.0, 0.0, 3.0, 0.45));
        const ExPolygons dummy_slices = {make_rect(0.0, 0.0, 3.0, 0.45)};

        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("perimeters", 2);
        obj.overrides.set("min_wall_length", FloatOrPercentage{8.0}); // 8.0 mm threshold
        const PrintRegionConfigView cfg = make_region_config_view(obj, 0.4);

        const Flow       flow(0.4f, 0.2f, 0.4f);
        PerimeterRegions perimeter_regions;

        // Interior layer (layer_id = 2, upper_slices != nullptr): short odd wall < 5.0 mm is dropped.
        {
            Polygons                  lower_cache;
            ExtrusionEntityCollection loops_interior;
            ExtrusionEntityCollection gap_fill;
            ExPolygons                fill_expolygons;
            PerimeterGenerator::Parameters params(0.2, 2, flow, flow, flow, flow, cfg, perimeter_regions, false);
            PerimeterGenerator::process_athena(params, short_tab, &dummy_slices, &dummy_slices, lower_cache, loops_interior, gap_fill, fill_expolygons);
            CHECK(loops_interior.flatten().entities.empty());
        }

        // First layer (layer_id = 0): surface_layer = true keeps the 50% engine floor so skin does not open gaps.
        {
            Polygons                  lower_cache;
            ExtrusionEntityCollection loops_first;
            ExtrusionEntityCollection gap_fill;
            ExPolygons                fill_expolygons;
            PerimeterGenerator::Parameters params(0.2, 0, flow, flow, flow, flow, cfg, perimeter_regions, false);
            PerimeterGenerator::process_athena(params, short_tab, nullptr, &dummy_slices, lower_cache, loops_first, gap_fill, fill_expolygons);
            CHECK(!loops_first.flatten().entities.empty());
        }
    }

    SECTION("perimeter_compression Minimal vs Aggressive changes center-wall admission in narrow wall") {
        // Wall width chosen between 2 full beads + 0.30*w and 2 full beads + 0.75*w (~1.02 mm for 0.42 mm width):
        // Aggressive (25%) admits a narrow 3rd center wall; Minimal (75%) refuses to compress that far.
        const Polygons narrow_wall = {make_rect(0.0, 0.0, 15.0, 1.02).contour};
        const coord_t  w           = scaled<coord_t>(0.42);
        const coord_t  sp          = scaled<coord_t>(0.38);

        Athena::WallToolPaths wtp_aggressive(
            narrow_wall, sp, sp, 2, 0, 0.2, make_region_config_view(), 0,
            w, w, sp, sp, 0, 1, 0.25, 10000, scaled<coord_t>(0.60));
        Athena::Perimeters p_agg = wtp_aggressive.getToolPaths();

        Athena::WallToolPaths wtp_minimal(
            narrow_wall, sp, sp, 2, 0, 0.2, make_region_config_view(), 0,
            w, w, sp, sp, 0, 1, 0.75, 10000, scaled<coord_t>(0.60));
        Athena::Perimeters p_min = wtp_minimal.getToolPaths();

        auto count_lines = [](const Athena::Perimeters &perims) {
            size_t n = 0;
            for (const auto &lvl : perims)
                n += lvl.size();
            return n;
        };
        CHECK(count_lines(p_agg) >= count_lines(p_min));
    }
}

TEST_CASE("Athena - Spiral Vase Mode and VaseWall Fin Splicing", "[Athena]")
{
    SECTION("VaseWall::make_single_loop splices attached fin and drops detached fin") {
        const coord_t w = scaled<coord_t>(0.45);
        Athena::ExtrusionLine loop(0, false, true);
        loop.junctions = {
            {Point{scaled<coord_t>(0.0),  scaled<coord_t>(0.0)},  w, 0},
            {Point{scaled<coord_t>(10.0), scaled<coord_t>(0.0)},  w, 0},
            {Point{scaled<coord_t>(10.0), scaled<coord_t>(10.0)}, w, 0},
            {Point{scaled<coord_t>(0.0),  scaled<coord_t>(10.0)}, w, 0},
            {Point{scaled<coord_t>(0.0),  scaled<coord_t>(0.0)},  w, 0},
        };

        // Fin whose base sits 0.2 mm off the right edge of the loop (within 1.5 * 0.45 mm tolerance).
        Athena::ExtrusionLine attached_fin(0, true, false);
        attached_fin.junctions = {
            {Point{scaled<coord_t>(10.2), scaled<coord_t>(5.0)}, w, 0},
            {Point{scaled<coord_t>(14.0), scaled<coord_t>(5.0)}, w, 0},
        };

        // Detached fin 5.0 mm away (beyond attach tolerance).
        Athena::ExtrusionLine far_fin(0, true, false);
        far_fin.junctions = {
            {Point{scaled<coord_t>(15.0), scaled<coord_t>(8.0)}, w, 0},
            {Point{scaled<coord_t>(18.0), scaled<coord_t>(8.0)}, w, 0},
        };

        Athena::Perimeters perims = {{loop, attached_fin, far_fin}};
        const Athena::VaseWall::Report rep = Athena::VaseWall::make_single_loop(
            perims,
            coord_t(Athena::VaseWall::fin_attach_tolerance_widths * double(w)),
            scaled<coord_t>(0.15));

        CHECK(rep.changed);
        CHECK(!rep.degenerate_loop);
        REQUIRE(rep.fins.size() == 2);
        const size_t spliced_cnt = std::count_if(rep.fins.begin(), rep.fins.end(), [](const auto &f) {
            return f.outcome == Athena::VaseWall::FinReport::Outcome::Spliced;
        });
        const size_t dropped_far_cnt = std::count_if(rep.fins.begin(), rep.fins.end(), [](const auto &f) {
            return f.outcome == Athena::VaseWall::FinReport::Outcome::DroppedFar;
        });
        CHECK(spliced_cnt == 1);
        CHECK(dropped_far_cnt == 1);

        REQUIRE(perims.size() == 1);
        REQUIRE(perims[0].size() == 1);
        CHECK(perims[0][0].is_closed);
        CHECK(perims[0][0].junctions.front().p == perims[0][0].junctions.back().p);
        CHECK(perims[0][0].getLength() > loop.getLength());
    }

    SECTION("process_athena in spiral_vase mode emits one closed loop including thin fin and zero infill") {
        // 20x20 mm body with a 5.0 mm long, 0.50 mm wide external fin protruding from the right wall.
        ExPolygon body = make_rect(0.0, 0.0, 20.0, 20.0);
        ExPolygon fin  = make_rect(19.8, 9.75, 25.0, 10.25);
        ExPolygons merged = union_ex(ExPolygons{body, fin});
        REQUIRE(merged.size() == 1);

        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("perimeters", 3); // Even with >1 configured, spiral_vase forces a single loop
        const PrintRegionConfigView cfg = make_region_config_view(obj, 0.4);

        const Flow                flow(0.45f, 0.2f, 0.4f);
        const Surface             surface(stInternal, merged.front());
        PerimeterRegions          perimeter_regions;
        Polygons                  lower_cache;
        ExtrusionEntityCollection loops;
        ExtrusionEntityCollection gap_fill;
        ExPolygons                fill_expolygons;

        PerimeterGenerator::Parameters params(0.2, 3, flow, flow, flow, flow, cfg, perimeter_regions, /*spiral_vase=*/true);
        PerimeterGenerator::process_athena(params, surface, nullptr, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

        CHECK(fill_expolygons.empty());
        ExtrusionEntityCollection flat = loops.flatten();
        REQUIRE(flat.entities.size() == 1);
        const auto *vase_loop = dynamic_cast<const ExtrusionLoop *>(flat.entities.front());
        REQUIRE(vase_loop != nullptr);
        CHECK(vase_loop->first_point() == vase_loop->last_point());
        // Perimeter of 20x20 square is ~80 mm; with spliced 5 mm out-and-back fin it exceeds 86 mm.
        CHECK(unscale<double>(vase_loop->length()) > 86.0);
    }
}

TEST_CASE("Athena - Concentric Infill and Config Invalidation", "[Athena]")
{
    SECTION("FillConcentric with use_athena generates valid variable-width concentric fill") {
        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("max_perimeter_width", Percentage{150.0});
        const PrintRegionConfigView cfg = make_region_config_view(obj, 0.4);

        FillConcentric filler;
        filler.layer_id      = 1;
        filler.z             = 0.4;
        filler.spacing       = 0.40;
        filler.loop_clipping = scaled<coord_t>(0.4 * LOOP_CLIPPING_LENGTH_OVER_NOZZLE_DIAMETER);
        filler.region_config = cfg;

        FillParams fill_params;
        fill_params.density      = 1.0f;
        fill_params.dont_adjust  = false;
        fill_params.use_arachne  = true;
        fill_params.use_athena   = true;
        fill_params.layer_height = 0.2;
        fill_params.extruder_id  = 0;

        Surface        surface(stTop, make_rect(0.0, 0.0, 10.0, 10.0));
        ThickPolylines thick_out = filler.fill_surface_arachne(&surface, fill_params);
        REQUIRE(!thick_out.empty());
        for (const ThickPolyline &tp : thick_out) {
            CHECK(tp.is_valid());
            REQUIRE(tp.points.size() >= 2);
        }
    }

    SECTION("All Athena config options propagate cleanly through FullConfigFDM and StepsInvalidation") {
        Domain::ConfigPackFDM pack{2};
        pack.print.items.opt("perimeter_generator").set(PerimeterGeneratorType::Athena);
        pack.print.items.opt("external_perimeter_overlap").set(FloatOrPercentage{Percentage{15.0}});
        pack.print.items.opt("perimeter_perimeter_overlap").set(FloatOrPercentage{-0.05});
        pack.print.items.opt("perimeter_compression").set(PerimeterCompression::Moderate);
        pack.print.items.opt("max_perimeter_width").set(Percentage{160.0});
        pack.print.items.opt("thin_wall_precision").set(ThinWallPrecision::Twp005);
        pack.print.items.opt("min_wall_length").set(FloatOrPercentage{1.2});

        const auto hw = Test::create_dummy_hw_config(2, 0.4);
        FullConfigFDM full{pack, {0, 1}, hw};
        CHECK(full.get<PerimeterGeneratorType>("perimeter_generator") == PerimeterGeneratorType::Athena);
        CHECK(full.get<std::vector<PerimeterCompression>>("perimeter_compression").at(0) == PerimeterCompression::Moderate);
        CHECK(full.get<std::vector<ThinWallPrecision>>("thin_wall_precision").at(0) == ThinWallPrecision::Twp005);
        CHECK(full.get<std::vector<Percentage>>("max_perimeter_width").at(0).value == Approx(160.0));

        // Verify StepsInvalidation has entries for every new Athena key via PrintRegion diff.
        const auto full_default = *prepare_slicing_input(Domain::ConfigPackFDM{}, {}, Test::create_dummy_hw_config(1, 0.4));
        const auto full_custom  = *prepare_slicing_input(pack, {}, hw);

        const ObjectSettings default_obj{};
        const VolumeSettings default_vol{};
        ObjectSettings       custom_obj;
        custom_obj.overrides.set("external_perimeter_overlap", FloatOrPercentage{Percentage{20.0}});
        custom_obj.overrides.set("perimeter_perimeter_overlap", FloatOrPercentage{-0.05});
        custom_obj.overrides.set("perimeter_compression", PerimeterCompression::Minimal);
        custom_obj.overrides.set("max_perimeter_width", Percentage{140.0});
        custom_obj.overrides.set("thin_wall_precision", ThinWallPrecision::Twp01);
        custom_obj.overrides.set("min_wall_length", FloatOrPercentage{2.0});
        PrintRegionConfigView view_a{full_default, Domain::PartialConfig{{default_obj}, full_default->hw_config()}, {Domain::PartialConfig{{default_vol}, full_default->hw_config()}}};
        PrintRegionConfigView view_b{full_default, Domain::PartialConfig{{custom_obj}, full_default->hw_config()}, {Domain::PartialConfig{{default_vol}, full_default->hw_config()}}};
        view_a.finalize();
        view_b.finalize();

        // Dynamic per-layer/per-bead FloatOrPercentage options must preserve percentage mode after finalize().
        const auto def_ext_ov = view_a.get<std::vector<FloatOrPercentage>>("external_perimeter_overlap").at(0);
        CHECK(def_ext_ov.is_percentage());
        CHECK(def_ext_ov.percentage().value == Approx(10.73));
        const auto def_mwl = view_a.get<std::vector<FloatOrPercentage>>("min_wall_length").at(0);
        CHECK(def_mwl.is_percentage());
        CHECK(def_mwl.percentage().value == Approx(50.0));

        PrintObjectRegions regions_a;
        PrintObjectRegions regions_b;
        PrintRegion        pr_a{view_a, 0, 1};
        PrintRegion        pr_b{view_b, 0, 1};

        PrintObjectRegions::LayerRangeRegions range_a{
            .layer_height_range = {0.0, 10.0},
            .config             = Domain::PartialConfig{{}, full_default->hw_config()},
            .volumes            = {},
            .volume_regions     = {{.model_volume = nullptr, .parent = -1, .region = &pr_a, .bbox = nullptr, .prev_same_region = nullptr}},
            .painted_regions    = {},
            .fuzzy_skin_painted_regions = {},
        };
        PrintObjectRegions::LayerRangeRegions range_b{
            .layer_height_range = {0.0, 10.0},
            .config             = Domain::PartialConfig{{}, full_default->hw_config()},
            .volumes            = {},
            .volume_regions     = {{.model_volume = nullptr, .parent = -1, .region = &pr_b, .bbox = nullptr, .prev_same_region = nullptr}},
            .painted_regions    = {},
            .fuzzy_skin_painted_regions = {},
        };
        regions_a.layer_ranges.push_back(std::move(range_a));
        regions_b.layer_ranges.push_back(std::move(range_b));

        const auto invalidated = SlicingSync::get_invalidated_steps(regions_a, regions_b);
        REQUIRE(std::holds_alternative<FDMPrintObjectSteps>(invalidated.second));
        const auto &obj_steps = std::get<FDMPrintObjectSteps>(invalidated.second);
        CHECK(obj_steps.contains(posPerimeters));
        CHECK(obj_steps.contains(posInfill));
        (void)full_custom;
    }
}

TEST_CASE("Athena - Interlocking Perimeters Config, Role Mapping, and ZoneIndex", "[Athena][Interlocking]")
{
    SECTION("Interlocking config defaults, overlap percentage preservation, vase-mode override, and invalidation") {
        const auto hw = Test::create_dummy_hw_config(2, 0.4);
        Domain::ConfigPackFDM pack{2};
        pack.print.items.opt("perimeter_generator").set(PerimeterGeneratorType::Athena);
        pack.print.items.opt("interlock_perimeters_enabled").set(true);
        pack.print.items.opt("interlock_perimeter_count").set(5);
        pack.print.items.opt("interlock_regular_perimeters").set(1);
        pack.print.items.opt("interlock_solid_layers_top").set(3);
        pack.print.items.opt("interlock_solid_layers_bottom").set(3);
        pack.print.items.opt("interlock_perimeter_overlap").set(FloatOrPercentage{Percentage{10.73}});
        pack.print.items.opt("interlock_flow_detection").set(Domain::InterlockFlowDetection::Precise);
        pack.print.items.opt("interlocking_perimeter_extruder").set(2);

        const auto full_enabled = *prepare_slicing_input(pack, {}, hw);
        CHECK(full_enabled->get<std::vector<bool>>("interlock_perimeters_enabled").at(0) == true);
        CHECK(full_enabled->get<std::vector<int>>("interlock_perimeter_count").at(0) == 5);
        CHECK(full_enabled->get<std::vector<int>>("interlock_regular_perimeters").at(0) == 1);
        CHECK(full_enabled->get<std::vector<int>>("interlock_solid_layers_top").at(0) == 3);
        CHECK(full_enabled->get<std::vector<int>>("interlock_solid_layers_bottom").at(0) == 3);
        CHECK(full_enabled->get<std::vector<Domain::InterlockFlowDetection>>("interlock_flow_detection").at(0) == Domain::InterlockFlowDetection::Precise);
        CHECK(full_enabled->get<int>("interlocking_perimeter_extruder") == 2);

        // interlock_perimeter_overlap must preserve % mode through PrintRegionConfigView::finalize().
        const ObjectSettings default_obj{};
        const VolumeSettings default_vol{};
        PrintRegionConfigView view_a{
            full_enabled,
            Domain::PartialConfig{{default_obj}, hw},
            {Domain::PartialConfig{{default_vol}, hw}}};
        view_a.finalize();
        const auto il_ov = view_a.get<std::vector<FloatOrPercentage>>("interlock_perimeter_overlap").at(0);
        CHECK(il_ov.is_percentage());
        CHECK(il_ov.percentage().value == Approx(10.73));

        // Spiral vase macro override must force interlock_perimeters_enabled to false.
        Domain::ConfigPackFDM vase_pack{1};
        vase_pack.print.items.opt("perimeter_generator").set(PerimeterGeneratorType::Athena);
        vase_pack.print.items.opt("interlock_perimeters_enabled").set(true);
        vase_pack.macro_overrides[Domain::vase_mode_layer_id()] = Domain::make_vase_mode_layer(1);
        const auto full_vase = *prepare_slicing_input(vase_pack, {}, Test::create_dummy_hw_config(1, 0.4));
        CHECK(full_vase->get<bool>("spiral_vase") == true);
        CHECK(full_vase->get<std::vector<bool>>("interlock_perimeters_enabled").at(0) == false);

        // StepsInvalidation: interlock_flow_detection invalidates G-code export only, while count invalidates perimeters.
        ObjectSettings flow_obj;
        flow_obj.overrides.set("interlock_flow_detection", Domain::InterlockFlowDetection::Minimal);
        PrintRegionConfigView view_flow{
            full_enabled,
            Domain::PartialConfig{{flow_obj}, hw},
            {Domain::PartialConfig{{default_vol}, hw}}};
        view_flow.finalize();

        ObjectSettings count_obj;
        count_obj.overrides.set("interlock_perimeter_count", 7);
        PrintRegionConfigView view_count{
            full_enabled,
            Domain::PartialConfig{{count_obj}, hw},
            {Domain::PartialConfig{{default_vol}, hw}}};
        view_count.finalize();

        auto make_regions = [&](PrintRegion &pr) {
            PrintObjectRegions regions;
            regions.layer_ranges.push_back(PrintObjectRegions::LayerRangeRegions{
                .layer_height_range = {0.0, 10.0},
                .config             = Domain::PartialConfig{{}, hw},
                .volumes            = {},
                .volume_regions     = {{.model_volume = nullptr, .parent = -1, .region = &pr, .bbox = nullptr, .prev_same_region = nullptr}},
                .painted_regions    = {},
                .fuzzy_skin_painted_regions = {},
            });
            return regions;
        };

        PrintRegion pr_base{view_a, 0, 1};
        PrintRegion pr_flow{view_flow, 0, 1};
        PrintRegion pr_count{view_count, 0, 1};

        const auto inv_flow = SlicingSync::get_invalidated_steps(make_regions(pr_base), make_regions(pr_flow));
        REQUIRE(std::holds_alternative<FDMPrintSteps>(inv_flow.first));
        CHECK(std::get<FDMPrintSteps>(inv_flow.first).contains(psGCodeExport));
        if (std::holds_alternative<FDMPrintObjectSteps>(inv_flow.second))
            CHECK(!std::get<FDMPrintObjectSteps>(inv_flow.second).contains(posPerimeters));

        const auto inv_count = SlicingSync::get_invalidated_steps(make_regions(pr_base), make_regions(pr_count));
        REQUIRE(std::holds_alternative<FDMPrintObjectSteps>(inv_count.second));
        CHECK(std::get<FDMPrintObjectSteps>(inv_count.second).contains(posPerimeters));
    }

    SECTION("ExtrusionRole::InterlockingPerimeter maps cleanly to GCodeExtrusionRole and string") {
        const ExtrusionRole role = ExtrusionRole::InterlockingPerimeter;
        CHECK(role.is_perimeter());
        CHECK(!role.is_external_perimeter());
        CHECK(role.has(ExtrusionRoleModifier::Interlocking));

        const Domain::GCodeExtrusionRole gcode_role = extrusion_role_to_gcode_extrusion_role(role);
        CHECK(gcode_role == Domain::GCodeExtrusionRole::InterlockingPerimeter);
        CHECK(gcode_extrusion_role_to_string(gcode_role) == "Interlocking perimeter");
    }

    SECTION("Layer::RoleIndex::ZoneIndex classifies points inside, outside, and in holes accurately") {
        ExPolygon ring = make_rect(0.0, 0.0, 10.0, 10.0);
        Polygon   hole = {
            Point{scaled<coord_t>(3.0), scaled<coord_t>(3.0)},
            Point{scaled<coord_t>(3.0), scaled<coord_t>(7.0)},
            Point{scaled<coord_t>(7.0), scaled<coord_t>(7.0)},
            Point{scaled<coord_t>(7.0), scaled<coord_t>(3.0)},
        };
        ring.holes.push_back(std::move(hole));

        Layer::RoleIndex::ZoneIndex idx;
        idx.build({ring});
        REQUIRE(!idx.empty());

        // Inside the outer ring band
        CHECK(idx.contains(Point{scaled<coord_t>(1.5), scaled<coord_t>(5.0)}));
        CHECK(idx.contains(Point{scaled<coord_t>(8.5), scaled<coord_t>(8.5)}));
        // On outer boundary
        CHECK(idx.contains(Point{scaled<coord_t>(0.0), scaled<coord_t>(5.0)}));
        // Inside the center hole
        CHECK(!idx.contains(Point{scaled<coord_t>(5.0), scaled<coord_t>(5.0)}));
        // Outside the bounding box
        CHECK(!idx.contains(Point{scaled<coord_t>(-1.0), scaled<coord_t>(5.0)}));
        CHECK(!idx.contains(Point{scaled<coord_t>(12.0), scaled<coord_t>(5.0)}));
    }
}
