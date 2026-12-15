#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <functional>

#include <algorithm>

#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/Polyline.hpp"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Support/SupportCommon.hpp"
#include "libslic3r/Support/SupportParameters.hpp"

#include "test_data.hpp" // get access to init_print, etc

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"

using namespace Slic3r::Test;
using namespace Slic3r;
using Domain::FloatOrPercentage;
using Domain::Percentage;
using Domain::SupportMode;
using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;
using Slic3r::Domain::BoundingBox3d;
using Slic3r::Domain::TriangleMesh;

TEST_CASE("SupportMaterial: Three raft layers created", "[SupportMaterial]")
{
	Slic3r::Print print;

    TestConfig config;
    config.print.items.opt("support_material").set(SupportMode::Everywhere);
    config.print.items.opt("raft_layers").set(3);

	Slic3r::Test::init_and_process_print({ TestMesh::cube_20x20x20 }, print, config);
    REQUIRE(print.objects().front()->support_layers().size() == 3);
}

SCENARIO("SupportMaterial: support_layers_z and contact_distance", "[SupportMaterial]")
{
    // Box h = 20mm, hole bottom at 5mm, hole height 10mm (top edge at 15mm).
    Domain::TriangleMesh mesh = Slic3r::Test::mesh(Slic3r::Test::TestMesh::cube_with_hole);
    mesh.rotate(float(M_PI / 2), Domain::Axis::X);
//    mesh.write_binary("d:\\temp\\cube_with_hole.stl");

	auto check = [](Slic3r::Print &print, bool &first_support_layer_height_ok, bool &layer_height_minimum_ok, bool &layer_height_maximum_ok, bool &top_spacing_ok)
	{
        SpanOfConstPtrs<SupportLayer> support_layers = print.objects().front()->support_layers();

		first_support_layer_height_ok = support_layers.front()->print_z == print.config().get<FloatOrPercentage>("first_layer_height").float_value();

		layer_height_minimum_ok = true;
		layer_height_maximum_ok = true;
		double min_layer_height = print.config().get<std::vector<double>>("min_layer_height").front();
		double max_layer_height = std::get<double>(print.config().hw_config().tools.front().features.at("nozzle_diameter"));
		if (print.config().get<std::vector<double>>("max_layer_height").front() > EPSILON)
			max_layer_height = std::min(max_layer_height, print.config().get<std::vector<double>>("max_layer_height").front());
		for (size_t i = 1; i < support_layers.size(); ++ i) {
			if (support_layers[i]->print_z - support_layers[i - 1]->print_z < min_layer_height - EPSILON)
				layer_height_minimum_ok = false;
			if (support_layers[i]->print_z - support_layers[i - 1]->print_z > max_layer_height + EPSILON)
				layer_height_maximum_ok = false;
		}

#if 0
		double expected_top_spacing = print.default_object_config().layer_height + print.config().nozzle_diameter.get_at(0);
		bool wrong_top_spacing = 0;
        std::vector<double> top_z { 1.1 };
		for (double top_z_el : top_z) {
			// find layer index of this top surface.
			size_t layer_id = -1;
			for (size_t i = 0; i < support_z.size(); ++ i) {
				if (abs(support_z[i] - top_z_el) < EPSILON) {
					layer_id = i;
					i = static_cast<int>(support_z.size());
				}
			}

			// check that first support layer above this top surface (or the next one) is spaced with nozzle diameter
			if (abs(support_z[layer_id + 1] - support_z[layer_id] - expected_top_spacing) > EPSILON && 
				abs(support_z[layer_id + 2] - support_z[layer_id] - expected_top_spacing) > EPSILON) {
				wrong_top_spacing = 1;
			}
		}
		d = ! wrong_top_spacing;
#else
		top_spacing_ok = true;
#endif
	};

    GIVEN("A print object having one modelObject") {
        WHEN("First layer height = 0.4") {
			Slic3r::Print print;

            TestConfig config;
            config.print.items.opt("support_material").set(SupportMode::Everywhere);
            config.print.items.opt("layer_height").set(0.2);
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.4});
            config.print.items.opt("dont_support_bridges").set(false);

			Slic3r::Test::init_and_process_print({ mesh }, print, config);
			bool a, b, c, d;
            check(print, a, b, c, d);
            THEN("First layer height is honored")					{ REQUIRE(a == true); }
            THEN("No null or negative support layers")				{ REQUIRE(b == true); }
            THEN("No layers thicker than nozzle diameter")			{ REQUIRE(c == true); }
//            THEN("Layers above top surfaces are spaced correctly")	{ REQUIRE(d == true); }
        }
        WHEN("Layer height = 0.2 and, first layer height = 0.3") {
			Slic3r::Print print;

            TestConfig config;
            config.print.items.opt("support_material").set(SupportMode::Everywhere);
            config.print.items.opt("layer_height").set(0.2);
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.3});
            config.print.items.opt("dont_support_bridges").set(false);

			Slic3r::Test::init_and_process_print({ mesh }, print, config);
            bool a, b, c, d;
            check(print, a, b, c, d);
            THEN("First layer height is honored")					{ REQUIRE(a == true); }
            THEN("No null or negative support layers")				{ REQUIRE(b == true); }
            THEN("No layers thicker than nozzle diameter")			{ REQUIRE(c == true); }
//            THEN("Layers above top surfaces are spaced correctly")	{ REQUIRE(d == true); }
        }
        WHEN("Layer height = nozzle_diameter[0]") {
			Slic3r::Print print;

            TestConfig config;
            config.print.items.opt("support_material").set(SupportMode::Everywhere);
            config.print.items.opt("layer_height").set(0.2);
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.3});
            config.print.items.opt("dont_support_bridges").set(false);

			Slic3r::Test::init_and_process_print({ mesh }, print, config);
            bool a, b, c, d;
            check(print, a, b, c, d);
            THEN("First layer height is honored")					{ REQUIRE(a == true); }
            THEN("No null or negative support layers")				{ REQUIRE(b == true); }
            THEN("No layers thicker than nozzle diameter")			{ REQUIRE(c == true); }
//            THEN("Layers above top surfaces are spaced correctly")	{ REQUIRE(d == true); }
        }
    }
}

TEST_CASE("SupportMaterial: Raft under a levitating object", "[SupportMaterial]")
{
    using Biz::Algorithms::TriangleMesh::make_cube;

    // 20mm cube lifted 10mm into the air.
    TriangleMesh cube = make_cube(20.0, 20.0, 20.0);
    cube.translate(Vec3f(0.0f, 0.0f, 10.0f));

    TestConfig config;
    config.print.items.opt("support_material").set(SupportMode::Everywhere);
    config.print.items.opt("raft_layers").set(20);

    Print print;
    Test::init_and_process_print({cube}, print, config, false);

    const PrintObject* object   = print.objects().front();
    const SlicingParameters& sp = object->slicing_parameters();

    // The raft must have at least one dense interface layer.
    bool has_interface_layer = false;
    for (const SupportLayer* support_layer : object->support_layers()) {
        if (support_layer->print_z > sp.raft_interface_top_z + EPSILON) {
            continue;
        }

        const ExtrusionRole role = support_layer->support_fills.role();
        if (role.is_support_interface()) {
            has_interface_layer = true;
        }
    }

    REQUIRE(has_interface_layer);
}

TEST_CASE("SupportMaterial: Raft under a levitating edge-balanced object", "[SupportMaterial]")
{
    using Biz::Algorithms::TriangleMesh::make_cube;

    // 20mm cube tilted 45 deg onto its edge and lifted 10mm into the air.
    TriangleMesh cube = make_cube(20.0, 20.0, 20.0);
    cube.rotate(std::numbers::pi_v<float> / 4.f, Axis::X);
    const BoundingBox3d bb = cube.bounding_box();
    cube.translate(Vec3f(
        static_cast<float>(-bb.min.x()),
        static_cast<float>(-bb.min.y()),
        static_cast<float>(10.0 - bb.min.z())
    ));

    TestConfig config;
    config.print.items.opt("support_material").set(SupportMode::Everywhere);
    config.print.items.opt("raft_layers").set(20);

    Print print;
    Test::init_and_process_print({cube}, print, config, false);

    const PrintObject* object   = print.objects().front();
    const SlicingParameters& sp = object->slicing_parameters();

    // The raft interface must have role SupportMaterialInterface, not Mixed.
    // Mixed means a dense interface only on the edge plus the support columns.
    bool pure_raft_interface_layer = false;
    for (const SupportLayer* support_layer : object->support_layers()) {
        if (support_layer->print_z > sp.raft_interface_top_z + EPSILON) {
            continue;
        }

        if (support_layer->support_fills.role() == ExtrusionRole::SupportMaterialInterface) {
            pure_raft_interface_layer = true;
        }
    }

    REQUIRE(pure_raft_interface_layer);
}

