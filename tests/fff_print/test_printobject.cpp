#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "libslic3r/libslic3r.h"
#include "libslic3r/Print.hpp"
#include "libslic3r/Layer.hpp"
#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"

#include "test_data.hpp"

using namespace Slic3r;
using namespace Slic3r::Test;
using namespace Catch;
using Domain::FloatOrPercentage;

TEST_CASE("Intersection volumes clip printable slices", "[PrintObject][KeepInside]")
{
    using Biz::Algorithms::ExPolygon::area;
    using Biz::Algorithms::ModelObject::add_volume;
    using Biz::Algorithms::TriangleMesh::make_cube;
    using Domain::ModelVolumeType;

    Print print;
    TestConfig config;
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("elefant_foot_compensation").set(0.0);
    config.print.items.opt("xy_size_compensation").set(0.0);
    Domain::Model model;
    Domain::ModelObject& object = *model.add_object();
    add_volume(&object, make_cube(20., 20., 20.));
    object.add_instance();
    constexpr double area_scale = SCALING_FACTOR * SCALING_FACTOR;

    const auto add_mask =
        [&](double width, double x, double z, double height = 10.) -> Domain::ModelVolume&
    {
        Domain::ModelVolume& volume = *add_volume(
            &object,
            make_cube(width, 20., height),
            ModelVolumeType::IntersectionVolume
        );
        volume.set_offset(Vec3d{x, 0., z});
        return volume;
    };
    const auto slice = [&]
    {
        init_print(std::initializer_list<Domain::TriangleMesh>{}, print, model, config, 0, true);
        REQUIRE(print.objects().size() == 1);
        print.process();
    };
    const auto check_error = [&](Biz::Slicing::ErrorCode expected)
    {
        try {
            slice();
            FAIL("Expected a slicing error");
        } catch (const Biz::Slicing::Exception& error) {
            CHECK(error.error().code == expected);
            CHECK(error.error().model_object_id == object.id());
        }
    };

    SECTION("A partial overlap keeps the selected half and clears the upper layers")
    {
        Domain::ModelVolume& mask = add_mask(10., 10., 0.);
        slice();
        const auto check_half = [&](double min_x)
        {
            const PrintObject& printed = *print.objects().front();
            REQUIRE(printed.layers().size() == 50);
            const double x = min_x + printed.trafo_centered().translation().x();
            for (const Layer* layer : printed.layers()) {
                const auto bounds = Biz::Algorithms::ExPolygon::get_extents(layer->lslices);
                CHECK(unscale<double>(bounds.min.x()) == Approx(x).margin(1e-5));
                CHECK(unscale<double>(bounds.max.x()) == Approx(x + 10.).margin(1e-5));
            }
        };
        check_half(10.);
        mask.set_offset(Vec3d::Zero());
        slice();
        check_half(0.);
    }
    SECTION("Overlapping and disjoint masks keep their union")
    {
        add_mask(5., 0., 0.);
        add_mask(5., 3., 0.);
        add_mask(5., 15., 0.);
        slice();
        const auto& polygons = print.objects().front()->layers().front()->lslices;
        CHECK(polygons.size() == 2);
        CHECK(area(polygons) * area_scale == Approx(260.));
    }
    SECTION("A negative volume retains its hole inside the kept region")
    {
        add_mask(10., 10., 0.);
        Domain::ModelVolume& hole =
            *add_volume(&object, make_cube(4., 4., 20.), ModelVolumeType::NEGATIVE_VOLUME);
        hole.set_offset(Vec3d{13., 8., 0.});
        slice();
        const auto& polygons = print.objects().front()->layers().front()->lslices;
        REQUIRE(polygons.size() == 1);
        CHECK(polygons.front().holes.size() == 1);
        CHECK(area(polygons) * area_scale == Approx(184.));
    }
    SECTION("A core through a closed cavity keeps both walls and the empty layers between them")
    {
        Domain::ModelVolume& cavity =
            *add_volume(&object, make_cube(10., 10., 10.), ModelVolumeType::NEGATIVE_VOLUME);
        cavity.set_offset(Vec3d{5., 5., 5.});
        Domain::ModelVolume& core =
            *add_volume(&object, make_cube(8., 8., 20.), ModelVolumeType::IntersectionVolume);
        core.set_offset(Vec3d{6., 6., 0.});
        slice();
        const auto layers = print.objects().front()->layers();
        REQUIRE(layers.size() == 100);
        for (const Layer* layer : layers) {
            const bool in_cavity = layer->slice_z > 5. && layer->slice_z < 15.;
            CHECK(area(layer->lslices) * area_scale == Approx(in_cavity ? 0. : 64.));
        }
    }
    SECTION("Clipping retains an ordinary modifier's settings")
    {
        config.print.items.opt("perimeters").set(2);
        add_mask(10., 10., 0.);
        Domain::ModelVolume& modifier =
            *add_volume(&object, make_cube(10., 20., 20.), ModelVolumeType::PARAMETER_MODIFIER);
        modifier.set_offset(Vec3d{5., 0., 0.});
        modifier.volume_settings.overrides.set("perimeters", 4);
        slice();
        const Layer& layer   = *print.objects().front()->layers().front();
        double base_area     = 0.;
        double modifier_area = 0.;
        for (const LayerRegion* region : layer.regions()) {
            const double region_area = area(to_expolygons(region->slices().surfaces)) * area_scale;
            const int perimeters =
                region->region().extruder_config_value<int>("perimeters", FlowRole::frPerimeter);
            if (perimeters == 4) {
                modifier_area += region_area;
            } else if (perimeters == 2) {
                base_area += region_area;
            }
        }
        CHECK(modifier_area == Approx(100.));
        CHECK(base_area == Approx(100.));
    }
    SECTION("Uncropped geometry stays whole")
    {
        SECTION("Without a keep volume") {}
        SECTION("With a keep volume covering the object")
        {
            add_mask(20., 0., 0., 20.);
        }
        slice();
        const auto layers = print.objects().front()->layers();
        REQUIRE(layers.size() == 100);
        CHECK(area(layers.front()->lslices) * area_scale == Approx(400.));
    }
    SECTION("A mask that misses the object leaves no printable layers")
    {
        add_mask(5., 30., 0.);
        check_error(Biz::Slicing::ErrorCode::NoLayers);
    }
    SECTION("A mask above the bed cannot leave the object floating")
    {
        add_mask(10., 10., 5.);
        check_error(Biz::Slicing::ErrorCode::NoExtrusionInFirstLayer);
    }
}

