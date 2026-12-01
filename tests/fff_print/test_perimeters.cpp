#include <catch2/catch_test_macros.hpp>

#include <numeric>
#include <sstream>

#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/SurfaceCollection.hpp"
#include "libslic3r/libslic3r.h"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"

#include "test_data.hpp"

using namespace Slic3r;
using Biz::GCodeReader::GCodeReader;
using Test::TestConfig;
using Domain::FullConfigFDM;
using Domain::ObjectSettings;
using Domain::VolumeSettings;
using Domain::FloatOrPercentage;
using Domain::Percentage;

SCENARIO("Perimeter nesting", "[Perimeters]")
{
    using namespace Slic3r::Biz;

    struct TestData {
        ExPolygons          expolygons;
        // expected number of loops
        int                 total;
        // expected number of external loops
        int                 external;
        // expected external perimeter
        std::vector<bool>   ext_order;
        // expected number of internal contour loops
        int                 cinternal;
        // expected number of ccw loops
        int                 ccw;
        // expected ccw/cw order
        std::vector<bool>   ccw_order;
        // expected nesting order
        std::vector<std::vector<int>> nesting;
    };

    TestConfig config;

    auto test = [&](const TestData &data, const TestConfig& config) {
        const auto full_config{std::make_shared<const FullConfigFDM>(config.get_full_config())};
        const ObjectSettings object_settings;
        const VolumeSettings volume_settings;
        const Domain::PartialConfig object_config{{object_settings}, full_config->hw_config()};
        const Domain::PartialConfig volume_config{{volume_settings}, full_config->hw_config()};
        PrintRegionConfigView region_config_view{full_config, object_config, {volume_config}};
        region_config_view.finalize();

        SurfaceCollection slices;
        slices.append(data.expolygons, stInternal);

        ExtrusionEntityCollection loops;
        ExtrusionEntityCollection gap_fill;
        ExPolygons                fill_expolygons;
        Flow                      flow(1., 1., 1.);
        PerimeterRegions          perimeter_regions;
        PerimeterGenerator::Parameters perimeter_generator_params(
            1., // layer height
            -1, // layer ID
            flow, flow, flow, flow,
            region_config_view,
            perimeter_regions,
            false); // spiral_vase
        Polygons lower_layer_polygons_cache;
        for (const Surface &surface : slices)
        // FIXME Lukas H.: Disable this test for Arachne because it is failing and needs more investigation.
//        if (config.perimeter_generator == Domain::PerimeterGeneratorType::Arachne)
//            PerimeterGenerator::process_arachne();
//        else
            PerimeterGenerator::process_classic(
                // input:
                perimeter_generator_params,
                surface,
                nullptr,
                nullptr,
                // cache:
                lower_layer_polygons_cache,
                // output:
                loops, gap_fill, fill_expolygons);

        THEN("expected number of collections") {
            REQUIRE(loops.entities.size() == data.expolygons.size());
        }        
        
        loops = loops.flatten();
        THEN("expected number of loops") {
            REQUIRE(loops.entities.size() == data.total);
        }
        THEN("expected number of external loops") {
            size_t num_external = std::count_if(loops.entities.begin(), loops.entities.end(), 
                [](const ExtrusionEntity *ee){ return ee->role() == ExtrusionRole::ExternalPerimeter; });
            REQUIRE(num_external == data.external);
        }
        THEN("expected external order") {
            std::vector<bool> ext_order;
            for (auto *ee : loops.entities)
                ext_order.emplace_back(ee->role() == ExtrusionRole::ExternalPerimeter);
            REQUIRE(ext_order == data.ext_order);
        }
        THEN("expected number of internal contour loops") {
            size_t cinternal = std::count_if(loops.entities.begin(), loops.entities.end(), 
                [](const ExtrusionEntity *ee){ return dynamic_cast<const ExtrusionLoop*>(ee)->loop_role() == elrContourInternalPerimeter; });
            REQUIRE(cinternal == data.cinternal);
        }
        THEN("expected number of ccw loops") {
            size_t ccw = std::count_if(loops.entities.begin(), loops.entities.end(), 
                [](const ExtrusionEntity *ee){ return Algorithms::Polygon::is_counter_clockwise(dynamic_cast<const ExtrusionLoop*>(ee)->polygon()); });
            REQUIRE(ccw == data.ccw);
        }
        THEN("expected ccw/cw order") {
            std::vector<bool> ccw_order;
            for (auto *ee : loops.entities)
                ccw_order.emplace_back(Algorithms::Polygon::is_counter_clockwise(dynamic_cast<const ExtrusionLoop*>(ee)->polygon()));
            REQUIRE(ccw_order == data.ccw_order);
        }
        THEN("expected nesting order") {
            for (const std::vector<int> &nesting : data.nesting) {
                for (size_t i = 1; i < nesting.size(); ++ i)
                    REQUIRE(Algorithms::Polygon::contains(dynamic_cast<const ExtrusionLoop*>(loops.entities[nesting[i - 1]])->polygon(), loops.entities[nesting[i]]->first_point()));
            }
        }
    };

    WHEN("Rectangle") {
        config.print.items.opt("perimeters").set(3);
        TestData data;
        data.expolygons  = { 
            ExPolygon{ Algorithms::Polygon::scaled({ {0,0}, {100,0}, {100,100}, {0,100} }) }
        };
        data.total       = 3;
        data.external    = 1;
        data.ext_order   = { false, false, true };
        data.cinternal   = 1;
        data.ccw         = 3;
        data.ccw_order   = { true, true, true };
        data.nesting     = { { 2, 1, 0 } };
        test(data, config);
    }
    WHEN("Rectangle with hole") {
        config.print.items.opt("perimeters").set(3);
        TestData data;
        data.expolygons  = { 
            ExPolygon{ Algorithms::Polygon::scaled({ {0,0}, {100,0}, {100,100}, {0,100} }),
                       Algorithms::Polygon::scaled({ {40,40}, {40,60}, {60,60}, {60,40} }) }
        };
        data.total       = 6;
        data.external    = 2;
        data.ext_order   = { false, false, true, false, false, true };
        data.cinternal   = 1;
        data.ccw         = 3;
        data.ccw_order   = { false, false, false, true, true, true };
        data.nesting     = { { 5, 4, 3, 0, 1, 2 } };
        test(data, config);
    }
    WHEN("Nested rectangles with holes") {
        config.print.items.opt("perimeters").set(3);
        TestData data;
        data.expolygons  = {
            ExPolygon{ Algorithms::Polygon::scaled({ {0,0}, {200,0}, {200,200}, {0,200} }),
                       Algorithms::Polygon::scaled({ {20,20}, {20,180}, {180,180}, {180,20} }) },
            ExPolygon{ Algorithms::Polygon::scaled({ {50,50}, {150,50}, {150,150}, {50,150} }),
                       Algorithms::Polygon::scaled({ {80,80}, {80,120}, {120,120}, {120,80} }) }
        };
        data.total       = 4*3;
        data.external    = 4;
        data.ext_order   = { false, false, true, false, false, true, false, false, true, false, false, true };
        data.cinternal   = 2;
        data.ccw         = 2*3;
        data.ccw_order   = { false, false, false, true, true, true, false, false, false, true, true, true };
        test(data, config);
    }
    WHEN("Rectangle with multiple holes") {
        config.print.items.opt("perimeters").set(2);
        TestData data;
        ExPolygon expoly{ Algorithms::Polygon::scaled({ {0,0}, {50,0}, {50,50}, {0,50} }) };
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,7.5},  {7.5,12.5},  {12.5,12.5}, {12.5,7.5}  }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,17.5}, {7.5,22.5},  {12.5,22.5}, {12.5,17.5} }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,27.5}, {7.5,32.5},  {12.5,32.5}, {12.5,27.5} }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,37.5}, {7.5,42.5},  {12.5,42.5}, {12.5,37.5} }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {17.5,7.5}, {17.5,12.5}, {22.5,12.5}, {22.5,7.5}  }));
        data.expolygons  = { expoly };
        data.total       = 12;
        data.external    = 6;
        data.ext_order   = { false, true, false, true, false, true, false, true, false, true, false, true };
        data.cinternal   = 1;
        data.ccw         = 2;
        data.ccw_order   = { false, false, false, false, false, false, false, false, false, false, true, true };
        data.nesting     = { {0,1},{2,3},{4,5},{6,7},{8,9} };
        test(data, config);
    };
}