TEST_CASE("SupportMaterial: Brim keeps the first layer under interface layers", "[SupportMaterial]")
{
    // With a brim, the islands of the first support layer are kept only if some support is printed
    // on top of them. The support printed on top may be an interface or a contact layer, and the
    // support layers of separate columns may have different heights.
    TestConfig config;
    config.print.items.opt("brim_type").set(Domain::BrimType::OuterOnly);
    config.print.items.opt("brim_width").set(5.);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    Print print;
    Test::init_and_process_print({TestMesh::cube_20x20x20}, print, config);
    const PrintObject& object = *print.objects().front();
    REQUIRE(object.has_brim());

    // 10x10 mm squares next to the object, outside of its brim and 10 mm apart, so they stay apart
    // after the first layer expansion.
    const BoundingBox object_bbox = get_extents(object.layers().front()->lslices);
    auto square                   = [&object_bbox](const int idx)
    {
        const coord_t x = object_bbox.max.x() + scaled<coord_t>(15. + 20. * idx);
        const coord_t y = object_bbox.min.y();
        return Polygon{
            {x, y},
            {x + scaled<coord_t>(10.), y},
            {x + scaled<coord_t>(10.), y + scaled<coord_t>(10.)},
            {x, y + scaled<coord_t>(10.)}
        };
    };
    // The layout of #236: interface layers start on top of the first layer, the second base layer is
    // empty.
    const Polygon under_interfaces = square(0);
    // A thin top contact on top of the first layer, ending at 0.3 mm.
    const Polygon under_contact = square(1);
    // A thick base layer on top of the first layer, ending at 0.475 mm.
    const Polygon under_base = square(2);
    // Nothing on top of the first layer, only an interface higher above.
    const Polygon stray = square(3);

    using namespace FFFSupport;
    SupportGeneratorLayerStorage layer_storage;
    auto add_layer =
        [&layer_storage](
            SupportGeneratorLayersPtr& layers,
            SupporLayerType type,
            double print_z,
            double height,
            Polygons polygons
        )
    {
        SupportGeneratorLayer& layer = layer_storage.allocate_unguarded(type);
        layer.print_z                = print_z;
        layer.height                 = height;
        layer.bottom_z               = print_z - height;
        layer.polygons               = std::move(polygons);
        layers.push_back(&layer);
    };
    SupportGeneratorLayersPtr top_contacts;
    SupportGeneratorLayersPtr interface_layers;
    SupportGeneratorLayersPtr base_interface_layers;
    SupportGeneratorLayersPtr base_layers;
    add_layer(
        base_layers,
        SupporLayerType::Base,
        0.2,
        0.2,
        {under_interfaces, under_contact, under_base, stray}
    );
    add_layer(base_layers, SupporLayerType::Base, 0.4, 0.2, {});
    add_layer(base_layers, SupporLayerType::Base, 0.475, 0.275, {under_base});
    add_layer(top_contacts, SupporLayerType::TopContact, 0.3, 0.1, {under_contact});
    add_layer(interface_layers, SupporLayerType::TopInterface, 0.4, 0.2, {under_interfaces});
    add_layer(interface_layers, SupporLayerType::TopInterface, 0.6, 0.2, {under_interfaces});
    add_layer(interface_layers, SupporLayerType::TopInterface, 0.8, 0.2, {stray});
    add_layer(top_contacts, SupporLayerType::TopContact, 0.8, 0.2, {under_interfaces});

    const SupportParameters support_params(object);
    const SupportGeneratorLayersPtr raft_layers = FFFSupport::generate_raft_base(
        object,
        support_params,
        object.slicing_parameters(),
        top_contacts,
        interface_layers,
        base_interface_layers,
        base_layers,
        layer_storage
    );
    REQUIRE(raft_layers.empty());
    const Polygons& first_layer = base_layers.front()->polygons;
    auto covered                = [&first_layer](const Polygon& square)
    {
        return Biz::Algorithms::Polygon::area(intersection(first_layer, Polygons{square}))
            / square.area();
    };
    CHECK(covered(under_interfaces) > 0.9);
    CHECK(covered(under_contact) > 0.9);
    CHECK(covered(under_base) > 0.9);
    CHECK(covered(stray) == 0.);
}

// A square frame standing on the bed: outer x outer, with a centred square hole of size inner.
static TriangleMesh
make_frame(const float outer, const float inner, const float height, const float z)
{
    const float wall  = 0.5f * (outer - inner);
    TriangleMesh mesh = make_cube(outer, wall, height);
    TriangleMesh back = make_cube(outer, wall, height);
    back.translate(Vec3f(0.f, outer - wall, 0.f));
    mesh.merge(back);
    TriangleMesh left = make_cube(wall, inner, height);
    left.translate(Vec3f(0.f, wall, 0.f));
    mesh.merge(left);
    TriangleMesh right = make_cube(wall, inner, height);
    right.translate(Vec3f(outer - wall, wall, 0.f));
    mesh.merge(right);
    mesh.translate(Vec3f(-0.5f * outer, -0.5f * outer, z));
    return mesh;
}

// Configuration of grid or snug support on the build plate only.
static TestConfig support_on_build_plate_only_config(const Domain::SupportMaterialStyle style)
{
    TestConfig config;
    config.print.items.opt("support_material").set(SupportMode::Everywhere);
    config.print.items.opt("support_material_buildplate_only").set(true);
    config.print.items.opt("support_material_style").set(style);
    config.print.items.opt("support_material_spacing").set(2.);
    config.print.items.opt("support_material_contact_distance").set(0.2);
    config.print.items.opt("support_material_interface_layers").set(2);
    config.print.items.opt("elefant_foot_compensation").set(0.2);
    config.print.items.opt("layer_height").set(0.15);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    return config;
}

// A square of the given size centred on the object, in the coordinates of its layers.
static Polygon centred_square(const PrintObject& object, const double size)
{
    const BoundingBox bbox = get_extents(object.layers().front()->lslices);
    const Point center((bbox.min.x() + bbox.max.x()) / 2, (bbox.min.y() + bbox.max.y()) / 2);
    const coord_t r = scaled<coord_t>(0.5 * size);
    return Polygon{
        {center.x() - r, center.y() - r},
        {center.x() + r, center.y() - r},
        {center.x() + r, center.y() + r},
        {center.x() - r, center.y() + r}
    };
}

// Length of the support extrusions of a support layer inside the region, in mm.
static double support_length_inside(const SupportLayer& layer, const Polygons& region)
{
    Polylines polylines;
    for (const ExtrusionEntity* entity : layer.support_fills.entities)
        entity->collect_polylines(polylines);
    return unscaled(Biz::Algorithms::Polyline::total_length(intersection_pl(polylines, region)));
}

TEST_CASE(
    "SupportMaterial: Grid support on the build plate only stays out of holes of the object",
    "[SupportMaterial]"
)
{
    // A thin walled frame with a 6x6 mm hole through it, surrounded by an overhanging rim 2.7 mm above
    // the bed. Nothing above the hole needs support, so the first layer must not put any into it.
    TriangleMesh mesh = make_frame(8.f, 6.f, 10.f, 0.f);
    mesh.merge(make_frame(36.f, 8.f, 1.f, 2.7f));

    for (const Domain::SupportMaterialStyle style :
         {Domain::SupportMaterialStyle::smsGrid, Domain::SupportMaterialStyle::smsSnug})
    {
        Print print;
        Test::init_and_process_print({mesh}, print, support_on_build_plate_only_config(style));
        const PrintObject& object = *print.objects().front();
        REQUIRE(!object.support_layers().empty());
        const SupportLayer& first_layer = *object.support_layers().front();
        REQUIRE(std::abs(first_layer.print_z - 0.2) < EPSILON);
        // Support under the rim.
        REQUIRE(support_length_inside(first_layer, {centred_square(object, 36.)}) > 0.);
        // The hole, a bit shrunk.
        CHECK(support_length_inside(first_layer, {centred_square(object, 5.8)}) == 0.);
    }
}

TEST_CASE(
    "SupportMaterial: Grid support on the build plate only supports a lip over a hole of the object",
    "[SupportMaterial]"
)
{
    // A thin walled frame with a 6x6 mm hole through it, narrowed to 2x2 mm by an inward lip from 4 mm up.
    // The lip overhangs the hole all around, so support must stand on the bed in the hole up to the lip.
    TriangleMesh mesh = make_frame(8.f, 6.f, 4.f, 0.f);
    mesh.merge(make_frame(8.f, 2.f, 1.f, 4.f));

    for (const Domain::SupportMaterialStyle style :
         {Domain::SupportMaterialStyle::smsGrid, Domain::SupportMaterialStyle::smsSnug})
    {
        TestConfig config = support_on_build_plate_only_config(style);
        config.print.items.opt("dont_support_bridges").set(false);
        Print print;
        Test::init_and_process_print({mesh}, print, config);
        const PrintObject& object = *print.objects().front();
        REQUIRE(!object.support_layers().empty());
        REQUIRE(std::abs(object.support_layers().front()->print_z - 0.2) < EPSILON);
        // Under the lip: the hole, a bit shrunk, without the hole of the lip.
        const Polygons under_lip =
            diff(Polygons{centred_square(object, 5.8)}, Polygons{centred_square(object, 2.4)});
        for (const SupportLayer* layer : object.support_layers())
            if (layer->print_z < 3.5)
                CHECK(support_length_inside(*layer, under_lip) > 0.);
    }
}

#if 0
// Test 8.
TEST_CASE("SupportMaterial: forced support is generated", "[SupportMaterial]")
{
    // Create a mesh & modelObject.
    TriangleMesh mesh = TriangleMesh::make_cube(20, 20, 20);

    Model model = Model();
    ModelObject *object = model.add_object();
    object->add_volume(mesh);
    model.add_default_instances();
    model.align_instances_to_origin();

    Print print = Print();

    std::vector<double> contact_z = {1.9};
    std::vector<double> top_z = {1.1};
    print.default_object_config.support_material_enforce_layers = 100;
    print.default_object_config.support_material = 0;
    print.default_object_config.layer_height = 0.2;
    print.default_object_config.set_deserialize("first_layer_height", "0.3");

    print.add_model_object(model.objects[0]);
    print.objects.front()->_slice();

    SupportMaterial *support = print.objects.front()->_support_material();
    auto support_z = support->support_layers_z(contact_z, top_z, print.default_object_config.layer_height);

    bool check = true;
    for (size_t i = 1; i < support_z.size(); i++) {
        if (support_z[i] - support_z[i - 1] <= 0)
            check = false;
    }

    REQUIRE(check == true);
}

// TODO
bool test_6_checks(Print& print)
{
	bool has_bridge_speed = true;

	// Pre-Processing.
	PrintObject* print_object = print.objects.front();
	print_object->infill();
	SupportMaterial* support_material = print.objects.front()->_support_material();
	support_material->generate(print_object);
	// TODO but not needed in test 6 (make brims and make skirts).

	// Exporting gcode.
	// TODO validation found in Simple.pm


	return has_bridge_speed;
}

