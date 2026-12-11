#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Print.hpp"

#include "test_data.hpp" // get access to init_print, etc

using namespace Slic3r::Test;
using namespace Slic3r;
using Biz::GCodeReader::GCodeReader;
using Domain::FloatOrPercentage;
using Domain::Percentage;
using Domain::SupportMode;

SCENARIO("Shells", "[Shells]") {
    GIVEN("20mm box") {
        auto test = [&](const TestConfig &config){
            std::vector<coord_t> zs;
            std::set<coord_t> layers_with_solid_infill;
            std::set<coord_t> layers_with_bridge_infill;
            const double solid_infill_speed = config.print.items.opt("solid_infill_speed").get<FloatOrPercentage>().float_value() * 60;
            const double bridge_speed       = config.print.items.opt("bridge_speed").get<double>() * 60;
            GCodeReader parser;
            parser.parse_buffer(Slic3r::Test::slice({ Slic3r::Test::TestMesh::cube_20x20x20 }, config),
                [&zs, &layers_with_solid_infill, &layers_with_bridge_infill, solid_infill_speed, bridge_speed]
                    (GCodeReader &self, const GCodeReader::GCodeLine &line)
            {
                double z = line.new_Z(self);
                REQUIRE(z >= 0);
                if (z > 0) {
                    coord_t scaled_z = scaled<float>(z);
                    zs.emplace_back(scaled_z);
                    if (line.extruding(self) && line.dist_XY(self) > 0) {
                        double f = line.new_F(self);
                        if (std::abs(f - solid_infill_speed) < EPSILON)
                            layers_with_solid_infill.insert(scaled_z);
                        if (std::abs(f - bridge_speed) < EPSILON)
                            layers_with_bridge_infill.insert(scaled_z);
                    }
                }
            });
            sort_remove_duplicates(zs);

            auto has_solid_infill  = [&layers_with_solid_infill](coord_t z) { return layers_with_solid_infill.find(z) != layers_with_solid_infill.end(); };
            auto has_bridge_infill = [&layers_with_bridge_infill](coord_t z) { return layers_with_bridge_infill.find(z) != layers_with_bridge_infill.end(); };
            auto has_shells        = [&has_solid_infill, &has_bridge_infill, &zs](int layer_idx) { coord_t z = zs[layer_idx]; return has_solid_infill(z) || has_bridge_infill(z); };
            const int bottom_solid_layers = config.print.items.opt("bottom_solid_layers").get<int>();
            const int top_solid_layers    = config.print.items.opt("top_solid_layers").get<int>();
            THEN("correct number of bottom solid layers") {
                for (int i = 0; i < bottom_solid_layers; ++ i)
                    REQUIRE(has_shells(i));
                for (int i = bottom_solid_layers; i < int(zs.size() / 2); ++ i)
                    REQUIRE(! has_shells(i));
            }
            THEN("correct number of top solid layers") {
                // NOTE: there is one additional layer with enusring line under the bridge layer, bridges would be otherwise anchored weakly to the perimeter.
                size_t additional_ensuring_anchors = top_solid_layers > 0 ? 1 : 0;
                for (int i = 0; i < top_solid_layers + additional_ensuring_anchors; ++ i)
                    REQUIRE(has_shells(int(zs.size()) - i - 1));
                for (int i = top_solid_layers + additional_ensuring_anchors; i < int(zs.size() / 2); ++ i)
                    REQUIRE(! has_shells(int(zs.size()) - i - 1));
            }
            if (top_solid_layers > 0) {
                THEN("solid infill speed is used on solid infill") {
                    for (int i = 0; i < top_solid_layers - 1; ++ i) {
                        auto z = zs[int(zs.size()) - i - 1];
                        REQUIRE(has_solid_infill(z));
                        REQUIRE(! has_bridge_infill(z));
                    }
                }
                THEN("bridge used in first solid layer over sparse infill") {
                    auto z = zs[int(zs.size()) - top_solid_layers];
                    REQUIRE(! has_solid_infill(z));
                    REQUIRE(has_bridge_infill(z));
                }
            }
        };

        TestConfig config;
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("perimeters").set(0);
        config.print.items.opt("solid_infill_speed").set(FloatOrPercentage{99});
        config.print.items.opt("top_solid_infill_speed").set(FloatOrPercentage{99});
        config.print.items.opt("bridge_speed").set(72.0);
        config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
        config.filament.at(0).items.opt("cooling").set(false);

        WHEN("three top and bottom layers") {
            // proper number of shells is applied
            config.print.items.opt("top_solid_layers").set(3);
            config.print.items.opt("bottom_solid_layers").set(3);
            test(config);
        }

        WHEN("zero top and bottom layers") {
            // no shells are applied when both top and bottom are set to zero
            config.print.items.opt("top_solid_layers").set(0);
            config.print.items.opt("bottom_solid_layers").set(0);
            test(config);
        }

        WHEN("three top and bottom layers, zero infill") {
            // proper number of shells is applied even when fill density is none
            config.print.items.opt("perimeters").set(1);
            config.print.items.opt("top_solid_layers").set(3);
            config.print.items.opt("bottom_solid_layers").set(3);
            test(config);
        }
    }
}

