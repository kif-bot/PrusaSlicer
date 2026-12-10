#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "libslic3r/libslic3r.h"
#include "libslic3r/Print.hpp"
#include "libslic3r/Layer.hpp"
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

namespace {

// Islands of the first layer of an object made of two 10 x 10 x 2 mm boxes side by side with a
// gap between them. The second box is a part with its own fill density, so that the object has
// two regions.
size_t first_layer_islands(double gap, double slice_closing_radius)
{
    using Biz::Algorithms::ModelObject::add_volume;
    using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;

    TestConfig config;
    config.print.items.opt("elefant_foot_compensation").set(0.2);
    config.print.items.opt("slice_closing_radius").set(slice_closing_radius);
    config.print.items.opt("skirts").set(0);

    Print print;
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name += "boxes.stl";
    add_volume(object, make_cube(10., 10., 2.));
    Domain::TriangleMesh second = make_cube(10., 10., 2.);
    second.translate(Vec3f(float(10. + gap), 0.f, 0.f));
    Domain::ModelVolume* volume = add_volume(object, second);
    volume->volume_settings.overrides.set("fill_density", Domain::Percentage{50});
    object->add_instance();
    init_print(std::initializer_list<Domain::TriangleMesh>{}, print, model, config);
    print.process();
    REQUIRE(print.objects().size() == 1);
    REQUIRE(!print.objects().front()->layers().empty());
    return print.objects().front()->layers().front()->lslices.size();
}

} // namespace

TEST_CASE(
    "PrintObject: The first layer of an object with several regions is closed with its own slice closing radius",
    "[PrintObject]"
)
{
    // With elephant foot compensation, the first layer of an object with several regions is closed
    // by 1.5 times the slice closing radius, which joins the two boxes across a 0.75 mm gap with a
    // radius of 0.3 mm but not with the default radius. The slicing itself closes gaps up to twice
    // the radius only. Each object is to use its own radius, also after an object with another one
    // was sliced in the same process.
    const double gap = 0.75;
    CHECK(first_layer_islands(gap, 0.049) == 2);
    CHECK(first_layer_islands(gap, 0.3) == 1);
    CHECK(first_layer_islands(gap, 0.049) == 2);
}