// Test 6.
SCENARIO("SupportMaterial: Checking bridge speed", "[SupportMaterial]")
{
    GIVEN("Print object") {
        // Create a mesh & modelObject.
        TriangleMesh mesh = TriangleMesh::make_cube(20, 20, 20);

        Model model = Model();
        ModelObject *object = model.add_object();
        object->add_volume(mesh);
        model.add_default_instances();
        model.align_instances_to_origin();

        Print print = Print();
        print.config.brim_width = 0;
        print.config.skirts = 0;
        print.config.skirts = 0;
        print.default_object_config.support_material = 1;
        print.default_region_config.top_solid_layers = 0; // so that we don't have the internal bridge over infill.
        print.default_region_config.bridge_speed = 99;
        print.config.cooling = 0;
        print.config.set_deserialize("first_layer_speed", "100%");

        WHEN("support_material_contact_distance = 0.2") {
            print.default_object_config.support_material_contact_distance = 0.2;
            print.add_model_object(model.objects[0]);

            bool check = test_6_checks(print);
            REQUIRE(check == true); // bridge speed is used.
        }

        WHEN("support_material_contact_distance = 0") {
            print.default_object_config.support_material_contact_distance = 0;
            print.add_model_object(model.objects[0]);

            bool check = test_6_checks(print);
            REQUIRE(check == true); // bridge speed is not used.
        }

        WHEN("support_material_contact_distance = 0.2 & raft_layers = 5") {
            print.default_object_config.support_material_contact_distance = 0.2;
            print.default_object_config.raft_layers = 5;
            print.add_model_object(model.objects[0]);

            bool check = test_6_checks(print);
            REQUIRE(check == true); // bridge speed is used.
        }

        WHEN("support_material_contact_distance = 0 & raft_layers = 5") {
            print.default_object_config.support_material_contact_distance = 0;
            print.default_object_config.raft_layers = 5;
            print.add_model_object(model.objects[0]);

            bool check = test_6_checks(print);

            REQUIRE(check == true); // bridge speed is not used.
        }
    }
}

#endif


/* 

Old Perl tests, which were disabled by Vojtech at the time of first Support Generator refactoring.

#if 0
{
    my $config = Slic3r::Config::new_from_defaults;
    $config->set('support_material', 1);
    my @contact_z = my @top_z = ();
    
    my $test = sub {
        my $print = Slic3r::Test::init_print('20mm_cube', config => $config);
        my $object_config = $print->print->objects->[0]->config;
        my $flow = Slic3r::Flow->new_from_width(
            width               => $object_config->support_material_extrusion_width || $object_config->extrusion_width,
            role                => FLOW_ROLE_SUPPORT_MATERIAL,
            nozzle_diameter     => $print->config->nozzle_diameter->[$object_config->support_material_extruder-1] // $print->config->nozzle_diameter->[0],
            layer_height        => $object_config->layer_height,
        );
        my $support = Slic3r::Print::SupportMaterial->new(
            object_config       => $print->print->objects->[0]->config,
            print_config        => $print->print->config,
            flow                => $flow,
            interface_flow      => $flow,
            first_layer_flow    => $flow,
        );
        my $support_z = $support->support_layers_z($print->print->objects->[0], \@contact_z, \@top_z, $config->layer_height);
        my $expected_top_spacing = $support->contact_distance($config->layer_height, $config->nozzle_diameter->[0]);
        
        is $support_z->[0], $config->first_layer_height,
            'first layer height is honored';
        is scalar(grep { $support_z->[$_]-$support_z->[$_-1] <= 0 } 1..$#$support_z), 0,
            'no null or negative support layers';
        is scalar(grep { $support_z->[$_]-$support_z->[$_-1] > $config->nozzle_diameter->[0] + epsilon } 1..$#$support_z), 0,
            'no layers thicker than nozzle diameter';
        
        my $wrong_top_spacing = 0;
        foreach my $top_z (@top_z) {
            # find layer index of this top surface
            my $layer_id = first { abs($support_z->[$_] - $top_z) < epsilon } 0..$#$support_z;
            
            # check that first support layer above this top surface (or the next one) is spaced with nozzle diameter
            $wrong_top_spacing = 1
                if ($support_z->[$layer_id+1] - $support_z->[$layer_id]) != $expected_top_spacing
                && ($support_z->[$layer_id+2] - $support_z->[$layer_id]) != $expected_top_spacing;
        }
        ok !$wrong_top_spacing, 'layers above top surfaces are spaced correctly';
    };
    
    $config->set('layer_height', 0.2);
    $config->set('first_layer_height', 0.3);
    @contact_z = (1.9);
    @top_z = (1.1);
    $test->();
    
    $config->set('first_layer_height', 0.4);
    $test->();
    
    $config->set('layer_height', $config->nozzle_diameter->[0]);
    $test->();
}

{
    my $config = Slic3r::Config::new_from_defaults;
    $config->set('raft_layers', 3);
    $config->set('brim_width',  0);
    $config->set('skirts', 0);
    $config->set('support_material_extruder', 2);
    $config->set('support_material_interface_extruder', 2);
    $config->set('layer_height', 0.4);
    $config->set('first_layer_height', 0.4);
    my $print = Slic3r::Test::init_print('overhang', config => $config);
    ok my $gcode = Slic3r::Test::gcode($print), 'no conflict between raft/support and brim';
    
    my $tool = 0;
    Slic3r::GCode::Reader->new->parse($gcode, sub {
        my ($self, $cmd, $args, $info) = @_;
        
        if ($cmd =~ /^T(\d+)/) {
            $tool = $1;
        } elsif ($info->{extruding}) {
            if ($self->Z <= ($config->raft_layers * $config->layer_height)) {
                fail 'not extruding raft with support material extruder'
                    if $tool != ($config->support_material_extruder-1);
            } else {
                fail 'support material exceeds raft layers'
                    if $tool == $config->support_material_extruder-1;
                # TODO: we should test that full support is generated when we use raft too
            }
        }
    });
}

{
    my $config = Slic3r::Config::new_from_defaults;
    $config->set('skirts', 0);
    $config->set('raft_layers', 3);
    $config->set('support_material_pattern', 'honeycomb');
    $config->set('support_material_extrusion_width', 0.6);
    $config->set('first_layer_extrusion_width', '100%');
    $config->set('bridge_speed', 99);
    $config->set('cooling', [ 0 ]);             # prevent speed alteration
    $config->set('first_layer_speed', '100%');  # prevent speed alteration
    $config->set('start_gcode', '');            # prevent any unexpected Z move
    my $print = Slic3r::Test::init_print('20mm_cube', config => $config);
    
    my $layer_id = -1;  # so that first Z move sets this to 0
    my @raft = my @first_object_layer = ();
    my %first_object_layer_speeds = ();  # F => 1
    Slic3r::GCode::Reader->new->parse(Slic3r::Test::gcode($print), sub {
        my ($self, $cmd, $args, $info) = @_;
        
        if ($info->{extruding} && $info->{dist_XY} > 0) {
            if ($layer_id <= $config->raft_layers) {
                # this is a raft layer or the first object layer
                my $line = Slic3r::Line->new_scale([ $self->X, $self->Y ], [ $info->{new_X}, $info->{new_Y} ]);
                my @path = @{$line->grow(scale($config->support_material_extrusion_width/2))};
                if ($layer_id < $config->raft_layers) {
                    # this is a raft layer
                    push @raft, @path;
                } else {
                    push @first_object_layer, @path;
                    $first_object_layer_speeds{ $args->{F} // $self->F } = 1;
                }
            }
        } elsif ($cmd eq 'G1' && $info->{dist_Z} > 0) {
            $layer_id++;
        }
    });
    
    ok !@{diff(\@first_object_layer, \@raft)},
        'first object layer is completely supported by raft';
    is scalar(keys %first_object_layer_speeds), 1,
        'only one speed used in first object layer';
    ok +(keys %first_object_layer_speeds)[0] == $config->bridge_speed*60,
        'bridge speed used in first object layer';
}

{
    my $config = Slic3r::Config::new_from_defaults;
    $config->set('skirts', 0);
    $config->set('layer_height', 0.35);
    $config->set('first_layer_height', 0.3);
    $config->set('nozzle_diameter', [0.5]);
    $config->set('support_material_extruder', 2);
    $config->set('support_material_interface_extruder', 2);
    
    my $test = sub {
        my ($raft_layers) = @_;
        $config->set('raft_layers', $raft_layers);
        my $print = Slic3r::Test::init_print('20mm_cube', config => $config);
        my %raft_z = ();  # z => 1
        my $tool = undef;
        Slic3r::GCode::Reader->new->parse(Slic3r::Test::gcode($print), sub {
            my ($self, $cmd, $args, $info) = @_;
        
            if ($cmd =~ /^T(\d+)/) {
                $tool = $1;
            } elsif ($info->{extruding} && $info->{dist_XY} > 0) {
                if ($tool == $config->support_material_extruder-1) {
                    $raft_z{$self->Z} = 1;
                }
            }
        });
    
        is scalar(keys %raft_z), $config->raft_layers, 'correct number of raft layers is generated';
    };
    
    $test->(2);
    $test->(70);
    
    $config->set('layer_height', 0.4);
    $config->set('first_layer_height', 0.35);
    $test->(3);
    $test->(70);
}

{
    my $config = Slic3r::Config::new_from_defaults;
    $config->set('brim_width',  0);
    $config->set('skirts', 0);
    $config->set('support_material', 1);
    $config->set('top_solid_layers', 0); # so that we don't have the internal bridge over infill
    $config->set('bridge_speed', 99);
    $config->set('cooling', [ 0 ]);
    $config->set('first_layer_speed', '100%');
    
    my $test = sub {
        my $print = Slic3r::Test::init_print('overhang', config => $config);
    
        my $has_bridge_speed = 0;
        Slic3r::GCode::Reader->new->parse(Slic3r::Test::gcode($print), sub {
            my ($self, $cmd, $args, $info) = @_;
        
            if ($info->{extruding}) {
                if (($args->{F} // $self->F) == $config->bridge_speed*60) {
                    $has_bridge_speed = 1;
                }
            }
        });
        return $has_bridge_speed;
    };
    
    $config->set('support_material_contact_distance', 0.2);
    ok $test->(), 'bridge speed is used when support_material_contact_distance > 0';
    
    $config->set('support_material_contact_distance', 0);
    ok !$test->(), 'bridge speed is not used when support_material_contact_distance == 0';
    
    $config->set('raft_layers', 5);
    $config->set('support_material_contact_distance', 0.2);
    ok $test->(), 'bridge speed is used when raft_layers > 0 and support_material_contact_distance > 0';
    
    $config->set('support_material_contact_distance', 0);
    ok !$test->(), 'bridge speed is not used when raft_layers > 0 and support_material_contact_distance == 0';
}

{
    my $config = Slic3r::Config::new_from_defaults;
    $config->set('skirts', 0);
    $config->set('start_gcode', '');
    $config->set('raft_layers', 8);
    $config->set('nozzle_diameter', [0.4, 1]);
    $config->set('layer_height', 0.1);
    $config->set('first_layer_height', 0.8);
    $config->set('support_material_extruder', 2);
    $config->set('support_material_interface_extruder', 2);
    $config->set('support_material_contact_distance', 0);
    my $print = Slic3r::Test::init_print('20mm_cube', config => $config);
    ok my $gcode = Slic3r::Test::gcode($print), 'first_layer_height is validated with support material extruder nozzle diameter when using raft layers';
    
    my $tool = undef;
    my @z = (0);
    my %layer_heights_by_tool = ();  # tool => [ lh, lh... ]
    Slic3r::GCode::Reader->new->parse($gcode, sub {
        my ($self, $cmd, $args, $info) = @_;
    
        if ($cmd =~ /^T(\d+)/) {
            $tool = $1;
        } elsif ($cmd eq 'G1' && exists $args->{Z} && $args->{Z} != $self->Z) {
            push @z, $args->{Z};
        } elsif ($info->{extruding} && $info->{dist_XY} > 0) {
            $layer_heights_by_tool{$tool} ||= [];
            push @{ $layer_heights_by_tool{$tool} }, $z[-1] - $z[-2];
        }
    });
    
    ok !defined(first { $_ > $config->nozzle_diameter->[0] + epsilon }
        @{ $layer_heights_by_tool{$config->perimeter_extruder-1} }),
        'no object layer is thicker than nozzle diameter';
    
    ok !defined(first { abs($_ - $config->layer_height) < epsilon }
        @{ $layer_heights_by_tool{$config->support_material_extruder-1} }),
        'no support material layer is as thin as object layers';
}

*/