SCENARIO("Perimeters", "[Perimeters]")
{
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("fill_density").set(Percentage{0.0});
    config.print.items.opt("perimeters").set(3);
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(0);
    // to prevent speeds from being altered
    config.filament.at(0).items.opt("cooling").set(false);
    // to prevent speeds from being altered
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});

    WHEN("Bridging perimeters disabled") {
        std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::overhang }, config);

        THEN("all perimeters extruded ccw") {
            GCodeReader parser;
            bool        has_cw_loops = false;
            Polygon     current_loop;
            parser.parse_buffer(gcode, [&has_cw_loops, &current_loop](GCodeReader &self, const GCodeReader::GCodeLine &line)
            {
                if (line.extruding(self) && line.dist_XY(self) > 0) {
                    if (current_loop.empty())
                        current_loop.points.emplace_back(self.xy_scaled());
                    current_loop.points.emplace_back(line.new_XY_scaled(self));
                } else if (! line.cmd_is("M73")) {
                    // skips remaining time lines (M73)
                    if (! current_loop.empty() && Slic3r::Biz::Algorithms::Polygon::is_clockwise(current_loop))
                        has_cw_loops = true;
                    current_loop.clear();
                }
            });
            REQUIRE(! has_cw_loops);
        }
    }
    
    auto test = [&](Test::TestMesh model) {    
        // we test two copies to make sure ExtrusionLoop objects are not modified in-place (the second object would not detect cw loops and thus would calculate wrong)
        std::string gcode = Slic3r::Test::slice({ model, model }, config);
        GCodeReader parser;
        bool        has_cw_loops = false;
        bool        has_outwards_move = false;
        bool        starts_on_convex_point = false;
        // print_z => count of external loops
        std::map<coord_t, int> external_loops;
        Polygon     current_loop;
        const double external_perimeter_speed = config.print.items.opt("external_perimeter_speed").get<FloatOrPercentage>().float_value() * 60.;
        parser.parse_buffer(gcode, [&has_cw_loops, &has_outwards_move, &starts_on_convex_point, &external_loops, &current_loop, external_perimeter_speed, model]
            (GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (line.extruding(self) && line.dist_XY(self) > 0) {
                if (current_loop.empty())
                    current_loop.points.emplace_back(self.xy_scaled());
                current_loop.points.emplace_back(line.new_XY_scaled(self));
            } else if (! line.cmd_is("M73")) {
                // skips remaining time lines (M73)
                if (! current_loop.empty()) {
                    if (Slic3r::Biz::Algorithms::Polygon::is_clockwise(current_loop))
                        has_cw_loops = true;
                    if (is_approx<double>(self.f(), external_perimeter_speed)) {
                        // reset counter for second object
                        coord_t z = scaled<coord_t>(self.z());
                        auto it = external_loops.find(z);
                        if (it == external_loops.end())
                            it = external_loops.insert(std::make_pair(z, 0)).first;
                        else if (it->second == 2)
                            it->second = 0;
                        ++ it->second;
                        bool is_contour          = it->second == 2;
                        bool is_hole             = it->second == 1;
                        // Testing whether the move point after loop ends up inside the extruded loop.
                        bool loop_contains_point = Slic3r::Biz::Algorithms::Polygon::contains(current_loop, line.new_XY_scaled(self));
                        if (// contour should include destination
                            (! loop_contains_point && is_contour) ||
                            // hole should not
                            (loop_contains_point && is_hole))
                            has_outwards_move = true;
                        if (model == Test::TestMesh::cube_with_concave_hole) {
                            // check that loop starts at a concave vertex
                            double cross = cross2((current_loop.points.front() - current_loop.points[current_loop.points.size() - 2]).cast<double>(), (current_loop.points[1] - current_loop.points.front()).cast<double>());
                            bool   convex = cross > 0.;
                            if ((convex && is_contour) || (! convex && is_hole))
                                starts_on_convex_point = true;
                        }
                    }
                    current_loop.clear();
                }
            }
        });
        THEN("all perimeters extruded ccw") {
            REQUIRE(! has_cw_loops);
        }

        // FIXME Lukas H.: Arachne is printing external loops before hole loops in this test case.
        if (config.print.items.opt("perimeter_generator").get<Domain::PerimeterGeneratorType>() == Domain::PerimeterGeneratorType::Arachne) {
            THEN("move outwards after completing external loop") {
//                REQUIRE(! has_outwards_move);
            }
            // FIXME Lukas H.: Disable this test for Arachne because it is failing and needs more investigation.
            THEN("loops start on concave point if any") {
//                REQUIRE(! starts_on_convex_point);
            }
        } else {
            THEN("move inwards after completing external loop") {
                REQUIRE(! has_outwards_move);
            }
            THEN("loops start on concave point if any") {
                REQUIRE(! starts_on_convex_point);
            }
        }

    };
    // Reusing the config above.
    config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{68.0});
    GIVEN("Cube with hole") { test(Test::TestMesh::cube_with_hole); }
    GIVEN("Cube with concave hole") { test(Test::TestMesh::cube_with_concave_hole); }

    WHEN("Bridging perimeters enabled") {
        // Reusing the config above.
        config.print.items.opt("perimeters").set(1);
        config.print.items.opt("perimeter_speed").set(77.0);
        config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{66});
        config.print.items.opt("enable_dynamic_overhang_speeds").set(false);
        config.print.items.opt("bridge_speed").set(99.0);
        config.filament.at(0).items.opt("cooling").set(true);
        config.filament.at(0).items.opt("fan_below_layer_time").set(0);
        config.filament.at(0).items.opt("slowdown_below_layer_time").set(0);
        config.filament.at(0).items.opt("bridge_fan_speed").set(100);
        // arbitrary value
        config.print.items.opt("bridge_flow_ratio").set(33.0);
        config.print.items.opt("overhangs").set(true);

        std::string gcode = Slic3r::Test::slice({ mesh(Slic3r::Test::TestMesh::overhang) }, config);

        THEN("Bridging is applied to bridging perimeters") {
            GCodeReader  parser;
            // print Z => speeds
            std::map<coord_t, std::set<double>> layer_speeds;
            int          fan_speed = 0;
            const double perimeter_speed            = config.print.items.opt("perimeter_speed").get<double>() * 60.;
            const double external_perimeter_speed   = config.print.items.opt("external_perimeter_speed").get<FloatOrPercentage>().float_value() * 60.;
            const double bridge_speed               = config.print.items.opt("bridge_speed").get<double>() * 60.;
            const double nozzle_dmr                 = std::get<double>(config.hw_config.tools.front().features.at("nozzle_diameter"));
            const double filament_dmr               = config.filament.at(0).items.opt("filament_diameter").get<double>();
            const double bridge_mm_per_mm           = sqr(nozzle_dmr / filament_dmr) * config.print.items.opt("bridge_flow_ratio").get<double>();
            parser.parse_buffer(gcode, [&layer_speeds, &fan_speed, perimeter_speed, external_perimeter_speed, bridge_speed, bridge_mm_per_mm]
                (GCodeReader &self, const GCodeReader::GCodeLine &line)
            {
                if (line.cmd_is("M107"))
                    fan_speed = 0;
                else if (line.cmd_is("M106"))
                    line.has_value('S', fan_speed);
                else if (line.extruding(self) && line.dist_XY(self) > 0) {
                    double feedrate = line.new_F(self);
                    REQUIRE((is_approx(feedrate, perimeter_speed) || is_approx(feedrate, external_perimeter_speed) || is_approx(feedrate, bridge_speed)));
                    layer_speeds[self.z()].insert(feedrate);
                    bool   bridging  = is_approx(feedrate, bridge_speed);
                    double mm_per_mm = line.dist_E(self) / line.dist_XY(self);
                    // Fan enabled at full speed when bridging, disabled when not bridging.
                    REQUIRE((! bridging || fan_speed == 255));
                    REQUIRE((bridging || fan_speed == 0));
                    // When bridging, bridge flow is applied.
                    REQUIRE((! bridging || std::abs(mm_per_mm - bridge_mm_per_mm) <= 0.01));
                }
            });
            // only overhang layer has more than one speed
            size_t num_overhangs = std::count_if(layer_speeds.begin(), layer_speeds.end(), [](const std::pair<double, std::set<double>> &v){ return v.second.size() > 1; });
            REQUIRE(num_overhangs == 1);
        }
    }

    GIVEN("iPad stand") {
        WHEN("Extra perimeters enabled") {
            TestConfig config;
            config.print.items.opt("skirts").set(0);
            config.print.items.opt("perimeters").set(3);
            config.print.items.opt("layer_height").set(0.4);
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.35});
            config.print.items.opt("extra_perimeters").set(true);
            // to prevent speeds from being altered
            config.filament.at(0).items.opt("cooling").set(false);
            // to prevent speeds from being altered
            config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
            config.print.items.opt("perimeter_speed").set(99.0);
            config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{99.0});
            config.print.items.opt("small_perimeter_speed").set(FloatOrPercentage{99.0});

            config.print.items.opt("thin_walls").set(false);

            std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::ipadstand }, config);
            // z => number of loops
            std::map<coord_t, int> perimeters;
            bool                   in_loop         = false;
            const double           perimeter_speed = config.print.items.opt("perimeter_speed").get<double>() * 60.;
            GCodeReader            parser;
            parser.parse_buffer(gcode, [&perimeters, &in_loop, perimeter_speed](GCodeReader &self, const GCodeReader::GCodeLine &line)
            {
                if (line.extruding(self) && line.dist_XY(self) > 0 && is_approx<double>(line.new_F(self), perimeter_speed)) {
                    if (! in_loop) {
                        coord_t z = scaled<coord_t>(self.z());
                        auto it = perimeters.find(z);
                        if (it == perimeters.end())
                            it = perimeters.insert(std::make_pair(z, 0)).first;
                        ++ it->second;
                    }
                    in_loop = true;
                } else if (! line.cmd_is("M73")) {
                    // skips remaining time lines (M73)
                    in_loop = false;
                }
            });
            THEN("no superfluous extra perimeters") {
                const auto num_perimeters = config.print.items.opt("perimeters").get<int>();
                size_t extra_perimeters = std::count_if(perimeters.begin(), perimeters.end(), [num_perimeters](const std::pair<const coord_t, int> &v){ return (v.second % num_perimeters) > 0; });
                REQUIRE(extra_perimeters == 0);
            }
        }
    }
}

