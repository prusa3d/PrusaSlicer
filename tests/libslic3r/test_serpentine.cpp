#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <set>
#include <vector>

#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/GCodeExtrusionRole.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "Slic3r/TestUtils/HwConfigUtils.hpp"
#include "libslic3r/Athena/Serpentine.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/ExtrusionRole.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/SlicingInput.hpp"
#include "libslic3r/StepsInvalidation.hpp"
#include "libslic3r/Surface.hpp"

using namespace Slic3r;
using Catch::Approx;
using Domain::FloatOrPercentage;
using Domain::GCodeExtrusionRole;
using Domain::ObjectSettings;
using Domain::Percentage;
using Domain::PerimeterGeneratorType;
using Domain::SerpentineAimType;
using Domain::SerpentineRidges;
using Domain::VolumeSettings;

namespace {

PrintRegionConfigView make_serp_region_config(const ObjectSettings &object_settings = {}, double nozzle_diameter = 0.4)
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

ExPolygon make_washer(double r_outer_mm, double r_inner_mm, size_t n = 64)
{
    Polygon outer = make_circle_num_segments(scaled<double>(r_outer_mm), n);
    Polygon inner = make_circle_num_segments(scaled<double>(r_inner_mm), n);
    Biz::Algorithms::Polygon::make_counter_clockwise(outer);
    Biz::Algorithms::Polygon::make_clockwise(inner);
    return ExPolygon(std::move(outer), std::move(inner));
}

Athena::Serpentine::Params make_default_serp_params(int layer_id = 0)
{
    Athena::Serpentine::Params p;
    p.flow       = Flow(0.45f, 0.2f, 0.4f);
    p.bead_width = scaled<coord_t>(0.45);
    p.overlap    = scaled<coord_t>(2.0 * 0.1073 * 0.2);
    p.max_bead   = scaled<coord_t>(0.4 * 1.5);
    p.phase_mode = int(SerpentineRidges::Staggered);
    p.aim        = int(SerpentineAimType::Convergent);
    p.layer_id   = layer_id;
    return p;
}

void collect_paths(const ExtrusionEntity &entity, std::vector<const ExtrusionPath *> &out)
{
    if (const auto *coll = dynamic_cast<const ExtrusionEntityCollection *>(&entity)) {
        for (const ExtrusionEntity *child : coll->entities)
            collect_paths(*child, out);
    } else if (const auto *mp = dynamic_cast<const ExtrusionMultiPath *>(&entity)) {
        for (const ExtrusionPath &path : mp->paths)
            out.push_back(&path);
    } else if (const auto *lp = dynamic_cast<const ExtrusionLoop *>(&entity)) {
        for (const ExtrusionPath &path : lp->paths)
            out.push_back(&path);
    } else if (const auto *p = dynamic_cast<const ExtrusionPath *>(&entity)) {
        out.push_back(p);
    }
}

} // namespace