static std::set<double> layers_with_speed(const std::string &gcode, int speed)
{
    std::set<double> out;
    GCodeReader parser;
    parser.parse_buffer(gcode, [&out, speed](GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.extruding(self) && is_approx<double>(line.new_F(self), speed * 60.))
            out.insert(self.z());
    });
    return out;
}

SCENARIO("Shells (from Perl)", "[Shells]") {
    GIVEN("V shape, Slic3r GH #1161") {
        double solid_speed = 99.0;

        TestConfig config;
        config.print.items.opt("layer_height").set(0.3);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.3});
        config.print.items.opt("bottom_solid_layers").set(0);
        config.print.items.opt("top_solid_layers").set(3);
        // to prevent speeds from being altered
        config.filament.at(0).items.opt("cooling").set(false);
        config.print.items.opt("bridge_speed").set(solid_speed);
        config.print.items.opt("solid_infill_speed").set(FloatOrPercentage{solid_speed});
        config.print.items.opt("top_solid_infill_speed").set(FloatOrPercentage{solid_speed});
        // to prevent speeds from being altered
        config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
        // prevent speed alteration
        config.print.items.opt("enable_dynamic_overhang_speeds").set(false);

        THEN("correct number of top solid shells is generated in V-shaped object") {
            size_t n = 0;
            for (auto z : layers_with_speed(Slic3r::Test::slice({TestMesh::V}, config), solid_speed))
                if (z <= 7.2)
                    ++ n;
            REQUIRE(n == 3 + 1/*one additional layer with ensuring for bridge anchors*/);
        }
    }

    GIVEN("20mm_cube, spiral vase") {
        double layer_height = 0.3;
        TestConfig config;
        config.print.items.opt("perimeters").set(1);
        config.print.items.opt("fill_density").set(Percentage{0});
        config.print.items.opt("layer_height").set(layer_height);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{layer_height});
        config.print.items.opt("top_solid_layers").set(0 );
        config.print.items.opt("spiral_vase").set(true);
        config.print.items.opt("bottom_solid_layers").set(0 );
        config.print.items.opt("skirts").set(0 );
        config.printer.items.opt("start_gcode").set("" );
        config.filament.at(0).items.opt("temperature").set(200);
        config.filament.at(0).items.opt("first_layer_temperature").set(205);

        // TODO: this needs to be tested with a model with sloping edges, where starting
        // points of each layer are not aligned - in that case we would test that no
        // travel moves are left to move to the new starting point - in a cube, end
        // points coincide with next layer starting points (provided there's no clipping)
        auto test = [&](const TestConfig &config) {
            size_t              travel_moves_after_first_extrusion  = 0;
            bool                started_extruding                   = false;
            bool                first_layer_temperature_set         = false;
            bool                temperature_set                     = false;
            std::vector<double> z_steps;
            GCodeReader         parser;
            parser.parse_buffer(Slic3r::Test::slice({TestMesh::cube_20x20x20}, config), 
                [&](GCodeReader &self, const GCodeReader::GCodeLine &line) {
                if (line.cmd_is("G1")) {
                    if (line.extruding(self))
                        started_extruding = true;
                    if (started_extruding) {
                        if (double dz = line.dist_Z(self); dz > 0)
                            z_steps.emplace_back(dz);
                        if (line.travel() && line.dist_XY(self) > 0 && ! line.has(Z))
                            ++ travel_moves_after_first_extrusion;
                    }
                } else if (line.cmd_is("M104")) {
                    int s;
                    if (line.has_value('S', s)) {
                        if (s == 205)
                            first_layer_temperature_set = true;
                        else if (s == 200)
                            temperature_set = true;
                    }
                }
            });
            THEN("first layer temperature is set") {
                REQUIRE(first_layer_temperature_set);
            }
            THEN("temperature is set") {
                REQUIRE(temperature_set);
            }
            // we allow one travel move after first extrusion: i.e. when moving to the first
            // spiral point after moving to second layer (bottom layer had loop clipping, so
            // we're slightly distant from the starting point of the loop)
            THEN("no gaps in spiral vase") {
                REQUIRE(travel_moves_after_first_extrusion <= 1);
            }
            THEN("no gaps in Z") {
                REQUIRE(std::count_if(z_steps.begin(), z_steps.end(), 
                    [&layer_height](auto z_step) { return z_step > layer_height + EPSILON; }) == 0);
            }
        };
        WHEN("solid model") {
            test(config);
        }
        WHEN("solid model with negative z-offset") {
            config.printer.items.opt("z_offset").set(-10.0);
            test(config);
        }
        // Disabled because the current unreliable medial axis code doesn't always produce valid loops.
        // $test->('40x10', 'hollow model with negative z-offset');
    }
    GIVEN("20mm_cube, spiral vase") {
        double layer_height = 0.4;

        TestConfig config;
        config.print.items.opt("spiral_vase").set(true);
        config.print.items.opt("perimeters").set(1);
        config.print.items.opt("fill_density").set(Percentage{0});
        config.print.items.opt("top_solid_layers").set(0);
        config.print.items.opt("bottom_solid_layers").set(0);
        config.print.items.opt("retract_layer_change").set(false);
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("layer_height").set(layer_height);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{layer_height});
        config.printer.items.opt("start_gcode").set("" );
            // { "use_relative_e_distances", 1}

        std::vector<std::pair<double, double>> this_layer; // [ dist_Z, dist_XY ], ...
        int  z_moves                                    = 0;
        bool bottom_layer_not_flat                      = false;
        bool null_z_moves_not_layer_changes             = false;
        bool null_z_moves_not_multiples_of_layer_height = false;
        bool sum_of_partial_z_equals_to_layer_height    = false;
        bool all_layer_segments_have_same_slope         = false;
        bool horizontal_extrusions                      = false;
        GCodeReader parser;
        parser.parse_buffer(Slic3r::Test::slice({TestMesh::cube_20x20x20}, config), 
            [&](GCodeReader &self, const GCodeReader::GCodeLine &line) {
            if (line.cmd_is("G1")) {
                if (z_moves < 2) {
                    // skip everything up to the second Z move
                    // (i.e. start of second layer)
                    if (line.has(Z)) {
                        ++ z_moves;
                        if (double dz = line.dist_Z(self); dz > 0 && ! is_approx<double>(dz, layer_height))
                            bottom_layer_not_flat = true;
                    }
                } else if (line.dist_Z(self) == 0 && line.has(Z)) {
                    if (line.dist_XY(self) != 0)
                        null_z_moves_not_layer_changes = true;
                    double z = line.new_Z(self);
                    if (fmod(z + EPSILON, layer_height) > 2 * EPSILON)
                        null_z_moves_not_multiples_of_layer_height = true;
                    double total_dist_XY = 0;
                    double total_dist_Z  = 0;
                    for (auto &seg : this_layer) {
                        total_dist_Z  += seg.first;
                        total_dist_XY += seg.second;
                    }
                    if (std::abs(total_dist_Z - layer_height) >
                            // The first segment on the 2nd layer has extrusion interpolated from zero 
                            // and the 1st segment has such a low extrusion assigned, that it is effectively zero, thus the move
                            // is considered non-extruding and a higher epsilon is required.
                            (z_moves == 2 ? 0.0021 : EPSILON))
                        sum_of_partial_z_equals_to_layer_height = true;
                    //printf("Total height: %f, layer height: %f, good: %d\n", sum(map $_->[0], @this_layer), $config->layer_height, $sum_of_partial_z_equals_to_layer_height);
                    for (auto &seg : this_layer)
                        // check that segment's dist_Z is proportioned to its dist_XY
                        if (std::abs(seg.first * total_dist_XY / layer_height - seg.second) > 0.2)
                            all_layer_segments_have_same_slope = true;
                    this_layer.clear();
                } else if (line.extruding(self) && line.dist_XY(self) > 0) {
                    if (line.dist_Z(self) == 0)
                        horizontal_extrusions = true;
                    //printf("Pushing dist_z: %f, dist_xy: %f\n", $info->{dist_Z}, $info->{dist_XY});
                    this_layer.emplace_back(line.dist_Z(self), line.dist_XY(self));
                }
            }
        });
        THEN("bottom layer is flat when using spiral vase") {
            REQUIRE(! bottom_layer_not_flat);
        }
        THEN("null Z moves are layer changes") {
            REQUIRE(! null_z_moves_not_layer_changes);
        }
        THEN("null Z moves are multiples of layer height") {
            REQUIRE(! null_z_moves_not_multiples_of_layer_height);
        }
        THEN("sum of partial Z increments equals to a full layer height") {
            REQUIRE(! sum_of_partial_z_equals_to_layer_height);
        }
        THEN("all layer segments have the same slope") {
            REQUIRE(! all_layer_segments_have_same_slope);
        }
        THEN("no horizontal extrusions") {
            REQUIRE(! horizontal_extrusions);
        }
    }
}