SCENARIO("Some weird coverage test", "[Perimeters]")
{
    TestConfig config{1, 0.4};
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("perimeter_extrusion_width").set(FloatOrPercentage{0.4});
    config.print.items.opt("external_perimeter_extrusion_width").set(FloatOrPercentage{0.4});
    config.print.items.opt("infill_extrusion_width").set(FloatOrPercentage{0.53});
    config.print.items.opt("solid_infill_extrusion_width").set(FloatOrPercentage{0.53});

    // we just need a pre-filled Print object
    Print print;
    Domain::Model model;
    Slic3r::Test::init_print({ Test::TestMesh::cube_20x20x20 }, print, model, config);

    // override a layer's slices
    ExPolygon expolygon;
    expolygon.contour = {
        {-71974463,-139999376},{-71731792,-139987456},{-71706544,-139985616},{-71682119,-139982639},{-71441248,-139946912},{-71417487,-139942895},{-71379384,-139933984},{-71141800,-139874480},
        {-71105247,-139862895},{-70873544,-139779984},{-70838592,-139765856},{-70614943,-139660064},{-70581783,-139643567},{-70368368,-139515680},{-70323751,-139487872},{-70122160,-139338352},
        {-70082399,-139306639},{-69894800,-139136624},{-69878679,-139121327},{-69707992,-138933008},{-69668575,-138887343},{-69518775,-138685359},{-69484336,-138631632},{-69356423,-138418207},
        {-69250040,-138193296},{-69220920,-138128976},{-69137992,-137897168},{-69126095,-137860255},{-69066568,-137622608},{-69057104,-137582511},{-69053079,-137558751},{-69017352,-137317872},
        {-69014392,-137293456},{-69012543,-137268207},{-68999369,-137000000},{-63999999,-137000000},{-63705947,-136985551},{-63654984,-136977984},{-63414731,-136942351},{-63364756,-136929840},
        {-63129151,-136870815},{-62851950,-136771631},{-62585807,-136645743},{-62377483,-136520895},{-62333291,-136494415},{-62291908,-136463728},{-62096819,-136319023},{-62058644,-136284432},
        {-61878676,-136121328},{-61680968,-135903184},{-61650275,-135861807},{-61505591,-135666719},{-61354239,-135414191},{-61332211,-135367615},{-61228359,-135148063},{-61129179,-134870847},
        {-61057639,-134585262},{-61014451,-134294047},{-61000000,-134000000},{-61000000,-107999999},{-61014451,-107705944},{-61057639,-107414736},{-61129179,-107129152},{-61228359,-106851953},
        {-61354239,-106585808},{-61505591,-106333288},{-61680967,-106096816},{-61878675,-105878680},{-62096820,-105680967},{-62138204,-105650279},{-62333292,-105505591},{-62585808,-105354239},
        {-62632384,-105332207},{-62851951,-105228360},{-62900463,-105211008},{-63129152,-105129183},{-63414731,-105057640},{-63705947,-105014448},{-63999999,-105000000},{-68999369,-105000000},
        {-69012543,-104731792},{-69014392,-104706544},{-69017352,-104682119},{-69053079,-104441248},{-69057104,-104417487},{-69066008,-104379383},{-69125528,-104141799},{-69137111,-104105248},
        {-69220007,-103873544},{-69234136,-103838591},{-69339920,-103614943},{-69356415,-103581784},{-69484328,-103368367},{-69512143,-103323752},{-69661647,-103122160},{-69693352,-103082399},
        {-69863383,-102894800},{-69878680,-102878679},{-70066999,-102707992},{-70112656,-102668576},{-70314648,-102518775},{-70368367,-102484336},{-70581783,-102356424},{-70806711,-102250040},
        {-70871040,-102220919},{-71102823,-102137992},{-71139752,-102126095},{-71377383,-102066568},{-71417487,-102057104},{-71441248,-102053079},{-71682119,-102017352},{-71706535,-102014392},
        {-71731784,-102012543},{-71974456,-102000624},{-71999999,-102000000},{-104000000,-102000000},{-104025536,-102000624},{-104268207,-102012543},{-104293455,-102014392},
        {-104317880,-102017352},{-104558751,-102053079},{-104582512,-102057104},{-104620616,-102066008},{-104858200,-102125528},{-104894751,-102137111},{-105126455,-102220007},
        {-105161408,-102234136},{-105385056,-102339920},{-105418215,-102356415},{-105631632,-102484328},{-105676247,-102512143},{-105877839,-102661647},{-105917600,-102693352},
        {-106105199,-102863383},{-106121320,-102878680},{-106292007,-103066999},{-106331424,-103112656},{-106481224,-103314648},{-106515663,-103368367},{-106643575,-103581783},
        {-106749959,-103806711},{-106779080,-103871040},{-106862007,-104102823},{-106873904,-104139752},{-106933431,-104377383},{-106942896,-104417487},{-106946920,-104441248},
        {-106982648,-104682119},{-106985607,-104706535},{-106987456,-104731784},{-107000630,-105000000},{-112000000,-105000000},{-112294056,-105014448},{-112585264,-105057640},
        {-112870848,-105129184},{-112919359,-105146535},{-113148048,-105228360},{-113194624,-105250392},{-113414191,-105354239},{-113666711,-105505591},{-113708095,-105536279},
        {-113903183,-105680967},{-114121320,-105878679},{-114319032,-106096816},{-114349720,-106138200},{-114494408,-106333288},{-114645760,-106585808},{-114667792,-106632384},
        {-114771640,-106851952},{-114788991,-106900463},{-114870815,-107129151},{-114942359,-107414735},{-114985551,-107705943},{-115000000,-107999999},{-115000000,-134000000},
        {-114985551,-134294048},{-114942359,-134585263},{-114870816,-134870847},{-114853464,-134919359},{-114771639,-135148064},{-114645759,-135414192},{-114494407,-135666720},
        {-114319031,-135903184},{-114121320,-136121327},{-114083144,-136155919},{-113903184,-136319023},{-113861799,-136349712},{-113666711,-136494416},{-113458383,-136619264},
        {-113414192,-136645743},{-113148049,-136771631},{-112870848,-136870815},{-112820872,-136883327},{-112585264,-136942351},{-112534303,-136949920},{-112294056,-136985551},
        {-112000000,-137000000},{-107000630,-137000000},{-106987456,-137268207},{-106985608,-137293440},{-106982647,-137317872},{-106946920,-137558751},{-106942896,-137582511},
        {-106933991,-137620624},{-106874471,-137858208},{-106862888,-137894751},{-106779992,-138126463},{-106765863,-138161424},{-106660080,-138385055},{-106643584,-138418223},
        {-106515671,-138631648},{-106487855,-138676256},{-106338352,-138877839},{-106306647,-138917600},{-106136616,-139105199},{-106121320,-139121328},{-105933000,-139291999},
        {-105887344,-139331407},{-105685351,-139481232},{-105631632,-139515663},{-105418216,-139643567},{-105193288,-139749951},{-105128959,-139779072},{-104897175,-139862016},
        {-104860247,-139873904},{-104622616,-139933423},{-104582511,-139942896},{-104558751,-139946912},{-104317880,-139982656},{-104293463,-139985616},{-104268216,-139987456},
        {-104025544,-139999376},{-104000000,-140000000},{-71999999,-140000000}
    };
    expolygon.holes = {
        {{-105000000,-138000000},{-105000000,-104000000},{-71000000,-104000000},{-71000000,-138000000}},
        {{-69000000,-132000000},{-69000000,-110000000},{-64991180,-110000000},{-64991180,-132000000}},
        {{-111008824,-132000000},{-111008824,-110000000},{-107000000,-110000000},{-107000000,-132000000}}
    };
    PrintObject *object = print.get_object(0);
    object->slice();
    Layer       *layer = object->get_layer(1);
    LayerRegion *layerm = layer->get_region(0);
    layerm->m_slices.clear();
    layerm->m_slices.append({ expolygon }, stInternal);
    layer->lslices = { expolygon };
    layer->lslices_ex = { { get_extents(expolygon) } };
    
    // make perimeters
    layer->make_perimeters();
    
    // compute the covered area
    Flow pflow = layerm->flow(frPerimeter);
    Flow iflow = layerm->flow(frInfill);
    Polygons covered_by_perimeters;
    Polygons covered_by_infill;
    {
        Polygons acc;
        for (const ExtrusionEntity *ee : layerm->perimeters())
            for (const ExtrusionEntity *ee : dynamic_cast<const ExtrusionEntityCollection*>(ee)->entities)
                append(acc, offset(Slic3r::Biz::Algorithms::Polygon::split_at_first_point(dynamic_cast<const ExtrusionLoop*>(ee)->polygon()), float(pflow.scaled_width() / 2.f + SCALED_EPSILON)));
        covered_by_perimeters = union_(acc);
    }
    {
        Polygons acc;
        for (const ExPolygon &expolygon : layerm->fill_expolygons())
            append(acc, Slic3r::Biz::Algorithms::ExPolygon::to_polygons(expolygon));
        for (const ExtrusionEntity *ee : layerm->thin_fills().entities)
            append(acc, offset(dynamic_cast<const ExtrusionPath*>(ee)->polyline, float(iflow.scaled_width() / 2.f + SCALED_EPSILON)));
        covered_by_infill = union_(acc);
    }
    
    // compute the non covered area
    ExPolygons non_covered = diff_ex(to_polygons(layerm->slices().surfaces), union_(covered_by_perimeters, covered_by_infill));
    
    /*
    if (0) {
        printf "max non covered = %f\n", List::Util::max(map unscale unscale $_->area, @$non_covered);
        require "Slic3r/SVG.pm";
        Slic3r::SVG::output(
            "gaps.svg",
            expolygons          => [ map $_->expolygon, @{$layerm->slices} ],
            red_expolygons      => union_ex([ map @$_, (@$covered_by_perimeters, @$covered_by_infill) ]),
            green_expolygons    => union_ex($non_covered),
            no_arrows           => 1,
            polylines           => [
                map $_->polygon->split_at_first_point, map @$_, @{$layerm->perimeters},
            ],
        );
    }
    */
    THEN("no gap between perimeters and infill") {
        size_t num_non_convered = std::count_if(non_covered.begin(), non_covered.end(), 
            [&iflow](const ExPolygon &ex){ return ex.area() > sqr(double(iflow.scaled_width())); });
        REQUIRE(num_non_convered == 0);
    }
}