// A box whose bottom face is split along x into strips of the given widths, each of two triangles.
// Returns the indices of the bottom triangles of each strip in strip_facets.
static TriangleMesh make_box_with_bottom_strips(
    const std::vector<float>& widths,
    const float size_y,
    const float height,
    std::vector<std::array<int, 2>>& strip_facets
)
{
    std::vector<float> xs{0.f};
    for (const float width : widths)
        xs.push_back(xs.back() + width);
    const int n = int(xs.size());
    indexed_triangle_set its;
    // Bottom vertices, front row (y = 0) followed by the back row.
    for (const float x : xs)
        its.vertices.emplace_back(x, 0.f, 0.f);
    for (const float x : xs)
        its.vertices.emplace_back(x, size_y, 0.f);
    // Top corners: front left, front right, back left, back right.
    const int top = int(its.vertices.size());
    its.vertices.emplace_back(xs.front(), 0.f, height);
    its.vertices.emplace_back(xs.back(), 0.f, height);
    its.vertices.emplace_back(xs.front(), size_y, height);
    its.vertices.emplace_back(xs.back(), size_y, height);
    auto add_triangle = [&its](const int a, const int b, const int c)
    {
        its.indices.push_back({a, b, c});
        return int(its.indices.size()) - 1;
    };
    for (int i = 0; i + 1 < n; ++i) {
        strip_facets.push_back(
            {add_triangle(i, n + i, n + i + 1), add_triangle(i, n + i + 1, i + 1)}
        );
        add_triangle(i, i + 1, top);
        add_triangle(n + i + 1, n + i, top + 2);
    }
    add_triangle(n - 1, top + 1, top);
    add_triangle(2 * n - 1, top + 2, top + 3);
    add_triangle(0, top, top + 2);
    add_triangle(0, top + 2, n);
    add_triangle(n - 1, 2 * n - 1, top + 3);
    add_triangle(n - 1, top + 3, top + 1);
    add_triangle(top, top + 1, top + 3);
    add_triangle(top, top + 3, top + 2);
    return TriangleMesh{std::move(its)};
}

TEST_CASE(
    "SupportMaterial: Organic support respects painted blockers with narrow gaps",
    "[SupportMaterial]"
)
{
    // A slab tilted by 20 degrees, its bottom of 2 mm wide strips painted as support blockers. Between the
    // strips are 0.1 mm wide unpainted gaps, as left by brush painting. The other support styles close
    // such gaps of the blockers, organic support has to as well. As a check that the slab needs
    // support at all, one of the strips is left unpainted.
    const int num_strips = 12;
    std::vector<float> widths;
    for (int i = 0; i < num_strips; ++i) {
        if (i > 0)
            widths.push_back(0.1f);
        widths.push_back(2.f);
    }
    std::vector<std::array<int, 2>> strip_facets;
    TriangleMesh mesh = make_box_with_bottom_strips(widths, 20.f, 2.f, strip_facets);
    // The strips are at the even indices, the gaps at the odd ones. The control strip is in the middle.
    const size_t control_strip = 2 * (num_strips / 2);
    REQUIRE(widths[control_strip] == 2.f);
    mesh.rotate(float(20. * M_PI / 180.), Domain::Axis::Y);

    auto support_length = [&](const bool paint_all_strips)
    {
        TestConfig config;
        config.print.items.opt("support_material").set(SupportMode::Everywhere);
        config.print.items.opt("support_material_style")
            .set(Domain::SupportMaterialStyle::smsOrganic);
        // A realistic XY separation, the test configuration leaves it at 0.
        config.print.items.opt("support_material_xy_spacing").set(FloatOrPercentage{0.6});
        config.print.items.opt("layer_height").set(0.2);
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name += "object.stl";
        Domain::ModelVolume* volume = Biz::Algorithms::ModelObject::add_volume(object, mesh);
        Biz::Algorithms::TriangleSelector selector{volume->mesh()};
        for (size_t i = 0; i < strip_facets.size(); ++i)
            // The 2 mm strips, all of them or all but the control strip.
            if (i % 2 == 0 && (paint_all_strips || i != control_strip))
                for (const int facet : strip_facets[i])
                    selector.set_facet(facet, Domain::TriangleSelector::TriangleStateType::BLOCKER);
        volume->supported_facets.triangle_splitting_data = selector.serialize();
        object->add_instance();
        Print print;
        Test::init_print(std::vector<TriangleMesh>{}, print, model, config);
        print.process();
        double length = 0.;
        for (const SupportLayer* layer : print.objects().front()->support_layers()) {
            Polylines polylines;
            for (const ExtrusionEntity* entity : layer->support_fills.entities)
                entity->collect_polylines(polylines);
            for (const Polyline& polyline : polylines)
                length += unscaled(polyline.length());
        }
        return length;
    };
    CHECK(support_length(false) > 0.);
    CHECK(support_length(true) == 0.);
}

// Length of the support extrusions of the given role inside the region, in mm.
static double support_role_length_inside(
    const ExtrusionEntityCollection& collection,
    const ExtrusionRole role,
    const Polygons& region
)
{
    double length = 0.;
    for (const ExtrusionEntity* entity : collection.entities)
        if (const auto* nested = dynamic_cast<const ExtrusionEntityCollection*>(entity))
            length += support_role_length_inside(*nested, role, region);
        else if (entity->role() == role) {
            Polylines polylines;
            entity->collect_polylines(polylines);
            for (const Polyline& polyline : intersection_pl(polylines, region))
                length += unscaled(polyline.length());
        }
    return length;
}

TEST_CASE(
    "SupportMaterial: Without bottom interface layers the bottom contact is not an interface",
    "[SupportMaterial]"
)
{
    // A low block, 2 mm high, under a plate 6 mm above the bed: the support of the plate starts with a bottom
    // contact on top of the block, printed at z 2.4. Next to it a plate 2.6 mm above the bed, whose top contact
    // is printed at the same height. Without thick bridges and with support layers no higher than the object
    // layers, both contacts are 0.2 mm high. The support and the interface use different extruders, so the
    // support regions are not merged.
    TriangleMesh mesh = make_cube(10., 10., 2.);
    TriangleMesh post = make_cube(2., 2., 7.);
    post.translate(Vec3f(-6.f, 4.f, 0.f));
    mesh.merge(post);
    TriangleMesh high_plate = make_cube(14., 10., 1.);
    high_plate.translate(Vec3f(-6.f, 0.f, 6.f));
    mesh.merge(high_plate);
    TriangleMesh low_post = make_cube(2., 2., 3.6f);
    low_post.translate(Vec3f(24.f, 4.f, 0.f));
    mesh.merge(low_post);
    TriangleMesh low_plate = make_cube(12., 10., 1.);
    low_plate.translate(Vec3f(14.f, 0.f, 2.6f));
    mesh.merge(low_plate);

    TestConfig config{2};
    config.print.items.opt("support_material").set(SupportMode::Everywhere);
    config.print.items.opt("support_material_style").set(Domain::SupportMaterialStyle::smsGrid);
    config.print.items.opt("support_material_extruder").set(1);
    config.print.items.opt("support_material_interface_extruder").set(2);
    config.print.items.opt("support_material_interface_layers").set(2);
    config.print.items.opt("support_material_bottom_interface_layers").set(0);
    config.print.items.opt("support_material_contact_distance").set(0.2);
    config.print.items.opt("support_material_bottom_contact_distance").set(0.2);
    config.print.items.opt("dont_support_bridges").set(false);
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("max_layer_height").set(0.2);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    Print print;
    Test::init_and_process_print({mesh}, print, config);
    const PrintObject& object = *print.objects().front();
    REQUIRE(!object.support_layers().empty());

    // Over the low block, in the coordinates of the object's layers: the block spans x 0..10, the object
    // x -6..26, centred.
    const BoundingBox bbox = get_extents(object.layers().front()->lslices);
    const coord_t x0       = bbox.min.x() + scaled<coord_t>(6.5);
    const coord_t y0       = bbox.min.y() + scaled<coord_t>(0.5);
    const Polygons over_block{Polygon{
        {x0, y0},
        {x0 + scaled<coord_t>(9.), y0},
        {x0 + scaled<coord_t>(9.), y0 + scaled<coord_t>(9.)},
        {x0, y0 + scaled<coord_t>(9.)}
    }};
    // Under the low plate, x 14..24 without its post.
    const coord_t x1 = bbox.min.x() + scaled<coord_t>(20.5);
    const Polygons under_low_plate{Polygon{
        {x1, y0},
        {x1 + scaled<coord_t>(9.), y0},
        {x1 + scaled<coord_t>(9.), y0 + scaled<coord_t>(9.)},
        {x1, y0 + scaled<coord_t>(9.)}
    }};

    double bottom_contact_support = 0.;
    double top_contact_interface  = 0.;
    double interface_over_block   = 0.;
    for (const SupportLayer* layer : object.support_layers()) {
        if (std::abs(layer->print_z - 2.4) < EPSILON) {
            bottom_contact_support = support_role_length_inside(
                layer->support_fills,
                ExtrusionRole::SupportMaterial,
                over_block
            );
            top_contact_interface = support_role_length_inside(
                layer->support_fills,
                ExtrusionRole::SupportMaterialInterface,
                under_low_plate
            );
        }
        // Below the top interface of the high plate.
        if (layer->print_z > 2. && layer->print_z < 5.)
            interface_over_block += support_role_length_inside(
                layer->support_fills,
                ExtrusionRole::SupportMaterialInterface,
                over_block
            );
    }
    CHECK(bottom_contact_support > 0.);
    // The top contact printed at the same height stays an interface.
    CHECK(top_contact_interface > 0.);
    CHECK(interface_over_block == 0.);
}