#if 0
// The current Spiral Vase slicing code removes the holes and all but the largest contours from each slice,
// therefore the following test is no more valid.
{
    my $config = Slic3r::Config::new_from_defaults;
    $config->set('perimeters', 1);
    $config->set('fill_density', 0);
    $config->set('top_solid_layers', 0);
    $config->set('spiral_vase', 1);
    $config->set('bottom_solid_layers', 0);
    $config->set('skirts', 0);
    $config->set('first_layer_height', $config->layer_height);
    $config->set('start_gcode', '');
    
    my $print = Slic3r::Test::init_print('two_hollow_squares', config => $config);
    my $diagonal_moves = 0;
    Slic3r::GCode::Reader->new->parse(Slic3r::Test::gcode($print), sub {
        my ($self, $cmd, $args, $info) = @_;
        
        if ($cmd eq 'G1') {
            if ($info->{extruding} && $info->{dist_XY} > 0) {
                if ($info->{dist_Z} > 0) {
                    $diagonal_moves++;
                }
            }
        }
    });
    is $diagonal_moves, 0, 'no spiral moves on two-island object';
}
#endif

TEST_CASE("Spiral vase of a sloped model is not interrupted by travels", "[Shells]")
{
    // The layers of a flat pyramid start at different points, the seam moves by about 0.28 mm per layer, more than
    // retract_before_travel.
    TestConfig config;
    config.print.items.opt("spiral_vase").set(true);
    config.print.items.opt("perimeters").set(1);
    config.print.items.opt("fill_density").set(Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("retract_before_travel").set(0.1);
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.printer.items.opt("start_gcode").set("");
    config.printer.items.opt("end_gcode").set("");

    SECTION("sloped ramping lift")
    {
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        config.print.items.opt("travel_slope").set(30.);
    }

    SECTION("vertical ramping lift")
    {
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
    }

    SECTION("plain lift")
    {
        config.print.items.opt("retract_lift").set(0.6);
    }

    // Every non-extruding XY move once the spiral started, the moves with a Z word included.
    std::vector<std::string> travels;
    bool is_spiral{false};
    GCodeReader parser;
    parser.set_use_relative_e_distances(true);
    parser.parse_buffer(
        Slic3r::Test::slice({Slic3r::Test::mesh(TestMesh::pyramid, Vec3d::Zero(), Vec3d{1., 1., 0.25})}, config),
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (!line.cmd_is("G1")) {
                return;
            }
            if (line.extruding(self) && line.has_z()) {
                // The spiral vase filter raises Z along the extrusions of the spiral.
                is_spiral = true;
            } else if (is_spiral && !line.extruding(self) && line.dist_XY(self) > 0.f) {
                travels.push_back(line.raw());
            }
        }
    );

    REQUIRE(is_spiral);
    for (const std::string& travel : travels) {
        UNSCOPED_INFO(travel);
    }
    CHECK(travels.empty());
}