SCENARIO("Perimeters3", "[Perimeters]")
{
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("perimeters").set(3);
    config.print.items.opt("layer_height").set(0.15);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.35});
    config.print.items.opt("bridge_speed").set(99.0);
    config.print.items.opt("enable_dynamic_overhang_speeds").set(false);
            // to prevent bridging over sparse infill
    config.print.items.opt("fill_density").set(Percentage{0.0});
    config.print.items.opt("overhangs").set(true);
            // to prevent speeds from being altered
    config.filament.at(0).items.opt("cooling").set(false);
            // to prevent speeds from being altered
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});

    auto test = [&config](const Vec3d &scale) {
        std::string         gcode = Slic3r::Test::slice({ mesh(Slic3r::Test::TestMesh::V, Vec3d::Zero(), scale) }, config);
        GCodeReader         parser;
        std::set<coord_t>   z_with_bridges;
        const double        bridge_speed = config.print.items.opt("bridge_speed").get<double>() * 60.;
        parser.parse_buffer(gcode, [&z_with_bridges, bridge_speed](GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (line.extruding(self) && line.dist_XY(self) > 0 && is_approx<double>(line.new_F(self), bridge_speed))
                z_with_bridges.insert(scaled<coord_t>(self.z()));
        });
        return z_with_bridges.size();
    };

    GIVEN("V shape, unscaled") {
        int n = test(Vec3d(1., 1., 1.));
        // One bridge layer under the V middle and one layer (two briding areas) under tops
        THEN("no overhangs printed with bridge speed") {
            REQUIRE(n == 2);
        }
    }
    GIVEN("V shape, scaled 3x in X") {
        int n = test(Vec3d(3., 1., 1.));
        // except for the two internal solid layers above void
        THEN("overhangs printed with bridge speed") {
            REQUIRE(n > 2);
        }
    }
}