TEST_CASE("Serpentine - Core generator geometry and modes", "[Athena][Serpentine]")
{
    SECTION("Solid rectangle produces a single continuous Serpentine tour") {
        const ExPolygon                  island = make_rect(0., 0., 16., 16.);
        const Athena::Serpentine::Params params = make_default_serp_params(0);
        ExtrusionEntityCollection        out;

        REQUIRE(Athena::Serpentine::generate(island, params, out));
        REQUIRE(out.entities.size() == 1);

        auto *island_coll = dynamic_cast<const ExtrusionEntityCollection *>(out.entities.front());
        REQUIRE(island_coll != nullptr);
        REQUIRE(island_coll->no_sort);

        std::vector<const ExtrusionPath *> paths;
        collect_paths(out, paths);
        REQUIRE(paths.size() >= 10);

        double total_len = 0.;
        for (const ExtrusionPath *p : paths) {
            REQUIRE(p->role() == ExtrusionRole::Serpentine);
            REQUIRE(p->attributes().perimeter_index.has_value());
            REQUIRE(*p->attributes().perimeter_index == 0);
            total_len += p->length();
        }
        REQUIRE(unscaled<double>(total_len) > 100.);

        // Check multipath endpoint continuity.
        auto *mp = dynamic_cast<const ExtrusionMultiPath *>(island_coll->entities.front());
        REQUIRE(mp != nullptr);
        for (size_t i = 1; i < mp->paths.size(); ++i) {
            const double gap = (mp->paths[i].first_point() - mp->paths[i - 1].last_point()).cast<double>().norm();
            REQUIRE(gap <= scaled<double>(0.06));
        }
    }

    SECTION("Holed washer triggers ring mode and wall_anchor_band") {
        const ExPolygon washer = make_washer(12., 5., 64);
        const ExPolygon solid  = make_rect(0., 0., 16., 16.);
        const auto      params = make_default_serp_params(0);

        REQUIRE(Athena::Serpentine::wall_anchor_band(solid, params.bead_width, params.overlap).empty());

        size_t samples = 0, loops = 0, rejected = 0, pruned = 0;
        const ExPolygons band = Athena::Serpentine::wall_anchor_band(
            washer, params.bead_width, params.overlap, &samples, &loops, &rejected, &pruned);
        REQUIRE(samples >= 8);
        REQUIRE(loops >= 1);
        REQUIRE(rejected == 0);
        REQUIRE(!band.empty());

        ExtrusionEntityCollection out;
        REQUIRE(Athena::Serpentine::generate(washer, params, out));
        std::vector<const ExtrusionPath *> paths;
        collect_paths(out, paths);
        REQUIRE(!paths.empty());
        for (const ExtrusionPath *p : paths)
            REQUIRE(p->role() == ExtrusionRole::Serpentine);
    }

    SECTION("Negative, zero, and positive overlaps all generate valid tours") {
        const ExPolygon disk = ExPolygon(make_circle_num_segments(scaled<double>(10.), 64));
        for (double ov_mm : {-0.25, 0.0, 0.05}) {
            Athena::Serpentine::Params params = make_default_serp_params(0);
            params.overlap                    = scaled<coord_t>(ov_mm);
            ExtrusionEntityCollection out;
            REQUIRE(Athena::Serpentine::generate(disk, params, out));
            REQUIRE(!out.empty());
        }
    }

    SECTION("Widened flanks record flow_ratio > 1") {
        // Test across ring/washer and larger solid geometries where deep teeth
        // widen past shallower neighbors.
        const std::vector<ExPolygon> shapes{
            make_washer(15., 4., 64),
            make_washer(12., 5., 64),
            make_rect(0., 0., 20., 20.),
            ExPolygon(make_circle_num_segments(scaled<double>(20.), 64)),
        };
        Athena::Serpentine::Params params = make_default_serp_params(0);
        params.max_bead                   = scaled<coord_t>(0.4 * 2.0);
        bool  found_widened = false;
        float max_w         = 0.f;
        float max_fr        = 1.f;
        for (const ExPolygon &island : shapes) {
            ExtrusionEntityCollection out;
            REQUIRE(Athena::Serpentine::generate(island, params, out));
            std::vector<const ExtrusionPath *> paths;
            collect_paths(out, paths);
            for (const ExtrusionPath *p : paths) {
                max_w  = std::max(max_w, p->width());
                max_fr = std::max(max_fr, p->attributes().flow_ratio);
                if (p->attributes().flow_ratio > 1.01f) {
                    found_widened = true;
                    REQUIRE(p->width() > params.flow.width());
                }
            }
        }
        CAPTURE(max_w, max_fr);
        REQUIRE(found_widened);
    }

    SECTION("Ridge phase modes (Aligned, Staggered, Random) behave deterministically") {
        const ExPolygon disk = ExPolygon(make_circle_num_segments(scaled<double>(10.), 64));

        auto first_path_start = [&](int phase_mode, int layer_id) -> Point {
            Athena::Serpentine::Params params = make_default_serp_params(layer_id);
            params.phase_mode                 = phase_mode;
            ExtrusionEntityCollection out;
            REQUIRE(Athena::Serpentine::generate(disk, params, out));
            std::vector<const ExtrusionPath *> paths;
            collect_paths(out, paths);
            REQUIRE(paths.size() >= 3);
            return paths[2]->first_point();
        };

        // Aligned: layer 0 and layer 1 match.
        REQUIRE(first_path_start(int(SerpentineRidges::Aligned), 0) ==
                first_path_start(int(SerpentineRidges::Aligned), 1));
        // Staggered: layer 0 and layer 1 differ, layer 0 and layer 2 match.
        REQUIRE(first_path_start(int(SerpentineRidges::Staggered), 0) !=
                first_path_start(int(SerpentineRidges::Staggered), 1));
        REQUIRE(first_path_start(int(SerpentineRidges::Staggered), 0) ==
                first_path_start(int(SerpentineRidges::Staggered), 2));
        // Random: deterministic for the same layer_id.
        REQUIRE(first_path_start(int(SerpentineRidges::Random), 3) ==
                first_path_start(int(SerpentineRidges::Random), 3));
    }

    SECTION("Relaxed spacing and outer surface loop modes succeed") {
        const ExPolygon disk = ExPolygon(make_circle_num_segments(scaled<double>(12.), 64));

        Athena::Serpentine::Params relaxed = make_default_serp_params(0);
        relaxed.rib_pitch                  = scaled<coord_t>(6.0);
        ExtrusionEntityCollection out_relaxed;
        REQUIRE(Athena::Serpentine::generate(disk, relaxed, out_relaxed));
        REQUIRE(!out_relaxed.empty());

        for (bool cw : {false, true}) {
            for (bool outer_first : {false, true}) {
                Athena::Serpentine::Params ol = make_default_serp_params(0);
                ol.outer_loop                 = true;
                ol.prefer_clockwise           = cw;
                ol.outer_first                = outer_first;
                ExtrusionEntityCollection out_ol;
                REQUIRE(Athena::Serpentine::generate(disk, ol, out_ol));
                REQUIRE(!out_ol.empty());
            }
        }
    }

    SECTION("Depth-limited mode supports Convergent and Perpendicular aim") {
        const ExPolygon washer = make_washer(15., 6., 64);
        for (SerpentineAimType aim : {SerpentineAimType::Convergent, SerpentineAimType::Perpendicular}) {
            Athena::Serpentine::Params params = make_default_serp_params(0);
            params.depth_clamp                = scaled<coord_t>(2.5);
            params.aim                        = int(aim);
            params.fill_core                  = offset_ex(washer, -float(params.depth_clamp));
            ExtrusionEntityCollection out;
            ExPolygons                interior;
            REQUIRE(Athena::Serpentine::generate(washer, params, out, &interior));
            REQUIRE(!out.empty());
            REQUIRE(!interior.empty());
        }
    }

    SECTION("Rejects islands narrower than 3 bead widths") {
        const ExPolygon tiny = make_rect(0., 0., 1.0, 1.0);
        ExtrusionEntityCollection out;
        REQUIRE_FALSE(Athena::Serpentine::generate(tiny, make_default_serp_params(0), out));
        REQUIRE(out.empty());
    }
}