TEST_CASE(
    "Spiral vase de-retracts what is retracted at a layer change with wipe",
    "[Shells][SpiralVase]"
)
{
    TestConfig config;
    config.print.items.opt("spiral_vase").set(true);
    config.print.items.opt("perimeters").set(1);
    config.print.items.opt("fill_density").set(Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    // The first vase layer above the solid bottom retracts at its layer change.
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("skirts").set(0);
    config.printer.items.opt("start_gcode").set("");
    config.print.items.opt("retract_layer_change").set(true);
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("wipe").set(true);
    config.print.items.opt("retract_before_wipe").set(Percentage{50});

    double retracted       = 0.;
    unsigned deretractions = 0;
    // Whether a de-retraction came after the last extrusion of the solid bottom.
    bool deretracted{false};
    bool is_spiral{false};
    bool spiral_entry_deretracted{false};
    GCodeReader parser;
    parser.parse_buffer(
        Slic3r::Test::slice(
            {Slic3r::Test::mesh(TestMesh::pyramid, Vec3d::Zero(), Vec3d{1., 1., 0.25})},
            config
        ),
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.retracting(self)) {
                retracted -= line.dist_E(self);
            } else if (line.extruding(self) && retracted > 0.) {
                INFO("The retracted length is de-retracted, line " << line.raw());
                CHECK(line.dist_E(self) == Catch::Approx(retracted).margin(1e-5));
                ++deretractions;
                retracted   = 0.;
                deretracted = true;
            } else if (line.extruding(self) && line.dist_XY(self) > 0.f) {
                if (!is_spiral && line.has_z()) {
                    // The spiral vase filter raises Z along the extrusions of the spiral.
                    is_spiral                = true;
                    spiral_entry_deretracted = deretracted;
                }
                deretracted = false;
            }
        }
    );
    CHECK(deretractions > 1);
    // The layer change into the spiral retracted with the wipe and de-retracted all of it.
    REQUIRE(is_spiral);
    CHECK(spiral_entry_deretracted);
}

