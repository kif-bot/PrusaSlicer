#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include "libslic3r/libslic3r.h"
#include "libslic3r/Print.hpp"
#include "libslic3r/Layer.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"

#include "test_data.hpp"

using namespace Slic3r;
using namespace Slic3r::Test;
using namespace Catch;
using Domain::FloatOrPercentage;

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

TEST_CASE(
    "PrintObject: A height range with a layer height overrides the variable layer height profile",
    "[PrintObject]"
)
{
    // A 20 mm cube with a variable layer height profile of 0.1 mm and a height range at 5-10 mm with
    // 0.2 mm layers. The layers well inside the range are 0.2 mm, the layers away from it 0.1 mm.
    using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    Print print;
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name += "cube.stl";
    Biz::Algorithms::ModelObject::add_volume(object, make_cube(20., 20., 20.));
    object->layer_height_profile.set(Domain::ZHeightPairs{{0., 0.1}, {20., 0.1}});
    Domain::VolumeSettings range_settings;
    range_settings.overrides.set("layer_height", 0.2);
    object->layer_config_ranges.insert({{5., 10.}, std::move(range_settings)});
    object->add_instance();
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    print.process();

    size_t inside = 0, outside = 0;
    for (const Layer* layer : print.objects().front()->layers()) {
        const double bottom = layer->print_z - layer->height;
        if (bottom >= 5.5 && layer->print_z <= 9.5) {
            CHECK(layer->height == Approx(0.2));
            ++inside;
        } else if (layer->print_z > 1. && (layer->print_z < 3. || bottom > 12.)) {
            CHECK(layer->height == Approx(0.1));
            ++outside;
        }
    }
    CHECK(inside > 0);
    CHECK(outside > 0);
}

TEST_CASE(
    "PrintObject: Adding or removing a height range layer height equal to the object's re-slices",
    "[PrintObject]"
)
{
    // A 20 mm cube with 0.2 mm layers, a variable layer height profile of 0.1 mm and a height range
    // at 5-10 mm. Overriding the layer height of the range with 0.2 mm, the object's own layer
    // height, makes the layers inside the range 0.2 mm, removing the override makes them 0.1 mm.
    using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    Print print;
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name += "cube.stl";
    Biz::Algorithms::ModelObject::add_volume(object, make_cube(20., 20., 20.));
    object->layer_height_profile.set(Domain::ZHeightPairs{{0., 0.1}, {20., 0.1}});
    object->layer_config_ranges.insert({{5., 10.}, Domain::VolumeSettings{}});
    object->add_instance();
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);

    const auto layer_heights_inside_range = [&print]()
    {
        print.process();
        std::vector<double> heights;
        for (const Layer* layer : print.objects().front()->layers()) {
            if (layer->print_z - layer->height >= 5.5 && layer->print_z <= 9.5) {
                heights.push_back(layer->height);
            }
        }
        REQUIRE(!heights.empty());
        return heights;
    };
    const auto all_equal = [](const std::vector<double>& heights, const double height)
    {
        return std::all_of(
            heights.begin(),
            heights.end(),
            [height](const double h) { return std::abs(h - height) < EPSILON; }
        );
    };

    CHECK(all_equal(layer_heights_inside_range(), 0.1));

    Domain::VolumeSettings& range_settings = object->layer_config_ranges.begin()->second;
    range_settings.overrides.set("layer_height", 0.2);
    Test::update_print(print, model, config);
    CHECK(all_equal(layer_heights_inside_range(), 0.2));

    range_settings.overrides.disable("layer_height");
    Test::update_print(print, model, config);
    CHECK(all_equal(layer_heights_inside_range(), 0.1));
}