TEST_CASE("Serpentine - PerimeterGenerator::process_athena integration", "[Athena][Serpentine]")
{
    const float layer_height  = 0.2f;
    const Flow  ext_flow(0.45f, layer_height, 0.4f);
    const Flow  int_flow(0.42f, layer_height, 0.4f);
    const Flow  overhang_flow = Flow::bridging_flow(0.4f, 0.4f);
    const Flow  solid_flow(0.42f, layer_height, 0.4f);

    SECTION("Full Serpentine mode emits Serpentine paths and consumes the interior") {
        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("serpentine_enabled", true);
        const PrintRegionConfigView cfg = make_serp_region_config(obj, 0.4);

        const Surface             surface(stInternal, make_rect(0., 0., 16., 16.));
        const PerimeterRegions    empty_regions;
        Polygons                  lower_cache;
        ExtrusionEntityCollection loops, gap_fill;
        ExPolygons                fill_expolygons;

        PerimeterGenerator::Parameters params(layer_height, 1, int_flow, ext_flow, overhang_flow, solid_flow, cfg, empty_regions, false);
        PerimeterGenerator::process_athena(params, surface, nullptr, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

        std::vector<const ExtrusionPath *> paths;
        collect_paths(loops, paths);
        REQUIRE(!paths.empty());
        for (const ExtrusionPath *p : paths)
            REQUIRE(p->role() == ExtrusionRole::Serpentine);
        // Full mode should leave almost no fill area (0 or at most a tiny hub pocket).
        REQUIRE(Biz::Algorithms::ExPolygon::area(fill_expolygons) < 0.05 * surface.expolygon.area());
    }

    SECTION("Depth-limited mode hands interior to infill and keeps Serpentine roles") {
        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("serpentine_enabled", true);
        obj.overrides.set("serpentine_limit_depth", true);
        obj.overrides.set("serpentine_depth", 2.5);
        const PrintRegionConfigView cfg = make_serp_region_config(obj, 0.4);

        const Surface             surface(stInternal, make_rect(0., 0., 24., 24.));
        const PerimeterRegions    empty_regions;
        Polygons                  lower_cache;
        ExtrusionEntityCollection loops, gap_fill;
        ExPolygons                fill_expolygons;

        PerimeterGenerator::Parameters params(layer_height, 1, int_flow, ext_flow, overhang_flow, solid_flow, cfg, empty_regions, false);
        PerimeterGenerator::process_athena(params, surface, nullptr, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

        std::vector<const ExtrusionPath *> paths;
        collect_paths(loops, paths);
        REQUIRE(!paths.empty());
        for (const ExtrusionPath *p : paths)
            REQUIRE(p->role().is_serpentine());
        REQUIRE(!fill_expolygons.empty());
        REQUIRE(Biz::Algorithms::ExPolygon::area(fill_expolygons) > 0.25 * surface.expolygon.area());
    }

    SECTION("Overhang detection splits Serpentine into Serpentine and SerpentineOverhang") {
        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("serpentine_enabled", true);
        obj.overrides.set("overhangs", true);
        const PrintRegionConfigView cfg = make_serp_region_config(obj, 0.4);

        const Surface             surface(stInternal, make_rect(0., 0., 16., 16.));
        const ExPolygons          lower_slices{make_rect(0., 0., 8., 16.)};
        const PerimeterRegions    empty_regions;
        Polygons                  lower_cache;
        ExtrusionEntityCollection loops, gap_fill;
        ExPolygons                fill_expolygons;

        PerimeterGenerator::Parameters params(layer_height, 1, int_flow, ext_flow, overhang_flow, solid_flow, cfg, empty_regions, false);
        PerimeterGenerator::process_athena(params, surface, &lower_slices, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

        std::vector<const ExtrusionPath *> paths;
        collect_paths(loops, paths);
        size_t n_normal = 0, n_overhang = 0;
        for (const ExtrusionPath *p : paths) {
            if (p->role() == ExtrusionRole::Serpentine)
                ++n_normal;
            else if (p->role() == ExtrusionRole::SerpentineOverhang)
                ++n_overhang;
            REQUIRE(p->attributes().perimeter_index.has_value());
        }
        REQUIRE(n_normal > 0);
        REQUIRE(n_overhang > 0);
    }

    SECTION("Thin strip falls back cleanly to normal Athena walls") {
        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("serpentine_enabled", true);
        const PrintRegionConfigView cfg = make_serp_region_config(obj, 0.4);

        const Surface             thin(stInternal, make_rect(0., 0., 12., 0.8));
        const PerimeterRegions    empty_regions;
        Polygons                  lower_cache;
        ExtrusionEntityCollection loops, gap_fill;
        ExPolygons                fill_expolygons;

        PerimeterGenerator::Parameters params(layer_height, 1, int_flow, ext_flow, overhang_flow, solid_flow, cfg, empty_regions, false);
        PerimeterGenerator::process_athena(params, thin, nullptr, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

        std::vector<const ExtrusionPath *> paths;
        collect_paths(loops, paths);
        REQUIRE(!paths.empty());
        for (const ExtrusionPath *p : paths)
            REQUIRE_FALSE(p->role().is_serpentine());
    }

    SECTION("Spiral vase disables Serpentine and emits standard vase loop") {
        ObjectSettings obj;
        obj.overrides.set("perimeter_generator", PerimeterGeneratorType::Athena);
        obj.overrides.set("serpentine_enabled", true);
        const PrintRegionConfigView cfg = make_serp_region_config(obj, 0.4);

        const Surface             surface(stInternal, make_rect(0., 0., 16., 16.));
        const PerimeterRegions    empty_regions;
        Polygons                  lower_cache;
        ExtrusionEntityCollection loops, gap_fill;
        ExPolygons                fill_expolygons;

        PerimeterGenerator::Parameters params(layer_height, 1, int_flow, ext_flow, overhang_flow, solid_flow, cfg, empty_regions, true);
        PerimeterGenerator::process_athena(params, surface, nullptr, nullptr, lower_cache, loops, gap_fill, fill_expolygons);

        std::vector<const ExtrusionPath *> paths;
        collect_paths(loops, paths);
        REQUIRE(!paths.empty());
        for (const ExtrusionPath *p : paths)
            REQUIRE_FALSE(p->role().is_serpentine());
    }
}

TEST_CASE("Serpentine - Config defaults, roles, flow_ratio, and step invalidation", "[Athena][Serpentine]")
{
    SECTION("Default config values and vase-mode macro override") {
        const PrintRegionConfigView cfg = make_serp_region_config();
        REQUIRE_FALSE(cfg.get<std::vector<bool>>("serpentine_enabled").at(0));
        REQUIRE(cfg.get<std::vector<FloatOrPercentage>>("serpentine_extrusion_width").at(0).is_zero());
        const auto ov = cfg.get<std::vector<FloatOrPercentage>>("serpentine_overlap").at(0);
        REQUIRE(ov.is_percentage());
        REQUIRE(ov.percentage().value == Approx(10.73));
        REQUIRE(cfg.get<std::vector<Percentage>>("serpentine_max_bead").at(0).value == Approx(150.));
        REQUIRE_FALSE(cfg.get<std::vector<bool>>("serpentine_relaxed").at(0));
        REQUIRE(cfg.get<std::vector<double>>("serpentine_spacing").at(0) == Approx(10.));
        REQUIRE_FALSE(cfg.get<std::vector<bool>>("serpentine_outer_loop").at(0));
        REQUIRE_FALSE(cfg.get<std::vector<bool>>("serpentine_limit_depth").at(0));
        REQUIRE(cfg.get<std::vector<double>>("serpentine_depth").at(0) == Approx(2.5));
        REQUIRE_FALSE(cfg.get<std::vector<bool>>("serpentine_solid_surfaces").at(0));
        REQUIRE(cfg.get<std::vector<SerpentineRidges>>("serpentine_ridges").at(0) == SerpentineRidges::Staggered);
        REQUIRE(cfg.get<std::vector<SerpentineAimType>>("serpentine_aim").at(0) == SerpentineAimType::Convergent);

        const auto vase = Domain::make_vase_mode_layer(1);
        REQUIRE(vase.slot_overrides.size() == 1);
        const auto serp_opt = vase.slot_overrides.front().overrides.get("serpentine_enabled");
        REQUIRE(serp_opt.has_value());
        REQUIRE_FALSE(serp_opt->get<bool>());
    }

    SECTION("ExtrusionRole mapping and ExtrusionFlow::flow_ratio equality") {
        REQUIRE(ExtrusionRole(ExtrusionRole::Serpentine).is_perimeter());
        REQUIRE(ExtrusionRole(ExtrusionRole::Serpentine).is_external_perimeter());
        REQUIRE(ExtrusionRole(ExtrusionRole::Serpentine).is_serpentine());
        REQUIRE_FALSE(ExtrusionRole(ExtrusionRole::Serpentine).is_bridge());

        REQUIRE(ExtrusionRole(ExtrusionRole::SerpentineOverhang).is_perimeter());
        REQUIRE(ExtrusionRole(ExtrusionRole::SerpentineOverhang).is_serpentine());
        REQUIRE(ExtrusionRole(ExtrusionRole::SerpentineOverhang).is_bridge());

        REQUIRE(extrusion_role_to_gcode_extrusion_role(ExtrusionRole::Serpentine) == GCodeExtrusionRole::Serpentine);
        REQUIRE(extrusion_role_to_gcode_extrusion_role(ExtrusionRole::SerpentineOverhang) == GCodeExtrusionRole::SerpentineOverhang);
        REQUIRE(gcode_extrusion_role_to_string(GCodeExtrusionRole::Serpentine) == "Serpentine");
        REQUIRE(gcode_extrusion_role_to_string(GCodeExtrusionRole::SerpentineOverhang) == "Serp. Overhang");

        ExtrusionFlow f1(0.09, 0.45f, 0.2f);
        ExtrusionFlow f2(0.09, 0.45f, 0.2f);
        REQUIRE(f1 == f2);
        f2.flow_ratio = 1.4f;
        REQUIRE_FALSE(f1 == f2);
    }

    SECTION("StepsInvalidation maps all 12 serpentine keys and solid-surface special case") {
        const auto full_default = *prepare_slicing_input(Domain::ConfigPackFDM{}, {}, Test::create_dummy_hw_config(1, 0.4));
        const VolumeSettings default_vol{};

        auto invalidated_between = [&](const ObjectSettings &obj_a, const ObjectSettings &obj_b) {
            PrintRegionConfigView view_a{full_default, Domain::PartialConfig{{obj_a}, full_default->hw_config()}, {Domain::PartialConfig{{default_vol}, full_default->hw_config()}}};
            PrintRegionConfigView view_b{full_default, Domain::PartialConfig{{obj_b}, full_default->hw_config()}, {Domain::PartialConfig{{default_vol}, full_default->hw_config()}}};
            view_a.finalize();
            view_b.finalize();

            PrintObjectRegions regions_a, regions_b;
            PrintRegion        pr_a{view_a, 0, 1};
            PrintRegion        pr_b{view_b, 0, 1};
            regions_a.layer_ranges.push_back(PrintObjectRegions::LayerRangeRegions{
                .layer_height_range = {0.0, 10.0},
                .config             = Domain::PartialConfig{{}, full_default->hw_config()},
                .volumes            = {},
                .volume_regions     = {{.model_volume = nullptr, .parent = -1, .region = &pr_a, .bbox = nullptr, .prev_same_region = nullptr}},
                .painted_regions    = {},
                .fuzzy_skin_painted_regions = {},
            });
            regions_b.layer_ranges.push_back(PrintObjectRegions::LayerRangeRegions{
                .layer_height_range = {0.0, 10.0},
                .config             = Domain::PartialConfig{{}, full_default->hw_config()},
                .volumes            = {},
                .volume_regions     = {{.model_volume = nullptr, .parent = -1, .region = &pr_b, .bbox = nullptr, .prev_same_region = nullptr}},
                .painted_regions    = {},
                .fuzzy_skin_painted_regions = {},
            });
            const auto inv = SlicingSync::get_invalidated_steps(regions_a, regions_b);
            REQUIRE(std::holds_alternative<FDMPrintObjectSteps>(inv.second));
            return std::get<FDMPrintObjectSteps>(inv.second);
        };

        const ObjectSettings base_obj{};
        ObjectSettings       all_serp_obj{};
        all_serp_obj.overrides.set("serpentine_enabled", true);
        all_serp_obj.overrides.set("serpentine_extrusion_width", FloatOrPercentage{0.5});
        all_serp_obj.overrides.set("serpentine_overlap", FloatOrPercentage{Percentage{15.0}});
        all_serp_obj.overrides.set("serpentine_max_bead", Percentage{175.0});
        all_serp_obj.overrides.set("serpentine_relaxed", true);
        all_serp_obj.overrides.set("serpentine_spacing", 8.0);
        all_serp_obj.overrides.set("serpentine_outer_loop", true);
        all_serp_obj.overrides.set("serpentine_limit_depth", true);
        all_serp_obj.overrides.set("serpentine_depth", 3.0);
        all_serp_obj.overrides.set("serpentine_solid_surfaces", true);
        all_serp_obj.overrides.set("serpentine_ridges", SerpentineRidges::Aligned);
        all_serp_obj.overrides.set("serpentine_aim", SerpentineAimType::Perpendicular);
        const auto inv_all = invalidated_between(base_obj, all_serp_obj);
        REQUIRE(inv_all.contains(posPerimeters));
        REQUIRE(inv_all.contains(posInfill));

        // Without serpentine_solid_surfaces, changing top_solid_layers does NOT invalidate posPerimeters.
        ObjectSettings top_only_obj{};
        top_only_obj.overrides.set("top_solid_layers", 6);
        const auto inv_plain = invalidated_between(base_obj, top_only_obj);
        REQUIRE_FALSE(inv_plain.contains(posPerimeters));
        REQUIRE(inv_plain.contains(posPrepareInfill));

        // With serpentine_enabled && serpentine_solid_surfaces, changing top/bottom_solid_layers invalidates posPerimeters.
        ObjectSettings serp_solid_a{};
        serp_solid_a.overrides.set("serpentine_enabled", true);
        serp_solid_a.overrides.set("serpentine_solid_surfaces", true);
        ObjectSettings serp_solid_b = serp_solid_a;
        serp_solid_b.overrides.set("top_solid_layers", 6);
        REQUIRE(invalidated_between(serp_solid_a, serp_solid_b).contains(posPerimeters));

        ObjectSettings serp_solid_c = serp_solid_a;
        serp_solid_c.overrides.set("bottom_solid_layers", 6);
        REQUIRE(invalidated_between(serp_solid_a, serp_solid_c).contains(posPerimeters));
    }
}