namespace {

struct VaseRetractions
{
    // The retractions where the spiral starts, after the last extrusion of the solid bottom.
    unsigned at_spiral_start{0};
    // The retractions inside the spiral, followed by another extrusion of the spiral.
    unsigned in_spiral{0};
    // The retractions after the last extrusion, the one at the end of the print among them.
    unsigned after_last_extrusion{0};
};

// The retractions are G1 moves with a negative E or the G10 of firmware retraction.
VaseRetractions vase_retractions(const std::string& gcode)
{
    VaseRetractions result;
    bool is_spiral{false};
    unsigned pending{0};
    GCodeReader parser;
    parser.set_use_relative_e_distances(true);
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.cmd_is("G10") || line.retracting(self)) {
                ++pending;
                return;
            }
            if (!line.extruding(self) || line.dist_XY(self) == 0.f) {
                return;
            }
            if (!is_spiral && line.has_z()) {
                // The spiral vase filter raises Z along the extrusions of the spiral.
                is_spiral              = true;
                result.at_spiral_start = pending;
            } else if (is_spiral) {
                result.in_spiral += pending;
            }
            pending = 0;
        }
    );
    REQUIRE(is_spiral);
    result.after_last_extrusion = pending;
    return result;
}

TestConfig vase_retraction_config()
{
    TestConfig config;
    config.print.items.opt("spiral_vase").set(true);
    config.print.items.opt("perimeters").set(1);
    config.print.items.opt("fill_density").set(Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("retract_layer_change").set(true);
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.printer.items.opt("start_gcode").set("");
    config.printer.items.opt("end_gcode").set("");
    return config;
}

} // namespace

TEST_CASE(
    "A spiral vase layer retracts at its layer change only at the start of the spiral",
    "[Shells][SpiralVase]"
)
{
    TestConfig config{vase_retraction_config()};
    // The seam of the cube is at the same point on every layer, the seam of a flat pyramid moves by
    // about 0.28 mm per layer.
    const bool pyramid{GENERATE(false, true)};
    const double min_travel{GENERATE(0., 0.1, 2.)};
    const bool firmware{GENERATE(false, true)};
    const bool retract_layer_change{GENERATE(true, false)};
    config.print.items.opt("retract_before_travel").set(min_travel);
    config.printer.items.opt("use_firmware_retraction").set(firmware);
    config.print.items.opt("retract_layer_change").set(retract_layer_change);
    CAPTURE(pyramid, min_travel, firmware, retract_layer_change);
    const VaseRetractions retractions{vase_retractions(
        Slic3r::Test::slice(
            {pyramid ? Slic3r::Test::mesh(TestMesh::pyramid, Vec3d::Zero(), Vec3d{1., 1., 0.25}) :
                       Slic3r::Test::mesh(TestMesh::cube_20x20x20)},
            config
        )
    )};
    // The first vase layer retracts at its layer change as any other layer: always with retract on
    // layer change, else only when the move to the spiral start needs it, as any move does with a
    // minimum travel of 0.
    if (retract_layer_change || min_travel == 0.) {
        CHECK(retractions.at_spiral_start == 1);
    } else {
        CHECK(retractions.at_spiral_start <= 1);
    }
    CHECK(retractions.in_spiral == 0);
    // The retraction at the end of the print.
    CHECK(retractions.after_last_extrusion == 1);
}

TEST_CASE(
    "A print with a single spiral vase layer repeats no retraction after it",
    "[Shells][SpiralVase]"
)
{
    // Three solid bottom layers and a single vase layer: the vase layer both starts and ends the
    // spiral. It retracts at its start, and at the end of the print only.
    TestConfig config{vase_retraction_config()};
    const bool firmware{GENERATE(false, true)};
    config.printer.items.opt("use_firmware_retraction").set(firmware);
    CAPTURE(firmware);
    const VaseRetractions retractions{vase_retractions(
        Slic3r::Test::slice(
            {Slic3r::Test::mesh(TestMesh::cube_20x20x20, Vec3d::Zero(), Vec3d{1., 1., 0.04})},
            config
        )
    )};
    CHECK(retractions.at_spiral_start == 1);
    CHECK(retractions.in_spiral == 0);
    CHECK(retractions.after_last_extrusion == 1);
}