TEST_CASE("SupportMaterial: Organic support with a zero XY separation", "[SupportMaterial]")
{
    // A sphere standing on the bed, organic support with no XY separation between the object and the support.
    // The avoidance areas and the branch movement are calculated in steps derived from the XY separation, a zero
    // separation made them zero and the slicer divided by zero.
    auto support_length = [](const double bottom_contact_distance)
    {
        TestConfig config;
        config.print.items.opt("support_material").set(SupportMode::Everywhere);
        config.print.items.opt("support_material_style")
            .set(Domain::SupportMaterialStyle::smsOrganic);
        config.print.items.opt("support_material_xy_spacing").set(FloatOrPercentage{0.});
        config.print.items.opt("support_material_bottom_contact_distance")
            .set(bottom_contact_distance);
        config.print.items.opt("layer_height").set(0.2);
        TriangleMesh sphere = Biz::Algorithms::TriangleMesh::make_sphere(20., 2. * M_PI / 36.);
        sphere.translate(Vec3f(0.f, 0.f, 20.f));
        Print print;
        Test::init_and_process_print({sphere}, print, config);
        double length = 0.;
        for (const SupportLayer* layer : print.objects().front()->support_layers()) {
            Polylines polylines;
            for (const ExtrusionEntity* entity : layer->support_fills.entities)
                entity->collect_polylines(polylines);
            for (const Polyline& polyline : polylines)
                length += unscaled(polyline.length());
        }
        return length;
    };
    // The avoidance areas.
    CHECK(support_length(0.2) > 0.);
    // A bottom contact distance that rounds to zero layers adds no minimum feature size to the step of the branch
    // movement.
    CHECK(support_length(0.05) > 0.);
}

TEST_CASE(
    "SupportMaterial: Organic support standing on the object has bottom interface layers",
    "[SupportMaterial]"
)
{
    // A plate 12 mm above the bed, held by a post at its edge, over a 3 mm high block: the organic support of the
    // plate stands on the block. With a bottom contact distance, the bottom of a branch resting on the object lies
    // inside the object's collision area; without one, there is nothing to drop down. Either way the branch got no
    // bottom contact on top of the block, and bottom interface layers -1 ("same as top") were not honoured at all.
    TriangleMesh mesh = make_cube(30., 30., 3.);
    TriangleMesh post = make_cube(4., 4., 14.);
    post.translate(Vec3f(36.f, 0.f, 0.f));
    mesh.merge(post);
    TriangleMesh plate = make_cube(40., 30., 2.);
    plate.translate(Vec3f(0.f, 0.f, 12.f));
    mesh.merge(plate);

    // The number of layers with support interface over the block.
    auto interface_layers_over_block =
        [&mesh](const int bottom_interface_layers, const double contact_distance)
    {
        TestConfig config;
        config.print.items.opt("support_material").set(SupportMode::Everywhere);
        config.print.items.opt("support_material_style")
            .set(Domain::SupportMaterialStyle::smsOrganic);
        config.print.items.opt("support_material_interface_layers").set(3);
        config.print.items.opt("support_material_bottom_interface_layers")
            .set(bottom_interface_layers);
        config.print.items.opt("support_material_contact_distance").set(contact_distance);
        config.print.items.opt("support_material_bottom_contact_distance").set(contact_distance);
        // The support settings of the printer profiles.
        config.print.items.opt("support_material_threshold").set(35);
        config.print.items.opt("dont_support_bridges").set(false);
        config.print.items.opt("thick_bridges").set(false);
        config.print.items.opt("layer_height").set(0.2);
        Print print;
        Test::init_and_process_print({mesh}, print, config);
        const PrintObject& object = *print.objects().front();
        REQUIRE(!object.support_layers().empty());

        // Over the block, in the coordinates of the object's layers: the block spans x 0..30 of the object's
        // x 0..40, centred.
        const BoundingBox bbox = get_extents(object.layers().front()->lslices);
        const coord_t x0       = bbox.min.x() + scaled<coord_t>(1.);
        const coord_t y0       = bbox.min.y() + scaled<coord_t>(1.);
        const Polygons over_block{Polygon{
            {x0, y0},
            {x0 + scaled<coord_t>(28.), y0},
            {x0 + scaled<coord_t>(28.), y0 + scaled<coord_t>(28.)},
            {x0, y0 + scaled<coord_t>(28.)}
        }};
        int num_layers = 0;
        // Above the block, below the top interface of the plate.
        for (const SupportLayer* layer : object.support_layers())
            if (layer->print_z > 3.
                && layer->print_z < 6.
                && support_role_length_inside(
                       layer->support_fills,
                       ExtrusionRole::SupportMaterialInterface,
                       over_block
                   ) > 0.)
                ++num_layers;
        return num_layers;
    };
    CHECK(interface_layers_over_block(2, 0.2) == 2);
    // Same as the top interface layers.
    CHECK(interface_layers_over_block(-1, 0.2) == 3);
    CHECK(interface_layers_over_block(0, 0.2) == 0);
    // Without a contact distance.
    CHECK(interface_layers_over_block(-1, 0.) == 3);
}

// A table: a 30 x 30 x 2 mm plate on a 4 x 4 mm post, the bottom of the plate 12 mm above the bed.
static TriangleMesh make_table()
{
    TriangleMesh mesh = make_cube(4., 4., 12.);
    mesh.translate(Vec3f(13.f, 13.f, 0.f));
    TriangleMesh plate = make_cube(30., 30., 2.);
    plate.translate(Vec3f(0.f, 0.f, 12.f));
    mesh.merge(plate);
    return mesh;
}

static TestConfig organic_support_config()
{
    TestConfig config;
    config.print.items.opt("support_material").set(SupportMode::Everywhere);
    config.print.items.opt("support_material_style").set(Domain::SupportMaterialStyle::smsOrganic);
    config.print.items.opt("support_material_threshold").set(40);
    config.print.items.opt("dont_support_bridges").set(false);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    return config;
}

// The XY bounding box of the first instance of a print object on the bed.
static Domain::BoundingBox2crd bed_footprint(const PrintObject& object)
{
    const Domain::BoundingBox2crd box = object.bounding_box();
    const Point shift                 = object.instances().front().shift();
    return {box.min + shift, box.max + shift};
}

// Moves the instance of the model object of a print object so that the minimum corner of its footprint is at
// the given position relative to the minimum corner of the footprint of another print object.
static void place_next_to(
    Domain::Model& model,
    const PrintObject& object,
    const PrintObject& reference,
    const Vec2d& position
)
{
    const Point delta = bed_footprint(reference).min + scaled(position) - bed_footprint(object).min;
    for (Domain::ModelObject* model_object : model.objects)
        if (model_object->id() == object.model_object()->id()) {
            Domain::ModelInstance& instance = *model_object->instances.front();
            instance.set_offset(
                instance.get_offset() + Vec3d(unscaled(delta.x()), unscaled(delta.y()), 0.)
            );
        }
}

// Support polylines of the layers of an object, for comparing two prints.
static std::vector<Polylines> support_polylines(const PrintObject& object)
{
    std::vector<Polylines> out;
    for (const SupportLayer* layer : object.support_layers()) {
        Polylines polylines;
        for (const ExtrusionEntity* entity : layer->support_fills.entities)
            entity->collect_polylines(polylines);
        out.push_back(std::move(polylines));
    }
    return out;
}

// Slices a table and an 8 x 30 x 8 mm block at the given position relative to the table.
static void slice_table_and_block(
    Print& print,
    Domain::Model& model,
    const TestConfig& config,
    const Vec2d& position
)
{
    Test::init_print({make_table(), make_cube(8., 30., 8.)}, print, model, config);
    REQUIRE(print.objects().size() == 2);
    place_next_to(model, *print.objects()[1], *print.objects()[0], position);
    Test::update_print(print, model, config);
    print.process();
}