SCENARIO("Perimeters4", "[Perimeters]")
{
    TestConfig config;
    config.print.items.opt("seam_position").set(Domain::SeamPosition::spRandom);
    std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::cube_20x20x20 }, config);
    THEN("successful generation of G-code with seam_position = random") {
        REQUIRE(! gcode.empty());
    }
}

SCENARIO("Seam alignment", "[Perimeters]")
{
    auto test = [&](Test::TestMesh model) {
        TestConfig config;
        config.print.items.opt("seam_position").set(Domain::SeamPosition::spAligned);
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("perimeters").set(1);
        config.print.items.opt("fill_density").set(Percentage{0.0});
        config.print.items.opt("top_solid_layers").set(0);
        config.print.items.opt("bottom_solid_layers").set(0);
        config.print.items.opt("retract_layer_change").set(false);

        std::string gcode = Slic3r::Test::slice({ model }, config);
        bool        was_extruding = false;
        Points      seam_points;
        GCodeReader parser;
        parser.parse_buffer(gcode, [&was_extruding, &seam_points](GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (line.extruding(self)) {
                if (! was_extruding)
                    seam_points.emplace_back(self.xy_scaled());
                was_extruding = true;
            } else if (! line.cmd_is("M73")) {
                // skips remaining time lines (M73)
                was_extruding = false;
            }
        });
        THEN("seam is aligned") {
            size_t num_not_aligned = 0;
            for (size_t i = 1; i < seam_points.size(); ++ i) {
                double d = (seam_points[i] - seam_points[i - 1]).cast<double>().norm();
                // Seams shall be aligned up to 3mm.
                if (d > scaled<double>(3.))
                    ++ num_not_aligned;
            }
            REQUIRE(num_not_aligned == 0);
        }
    };

    GIVEN("20mm cube") {
        test(Slic3r::Test::TestMesh::cube_20x20x20);
    }
    GIVEN("small_dorito") {
        test(Slic3r::Test::TestMesh::small_dorito);
    }
}