namespace {

// The print values spiral vase cannot print: the vase mode layer replaces them.
TestConfig vase_conflict_config()
{
    TestConfig config;
    config.print.items.opt("perimeters").set(3);
    config.print.items.opt("fill_density").set(Percentage{20});
    config.print.items.opt("top_solid_layers").set(4);
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.printer.items.opt("start_gcode").set("");
    config.printer.items.opt("end_gcode").set("");
    return config;
}

// The error codes of Print::update() for a 20 mm cube, with a support enforcer painted on a facet.
std::vector<Biz::Slicing::ErrorCode> update_errors(
    const TestConfig& config, const bool paint_support_enforcer = false
)
{
    Print print;
    Domain::Model model;
    Slic3r::Test::init_print({TestMesh::cube_20x20x20}, print, model, TestConfig{});
    if (paint_support_enforcer) {
        Domain::ModelVolume& volume{*model.objects.front()->volumes.front()};
        Biz::Algorithms::TriangleSelector selector{volume.mesh()};
        selector.set_facet(0, Domain::TriangleSelector::TriangleStateType::ENFORCER);
        volume.supported_facets.triangle_splitting_data = selector.serialize();
    }
    Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    bed_instance.model_instances = {model.objects.front()->instances.front()};
    const auto preset_metadata{create_dummy_selected_preset_metadata(config.hw_config)};
    const auto metadata{Biz::Slicing::build_gcode_metadata({}, preset_metadata, config)};
    const Biz::Slicing::UpdateResult result{print.update(
        model,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    )};
    std::vector<Biz::Slicing::ErrorCode> codes;
    if (const auto* invalid{std::get_if<Biz::Slicing::ApplyStatus::InvalidData>(&result.status)}) {
        for (const Biz::Slicing::Error& error : invalid->errors) {
            codes.push_back(error.code);
        }
    }
    return codes;
}

// The extrusions without a Z after the spiral started, below the top layer: they belong to the
// layers on which the spiral was left out.
unsigned extrusions_outside_spiral(const std::string& gcode, double top_z)
{
    bool is_spiral{false};
    unsigned result{0};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (!line.extruding(self) || line.dist_XY(self) == 0.f) {
                return;
            }
            if (line.has_z()) {
                // The spiral vase filter raises Z along the extrusions of the spiral.
                is_spiral = true;
            } else if (is_spiral && self.z() < top_z) {
                ++result;
            }
        }
    );
    REQUIRE(is_spiral);
    return result;
}

} // namespace

TEST_CASE(
    "The vase mode layer prints a spiral over incompatible print values",
    "[Shells][SpiralVase]"
)
{
    TestConfig config{vase_conflict_config()};
    config.print.items.opt("support_material").set(SupportMode::Everywhere);
    config.macro_overrides[Domain::vase_mode_layer_id()] = Domain::make_vase_mode_layer(1);
    CHECK(update_errors(config).empty());
    CHECK(
        extrusions_outside_spiral(Slic3r::Test::slice({TestMesh::cube_20x20x20}, config), 19.8) == 0
    );
}