TEST_CASE("SupportMaterial: Organic support avoids another object", "[SupportMaterial]")
{
    // The block stands under one side of the plate of the table, 4 mm below it.
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, organic_support_config(), Vec2d(20., 0.));
    const PrintObject& table = *print.objects()[0];
    const PrintObject& block = *print.objects()[1];
    REQUIRE(!table.support_layers().empty());

    // The block, a bit shrunk, in the coordinates of the table.
    const Domain::BoundingBox2crd footprint = bed_footprint(block);
    const Point shift                       = table.instances().front().shift();
    const coord_t shrink                    = scaled<coord_t>(0.5);
    const Polygons inside_block{Polygon{
        {footprint.min.x() - shift.x() + shrink, footprint.min.y() - shift.y() + shrink},
        {footprint.max.x() - shift.x() - shrink, footprint.min.y() - shift.y() + shrink},
        {footprint.max.x() - shift.x() - shrink, footprint.max.y() - shift.y() - shrink},
        {footprint.min.x() - shift.x() + shrink, footprint.max.y() - shift.y() - shrink}
    }};
    double support_over_block = 0.;
    for (const SupportLayer* layer : table.support_layers()) {
        INFO("print_z " << layer->print_z << ", height " << layer->height);
        // The last layer of the block is at 8 mm.
        if (layer->print_z < 8. + EPSILON)
            CHECK(support_length_inside(*layer, inside_block) == 0.);
        else
            support_over_block += support_length_inside(*layer, inside_block);
    }
    // The support of the plate over the block rests on the block.
    CHECK(support_over_block > 0.);
    CHECK(FFFSupport::support_obstacles(table).size() == 1);
}

TEST_CASE("SupportMaterial: Organic support ignores an object farther away", "[SupportMaterial]")
{
    const TestConfig config = organic_support_config();
    Print alone;
    Test::init_and_process_print({make_table()}, alone, config);

    // The block is 20 mm from the table, farther than the obstacle margin.
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, config, Vec2d(50., 0.));
    REQUIRE(!alone.objects().front()->support_layers().empty());
    CHECK(support_polylines(*print.objects()[0]) == support_polylines(*alone.objects().front()));
}

TEST_CASE(
    "SupportMaterial: Moving an object invalidates the organic support of a nearby object only",
    "[SupportMaterial][PrintApply]"
)
{
    const TestConfig config = organic_support_config();
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, config, Vec2d(60., 0.));
    const PrintObject& table = *print.objects()[0];
    REQUIRE(table.is_step_done(posSupportMaterial));

    // From 30 mm to 40 mm away: farther than the obstacle margin before and after.
    place_next_to(model, *print.objects()[1], table, Vec2d(70., 0.));
    Test::update_print(print, model, config);
    CHECK(table.is_step_done(posSupportMaterial));

    print.process();
    // Under the plate.
    place_next_to(model, *print.objects()[1], table, Vec2d(20., 0.));
    Test::update_print(print, model, config);
    CHECK(!table.is_step_done(posSupportMaterial));

    print.process();
    // Away again.
    place_next_to(model, *print.objects()[1], table, Vec2d(70., 0.));
    Test::update_print(print, model, config);
    CHECK(!table.is_step_done(posSupportMaterial));

    print.process();
    // The table moves, far from the block before and after.
    place_next_to(model, table, *print.objects()[1], Vec2d(-80., 0.));
    Test::update_print(print, model, config);
    CHECK(table.is_step_done(posSupportMaterial));

    print.process();
    // The table moves over the block.
    place_next_to(model, table, *print.objects()[1], Vec2d(-20., 0.));
    Test::update_print(print, model, config);
    CHECK(!table.is_step_done(posSupportMaterial));

    print.process();
    // The table moves away from the block.
    place_next_to(model, table, *print.objects()[1], Vec2d(-80., 0.));
    Test::update_print(print, model, config);
    CHECK(!table.is_step_done(posSupportMaterial));

    print.process();
    // A copy of the block is added under the plate.
    {
        const Point delta = bed_footprint(table).min
            + scaled(Vec2d(20., 0.))
            - bed_footprint(*print.objects()[1]).min;
        Domain::ModelObject& copy       = *model.add_object(*model.objects[1]);
        Domain::ModelInstance& instance = *copy.instances.front();
        instance.set_offset(
            instance.get_offset() + Vec3d(unscaled(delta.x()), unscaled(delta.y()), 0.)
        );
    }
    Test::update_print(print, model, config);
    REQUIRE(print.objects().size() == 3);
    CHECK(!table.is_step_done(posSupportMaterial));

    print.process();
    // The copy is sliced again in place, with the same footprint: a per-object slicing setting changes.
    {
        const PrintObject* const copy = print.objects()[2];
        model.objects[2]->object_settings.overrides.set("slice_closing_radius", 0.1);
        Test::update_print(print, model, config);
        REQUIRE(print.objects().size() == 3);
        REQUIRE(print.objects()[2] == copy);
        REQUIRE(!copy->is_step_done(posSlice));
        CHECK(!table.is_step_done(posSupportMaterial));
    }

    print.process();
    // The copy is deleted.
    model.delete_object(size_t(2));
    Test::update_print(print, model, config);
    REQUIRE(print.objects().size() == 2);
    CHECK(!table.is_step_done(posSupportMaterial));
}

TEST_CASE(
    "SupportMaterial: Organic support does not avoid the other instances of its object",
    "[SupportMaterial]"
)
{
    // The support is printed under all instances, and no set of instances is shifted onto itself by the offset of
    // one instance to another, so the instances of an object are never obstacles to each other.
    const TestConfig config = organic_support_config();
    Print print;
    Domain::Model model;
    Test::init_print({make_table()}, print, model, config);
    Domain::ModelObject& table_object = *model.objects.front();
    for (double y : {33., 66.}) {
        Domain::ModelInstance& instance =
            *table_object.add_instance(*table_object.instances.front());
        instance.set_offset(instance.get_offset() + Vec3d(0., y, 0.));
    }
    Test::update_print(print, model, config);
    REQUIRE(print.objects().front()->instances().size() == 3);
    CHECK(FFFSupport::support_obstacles(*print.objects().front()).empty());
}

TEST_CASE(
    "SupportMaterial: Organic support has no obstacles in sequential printing",
    "[SupportMaterial][PrintApply]"
)
{
    TestConfig config = organic_support_config();
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, config, Vec2d(20., 0.));
    const PrintObject& table = *print.objects()[0];
    REQUIRE(table.is_step_done(posSupportMaterial));
    CHECK(FFFSupport::support_obstacles(table).size() == 1);

    // The objects are printed one after another, kept apart by the extruder clearance.
    config.print.items.opt("complete_objects").set(true);
    Test::update_print(print, model, config);
    CHECK(FFFSupport::support_obstacles(table).empty());
    // The support was generated with the block as an obstacle.
    CHECK(!table.is_step_done(posSupportMaterial));
}

// Slices a table with two instances 60 mm apart, and the block under the plate of the first instance if with_block.
static void slice_two_tables(
    Print& print,
    Domain::Model& model,
    const TestConfig& config,
    const bool with_block
)
{
    std::vector<TriangleMesh> meshes{make_table()};
    if (with_block)
        meshes.push_back(make_cube(8., 30., 8.));
    Test::init_print(std::move(meshes), print, model, config);
    Domain::ModelObject& table_object = *model.objects.front();
    Domain::ModelInstance& second     = *table_object.add_instance(*table_object.instances.front());
    second.set_offset(second.get_offset() + Vec3d(0., 60., 0.));
    Test::update_print(print, model, config);
    if (with_block)
        place_next_to(model, *print.objects()[1], *print.objects()[0], Vec2d(20., 0.));
    Test::update_print(print, model, config);
    print.process();
}

TEST_CASE(
    "SupportMaterial: Organic support of an object with two instances ignores an obstacle next to one of them",
    "[SupportMaterial]"
)
{
    // The support is printed under both instances. Avoiding the block, or resting on it, would leave a branch ending
    // in the air under the second instance.
    const TestConfig config = organic_support_config();
    Print with_block;
    Domain::Model model;
    slice_two_tables(with_block, model, config, true);
    const PrintObject& table = *with_block.objects()[0];
    REQUIRE(table.instances().size() == 2);
    CHECK(FFFSupport::support_obstacles(table).empty());

    Print alone;
    Domain::Model model_alone;
    slice_two_tables(alone, model_alone, config, false);
    REQUIRE(!alone.objects().front()->support_layers().empty());
    CHECK(support_polylines(table) == support_polylines(*alone.objects().front()));
}

TEST_CASE(
    "SupportMaterial: Organic support avoids an obstacle next to all instances",
    "[SupportMaterial]"
)
{
    // Two instances of the table, each with a block under its plate at the same offset.
    const TestConfig config = organic_support_config();
    Print print;
    Domain::Model model;
    Test::init_print({make_table(), make_cube(8., 30., 8.)}, print, model, config);
    for (Domain::ModelObject* object : model.objects) {
        Domain::ModelInstance& second = *object->add_instance(*object->instances.front());
        second.set_offset(second.get_offset() + Vec3d(0., 60., 0.));
    }
    Test::update_print(print, model, config);
    REQUIRE(print.objects().size() == 2);
    place_next_to(model, *print.objects()[1], *print.objects()[0], Vec2d(20., 0.));
    for (Domain::ModelObject* object : model.objects)
        if (object->instances.size() == 2)
            object->instances.back()->set_offset(
                object->instances.front()->get_offset() + Vec3d(0., 60., 0.)
            );
    Test::update_print(print, model, config);
    print.process();
    const PrintObject& table = *print.objects()[0];
    const PrintObject& block = *print.objects()[1];
    REQUIRE(table.instances().size() == 2);
    REQUIRE(block.instances().size() == 2);
    REQUIRE(FFFSupport::support_obstacles(table).size() == 1);

    const Domain::BoundingBox2crd footprint = bed_footprint(block);
    const Point shift                       = table.instances().front().shift();
    const coord_t shrink                    = scaled<coord_t>(0.5);
    const Polygons inside_block{Polygon{
        {footprint.min.x() - shift.x() + shrink, footprint.min.y() - shift.y() + shrink},
        {footprint.max.x() - shift.x() - shrink, footprint.min.y() - shift.y() + shrink},
        {footprint.max.x() - shift.x() - shrink, footprint.max.y() - shift.y() - shrink},
        {footprint.min.x() - shift.x() + shrink, footprint.max.y() - shift.y() - shrink}
    }};
    for (const SupportLayer* layer : table.support_layers())
        if (layer->print_z < 8. + EPSILON) {
            INFO("print_z " << layer->print_z);
            CHECK(support_length_inside(*layer, inside_block) == 0.);
        }
}