SCENARIO("Athena Interlocking Perimeters end-to-end slicing and G-code export", "[Athena][Interlocking]")
{
    auto make_interlocking_config = []() {
        TestConfig config;
        config.print.items.opt("perimeter_generator").set(Domain::PerimeterGeneratorType::Athena);
        config.print.items.opt("interlock_perimeters_enabled").set(true);
        config.print.items.opt("interlock_perimeter_count").set(5);
        config.print.items.opt("interlock_regular_perimeters").set(0);
        config.print.items.opt("interlock_solid_layers_top").set(3);
        config.print.items.opt("interlock_solid_layers_bottom").set(3);
        config.print.items.opt("perimeters").set(2);
        config.print.items.opt("layer_height").set(0.2);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
        config.print.items.opt("top_solid_layers").set(3);
        config.print.items.opt("bottom_solid_layers").set(3);
        config.print.items.opt("fill_density").set(Percentage{15.0});
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("arc_fitting").set(Domain::ArcFittingType::EmitCenter);
        return config;
    };

    GIVEN("20x20x20 cube sliced with Athena Interlocking Perimeters") {
        TestConfig  config = make_interlocking_config();
        std::string gcode  = Slic3r::Test::slice({Slic3r::Test::TestMesh::cube_20x20x20}, config);

        THEN("G-code emits Interlocking perimeter role, modulated flow tags, and no G2/G3 arcs inside interlocking") {
            REQUIRE(!gcode.empty());
            CHECK(gcode.find(";TYPE:Interlocking perimeter\n") != std::string::npos);
            CHECK(gcode.find(";Interlocking: E100% F100.0%\n") != std::string::npos);
            CHECK(gcode.find(";Interlocking: E146% F68.6%\n") != std::string::npos);
            CHECK(gcode.find(";Interlocking: E200% F50.0%\n") != std::string::npos);

            // Verify no G2/G3 arc moves are emitted while printing Interlocking perimeter,
            // and verify libpgcode parses Interlocking perimeter with distinct width bands
            // only on buried interior layers (not on top/bottom solid buffer layers).
            std::istringstream iss(gcode);
            std::string        line;
            bool               in_interlocking = false;
            size_t             il_moves        = 0;
            size_t             il_arcs         = 0;
            while (std::getline(iss, line)) {
                if (line.rfind(";TYPE:", 0) == 0) {
                    in_interlocking = (line == ";TYPE:Interlocking perimeter");
                } else if (in_interlocking) {
                    if (line.rfind("G1 ", 0) == 0 && line.find(" E") != std::string::npos)
                        ++il_moves;
                    else if (line.rfind("G2 ", 0) == 0 || line.rfind("G3 ", 0) == 0)
                        ++il_arcs;
                }
            }
            CHECK(il_moves > 100);
            CHECK(il_arcs == 0);

            Biz::libpgcode::ProcessorConfig proc_cfg;
            proc_cfg.producer = Biz::libpgcode::GCodeProducer::PrusaSlicer;
            Biz::libpgcode::Processor proc(std::move(proc_cfg));
            proc.process_buffer(std::string(gcode));
            Biz::libpgcode::ProcessorResult parsed = proc.finalize();

            size_t            parsed_il_moves = 0;
            float             min_il_w        = 1e9f;
            float             max_il_w        = 0.0f;
            float             min_il_z        = 1e9f;
            float             max_il_z        = 0.0f;
            float             min_x           = 1e9f;
            float             max_x           = -1e9f;
            std::map<int, float> min_il_x_by_layer;
            for (const Biz::libpgcode::MoveVertex &mv : parsed.moves()) {
                if (mv.type != Biz::libpgcode::MoveType::Extrude)
                    continue;
                min_x = std::min(min_x, mv.position.x());
                max_x = std::max(max_x, mv.position.x());
                if (mv.extrusion_role == Domain::GCodeExtrusionRole::InterlockingPerimeter) {
                    ++parsed_il_moves;
                    min_il_w = std::min(min_il_w, mv.width);
                    max_il_w = std::max(max_il_w, mv.width);
                    min_il_z = std::min(min_il_z, mv.position.z());
                    max_il_z = std::max(max_il_z, mv.position.z());
                    const int layer_idx = int(std::lround(mv.position.z() / 0.2f)) - 1;
                    auto [it, inserted] = min_il_x_by_layer.emplace(layer_idx, mv.position.x());
                    if (!inserted)
                        it->second = std::min(it->second, mv.position.x());
                }
            }
            CHECK(parsed_il_moves > 100);
            // Visual width scales by sqrt(flow): 100% (~0.45mm) up to 200% (~0.63mm).
            CHECK(max_il_w > min_il_w * 1.3f);
            // Bottom 3 layers (z <= 0.6) and top 3 layers (z >= 19.6) must stay free of interlocking.
            CHECK(min_il_z > 0.65f);
            CHECK(max_il_z < 19.55f);
            // Cube outer X span stays ~20 mm.
            CHECK((max_x - min_x) > 19.0f);
            CHECK((max_x - min_x) < 20.5f);
            // Adjacent odd/even buried layers stagger their outermost interlocking shell X position.
            REQUIRE(min_il_x_by_layer.count(10) == 1);
            REQUIRE(min_il_x_by_layer.count(11) == 1);
            CHECK(std::abs(min_il_x_by_layer[10] - min_il_x_by_layer[11]) > 0.02f);
        }
    }

    GIVEN("20x20x20 cube with Perimeters While Interlocking (PWI) and spiral vase mode") {
        TestConfig pwi_cfg = make_interlocking_config();
        pwi_cfg.print.items.opt("perimeters").set(3);
        pwi_cfg.print.items.opt("interlock_regular_perimeters").set(1);
        std::string pwi_gcode = Slic3r::Test::slice({Slic3r::Test::TestMesh::cube_20x20x20}, pwi_cfg);
        THEN("PWI mode succeeds and emits interlocking perimeters") {
            REQUIRE(!pwi_gcode.empty());
            CHECK(pwi_gcode.find(";TYPE:Interlocking perimeter\n") != std::string::npos);
            CHECK(pwi_gcode.find(";Interlocking: E200% F50.0%\n") != std::string::npos);
        }

        TestConfig vase_cfg = make_interlocking_config();
        vase_cfg.print.items.opt("spiral_vase").set(true);
        vase_cfg.print.items.opt("perimeters").set(1);
        vase_cfg.print.items.opt("top_solid_layers").set(0);
        vase_cfg.print.items.opt("bottom_solid_layers").set(1);
        vase_cfg.print.items.opt("fill_density").set(Percentage{0.0});
        std::string vase_gcode = Slic3r::Test::slice({Slic3r::Test::TestMesh::cube_20x20x20}, vase_cfg);
        THEN("Spiral vase mode disables interlocking perimeters") {
            REQUIRE(!vase_gcode.empty());
            CHECK(vase_gcode.find(";TYPE:Interlocking perimeter") == std::string::npos);
        }
    }
}