TEST_CASE(
    "Spiral vase rejects a print mode that prints what the spiral cannot",
    "[Shells][SpiralVase]"
)
{
    using Biz::Slicing::ErrorCode;
    TestConfig config{vase_conflict_config()};
    // A print mode plugin layer, applied after the vase mode layer.
    Domain::MacroOverridesLayerFDM& plugin_layer{config.macro_overrides["org.example.print_mode"]};
    plugin_layer.slot_overrides.resize(1);

    SECTION("spiral vase only, with the print values")
    {
        plugin_layer.overrides.overrides.set("spiral_vase", true);
        config.print.items.opt("support_material_enforce_layers").set(2);
        CHECK(
            update_errors(config)
            == std::vector{
                ErrorCode::SpiralVasePerimeters,
                ErrorCode::SpiralVaseFillDensity,
                ErrorCode::SpiralVaseTopSolidLayers,
                ErrorCode::SpiralVaseSupportMaterial
            }
        );
    }
    SECTION("over the vase mode layer")
    {
        config.macro_overrides[Domain::vase_mode_layer_id()] = Domain::make_vase_mode_layer(1);
        CHECK(update_errors(config).empty());
        plugin_layer.slot_overrides.front().overrides.set("perimeters", 2);
        plugin_layer.overrides.overrides.set("support_material", SupportMode::Everywhere);
        CHECK(
            update_errors(config)
            == std::vector{ErrorCode::SpiralVasePerimeters, ErrorCode::SpiralVaseSupportMaterial}
        );
    }
    SECTION("support of the enforcers only, with and without an enforcer")
    {
        config.macro_overrides[Domain::vase_mode_layer_id()] = Domain::make_vase_mode_layer(1);
        plugin_layer.overrides.overrides.set("support_material", SupportMode::EnforcersOnly);
        // No support layer without an enforcer: the spiral prints.
        CHECK(update_errors(config).empty());
        // 2.9.7 rejected support with spiral vase, enforcers included.
        CHECK(
            update_errors(config, true) == std::vector{ErrorCode::SpiralVaseSupportMaterial}
        );
    }
    SECTION("spiral vase only, with support of the enforcers only and an enforcer")
    {
        config.print.items.opt("perimeters").set(1);
        config.print.items.opt("fill_density").set(Percentage{0});
        config.print.items.opt("top_solid_layers").set(0);
        config.print.items.opt("support_material").set(SupportMode::EnforcersOnly);
        plugin_layer.overrides.overrides.set("spiral_vase", true);
        CHECK(update_errors(config).empty());
        CHECK(
            update_errors(config, true) == std::vector{ErrorCode::SpiralVaseSupportMaterial}
        );
    }
    SECTION("perimeters below one")
    {
        config.macro_overrides[Domain::vase_mode_layer_id()] = Domain::make_vase_mode_layer(1);
        plugin_layer.slot_overrides.front().overrides.set("perimeters", 0);
        CHECK(update_errors(config) == std::vector{ErrorCode::SpiralVasePerimeters});
    }
}

namespace {

// A closed 20 mm cube with a box cavity inside, given by its minimum corner and size. The
// triangles of the cavity face inwards.
Domain::TriangleMesh cube_with_cavity(const Vec3d& cavity_origin, const Vec3d& cavity_size)
{
    indexed_triangle_set its = Biz::Algorithms::TriangleMesh::its_make_cube(20., 20., 20.);
    indexed_triangle_set cavity =
        Biz::Algorithms::TriangleMesh::its_make_cube(cavity_size.x(), cavity_size.y(), cavity_size.z());
    for (stl_vertex& vertex : cavity.vertices)
        vertex += cavity_origin.cast<float>();
    Domain::its_flip_triangles(cavity);
    Domain::its_merge(its, std::move(cavity));
    return Domain::TriangleMesh{std::move(its)};
}

// The longest top solid infill of a layer of the only object of the print that lies over nothing
// printed in the layer below, in mm. Only the top solid infill below max_z and in the square of the
// given half size around the center of the object is measured.
double max_top_solid_infill_over_air(const Print& print, double max_z, double half_size)
{
    const PrintObject& object = *print.objects().front();
    // The center of the first layer.
    coord_t min_x = std::numeric_limits<coord_t>::max(), min_y = min_x;
    coord_t max_x = std::numeric_limits<coord_t>::lowest(), max_y = max_x;
    for (const ExPolygon& expolygon : object.layers().front()->lslices)
        for (const Point& point : expolygon.contour.points) {
            min_x = std::min(min_x, point.x());
            min_y = std::min(min_y, point.y());
            max_x = std::max(max_x, point.x());
            max_y = std::max(max_y, point.y());
        }
    const coord_t x = (min_x + max_x) / 2;
    const coord_t y = (min_y + max_y) / 2;
    const coord_t r = scaled<coord_t>(half_size);
    const Polygon window{Point(x - r, y - r), Point(x + r, y - r), Point(x + r, y + r), Point(x - r, y + r)};
    double max_length = 0.;
    for (size_t layer_idx = 1; layer_idx < object.layers().size() && object.layers()[layer_idx]->print_z < max_z; ++layer_idx) {
        Polygons below;
        for (const LayerRegion* layerm : object.layers()[layer_idx - 1]->regions())
            for (const ExtrusionEntityCollection* collection :
                 {&layerm->perimeters(), &layerm->fills(), &layerm->thin_fills()})
                for (const ExtrusionEntity* ee : collection->flatten().entities)
                    append(below, ee->polygons_covered_by_width());
        Polylines top;
        for (const LayerRegion* layerm : object.layers()[layer_idx]->regions())
            for (const ExtrusionEntity* ee : layerm->fills().flatten().entities)
                if (ee->role() == ExtrusionRole::TopSolidInfill)
                    ee->collect_polylines(top);
        double length = 0.;
        for (const Polyline& polyline : diff_pl(intersection_pl(top, Polygons{window}), union_(below)))
            length += unscaled<double>(polyline.length());
        max_length = std::max(max_length, length);
    }
    return max_length;
}

// Boxes given by their minimum corner and size, merged into one mesh.
Domain::TriangleMesh stacked_boxes(const std::vector<std::pair<Vec3d, Vec3d>>& boxes)
{
    indexed_triangle_set its;
    for (const auto& [origin, size] : boxes) {
        indexed_triangle_set box =
            Biz::Algorithms::TriangleMesh::its_make_cube(size.x(), size.y(), size.z());
        for (stl_vertex& vertex : box.vertices)
            vertex += origin.cast<float>();
        Domain::its_merge(its, std::move(box));
    }
    return Domain::TriangleMesh{std::move(its)};
}

// The length of the top solid infill of the layer of the only object of the print at print_z, in mm.
double top_solid_infill_length(const Print& print, double print_z)
{
    double length = 0.;
    for (const Layer* layer : print.objects().front()->layers())
        if (std::abs(layer->print_z - print_z) < EPSILON)
            for (const LayerRegion* layerm : layer->regions())
                for (const ExtrusionEntity* ee : layerm->fills().flatten().entities)
                    if (ee->role() == ExtrusionRole::TopSolidInfill) {
                        Polylines polylines;
                        ee->collect_polylines(polylines);
                        for (const Polyline& polyline : polylines)
                            length += unscaled<double>(polyline.length());
                    }
    return length;
}

} // namespace