SCENARIO("PrintObject: object layer heights", "[PrintObject]") {
    GIVEN("20mm cube and default initial config, initial layer height of 2mm") {
        WHEN("generate_object_layers() is called for 2mm layer heights and nozzle diameter of 3mm") {
            Slic3r::Print print;

            TestConfig config{1, 3.0};
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{2.0});
            config.print.items.opt("layer_height").set(2.0);

            Slic3r::Test::init_and_process_print({TestMesh::cube_20x20x20}, print, config);
            SpanOfConstPtrs<Layer> layers = print.objects().front()->layers();
            THEN("The output vector has 10 entries") {
                REQUIRE(layers.size() == 10);
            }
            AND_THEN("Each layer is approximately 2mm above the previous Z") {
                double last = 0.0;
                for (size_t i = 0; i < layers.size(); ++ i) {
                    REQUIRE((layers[i]->print_z - last) == Approx(2.0));
                    last = layers[i]->print_z;
                }
            }
        }
        WHEN("generate_object_layers() is called for 10mm layer heights and nozzle diameter of 11mm") {
            Slic3r::Print print;

            TestConfig config{1, 11.0};
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{2.0});
            config.print.items.opt("layer_height").set(10.0);
            Slic3r::Test::init_and_process_print({TestMesh::cube_20x20x20}, print, config);

            SpanOfConstPtrs<Layer> layers = print.objects().front()->layers();
			THEN("The output vector has 3 entries") {
                REQUIRE(layers.size() == 3);
            }
            AND_THEN("Layer 0 is at 2mm") {
                REQUIRE(layers.front()->print_z == Approx(2.0));
            }
            AND_THEN("Layer 1 is at 12mm") {
                REQUIRE(layers[1]->print_z == Approx(12.0));
            }
        }
        WHEN("generate_object_layers() is called for 15mm layer heights and nozzle diameter of 16mm") {
            Slic3r::Print print;

            TestConfig config{1, 16.0};
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{2.0});
            config.print.items.opt("layer_height").set(15.0);

            Slic3r::Test::init_and_process_print({TestMesh::cube_20x20x20}, print, config);
            SpanOfConstPtrs<Layer> layers = print.objects().front()->layers();

			THEN("The output vector has 2 entries") {
                REQUIRE(layers.size() == 2);
            }
            AND_THEN("Layer 0 is at 2mm") {
                REQUIRE(layers[0]->print_z == Approx(2.0));
            }
            AND_THEN("Layer 1 is at 17mm") {
                REQUIRE(layers[1]->print_z == Approx(17.0));
            }
        }
    }
}

TEST_CASE("PrintObject: extreme mesh coordinates (regression test for coord_t overflow)", "[PrintObject]") {
    using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;

    GIVEN("A 20mm cube translated to Y=3000mm (beyond coord_t range when scaled)") {
        Domain::TriangleMesh cube = make_cube(20.0, 20.0, 20.0);

        const float offset{3000.0f};
        // Center will be at Y=3010mm, scaled = 3,010,000,000 > int32_t max (2,147,483,647)
        cube.translate(Vec3f(0.0f, offset, 0.0f));

        Print print;
        TestConfig config;
        Domain::Model model;
        config.print.items.opt("layer_height").set(0.2);

        Domain::ModelObject *object = model.add_object();
        object->name += "cube.stl";

        using Biz::Algorithms::ModelObject::add_volume;
        Domain::ModelVolume* volume{add_volume(object, cube)};
        object->add_instance();
        volume->set_offset(Vec3d{0.0, -offset, 0.0});

        init_print(std::initializer_list<Domain::TriangleMesh>{}, print, model, config, 0, true);
        REQUIRE_NOTHROW(print.process());

        THEN("Print has layers (slicing succeeded)") {
            REQUIRE(!print.objects().empty());
            const PrintObject* obj = print.objects().front();
            REQUIRE(obj->layers().size() > 0);
        }

        AND_THEN("Layers have non-empty slices") {
            const PrintObject* obj = print.objects().front();
            size_t non_empty_layers = 0;
            for (const Layer* layer : obj->layers()) {
                if (!layer->lslices.empty()) {
                    non_empty_layers++;
                }
            }

            REQUIRE(non_empty_layers == obj->layers().size());
        }

        AND_THEN("Instance shift is correct (no overflow)") {
            const PrintObject* obj = print.objects().front();
            const PrintInstance& inst = obj->instances().front();
            REQUIRE(inst.shift().y() > 0); // Should be positive, not negative from overflow.
        }
    }
}