static TestConfig grid_support_config(const Domain::SupportMaterialStyle style)
{
    TestConfig config = organic_support_config();
    config.print.items.opt("support_material_style").set(style);
    config.print.items.opt("support_material_interface_layers").set(2);
    config.print.items.opt("support_material_bottom_interface_layers").set(-1);
    config.print.items.opt("thick_bridges").set(false);
    return config;
}

// The footprint of the second object, shrunk by 0.5 mm, in the coordinates of the first object.
static Polygons inside_second_object(const Print& print)
{
    const Domain::BoundingBox2crd footprint = bed_footprint(*print.objects()[1]);
    const Point shift                       = print.objects()[0]->instances().front().shift();
    const coord_t shrink                    = scaled<coord_t>(0.5);
    return {Polygon{
        {footprint.min.x() - shift.x() + shrink, footprint.min.y() - shift.y() + shrink},
        {footprint.max.x() - shift.x() - shrink, footprint.min.y() - shift.y() + shrink},
        {footprint.max.x() - shift.x() - shrink, footprint.max.y() - shift.y() - shrink},
        {footprint.min.x() - shift.x() + shrink, footprint.max.y() - shift.y() - shrink}
    }};
}

TEST_CASE("SupportMaterial: Grid and snug support avoid another object", "[SupportMaterial]")
{
    const auto style =
        GENERATE(Domain::SupportMaterialStyle::smsGrid, Domain::SupportMaterialStyle::smsSnug);
    INFO("style " << int(style));
    // The block stands under one side of the plate of the table, 4 mm below it.
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, grid_support_config(style), Vec2d(20., 0.));
    const PrintObject& table = *print.objects()[0];
    REQUIRE(!table.support_layers().empty());
    REQUIRE(FFFSupport::support_obstacles(table).size() == 1);

    const Polygons inside_block = inside_second_object(print);
    double support_over_block   = 0.;
    int bottom_interface_layers = 0;
    for (const SupportLayer* layer : table.support_layers()) {
        INFO("print_z " << layer->print_z << ", height " << layer->height);
        // The last layer of the block is at 8 mm.
        if (layer->print_z < 8. + EPSILON) {
            CHECK(support_length_inside(*layer, inside_block) == 0.);
            continue;
        }
        support_over_block += support_length_inside(*layer, inside_block);
        // The plate is at 12 mm, its top interface layers are just below it.
        if (layer->print_z < 10.
            && support_role_length_inside(
                   layer->support_fills,
                   ExtrusionRole::SupportMaterialInterface,
                   inside_block
               ) > 0.)
            ++bottom_interface_layers;
    }
    // The support of the plate over the block rests on the block, with bottom interface layers like on the table.
    CHECK(support_over_block > 0.);
    CHECK(bottom_interface_layers == 2);
}

TEST_CASE(
    "SupportMaterial: Grid support on the build plate only does not stand on another object",
    "[SupportMaterial]"
)
{
    TestConfig config = grid_support_config(Domain::SupportMaterialStyle::smsGrid);
    config.print.items.opt("support_material_buildplate_only").set(true);
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, config, Vec2d(20., 0.));
    const PrintObject& table = *print.objects()[0];
    REQUIRE(!table.support_layers().empty());

    const Polygons inside_block = inside_second_object(print);
    for (const SupportLayer* layer : table.support_layers()) {
        INFO("print_z " << layer->print_z);
        CHECK(support_length_inside(*layer, inside_block) == 0.);
    }
}

TEST_CASE("SupportMaterial: Grid support ignores an object farther away", "[SupportMaterial]")
{
    const TestConfig config = grid_support_config(Domain::SupportMaterialStyle::smsGrid);
    Print alone;
    Test::init_and_process_print({make_table()}, alone, config);

    // The block is 20 mm from the table, farther than the obstacle margin.
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, config, Vec2d(50., 0.));
    REQUIRE(!alone.objects().front()->support_layers().empty());
    CHECK(support_polylines(*print.objects()[0]) == support_polylines(*alone.objects().front()));
}

TEST_CASE(
    "SupportMaterial: Moving an object invalidates the grid support of a nearby object",
    "[SupportMaterial][PrintApply]"
)
{
    const TestConfig config = grid_support_config(Domain::SupportMaterialStyle::smsGrid);
    Print print;
    Domain::Model model;
    slice_table_and_block(print, model, config, Vec2d(60., 0.));
    // The block itself has no support.
    model.objects[1]->object_settings.overrides.set("support_material", SupportMode::None);
    Test::update_print(print, model, config);
    print.process();
    REQUIRE(!print.objects()[1]->has_support());
    const PrintObject& table = *print.objects()[0];
    REQUIRE(table.is_step_done(posSupportMaterial));

    // From 30 mm to 40 mm away: farther than the obstacle margin before and after.
    place_next_to(model, *print.objects()[1], table, Vec2d(70., 0.));
    Test::update_print(print, model, config);
    CHECK(table.is_step_done(posSupportMaterial));

    print.process();
    // Under the plate.
    place_next_to(model, *print.objects()[1], table, Vec2d(20., 0.));
    Test::update_print(print, model, config);
    CHECK(!table.is_step_done(posSupportMaterial));
}

// A table and another object at the given position relative to the table, the other object with its own settings.
static void slice_table_and(
    Print& print,
    Domain::Model& model,
    const TestConfig& config,
    TriangleMesh&& other,
    const Vec2d& position,
    const std::function<void(Domain::ModelObject&)>& setup = {}
)
{
    Test::init_print({make_table(), std::move(other)}, print, model, config);
    REQUIRE(print.objects().size() == 2);
    if (setup)
        setup(*model.objects[1]);
    place_next_to(model, *print.objects()[1], *print.objects()[0], position);
    Test::update_print(print, model, config);
    print.process();
}

// Length of the support interface extrusions of the layers of an object between two heights, in mm.
static double interface_length(const PrintObject& object, const double min_z, const double max_z)
{
    const coord_t big = scaled<coord_t>(1000.);
    const Polygons everywhere{Polygon{{-big, -big}, {big, -big}, {big, big}, {-big, big}}};
    double length = 0.;
    for (const SupportLayer* layer : object.support_layers())
        if (layer->print_z > min_z && layer->print_z < max_z)
            length += support_role_length_inside(
                layer->support_fills,
                ExtrusionRole::SupportMaterialInterface,
                everywhere
            );
    return length;
}

TEST_CASE(
    "SupportMaterial: Grid support does not rest on the walls of an object nearby",
    "[SupportMaterial]"
)
{
    // A wall 20 mm tall, 1 mm beside the plate of the table. Its sides lean inwards by 0.3 mm over its height, so each
    // layer is a few micrometres smaller than the one below. That is no top surface to rest on.
    indexed_triangle_set its;
    const float inset = 0.3f;
    its.vertices      = {
        {0.f, 0.f, 0.f},
        {8.f, 0.f, 0.f},
        {8.f, 30.f, 0.f},
        {0.f, 30.f, 0.f},
        {inset, inset, 20.f},
        {8.f - inset, inset, 20.f},
        {8.f - inset, 30.f - inset, 20.f},
        {inset, 30.f - inset, 20.f}
    };
    its.indices = {
        {0, 2, 1},
        {0, 3, 2},
        {4, 5, 6},
        {4, 6, 7},
        {0, 1, 5},
        {0, 5, 4},
        {1, 2, 6},
        {1, 6, 5},
        {2, 3, 7},
        {2, 7, 6},
        {3, 0, 4},
        {3, 4, 7}
    };
    const TestConfig config = grid_support_config(Domain::SupportMaterialStyle::smsGrid);
    Print print;
    Domain::Model model;
    slice_table_and(print, model, config, TriangleMesh{std::move(its)}, Vec2d(31., 0.));
    const PrintObject& table = *print.objects()[0];
    REQUIRE(!table.support_layers().empty());
    REQUIRE(FFFSupport::support_obstacles(table).size() == 1);
    // The table has no top surface under its plate; the top interface of the plate is above 11 mm.
    CHECK(interface_length(table, 0., 10.) == 0.);
}

TEST_CASE(
    "SupportMaterial: Grid support ignores an object nearby that is not under the overhang",
    "[SupportMaterial]"
)
{
    const TestConfig config = grid_support_config(Domain::SupportMaterialStyle::smsGrid);
    Print alone;
    Test::init_and_process_print({make_table()}, alone, config);

    // The block is 9 mm beside the plate: within the obstacle margin, but away from the support, which reaches about
    // 5 mm beyond the plate.
    Print print;
    Domain::Model model;
    slice_table_and(print, model, config, make_cube(8., 30., 8.), Vec2d(39., 0.));
    REQUIRE(FFFSupport::support_obstacles(*print.objects()[0]).size() == 1);
    REQUIRE(!alone.objects().front()->support_layers().empty());
    CHECK(support_polylines(*print.objects()[0]) == support_polylines(*alone.objects().front()));
}