SCENARIO("Top solid infill of a narrow cavity floor is not printed in mid-air", "[Shells]")
{
    // With 0 % infill, the floor of a thin hole inside the object is a top surface narrower than a
    // solid infill line, over the void of the infill. The shells under it are too small to print, so
    // PrintObject::discover_vertical_shells() drops them (by their area here, a narrower floor by the
    // opening of the shells). With partial vertical shells, no shells are added under the walls of
    // the hole either. The top surface must not grow into the void as a printable top solid infill
    // that hangs in the air.
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("fill_density").set(Percentage{0});
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("top_solid_layers").set(5);
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("ensure_vertical_shell_thickness").set(Domain::EnsureVerticalShellThickness::Partial);

    GIVEN("a 20 mm cube with a 0.25 mm wide hole cavity in the middle")
    {
        Print print;
        init_and_process_print({cube_with_cavity({9.875, 9.875, 10.05}, {0.25, 0.25, 3.})}, print, config);
        THEN("no top solid infill lies over nothing printed in the layer below")
        {
            // The cavity is below the top solid layers of the cube.
            CHECK(max_top_solid_infill_over_air(print, 15., 3.) < 0.2);
        }
    }
}

SCENARIO("Top solid infill of a narrow top resting on the layer below is printed", "[Shells]")
{
    // A narrow top surface that rests on the perimeters or on the solid infill of the layer below is
    // carried by them, so it keeps its top solid infill, even with 0 % infill around it.
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("fill_density").set(Percentage{0});
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("top_solid_layers").set(5);
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("ensure_vertical_shell_thickness")
        .set(Domain::EnsureVerticalShellThickness::Partial);

    GIVEN("a 20 mm block with a one layer ledge on one side and a slightly narrower block on it")
    {
        // The ledge sticks out by 0.6 mm, so the infill of its layer reaches over the perimeters of
        // the layer below. The block on it is 0.3 mm narrower than the one below, which leaves a
        // narrow top surface on the outer edge of the infill of the ledge layer, over those perimeters.
        Print print;
        init_and_process_print(
            {stacked_boxes(
                {{{0., 0., 0.}, {20., 20., 10.}},
                 {{0., 0., 10.}, {20.6, 20., 0.2}},
                 {{0., 0., 10.2}, {19.7, 20., 9.8}}}
            )},
            print,
            config
        );
        THEN("the narrow top surface of the ledge layer gets top solid infill")
        {
            CHECK(top_solid_infill_length(print, 10.2) > 10.);
        }
    }
    GIVEN("a 20 mm cube with a slot cavity 0.25 mm wide and 8 mm long in the middle")
    {
        // The floor of the slot is as narrow as the floor of a thin hole, but it is long enough for
        // its shells to be kept, so it rests on the solid infill of the layer below.
        Print print;
        init_and_process_print(
            {cube_with_cavity({9.875, 6., 10.05}, {0.25, 8., 3.})},
            print,
            config
        );
        THEN("the floor of the slot gets top solid infill")
        {
            CHECK(top_solid_infill_length(print, 10.) > 10.);
        }
    }
}