TEST_CASE(
    "SupportMaterial: Grid support rests on another object in other slicing setups",
    "[SupportMaterial]"
)
{
    TestConfig config = grid_support_config(Domain::SupportMaterialStyle::smsGrid);
    std::function<void(Domain::ModelObject&)> setup;
    SECTION("raft")
    {
        config.print.items.opt("raft_layers").set(2);
    }
    SECTION("no contact distance")
    {
        config.print.items.opt("support_material_contact_distance").set(0.);
    }
    SECTION("block with 0.15 mm layers")
    {
        setup = [](Domain::ModelObject& object)
        { object.object_settings.overrides.set("layer_height", 0.15); };
    }
    Print print;
    Domain::Model model;
    slice_table_and(print, model, config, make_cube(8., 30., 8.), Vec2d(20., 0.), setup);
    const PrintObject& table = *print.objects()[0];
    const PrintObject& block = *print.objects()[1];
    REQUIRE(!table.support_layers().empty());
    REQUIRE(FFFSupport::support_obstacles(table).size() == 1);

    const double raft_top       = table.slicing_parameters().raft_contact_top_z;
    const double block_top      = block.layers().back()->print_z;
    const Polygons inside_block = inside_second_object(print);
    double bottom_interface     = 0.;
    for (const SupportLayer* layer : table.support_layers()) {
        INFO("print_z " << layer->print_z << ", height " << layer->height);
        // The raft does not avoid the block (#804).
        if (layer->print_z < raft_top + EPSILON)
            continue;
        if (layer->print_z < block_top + EPSILON)
            CHECK(support_length_inside(*layer, inside_block) == 0.);
        else if (layer->print_z < block_top + 2.)
            bottom_interface += support_role_length_inside(
                layer->support_fills,
                ExtrusionRole::SupportMaterialInterface,
                inside_block
            );
    }
    // The support standing on the block starts with an interface.
    CHECK(bottom_interface > 0.);
}

TEST_CASE(
    "SupportMaterial: Without support of bridges the bridge extrusions start over the support",
    "[SupportMaterial]"
)
{
    // A 40 x 12 x 1 mm plate on two 4 mm wide posts at its ends, 6 mm above the bed. With "Don't support bridges",
    // the bridge over the gap between the posts is not supported. Forced across the plate, the bridge extrusions
    // run from one long side of the plate to the other, both hanging in the air: the support is to stay under the
    // first 1.5 mm of the extrusions, not only under the perimeters along the sides.
    TriangleMesh mesh       = make_cube(4., 12., 6.);
    TriangleMesh right_post = make_cube(4., 12., 6.);
    right_post.translate(Vec3f(36.f, 0.f, 0.f));
    mesh.merge(right_post);
    TriangleMesh plate = make_cube(40., 12., 1.);
    plate.translate(Vec3f(0.f, 0.f, 6.f));
    mesh.merge(plate);

    // The length of the support interface under the plate, below the given band along both long sides of the
    // plate (distances from its outline) and between the posts with 4 mm of margin.
    const auto interface_under_plate =
        [&mesh](
            const Domain::SupportMaterialStyle style,
            const bool dont_support_bridges,
            const double bridge_angle,
            const double band_min,
            const double band_max
        )
    {
        TestConfig config;
        config.print.items.opt("support_material").set(SupportMode::Everywhere);
        config.print.items.opt("support_material_style").set(style);
        config.print.items.opt("dont_support_bridges").set(dont_support_bridges);
        config.print.items.opt("bridge_angle").set(bridge_angle);
        config.print.items.opt("support_material_contact_distance").set(0.2);
        config.print.items.opt("support_material_interface_layers").set(2);
        config.print.items.opt("thick_bridges").set(false);
        config.print.items.opt("perimeters").set(2);
        config.print.items.opt("layer_height").set(0.2);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
        Print print;
        Test::init_and_process_print({mesh}, print, config);
        const PrintObject& object = *print.objects().front();
        // Without anything to support, no support layers are generated at all.
        if (object.support_layers().empty())
            return 0.;

        // The outline of the plate, in the coordinates of the object's layers.
        const auto it_plate = std::find_if(
            object.layers().begin(),
            object.layers().end(),
            [](const Layer* layer) { return layer->print_z > 6. + EPSILON; }
        );
        REQUIRE(it_plate != object.layers().end());
        const BoundingBox plate_bbox = get_extents((*it_plate)->lslices);
        const auto band              = [&plate_bbox](const double y_min, const double y_max)
        {
            return Polygon{
                {plate_bbox.min.x() + scaled<coord_t>(8.),
                 plate_bbox.min.y() + scaled<coord_t>(y_min)},
                {plate_bbox.max.x() - scaled<coord_t>(8.),
                 plate_bbox.min.y() + scaled<coord_t>(y_min)},
                {plate_bbox.max.x() - scaled<coord_t>(8.),
                 plate_bbox.min.y() + scaled<coord_t>(y_max)},
                {plate_bbox.min.x() + scaled<coord_t>(8.),
                 plate_bbox.min.y() + scaled<coord_t>(y_max)}
            };
        };
        const Polygons region{band(band_min, band_max), band(12. - band_max, 12. - band_min)};

        double length = 0.;
        for (const SupportLayer* layer : object.support_layers())
            if (layer->print_z > 5. && layer->print_z < 6. + EPSILON)
                length += support_role_length_inside(
                    layer->support_fills,
                    ExtrusionRole::SupportMaterialInterface,
                    region
                );
        return length;
    };

    SECTION("snug")
    {
        // Inside the plate, beyond its two perimeters, where the bridge extrusions start.
        const double bridge_starts =
            interface_under_plate(Domain::SupportMaterialStyle::smsSnug, true, 90., 1.5, 2.2);
        INFO("interface under the bridge starts " << bridge_starts << " mm");
        CHECK(bridge_starts > 10.);
        // The middle of the plate stays unsupported. A stray end of an interface line may reach into the region.
        CHECK(interface_under_plate(Domain::SupportMaterialStyle::smsSnug, true, 90., 4., 8.) < 1.);
        // Bridged from post to post, the sides of the plate run along the bridge: there is nothing to support.
        CHECK(interface_under_plate(Domain::SupportMaterialStyle::smsSnug, true, 0., 1.5, 8.) < 1.);
        // Bridged a hundredth of a degree off the sides, the extrusions still run along them, none starts there.
        CHECK(
            interface_under_plate(Domain::SupportMaterialStyle::smsSnug, true, 0.01, 1.5, 8.) < 1.
        );
        // Supporting the bridges, the support is everywhere.
        CHECK(
            interface_under_plate(Domain::SupportMaterialStyle::smsSnug, false, 90., 4., 8.) > 10.
        );
    }
    SECTION("grid")
    {
        // The grid stretches the contact areas into the cells of the support grid, so it may support more.
        CHECK(
            interface_under_plate(Domain::SupportMaterialStyle::smsGrid, true, 90., 1.5, 2.2) > 10.
        );
        CHECK(
            interface_under_plate(Domain::SupportMaterialStyle::smsGrid, false, 90., 4., 8.) > 10.
        );
    }
    SECTION("organic")
    {
        // The branches grow from the overhangs left after removing the bridges, so they reach the bridge starts too.
        CHECK(
            interface_under_plate(Domain::SupportMaterialStyle::smsOrganic, true, 90., 1.5, 2.2)
            > 0.
        );
    }
}

TEST_CASE(
    "SupportMaterial: Organic support dropped down onto a slope has its bottom contact at its own layer",
    "[SupportMaterial]"
)
{
    // A plate 12 mm above the bed, held by a post at a corner, over a low cone with 15 degree sides. The branches
    // of the organic support end on the cone and are extended down along its side ("dropped down"), one layer at
    // a time. Each dropped layer gets a bottom contact where it rests on the cone. The contacts were stored one layer
    // too low: without a bottom contact distance, the interface computed for a layer was printed in the layer below,
    // inside the cone, and the lowest dropped layer got no contact at all.
    TriangleMesh mesh = Biz::Algorithms::TriangleMesh::make_cone(15., 4., 2. * M_PI / 72.);
    TriangleMesh post = make_cube(4., 4., 14.);
    post.translate(Vec3f(16.f, 16.f, 0.f));
    mesh.merge(post);
    TriangleMesh plate = make_cube(40., 40., 2.);
    plate.translate(Vec3f(-20.f, -20.f, 12.f));
    mesh.merge(plate);

    TestConfig config = organic_support_config();
    config.print.items.opt("support_material_interface_layers").set(2);
    config.print.items.opt("support_material_bottom_interface_layers").set(2);
    config.print.items.opt("support_material_contact_distance").set(0.);
    config.print.items.opt("support_material_bottom_contact_distance").set(0.);
    config.print.items.opt("thick_bridges").set(false);
    Print print;
    Test::init_and_process_print({mesh}, print, config);
    const PrintObject& object = *print.objects().front();
    REQUIRE(!object.support_layers().empty());

    // The footprint of the cone: the largest island of the first layer (the other one is the post).
    const ExPolygons& first_layer = object.layers().front()->lslices;
    const auto cone_island = std::max_element(
        first_layer.begin(),
        first_layer.end(),
        [](const ExPolygon& a, const ExPolygon& b) { return a.area() < b.area(); }
    );
    REQUIRE(cone_island != first_layer.end());
    const Polygons cone_footprint{cone_island->contour};

    double interface_on_cone = 0.;
    for (const SupportLayer* layer : object.support_layers()) {
        const auto object_layer = std::find_if(
            object.layers().begin(),
            object.layers().end(),
            [layer](const Layer* l) { return std::abs(l->print_z - layer->print_z) < EPSILON; }
        );
        REQUIRE(object_layer != object.layers().end());
        // The object at the height of the support layer, less a margin for the rounding of the outlines.
        const Polygons inside_object = offset((*object_layer)->lslices, -scaled<float>(0.1));
        INFO("print_z " << layer->print_z);
        CHECK(support_role_length_inside(layer->support_fills, ExtrusionRole::SupportMaterial, inside_object) == 0.);
        CHECK(
            support_role_length_inside(layer->support_fills, ExtrusionRole::SupportMaterialInterface, inside_object)
            == 0.
        );
        // Over the cone, outside its layer at this height: the bottom interface of the support standing on the slope.
        if (layer->print_z < 5.)
            interface_on_cone += support_role_length_inside(
                layer->support_fills,
                ExtrusionRole::SupportMaterialInterface,
                diff(cone_footprint, offset((*object_layer)->lslices, scaled<float>(0.1)))
            );
    }
    // The branches are dropped down onto the cone, and the support standing on it starts with bottom interface
    // layers. With the contacts one layer too low, part of the interface was printed inside the cone and the lowest
    // dropped layers got none: about 60 mm of interface over the cone, against about 140 mm with the contacts at
    // their own layers.
    CHECK(interface_on_cone > 100.);
}
