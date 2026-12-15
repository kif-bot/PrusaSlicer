#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iterator>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string_view>
#include <vector>

#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Feature/VirtualExtruder/VirtualExtruder.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/Geometry/ConvexHull.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/GCode/WipeTower.hpp"
#include "libslic3r/libslic3r.h"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

#include "test_data.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"

#include "boost/algorithm/string.hpp"

using namespace Slic3r;
using namespace std::literals;
using Catch::Approx;
using Biz::GCodeReader::GCodeReader;
using Test::TestConfig;
using Domain::VolumeSettings;
using Domain::FloatOrPercentage;
using Domain::Percentage;
using Biz::Algorithms::ModelObject::add_volume;
using Biz::Algorithms::ModelObject::ensure_on_bed;
using Biz::Algorithms::ModelVolume::translate;
using Biz::Slicing::SerializedConfig;
using Domain::Preset::HwPrinterConfig;

SCENARIO("Basic tests", "[Multi]")
{
    WHEN("Slicing multi-material print with non-consecutive extruders") {

        Test::TestConfig config{4, 0.6};
        config.print.items.opt("support_material_extruder").set(0);
        config.print.items.opt("perimeter_extruder").set(2);
        config.print.items.opt("solid_infill_extruder").set(2);
        config.print.items.opt("infill_extruder").set(4);
        std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::cube_20x20x20 }, config);
        THEN("Sliced successfully") {
            REQUIRE(! gcode.empty());
        }
        THEN("T3 toolchange command found") {
            bool T1_found = gcode.find("\nT3\n") != gcode.npos;
            REQUIRE(T1_found);
        }
    }

    WHEN("Slicing with multiple skirts with a single, non-zero extruder") {
        Test::TestConfig config{4, 0.6};
        config.print.items.opt("support_material_interface_extruder").set(2);
        config.print.items.opt("support_material_extruder").set(0);
        config.print.items.opt("perimeter_extruder").set(2);
        config.print.items.opt("solid_infill_extruder").set(2);
        config.print.items.opt("infill_extruder").set(4);

        std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::cube_20x20x20 }, config);
        THEN("Sliced successfully") {
            REQUIRE(! gcode.empty());
        }
    }
}

TEST_CASE("Ooze prevention", "[Multi]")
{
    TestConfig config{4, 0.6};

    config.print.items.opt("support_material_extruder").set(4);
    config.print.items.opt("raft_layers").set(2);
    config.print.items.opt("infill_extruder").set(2);
    config.print.items.opt("solid_infill_extruder").set(3);
    config.print.items.opt("ooze_prevention").set(true);

    config.printer.items.opt("extruder_offset")
        .set(std::vector{Vec2d{0, 0}, Vec2d{20, 0}, Vec2d{0, 20}, Vec2d{20, 20}});
    config.filament.at(0).items.opt("temperature").set(200);
    config.filament.at(1).items.opt("temperature").set(180);
    config.filament.at(2).items.opt("temperature").set(170);
    config.filament.at(3).items.opt("temperature").set(160);
    config.filament.at(0).items.opt("first_layer_temperature").set(206);
    config.filament.at(1).items.opt("first_layer_temperature").set(186);
    config.filament.at(2).items.opt("first_layer_temperature").set(166);
    config.filament.at(3).items.opt("first_layer_temperature").set(156);
    // test that it doesn't crash when this is supplied
    config.printer.items.opt("toolchange_gcode").set("T[next_extruder] ;toolchange" );

    // Since July 2019, PrusaSlicer only emits automatic Tn command in case that the toolchange_gcode is empty
    // The "T[next_extruder]" is therefore needed in this test.

    std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::cube_20x20x20 }, config);

    GCodeReader parser;
    int         tool = -1;
    int         tool_temp[] = { 0, 0, 0, 0};
    Points      toolchange_points;
    Points      extrusion_points;
    parser.parse_buffer(gcode, [&tool, &tool_temp, &toolchange_points, &extrusion_points, &config]
        (GCodeReader &self, const GCodeReader::GCodeLine &line)
    {
        // if the command is a T command, set the the current tool
        if (boost::starts_with(line.cmd(), "T")) {
            // Ignore initial toolchange.
            if (tool != -1) {
                int expected_temp = is_approx<double>(self.z(), config.print.items.opt("first_layer_height").get<FloatOrPercentage>().get_abs_value(1.0) + config.printer.items.opt("z_offset").get<double>()) ?
                    config.filament.at(tool).items.opt("first_layer_temperature").get<int>() :
                    config.filament.at(tool).items.opt("temperature").get<int>();
                if (tool_temp[tool] != expected_temp + config.print.items.opt("standby_temperature_delta").get<int>())
                    throw std::runtime_error("Standby temperature was not set before toolchange.");
                toolchange_points.emplace_back(self.xy_scaled());
            }
            tool = atoi(line.cmd().data() + 1);
        } else if (line.cmd_is("M104") || line.cmd_is("M109")) {
            // May not be defined on this line.
            int t = tool;
            line.has_value('T', t);
            // Should be available on this line.
            int s;
            if (! line.has_value('S', s))
                throw std::runtime_error("M104 or M109 without S");

            // Following is obsolete. The first printing extruder is newly set to its first layer temperature immediately, not to the standby.
            //if (tool_temp[t] == 0 && s != print_config.first_layer_temperature.get_at(t) + print_config.standby_temperature_delta)
            //    throw std::runtime_error("initial temperature is not equal to first layer temperature + standby delta");

            tool_temp[t] = s;
        } else if (line.cmd_is("G1") && line.extruding(self) && line.dist_XY(self) > 0) {
            extrusion_points.emplace_back(
                line.new_XY_scaled(self)
                + scaled<coord_t>(
                    config.printer.items.opt("extruder_offset").get<std::vector<Vec2d>>().at(tool)
                )
            );
        }
    });

    Polygon convex_hull = Geometry::convex_hull(extrusion_points);
    
    // THEN("all nozzles are outside skirt at toolchange") {
    //     Points t;
    //     sort_remove_duplicates(toolchange_points);
    //     size_t inside = 0;
    //     for (const auto &point : toolchange_points)
    //         for (const Vec2d &offset : print_config.extruder_offset.values) {
    //             Point p = point + scaled<coord_t>(offset);
    //             if (convex_hull.contains(p))
    //                 ++ inside;
    //         }
    //     REQUIRE(inside == 0);
    // }

#if 0
    require "Slic3r/SVG.pm";
    Slic3r::SVG::output(
        "ooze_prevention_test.svg",
        no_arrows   => 1,
        polygons    => [$convex_hull],
        red_points  => \@t,
        points      => \@toolchange_points,
    );
#endif
    
    THEN("all toolchanges happen within expected area") {
        // offset the skirt by the maximum displacement between extruders plus a safety extra margin
        const float delta = scaled<float>(20. * sqrt(2.) + 1.);
        Polygon outer_convex_hull = expand(convex_hull, delta).front();
        size_t inside = std::count_if(toolchange_points.begin(), toolchange_points.end(), [&outer_convex_hull](const Point &p){ return Slic3r::Biz::Algorithms::Polygon::contains(outer_convex_hull, p); });
        REQUIRE(inside == toolchange_points.size());
    }
}

std::string slice_model(Domain::Model &model, const TestConfig &config)
{
    Domain::Bed model_bed;
    Domain::BedInstance bed_instance{model_bed};
    for (const Domain::ModelObject* object : model.objects) {
        for (Domain::ModelInstance* instance : object->instances) {
            bed_instance.model_instances.push_back(instance);
        }
    }
    Print print;
    auto preset_metadata = Test::create_dummy_selected_preset_metadata(
        Test::create_dummy_hw_config(config.tool.size())
    );
    auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
    auto result{print.update(
        model,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    )};
    REQUIRE(std::holds_alternative<Biz::Slicing::ApplyStatus::Changed>(result.status));
    print.validate();
    return Test::gcode(print);
}

std::string slice_stacked_cubes(const TestConfig &config, const VolumeSettings &volume1config, const VolumeSettings &volume2config)
{
    Domain::Model        model;
    Domain::ModelObject* object = model.add_object();
    object->name = "object.stl";
    Domain::ModelVolume *v1 = add_volume(object, Test::mesh(Test::TestMesh::cube_20x20x20));
    v1->volume_settings = volume1config;
    Domain::ModelVolume *v2 = add_volume(object, Test::mesh(Test::TestMesh::cube_20x20x20));
    translate(*v2, 0., 0., 20.);
    v2->volume_settings = volume2config;
    object->add_instance();
    ensure_on_bed(*object);

    return slice_model(model, config);
}

TEST_CASE("Stacked cubes", "[Multi]")
{
    VolumeSettings lower_config;

    lower_config.overrides.set("extruder", 1);
    lower_config.overrides.set("bottom_solid_layers", 0);
    lower_config.overrides.set("top_solid_layers", 1);

    VolumeSettings upper_config;

    upper_config.overrides.set("extruder", 2);
    upper_config.overrides.set("bottom_solid_layers", 1);
    upper_config.overrides.set("top_solid_layers", 0);

    static constexpr const double solid_infill_speed = 99;
    TestConfig config{4, 0.6};

    config.print.items.opt("fill_density").set(Percentage{0});
    config.print.items.opt("solid_infill_speed").set(FloatOrPercentage{solid_infill_speed});
    config.print.items.opt("top_solid_infill_speed").set(FloatOrPercentage{solid_infill_speed});
    // for preventing speeds from being altered
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});

    // for preventing speeds from being altered
    for (auto& filament_settings : config.filament) {
        filament_settings.items.opt("cooling").set(false);
    }


    auto test_shells = [](const std::string &gcode) {
        GCodeReader       parser;
        int               tool = -1;
        // Scaled Z heights.
        std::set<coord_t> T0_shells, T1_shells;
        parser.parse_buffer(gcode, [&tool, &T0_shells, &T1_shells]
            (GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (boost::starts_with(line.cmd(), "T")) {
                tool = atoi(line.cmd().data() + 1);
            } else if (line.cmd() == "G1" && line.extruding(self) && line.dist_XY(self) > 0) {
                if (is_approx<double>(line.new_F(self), solid_infill_speed * 60.) && (tool == 0 || tool == 1))
                    (tool == 0 ? T0_shells : T1_shells).insert(scaled<coord_t>(self.z()));
            }
        });
        return std::make_pair(T0_shells, T1_shells);
    };

    WHEN("Interface shells disabled") {
        std::string gcode = slice_stacked_cubes(config, lower_config, upper_config);
        auto [t0, t1] = test_shells(gcode);
        THEN("no interface shells") {
            REQUIRE(t0.empty());
            REQUIRE(t1.empty());
        }
    }
    WHEN("Interface shells enabled") {
        config.print.items.opt("interface_shells").set(true);
        std::string gcode = slice_stacked_cubes(config, lower_config, upper_config);
        auto [t0, t1] = test_shells(gcode);
        THEN("top interface shells") {
            REQUIRE(t0.size() == lower_config.overrides.get("top_solid_layers")->get<int>());
        }
        THEN("bottom interface shells") {
            REQUIRE(t1.size() == upper_config.overrides.get("bottom_solid_layers")->get<int>());
        }
    }
    WHEN("Slicing with auto-assigned extruders") {
        TestConfig config{4, 0.6};
        config.print.items.opt("layer_height").set(0.4);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.4});
        config.print.items.opt("skirts").set(0);
        std::string gcode = slice_stacked_cubes(config, VolumeSettings{}, VolumeSettings{});
        GCodeReader       parser;
        int               tool = -1;
        // Scaled Z heights.
        std::set<coord_t> T0_shells, T1_shells;
        parser.parse_buffer(gcode, [&tool, &T0_shells, &T1_shells](GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (boost::starts_with(line.cmd(), "T")) {
                tool = atoi(line.cmd().data() + 1);
            } else if (line.cmd() == "G1" && line.extruding(self) && line.dist_XY(self) > 0) {
                if (tool == 0 && self.z() > 20)
                    // Layers incorrectly extruded with T0 at the top object.
                    T0_shells.insert(scaled<coord_t>(self.z()));
                else if (tool == 1 && self.z() < 20)
                    // Layers incorrectly extruded with T1 at the bottom object.
                    T1_shells.insert(scaled<coord_t>(self.z()));
            }
        });
        THEN("T0 is never used for upper object") {
            REQUIRE(T0_shells.empty());
        }
        THEN("T0 is never used for lower object") {
            REQUIRE(T1_shells.empty());
        }
    }
}

namespace {

const constexpr std::string_view tool_change_marker{"TEST_TOOLCHANGE"};
const constexpr std::string_view layer_change_marker{"LAYER_CHANGE"};

struct LayerStartToolChange
{
    Point position_at_tool_change;
    Point previous_layer_last_extrusion;
};

std::vector<LayerStartToolChange> collect_layer_start_tool_changes(const std::string& gcode)
{
    std::vector<LayerStartToolChange> tool_changes;

    GCodeReader parser;
    Point last_extrusion_position{0, 0};
    bool anything_extruded{false};
    bool is_layer_change_pending{false};

    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            const std::string_view comment{line.comment()};

            if (comment.find(tool_change_marker) != std::string_view::npos) {
                // Skip the initial tool selection, there is nothing printed before it.
                if (is_layer_change_pending && anything_extruded) {
                    tool_changes.push_back({self.xy_scaled(), last_extrusion_position});
                }

                return;
            }

            if (comment.find(layer_change_marker) != std::string_view::npos) {
                is_layer_change_pending = true;
                return;
            }

            if (line.cmd_is("G1") && line.extruding(self) && line.dist_XY(self) > 0.f) {
                last_extrusion_position = line.new_XY_scaled(self);
                anything_extruded       = true;
                is_layer_change_pending = false;
            }
        }
    );

    return tool_changes;
}

std::string slice_two_cubes_with_different_extruders(const TestConfig& config)
{
    Domain::Model model;

    for (int object_index = 0; object_index < 2; ++object_index) {
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        Domain::ModelVolume* volume = add_volume(object, Test::mesh(Test::TestMesh::cube_20x20x20));
        translate(*volume, object_index * 40., 0., 0.);
        VolumeSettings volume_settings;
        volume_settings.overrides.set("extruder", object_index + 1);
        volume->volume_settings = volume_settings;
        object->add_instance();
        ensure_on_bed(*object);
    }

    return slice_model(model, config);
}

} // namespace

TEST_CASE(
    "Tool change without a wipe tower is not preceded by a travel to another object",
    "[Multi]"
)
{
    TestConfig config{2};

    config.print.items.opt("wipe_tower").set(false);
    config.print.items.opt("travel_ramping_lift").set(true);
    config.print.items.opt("travel_slope").set(30.);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.printer.items.opt("toolchange_gcode")
        .set("T[next_extruder] ; " + std::string{tool_change_marker});
    config.print.items.opt("toolchange_ordering").set(Domain::ToolChangeOrderingType::Cyclic);

    const std::string gcode{slice_two_cubes_with_different_extruders(config)};
    const std::vector<LayerStartToolChange> tool_changes{collect_layer_start_tool_changes(gcode)};

    REQUIRE(!tool_changes.empty());

    for (const LayerStartToolChange& tool_change : tool_changes) {
        REQUIRE(
            tool_change.position_at_tool_change.x() == tool_change.previous_layer_last_extrusion.x()
        );
        REQUIRE(
            tool_change.position_at_tool_change.y() == tool_change.previous_layer_last_extrusion.y()
        );
    }
}

namespace {

constexpr std::string_view end_marker{"; END OF THE PRINT"};

// The state of the tools where the custom end G-code starts.
struct EndState
{
    // The length each tool is retracted by.
    std::map<int, double> retracted;
    // The tools that extruded while moving.
    std::set<int> printed;
    int last_tool{0};
    // The E position the custom end G-code starts from.
    double e_at_end{0.};
};

EndState end_state(const std::string& gcode, const bool relative_e)
{
    EndState state;
    int tool{0};
    bool at_end{false};
    GCodeReader parser;
    parser.set_use_relative_e_distances(relative_e);
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (at_end) {
                return;
            }
            if (boost::starts_with(line.raw(), end_marker)) {
                state.last_tool = tool;
                state.e_at_end  = self.e();
                at_end          = true;
                return;
            }
            const std::string_view cmd{line.cmd()};
            if (cmd.size() > 1
                && cmd.front() == 'T'
                && std::all_of(
                    cmd.begin() + 1,
                    cmd.end(),
                    [](const char c) { return std::isdigit(c); }
                ))
            {
                tool = std::stoi(std::string{cmd.substr(1)});
                return;
            }
            if (!line.cmd_is("G1")) {
                return;
            }
            const double dE{line.dist_E(self)};
            double& retracted{state.retracted[tool]};
            if (dE < 0.) {
                retracted -= dE;
            } else if (dE > 0.) {
                retracted = std::max(0., retracted - dE);
                if (line.has_x() || line.has_y()) {
                    state.printed.insert(tool);
                }
            }
        }
    );
    REQUIRE(at_end);
    return state;
}

// No custom G-code retracts before the end marker, the travel retraction is 1 mm and the parking
// retraction 10 mm.
TestConfig end_retraction_config(const int tools)
{
    TestConfig config{tools};
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.printer.items.opt("end_gcode").set(std::string{end_marker} + "\nG1 E-2 F2400\nM84");
    for (auto& filament_settings : config.filament) {
        filament_settings.items.opt("end_filament_gcode").set("");
    }
    config.print.items.opt("wipe_tower").set(false);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("retract_length").set(1.);
    config.print.items.opt("retract_length_toolchange").set(10.);
    return config;
}

void print_with_both_tools(TestConfig& config)
{
    config.print.items.opt("infill_extruder").set(2);
    config.print.items.opt("solid_infill_extruder").set(2);
}

} // namespace

TEST_CASE("The last tool of a multi-tool printer ends retracted as a parked tool", "[Multi]")
{
    SECTION("Both tools print")
    {
        TestConfig config{end_retraction_config(2)};
        print_with_both_tools(config);
        const EndState state{end_state(Test::slice({Test::TestMesh::cube_20x20x20}, config), true)};
        CHECK(state.printed == std::set<int>{0, 1});
        CHECK(state.retracted.at(state.last_tool) == Approx(10.));
    }
    SECTION("Only the first tool prints")
    {
        const EndState state{
            end_state(Test::slice({Test::TestMesh::cube_20x20x20}, end_retraction_config(2)), true)
        };
        CHECK(state.printed == std::set<int>{0});
        CHECK(state.last_tool == 0);
        CHECK(state.retracted.at(0) == Approx(10.));
    }
    SECTION("The filaments set different parking retractions")
    {
        // The parking retraction of each filament, longer and shorter than the travel retraction.
        const std::vector<double> parking{
            GENERATE(std::vector<double>{10., 3.}, std::vector<double>{0.5, 0.})
        };
        TestConfig config{end_retraction_config(2)};
        print_with_both_tools(config);
        for (size_t i = 0; i < parking.size(); ++i) {
            config.filament.at(i).overrides.set("retract_length_toolchange", parking[i]);
        }
        const EndState state{end_state(Test::slice({Test::TestMesh::cube_20x20x20}, config), true)};
        INFO("last tool: " << state.last_tool);
        CHECK(state.printed == std::set<int>{0, 1});
        CHECK(state.retracted.at(state.last_tool) == Approx(parking.at(state.last_tool)));
    }
    SECTION("The last tool keeps no negative extra length on restart")
    {
        // The extra length on restart of a tool change may be negative. The last tool is not
        // restarted, so the end G-code sees no extra length, also when it reports a retraction.
        TestConfig config{end_retraction_config(2)};
        for (auto& filament_settings : config.filament) {
            filament_settings.overrides.set("retract_restart_extra_toolchange", -0.1);
        }
        config.printer.items.opt("end_gcode")
            .set(
                std::string{end_marker}
                + "\n; RESTART EXTRA {e_restart_extra[current_extruder]}"
                + "\n{e_retracted[current_extruder] = e_retracted[current_extruder] + 2}G1 E-2 F2400"
            );
        const std::string gcode{Test::slice({Test::TestMesh::cube_20x20x20}, config)};
        const EndState state{end_state(gcode, true)};
        CHECK(state.printed == std::set<int>{0});
        CHECK(state.retracted.at(0) == Approx(10.));
        constexpr std::string_view restart_extra_tag{"; RESTART EXTRA "};
        const size_t tag{gcode.find(restart_extra_tag)};
        REQUIRE(tag != std::string::npos);
        CHECK(std::stod(gcode.substr(tag + restart_extra_tag.size())) == Approx(0.));
    }
    SECTION("The last tool keeps no extra length on restart after a wipe")
    {
        // The wipe retracts the last tool while it moves. The last tool is not restarted, so the
        // wipe leaves no extra length for its restart either.
        TestConfig config{end_retraction_config(2)};
        config.print.items.opt("wipe").set(true);
        // The wipe does the whole retraction.
        config.print.items.opt("retract_before_wipe").set(Percentage{0.});
        for (auto& filament_settings : config.filament) {
            filament_settings.overrides.set("retract_restart_extra_toolchange", 0.5);
        }
        config.printer.items.opt("end_gcode")
            .set(std::string{end_marker} + "\n; RESTART EXTRA {e_restart_extra[current_extruder]}");
        const std::string gcode{Test::slice({Test::TestMesh::cube_20x20x20}, config)};
        const EndState state{end_state(gcode, true)};
        CHECK(state.printed == std::set<int>{0});
        CHECK(state.retracted.at(0) == Approx(10.));
        constexpr std::string_view restart_extra_tag{"; RESTART EXTRA "};
        const size_t tag{gcode.find(restart_extra_tag)};
        REQUIRE(tag != std::string::npos);
        CHECK(std::stod(gcode.substr(tag + restart_extra_tag.size())) == Approx(0.));
        // The end of the print wiped: a wipe follows the last extrusion of the print, not only an
        // earlier travel.
        const size_t end{gcode.find(end_marker)};
        REQUIRE(end != std::string::npos);
        size_t last_extrusion{gcode.rfind(";TYPE:", end)};
        while (
            last_extrusion != std::string::npos
            && last_extrusion > 0
            && gcode.compare(last_extrusion, 12, ";TYPE:Custom") == 0
        )
        {
            last_extrusion = gcode.rfind(";TYPE:", last_extrusion - 1);
        }
        REQUIRE(last_extrusion != std::string::npos);
        const size_t wipe_end{gcode.rfind(";WIPE_END", end)};
        REQUIRE(wipe_end != std::string::npos);
        CHECK(wipe_end > last_extrusion);
    }
    SECTION("The end G-code starts from E0 with absolute E")
    {
        TestConfig config{end_retraction_config(2)};
        config.printer.items.opt("use_relative_e_distances").set(false);
        print_with_both_tools(config);
        const EndState state{
            end_state(Test::slice({Test::TestMesh::cube_20x20x20}, config), false)
        };
        CHECK(state.retracted.at(state.last_tool) == Approx(10.));
        CHECK(state.e_at_end == Approx(0.));
    }
}

TEST_CASE("A printer with one extruder ends with the normal retraction", "[Multi]")
{
    SECTION("One tool")
    {
        const EndState state{
            end_state(Test::slice({Test::TestMesh::cube_20x20x20}, end_retraction_config(1)), true)
        };
        CHECK(state.retracted.at(0) == Approx(1.));
    }
    SECTION("A single extruder for several materials")
    {
        TestConfig config{end_retraction_config(2)};
        config.printer.items.opt("single_extruder_multi_material").set(true);
        const EndState state{end_state(Test::slice({Test::TestMesh::cube_20x20x20}, config), true)};
        CHECK(state.retracted.at(state.last_tool) == Approx(1.));
    }
}

namespace {
// Counts the lines of @p text equal to @p line.
size_t count_lines(const std::string& text, const std::string& line)
{
    const std::string pattern{"\n" + line + "\n"};
    size_t count{0};
    for (size_t pos{text.find(pattern)}; pos != std::string::npos; pos = text.find(pattern, pos + 1)) {
        ++count;
    }
    return count;
}

// The custom G-code block at the end of the print, which holds the filament end G-code: from the last
// role tag before the end G-code (@p end_gcode_line) to it. The filament end G-code at tool changes
// and the configuration dump at the end of the file are outside of it.
std::string end_of_print_block(const std::string& gcode, const std::string& end_gcode_line)
{
    const size_t end{gcode.find("\n" + end_gcode_line + "\n")};
    REQUIRE(end != std::string::npos);
    const size_t start{gcode.rfind("\n;TYPE:Custom\n", end)};
    REQUIRE(start != std::string::npos);
    return gcode.substr(start, end - start + 1);
}
} // namespace

TEST_CASE("The filament end G-code is emitted for the used extruders only", "[Multi]")
{
    const std::string end_gcode{"; END_GCODE"};
    TestConfig config{2};
    config.filament.at(0).items.opt("end_filament_gcode").set(std::string{"; END_FILAMENT_0"});
    config.filament.at(1).items.opt("end_filament_gcode").set(std::string{"; END_FILAMENT_1"});
    config.printer.items.opt("end_gcode").set(end_gcode);
    config.print.items.opt("wipe_tower").set(false);
    config.print.items.opt("skirts").set(0);

    SECTION("An unused extruder gets no filament end G-code")
    {
        const std::string block{end_of_print_block(
            Slic3r::Test::slice({Slic3r::Test::TestMesh::cube_20x20x20}, config), end_gcode
        )};
        CHECK(count_lines(block, "; END_FILAMENT_0") == 1);
        CHECK(count_lines(block, "; END_FILAMENT_1") == 0);
    }
    SECTION("A support extruder without support gets no filament end G-code")
    {
        // The support is enabled on the second extruder, but a cube needs none: the second extruder
        // never starts.
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        config.print.items.opt("support_material_extruder").set(2);
        config.print.items.opt("support_material_interface_extruder").set(2);
        const std::string block{end_of_print_block(
            Slic3r::Test::slice({Slic3r::Test::TestMesh::cube_20x20x20}, config), end_gcode
        )};
        CHECK(count_lines(block, "; END_FILAMENT_0") == 1);
        CHECK(count_lines(block, "; END_FILAMENT_1") == 0);
    }
    SECTION("Every used extruder gets its filament end G-code once")
    {
        print_with_both_tools(config);
        const std::string block{end_of_print_block(
            Slic3r::Test::slice({Slic3r::Test::TestMesh::cube_20x20x20}, config), end_gcode
        )};
        CHECK(count_lines(block, "; END_FILAMENT_0") == 1);
        CHECK(count_lines(block, "; END_FILAMENT_1") == 1);
    }
}

namespace {

// A 20 mm cube printed by the first extruder beside a 30 mm cube printed by the second one: the
// layers up to 20 mm print with both extruders, the layers above with the second one only.
// @p support_object: the object (0 or 1) that enables the support in its object settings, -1 none.
std::string slice_cubes_of_two_heights_with_different_extruders(
    const TestConfig& config,
    const int support_object = -1
)
{
    Domain::Model model;

    for (int object_index = 0; object_index < 2; ++object_index) {
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        Domain::ModelVolume* volume = add_volume(
            object,
            Test::mesh(
                Test::TestMesh::cube_20x20x20,
                Vec3d::Zero(),
                Vec3d{1., 1., object_index == 0 ? 1. : 1.5}
            )
        );
        translate(*volume, object_index * 40., 0., 0.);
        VolumeSettings volume_settings;
        volume_settings.overrides.set("extruder", object_index + 1);
        volume->volume_settings = volume_settings;
        if (object_index == support_object) {
            object->object_settings.overrides
                .set("support_material", Domain::SupportMode::Everywhere);
        }
        object->add_instance();
        ensure_on_bed(*object);
    }

    return slice_model(model, config);
}

struct SkirtTools
{
    // Per layer (0 = the first layer): the tools that extrude the skirt and the tools that extrude
    // anything.
    std::vector<std::set<int>> skirt;
    std::vector<std::set<int>> printing;
    // The number of tool changes after the initial tool selection.
    int tool_changes{0};
};

SkirtTools collect_skirt_tools(const std::string& gcode)
{
    SkirtTools result;
    int tool{-1};
    bool is_skirt{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            const std::string_view comment{line.comment()};
            if (comment.starts_with("LAYER_CHANGE")) {
                result.skirt.emplace_back();
                result.printing.emplace_back();
            } else if (comment.starts_with("TYPE:")) {
                is_skirt = comment.starts_with("TYPE:Skirt/Brim");
            }
            if (boost::starts_with(line.cmd(), "T")) {
                const int new_tool{atoi(line.cmd().data() + 1)};
                if (tool != -1 && new_tool != tool) {
                    ++result.tool_changes;
                }
                tool = new_tool;
            } else if (
                // An extrusion that moves, not the deretraction after a tool change.
                !result.printing.empty() && line.dist_E(self) > 0 &&
                ((line.cmd_is("G1") && line.dist_XY(self) > 0) || line.cmd_is("G2") || line.cmd_is("G3"))
            ) {
                result.printing.back().insert(tool);
                if (is_skirt) {
                    result.skirt.back().insert(tool);
                }
            }
        }
    );
    return result;
}

} // namespace

TEST_CASE(
    "With support, the skirt above the first layer uses the support material/raft/skirt extruder",
    "[Multi]"
)
{
    TestConfig config{2};
    config.print.items.opt("wipe_tower").set(false);
    config.print.items.opt("skirts").set(2);
    config.print.items.opt("skirt_height").set(1000);

    const std::set<int> both_tools{0, 1};

    // The skirt is split between the extruders of every layer, as without the skirt extruder rule.
    const auto check_split = [](const SkirtTools& tools)
    {
        REQUIRE(tools.skirt.size() > 2);
        for (size_t layer = 0; layer < tools.skirt.size(); ++layer) {
            INFO("layer " << layer);
            CHECK(tools.skirt[layer] == tools.printing[layer]);
        }
    };

    SECTION("The skirt extruder takes the whole skirt on the layers it prints")
    {
        // The cubes need no support, the support is only enabled.
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        const int skirt_tool{GENERATE(0, 1)};
        config.print.items.opt("support_material_extruder").set(skirt_tool + 1);

        const SkirtTools tools{
            collect_skirt_tools(slice_cubes_of_two_heights_with_different_extruders(config))
        };
        REQUIRE(tools.skirt.size() > 2);

        // The first layer primes all its extruders over the skirt loops.
        CHECK(tools.printing.front() == both_tools);
        CHECK(tools.skirt.front() == both_tools);

        bool layer_with_both_tools{false};
        bool layer_without_first_tool{false};
        for (size_t layer = 1; layer < tools.skirt.size(); ++layer) {
            INFO("layer " << layer);
            REQUIRE(!tools.skirt[layer].empty());
            if (tools.printing[layer].count(skirt_tool) > 0) {
                CHECK(tools.skirt[layer] == std::set<int>{skirt_tool});
            } else {
                // The skirt extruder does not print on this layer: the skirt does not add a tool change.
                CHECK(tools.skirt[layer] == tools.printing[layer]);
            }
            layer_with_both_tools |= tools.printing[layer] == both_tools;
            layer_without_first_tool |= tools.printing[layer] == std::set<int>{1};
        }
        // Both kinds of layers were checked.
        CHECK(layer_with_both_tools);
        CHECK(layer_without_first_tool);

        // The skirt adds no tool change.
        config.print.items.opt("skirts").set(0);
        CHECK(
            tools.tool_changes
            == collect_skirt_tools(slice_cubes_of_two_heights_with_different_extruders(config))
                   .tool_changes
        );
    }
    SECTION("Without support or without a skirt extruder the skirt stays split")
    {
        const int variant{GENERATE(0, 1, 2, 3)};
        INFO("variant " << variant);
        if (variant == 0) {
            // No support, the default skirt extruder 1.
            config.print.items.opt("support_material").set(Domain::SupportMode::None);
        } else if (variant == 1) {
            // A raft alone, printed by the skirt extruder: only generated support counts.
            config.print.items.opt("support_material").set(Domain::SupportMode::None);
            config.print.items.opt("raft_layers").set(3);
            config.print.items.opt("support_material_extruder").set(2);
        } else if (variant == 2) {
            // Support from enforcers only, but the objects have no enforcer: no support is generated.
            config.print.items.opt("support_material").set(Domain::SupportMode::EnforcersOnly);
            config.print.items.opt("support_material_extruder").set(2);
        } else {
            // Support with the current extruder.
            config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
            config.print.items.opt("support_material_extruder").set(0);
        }
        check_split(
            collect_skirt_tools(slice_cubes_of_two_heights_with_different_extruders(config))
        );
    }
    SECTION("The first object decides when the objects differ")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::None);
        config.print.items.opt("support_material_extruder").set(2);
        SECTION("Support on the first object")
        {
            // The second extruder prints on every layer, so it takes the skirt above the first layer.
            const SkirtTools tools{
                collect_skirt_tools(slice_cubes_of_two_heights_with_different_extruders(config, 0))
            };
            REQUIRE(tools.skirt.size() > 2);
            CHECK(tools.skirt.front() == both_tools);
            for (size_t layer = 1; layer < tools.skirt.size(); ++layer) {
                INFO("layer " << layer);
                CHECK(tools.skirt[layer] == std::set<int>{1});
            }
        }
        SECTION("Support on the second object only")
        {
            check_split(
                collect_skirt_tools(slice_cubes_of_two_heights_with_different_extruders(config, 1))
            );
        }
    }
}

namespace {
// The purging volume of the printer and the purge multiplier of the filament in tool @p j give
// the default volume to purge when changing to tool @p j.
constexpr double wipe_matrix_test_purging{70.};
double wipe_matrix_test_multiplier(size_t j) { return 100. + 10. * j; }
double wipe_matrix_test_default(size_t j)
{
    return wipe_matrix_test_purging * wipe_matrix_test_multiplier(j) / 100.;
}
double wipe_matrix_test_minimal_purge(size_t j) { return 5. + j; }

// A matrix of @p size tools with a distinct value for each pair: 0 on the diagonal, 100 + 10 i + j
// elsewhere. @p extra values follow, which are not a part of any square.
std::vector<double> wipe_matrix_test_matrix(size_t size, size_t extra = 0)
{
    std::vector<double> matrix;
    for (size_t i = 0; i < size; ++i)
        for (size_t j = 0; j < size; ++j)
            matrix.push_back(i == j ? 0. : 100. + 10. * i + j);
    matrix.insert(matrix.end(), extra, 1000.);
    return matrix;
}

TestConfig wipe_matrix_test_config(
    const size_t tools, const std::vector<double>& matrix, const bool semm, const bool custom_matrix
)
{
    TestConfig config{int(tools)};
    config.printer.items.opt("single_extruder_multi_material").set(semm);
    config.printer.items.opt("multimaterial_purging").set(wipe_matrix_test_purging);
    for (size_t j = 0; j < tools; ++j) {
        config.filament.at(j).items.opt("filament_purge_multiplier").set(Percentage{wipe_matrix_test_multiplier(j)});
        config.filament.at(j).items.opt("filament_minimal_purge_on_wipe_tower").set(wipe_matrix_test_minimal_purge(j));
    }
    config.project.items.opt("wiping_volumes_matrix").set(matrix);
    config.project.items.opt("wiping_volumes_use_custom_matrix").set(custom_matrix);
    return config;
}

// The volumes expected for @p tools tools from a matrix of @p matrix_size tools: the matrix values
// inside of it for SEMM with a custom matrix, the defaults of the desktop app outside of it (and for
// SEMM without a custom matrix), nothing without SEMM; at least the minimal purge.
std::vector<std::vector<float>> wipe_matrix_test_expected(
    const size_t tools, const size_t matrix_size, const bool semm, const bool custom_matrix
)
{
    const std::vector<double> matrix{wipe_matrix_test_matrix(matrix_size)};
    std::vector<std::vector<float>> expected(tools, std::vector<float>(tools));
    for (size_t i = 0; i < tools; ++i) {
        for (size_t j = 0; j < tools; ++j) {
            double volume{0.};
            if (semm) {
                if (custom_matrix && i < matrix_size && j < matrix_size)
                    volume = matrix[i * matrix_size + j];
                else if (i != j)
                    volume = wipe_matrix_test_default(j);
            }
            expected[i][j] = float(std::max(volume, wipe_matrix_test_minimal_purge(j)));
        }
    }
    return expected;
}

void check_wipe_volumes(
    const std::vector<std::vector<float>>& volumes, const std::vector<std::vector<float>>& expected
)
{
    REQUIRE(volumes.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        REQUIRE(volumes[i].size() == expected[i].size());
        for (size_t j = 0; j < expected[i].size(); ++j) {
            INFO("from tool " << i << " to tool " << j);
            CHECK(volumes[i][j] == Approx(expected[i][j]));
        }
    }
}
} // namespace

// The command line does not resize the matrix to the tool count as the desktop app does: an 8 tool
// printer gets the 5 tool matrix of the defaults. Before, its rows were read with the stride of the
// tool count, past the end of the matrix (which AddressSanitizer reports as a heap buffer overflow).
TEST_CASE("The wipe volumes are read only within the size of the wiping volumes matrix", "[Multi][WipeTower]")
{
    const size_t tools{8};
    SECTION("A smaller matrix")
    {
        const auto [semm, custom_matrix] = GENERATE(
            std::make_pair(true, true), std::make_pair(true, false), std::make_pair(false, true),
            std::make_pair(false, false)
        );
        INFO("SEMM " << semm << ", custom matrix " << custom_matrix);
        const TestConfig config{wipe_matrix_test_config(tools, wipe_matrix_test_matrix(5), semm, custom_matrix)};
        check_wipe_volumes(
            WipeTower::extract_wipe_volumes(config.get_view()),
            wipe_matrix_test_expected(tools, 5, semm, custom_matrix)
        );
    }
    SECTION("A larger matrix")
    {
        const TestConfig config{wipe_matrix_test_config(tools, wipe_matrix_test_matrix(9), true, true)};
        check_wipe_volumes(
            WipeTower::extract_wipe_volumes(config.get_view()),
            wipe_matrix_test_expected(tools, 9, true, true)
        );
    }
    SECTION("A matrix which is not a square counts as its largest square")
    {
        const TestConfig config{wipe_matrix_test_config(tools, wipe_matrix_test_matrix(5, 3), true, true)};
        check_wipe_volumes(
            WipeTower::extract_wipe_volumes(config.get_view()),
            wipe_matrix_test_expected(tools, 5, true, true)
        );
    }
    SECTION("A matrix of the tool count is used as it is")
    {
        const TestConfig config{wipe_matrix_test_config(tools, wipe_matrix_test_matrix(tools), true, true)};
        check_wipe_volumes(
            WipeTower::extract_wipe_volumes(config.get_view()),
            wipe_matrix_test_expected(tools, tools, true, true)
        );
    }
}

namespace {

// A 40 x 40 mm box of the given height with a 16 x 16 mm part at its center, from part_bottom to the top of
// the box. The part is a later model volume, so it replaces the box where they overlap.
void process_box_with_part(
    Print& print,
    Domain::Model& model,
    const TestConfig& config,
    const double box_height,
    const VolumeSettings& part_settings,
    const double part_bottom,
    const double part_top
)
{
    Domain::ModelObject* object = model.add_object();
    object->name                = "object.stl";
    add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(40., 40., box_height));
    Domain::ModelVolume* part = add_volume(
        object,
        Biz::Algorithms::TriangleMesh::make_cube(16., 16., part_top - part_bottom)
    );
    translate(*part, 12., 12., part_bottom);
    part->volume_settings = part_settings;
    object->add_instance();
    ensure_on_bed(*object);
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    print.process();
}

TestConfig walls_between_regions_config()
{
    TestConfig config{2};
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("top_solid_layers").set(3);
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("fill_density").set(Percentage{20});
    config.print.items.opt("fill_pattern").set(Domain::InfillPattern::ipRectilinear);
    return config;
}

// The index of the layer region of the part: the region that has no slices on the first layer.
size_t part_region_id(const PrintObject& object)
{
    const Layer& first_layer = *object.layers().front();
    for (size_t region_id = 0; region_id < first_layer.regions().size(); ++region_id)
        if (first_layer.regions()[region_id]->slices().empty())
            return region_id;
    return first_layer.regions().size();
}

// The index of the first layer where the region has slices.
size_t first_layer_of_region(const PrintObject& object, const size_t region_id)
{
    for (size_t layer_idx = 0; layer_idx < object.layers().size(); ++layer_idx)
        if (!object.layers()[layer_idx]->regions()[region_id]->slices().empty())
            return layer_idx;
    return object.layers().size();
}

// The area of the given polygons covered by the fill surfaces of the given types of all regions of a layer.
double covered_area(
    const Layer& layer,
    const Polygons& polygons,
    const std::initializer_list<SurfaceType> types
)
{
    Polygons surfaces;
    for (const LayerRegion* layerm : layer.regions())
        append(surfaces, to_polygons(layerm->fill_surfaces().filter_by_types(types)));
    return Biz::Algorithms::Polygon::area(intersection(polygons, union_(surfaces)));
}

// The footprint of the part on the layer where it starts: a 16 mm square.
Polygons part_footprint(const PrintObject& object, const size_t region_id, const size_t layer_idx)
{
    return union_(to_polygons(object.layers()[layer_idx]->regions()[region_id]->slices().surfaces));
}

// Wall sets of one slice made by different layer regions: the boundaries between them are walls.
size_t slices_with_walls_between_regions(const PrintObject& object)
{
    size_t count = 0;
    for (const Layer* layer : object.layers())
        for (const LayerSlice& lslice : layer->lslices_ex)
            for (const LayerIsland& island : lslice.islands)
                if (island.perimeters.region() != lslice.islands.front().perimeters.region()) {
                    ++count;
                    break;
                }
    return count;
}

} // namespace

TEST_CASE(
    "Walls of a part starting inside another region get a bridge and a solid layer under them",
    "[Multi][Shells][PrintObject]"
)
{
    // The part has its own perimeter extruder, so both regions get walls along their boundary. The part starts
    // inside the box, over its sparse infill. Nothing there is a top or a bottom surface, so without an
    // interface the walls on both sides of the boundary are printed over the gaps of the sparse infill.
    const TestConfig config = walls_between_regions_config();
    VolumeSettings part_settings;
    part_settings.overrides.set("extruder", 2);
    Domain::Model model;
    Print print;
    process_box_with_part(print, model, config, 6., part_settings, 3., 6.);

    const PrintObject& object = *print.objects().front();
    const size_t part_id      = part_region_id(object);
    REQUIRE(part_id < object.layers().front()->regions().size());
    const size_t start = first_layer_of_region(object, part_id);
    REQUIRE(start >= 4);
    REQUIRE(start < object.layers().size());
    REQUIRE(slices_with_walls_between_regions(object) > 0);

    const Polygons footprint = part_footprint(object, part_id, start);
    // The walls of both regions lie within 1 mm of the boundary (2 perimeters of 0.45 mm).
    const Polygons under_walls =
        diff(expand(footprint, scaled<float>(1.)), shrink(footprint, scaled<float>(1.)));
    const Polygons part_core = shrink(footprint, scaled<float>(3.));
    const Polygons box_far   = diff(
        shrink(union_(object.layers()[start - 1]->lslices), scaled<float>(3.)),
        expand(footprint, scaled<float>(6.))
    );
    const double under_walls_area = Biz::Algorithms::Polygon::area(under_walls);
    REQUIRE(under_walls_area > 0.);
    REQUIRE(Biz::Algorithms::Polygon::area(part_core) > 0.);
    REQUIRE(Biz::Algorithms::Polygon::area(box_far) > 0.);

    const Layer& solid_layer  = *object.layers()[start - 1];
    const Layer& bridge_layer = *object.layers()[start - 2];
    const Layer& below        = *object.layers()[start - 3];
    CHECK(covered_area(solid_layer, under_walls, {stInternalSolid}) > 0.9 * under_walls_area);
    CHECK(covered_area(bridge_layer, under_walls, {stInternalBridge}) > 0.75 * under_walls_area);
    CHECK(
        covered_area(below, under_walls, {stInternalSolid, stInternalBridge})
        < 0.05 * under_walls_area
    );
    // Only under the walls: not under the middle of the part and not away from it.
    CHECK(covered_area(solid_layer, part_core, {stInternalSolid, stInternalBridge}) == 0.);
    CHECK(covered_area(solid_layer, box_far, {stInternalSolid, stInternalBridge}) == 0.);
    CHECK(covered_area(bridge_layer, box_far, {stInternalSolid, stInternalBridge}) == 0.);
}

TEST_CASE(
    "A part with the perimeter extruder of the box gets no interface",
    "[Multi][Shells][PrintObject]"
)
{
    // The part only has another infill extruder. The regions share their perimeters, so there are no walls
    // along their boundary and nothing changes under it.
    const TestConfig config = walls_between_regions_config();
    VolumeSettings part_settings;
    part_settings.overrides.set("infill_extruder", 2);
    Domain::Model model;
    Print print;
    process_box_with_part(print, model, config, 6., part_settings, 3., 6.);

    const PrintObject& object = *print.objects().front();
    const size_t part_id      = part_region_id(object);
    REQUIRE(part_id < object.layers().front()->regions().size());
    const size_t start = first_layer_of_region(object, part_id);
    REQUIRE(start >= 4);
    REQUIRE(start < object.layers().size());
    CHECK(slices_with_walls_between_regions(object) == 0);

    const Polygons footprint = part_footprint(object, part_id, start);
    const Polygons under_walls =
        diff(expand(footprint, scaled<float>(1.)), shrink(footprint, scaled<float>(1.)));
    for (const size_t layer_idx : {start - 1, start - 2})
        CHECK(
            covered_area(
                *object.layers()[layer_idx],
                under_walls,
                {stInternalSolid, stInternalBridge}
            )
            == 0.
        );
}

TEST_CASE("A part resting on the top of the box gets no interface", "[Multi][Shells][PrintObject]")
{
    // The box ends where the part starts: the layer of the part has a single set of walls, the box has its own
    // top surface. Its surfaces are the same whether the part has its own perimeter extruder or not.
    const TestConfig config = walls_between_regions_config();
    auto box_surfaces       = [&config](const VolumeSettings& part_settings)
    {
        Domain::Model model;
        Print print;
        process_box_with_part(print, model, config, 3., part_settings, 3., 6.);
        const PrintObject& object = *print.objects().front();
        CHECK(slices_with_walls_between_regions(object) == 0);
        const size_t box_id = part_region_id(object) == 0 ? 1 : 0;
        // Area of each surface type of the box on each layer, in mm^2 rounded to 0.01 mm^2.
        std::vector<std::array<long long, stCount>> areas;
        for (const Layer* layer : object.layers()) {
            std::array<long long, stCount> layer_areas{};
            for (const Surface& surface : layer->regions()[box_id]->fill_surfaces())
                layer_areas[surface.surface_type] +=
                    std::llround(100. * surface.area() * SCALING_FACTOR * SCALING_FACTOR);
            areas.push_back(layer_areas);
        }
        return areas;
    };
    VolumeSettings own_extruder;
    own_extruder.overrides.set("extruder", 2);
    VolumeSettings same_extruder;
    same_extruder.overrides.set("infill_extruder", 2);
    CHECK(box_surfaces(own_extruder) == box_surfaces(same_extruder));
}

TEST_CASE("A single material object gets no interface", "[Multi][Shells][PrintObject]")
{
    // The interface is only added where one slice of a layer has walls of several layer regions, and only
    // where they have different perimeter extruders.
    SECTION("Without modifiers there are no walls between regions")
    {
        Print print;
        Test::init_and_process_print(
            {Test::TestMesh::cube_with_hole, Test::TestMesh::overhang},
            print,
            walls_between_regions_config()
        );
        for (const PrintObject* object : print.objects())
            CHECK(slices_with_walls_between_regions(*object) == 0);
    }
    SECTION("A part with another perimeter count has walls but nothing under them")
    {
        // The geometry of the reproducer, but the part has the extruder of the box: nothing is added under its
        // walls.
        const TestConfig config = walls_between_regions_config();
        VolumeSettings part_settings;
        part_settings.overrides.set("perimeters", 3);
        Domain::Model model;
        Print print;
        process_box_with_part(print, model, config, 6., part_settings, 3., 6.);

        const PrintObject& object = *print.objects().front();
        const size_t part_id      = part_region_id(object);
        REQUIRE(part_id < object.layers().front()->regions().size());
        const size_t start = first_layer_of_region(object, part_id);
        REQUIRE(start >= 4);
        REQUIRE(start < object.layers().size());
        CHECK(slices_with_walls_between_regions(object) > 0);

        const Polygons footprint = part_footprint(object, part_id, start);
        const Polygons under_walls =
            diff(expand(footprint, scaled<float>(1.)), shrink(footprint, scaled<float>(1.)));
        for (const size_t layer_idx : {start - 1, start - 2})
            CHECK(
                covered_area(
                    *object.layers()[layer_idx],
                    under_walls,
                    {stInternalSolid, stInternalBridge}
                )
                == 0.
            );
    }
}

TEST_CASE(
    "A part with its own perimeter extruder from the bed to the top gets no interface",
    "[Multi][Shells][PrintObject]"
)
{
    // The walls between the regions start on the first layer, never over sparse infill: between the bottom and
    // the top shells nothing along the boundary is solid.
    const TestConfig config = walls_between_regions_config();
    VolumeSettings part_settings;
    part_settings.overrides.set("extruder", 2);
    Domain::Model model;
    Print print;
    process_box_with_part(print, model, config, 6., part_settings, 0., 6.);

    const PrintObject& object = *print.objects().front();
    REQUIRE(object.layers().front()->regions().size() == 2);
    const size_t middle = object.layers().size() / 2;
    // The part is the region with the smaller slices.
    const auto region_area = [&object, middle](const size_t region_id)
    {
        return Biz::Algorithms::Polygon::area(
            to_polygons(object.layers()[middle]->regions()[region_id]->slices().surfaces)
        );
    };
    const size_t part_id = region_area(0) < region_area(1) ? 0 : 1;
    REQUIRE(first_layer_of_region(object, part_id) == 0);
    REQUIRE(slices_with_walls_between_regions(object) == object.layers().size());

    const Polygons footprint = part_footprint(object, part_id, middle);
    const Polygons boundary =
        diff(expand(footprint, scaled<float>(2.)), shrink(footprint, scaled<float>(2.)));
    REQUIRE(Biz::Algorithms::Polygon::area(boundary) > 0.);
    // The layers between the bottom shells and the layers under the top shells (the lowest of those is the
    // bridge of the top surface).
    const size_t first = size_t(config.print.items.opt("bottom_solid_layers").get<int>());
    const size_t last =
        object.layers().size() - size_t(config.print.items.opt("top_solid_layers").get<int>()) - 1;
    REQUIRE(first + 10 < last);
    for (size_t layer_idx = first; layer_idx < last; ++layer_idx) {
        INFO("layer " << layer_idx);
        CHECK(
            covered_area(*object.layers()[layer_idx], boundary, {stInternalSolid, stInternalBridge})
            == 0.
        );
    }
}

TEST_CASE(
    "With interface shells the walls between regions get no extra interface",
    "[Multi][Shells][PrintObject]"
)
{
    // Interface shells already give the part its own bottom and the box its own top, so the walls between them
    // are supported and nothing more is added: the box around the part stays sparse under them.
    TestConfig config = walls_between_regions_config();
    config.print.items.opt("interface_shells").set(true);
    VolumeSettings part_settings;
    part_settings.overrides.set("extruder", 2);
    Domain::Model model;
    Print print;
    process_box_with_part(print, model, config, 6., part_settings, 3., 6.);

    const PrintObject& object = *print.objects().front();
    const size_t part_id      = part_region_id(object);
    REQUIRE(part_id < object.layers().front()->regions().size());
    const size_t start = first_layer_of_region(object, part_id);
    REQUIRE(start >= 4);
    REQUIRE(start < object.layers().size());
    REQUIRE(slices_with_walls_between_regions(object) > 0);

    // The box under the outer walls, just outside the part. Without interface shells the interface makes it
    // solid on the layer under the part and bridge on the layer below.
    const Polygons footprint  = part_footprint(object, part_id, start);
    const Polygons outer_ring = diff(expand(footprint, scaled<float>(1.)), footprint);
    const double ring_area    = Biz::Algorithms::Polygon::area(outer_ring);
    REQUIRE(ring_area > 0.);
    CHECK(
        covered_area(*object.layers()[start - 1], outer_ring, {stInternalSolid, stInternalBridge})
        < 0.25 * ring_area
    );
    CHECK(
        covered_area(*object.layers()[start - 2], outer_ring, {stInternalBridge}) < 0.25 * ring_area
    );
}

TEST_CASE(
    "A modifier with another perimeter count gets no interface",
    "[Multi][Shells][PrintObject]"
)
{
    // The modifier starts inside the box and only changes the perimeter count. Its region gets its own walls
    // along the boundary, but they have the perimeter extruder of the box, so nothing is added under them:
    // the box has the surfaces it has with a modifier that does not split the walls. Only the two layers under
    // the modifier are compared, where the interface would be. Not the layers of the modifier (its third
    // perimeter takes area from its infill), nor those near the bottom and the top of the box (the vertical
    // shells depend on the perimeter count of every region).
    const TestConfig config = walls_between_regions_config();
    // Area of each surface type of all regions on a layer, in mm^2 rounded to 0.01 mm^2.
    using Areas = std::array<long long, stCount>;
    auto surfaces =
        [&config](const VolumeSettings& modifier_settings, const size_t walls_between_regions)
    {
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(40., 40., 6.));
        Domain::ModelVolume* modifier = add_volume(
            object,
            Biz::Algorithms::TriangleMesh::make_cube(16., 16., 3.),
            Domain::ModelVolumeType::PARAMETER_MODIFIER
        );
        translate(*modifier, 12., 12., 3.);
        modifier->volume_settings = modifier_settings;
        object->add_instance();
        ensure_on_bed(*object);
        Print print;
        Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
        print.process();
        const PrintObject& object_out = *print.objects().front();
        CHECK((slices_with_walls_between_regions(object_out) > 0) == (walls_between_regions > 0));
        const size_t modifier_id = part_region_id(object_out);
        REQUIRE(modifier_id < object_out.layers().front()->regions().size());
        const size_t start = first_layer_of_region(object_out, modifier_id);
        REQUIRE(start >= 4);
        REQUIRE(start < object_out.layers().size());
        std::vector<Areas> areas;
        for (const size_t layer_idx : {start - 2, start - 1}) {
            Areas layer_areas{};
            for (const LayerRegion* layerm : object_out.layers()[layer_idx]->regions())
                for (const Surface& surface : layerm->fill_surfaces())
                    layer_areas[surface.surface_type] +=
                        std::llround(100. * surface.area() * SCALING_FACTOR * SCALING_FACTOR);
            areas.push_back(layer_areas);
        }
        return std::make_pair(start, areas);
    };
    VolumeSettings more_perimeters;
    more_perimeters.overrides.set("perimeters", 3);
    VolumeSettings same_walls;
    same_walls.overrides.set("infill_extruder", 2);
    const auto with_walls    = surfaces(more_perimeters, 1);
    const auto without_walls = surfaces(same_walls, 0);
    CHECK(with_walls.first == without_walls.first);
    CHECK(with_walls.second == without_walls.second);
}

namespace {

// An inverted L: a 10 x 10 x 20 mm column under a 30 x 10 x 4 mm arm, which needs support from the bed.
Domain::TriangleMesh inverted_l()
{
    using Biz::Algorithms::TriangleMesh::make_cube;
    Domain::TriangleMesh mesh{make_cube(10., 10., 20.)};
    Domain::TriangleMesh arm{make_cube(30., 10., 4.)};
    arm.translate(Vec3f{0.f, 0.f, 18.f});
    mesh.merge(arm);
    return mesh;
}

// Two 20 mm cubes, the first one printed by @p first_extruder, the second one by @p second_extruder.
std::string
slice_two_cubes(const TestConfig& config, const int first_extruder, const int second_extruder)
{
    Domain::Model model;
    for (int object_index = 0; object_index < 2; ++object_index) {
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        Domain::ModelVolume* volume = add_volume(object, Test::mesh(Test::TestMesh::cube_20x20x20));
        translate(*volume, object_index * 40., 0., 0.);
        VolumeSettings volume_settings;
        volume_settings.overrides
            .set("extruder", object_index == 0 ? first_extruder : second_extruder);
        volume->volume_settings = volume_settings;
        object->add_instance();
        ensure_on_bed(*object);
    }
    return slice_model(model, config);
}

struct FirstLayerTools
{
    // The tools that extrude the skirt or brim and the tools that extrude anything on the first layer.
    std::set<int> brim;
    std::set<int> printing;
    // The tools of the first layer in the order they start to extrude, the wipe tower excluded.
    std::vector<int> order;
    // Whether the first extrusion of the first layer, the wipe tower excluded, is the skirt or brim.
    bool brim_first{false};
    // The number of tool changes after the initial tool selection, on the first layer.
    int tool_changes{0};
};

FirstLayerTools collect_first_layer_tools(const std::string& gcode)
{
    FirstLayerTools result;
    int layer{-1};
    int tool{-1};
    bool is_brim{false};
    bool is_wipe_tower{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            const std::string_view comment{line.comment()};
            if (comment.starts_with("LAYER_CHANGE")) {
                ++layer;
            } else if (comment.starts_with("TYPE:")) {
                is_brim       = comment.starts_with("TYPE:Skirt/Brim");
                is_wipe_tower = comment.starts_with("TYPE:Wipe tower");
            }
            if (layer > 0) {
                return;
            }
            if (boost::starts_with(line.cmd(), "T")) {
                const int new_tool{atoi(line.cmd().data() + 1)};
                if (layer == 0 && tool != -1 && new_tool != tool) {
                    ++result.tool_changes;
                }
                tool = new_tool;
            } else if (
                // An extrusion that moves, not the deretraction after a tool change.
                layer == 0 && line.dist_E(self) > 0 &&
                ((line.cmd_is("G1") && line.dist_XY(self) > 0) || line.cmd_is("G2") || line.cmd_is("G3"))
            ) {
                result.printing.insert(tool);
                if (is_brim) {
                    result.brim.insert(tool);
                }
                if (!is_wipe_tower) {
                    if (result.order.empty()) {
                        result.brim_first = is_brim;
                    }
                    if (std::ranges::find(result.order, tool) == result.order.end()) {
                        result.order.push_back(tool);
                    }
                }
            }
        }
    );
    return result;
}

} // namespace

TEST_CASE("The brim is printed by the perimeter extruder of the first object", "[Multi][SkirtBrim]")
{
    TestConfig config{2};
    config.print.items.opt("wipe_tower").set(false);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("brim_type").set(Domain::BrimType::OuterOnly);
    config.print.items.opt("brim_width").set(5.0);

    const std::set<int> both_tools{0, 1};

    // The same print without the brim, for the tool changes of the first layer.
    const auto without_brim = [](TestConfig no_brim_config, const auto& slice)
    {
        no_brim_config.print.items.opt("brim_width").set(0.0);
        return collect_first_layer_tools(slice(no_brim_config));
    };

    SECTION("Support printed by the other extruder touches the bed")
    {
        const int model_tool{GENERATE(0, 1)};
        INFO("model tool " << model_tool);
        const int support_tool{1 - model_tool};
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        config.print.items.opt("support_material_extruder").set(support_tool + 1);
        config.print.items.opt("support_material_interface_extruder").set(support_tool + 1);
        config.print.items.opt("perimeter_extruder").set(model_tool + 1);
        config.print.items.opt("infill_extruder").set(model_tool + 1);
        config.print.items.opt("solid_infill_extruder").set(model_tool + 1);
        const auto slice = [](const TestConfig& slice_config)
        { return Slic3r::Test::slice({inverted_l()}, slice_config); };

        const FirstLayerTools tools{collect_first_layer_tools(slice(config))};
        REQUIRE(tools.printing == both_tools);
        CHECK(tools.brim == std::set<int>{model_tool});
        // The first layer starts with the brim.
        CHECK(tools.order == std::vector<int>{model_tool, support_tool});
        CHECK(tools.brim_first);
        // Only the order changes: no tool change is added on the first layer.
        const FirstLayerTools no_brim{without_brim(config, slice)};
        CHECK(no_brim.printing == both_tools);
        CHECK(tools.tool_changes == no_brim.tool_changes);
    }
    SECTION("Support printed by the current extruder")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        config.print.items.opt("support_material_extruder").set(0);
        config.print.items.opt("support_material_interface_extruder").set(0);
        config.print.items.opt("perimeter_extruder").set(2);
        config.print.items.opt("infill_extruder").set(2);
        config.print.items.opt("solid_infill_extruder").set(2);

        const FirstLayerTools tools{
            collect_first_layer_tools(Slic3r::Test::slice({inverted_l()}, config))
        };
        CHECK(tools.printing == std::set<int>{1});
        CHECK(tools.brim == std::set<int>{1});
        CHECK(tools.tool_changes == 0);
    }
    SECTION("An object with a raft has no brim: the brim setting does not reorder the first layer")
    {
        // The first object has a raft printed by tool 0 and its perimeters on tool 1. The second object,
        // on tool 1 without a brim of its own, puts tool 1 on the first layer next to the raft. No object
        // has a brim, so the first layer keeps the ascending order, although the perimeter extruder of
        // the first object prints there.
        Domain::Model model;
        for (int object_index = 0; object_index < 2; ++object_index) {
            Domain::ModelObject* object = model.add_object();
            object->name                = "object.stl";
            Domain::ModelVolume* volume =
                add_volume(object, Test::mesh(Test::TestMesh::cube_20x20x20));
            translate(*volume, object_index * 40., 0., 0.);
            VolumeSettings volume_settings;
            volume_settings.overrides.set("extruder", 2);
            volume->volume_settings = volume_settings;
            if (object_index == 0) {
                object->object_settings.overrides.set("raft_layers", 2);
                object->object_settings.overrides.set("support_material_extruder", 1);
                object->object_settings.overrides.set("support_material_interface_extruder", 1);
            } else {
                object->object_settings.overrides.set("brim_width", 0.0);
            }
            object->add_instance();
            ensure_on_bed(*object);
        }

        const FirstLayerTools tools{collect_first_layer_tools(slice_model(model, config))};
        REQUIRE(tools.printing == both_tools);
        CHECK(tools.brim.empty());
        CHECK(tools.order == std::vector<int>{0, 1});
    }
    SECTION("The perimeter extruder of the first object does not print on the first layer")
    {
        // The first part of the object, which gives the brim extruder, sits on top of the second part,
        // which alone prints the first layer: the brim goes to its extruder, no tool change is added.
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        for (int part = 0; part < 2; ++part) {
            Domain::ModelVolume* volume =
                add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(20., 20., 10.));
            translate(*volume, 0., 0., part == 0 ? 10. : 0.);
            VolumeSettings volume_settings;
            volume_settings.overrides.set("extruder", part == 0 ? 2 : 1);
            volume->volume_settings = volume_settings;
        }
        object->add_instance();
        ensure_on_bed(*object);

        const FirstLayerTools tools{collect_first_layer_tools(slice_model(model, config))};
        CHECK(tools.printing == std::set<int>{0});
        CHECK(tools.brim == std::set<int>{0});
        CHECK(tools.tool_changes == 0);
    }
    SECTION("With objects of different extruders, the first object decides")
    {
        const int first_tool{GENERATE(0, 1)};
        INFO("first object tool " << first_tool);
        const int second_tool{1 - first_tool};
        const auto slice = [first_tool, second_tool](const TestConfig& slice_config)
        { return slice_two_cubes(slice_config, first_tool + 1, second_tool + 1); };

        const FirstLayerTools tools{collect_first_layer_tools(slice(config))};
        REQUIRE(tools.printing == both_tools);
        // One brim around both objects, printed by one extruder.
        CHECK(tools.brim == std::set<int>{first_tool});
        CHECK(tools.order == std::vector<int>{first_tool, second_tool});
        CHECK(tools.brim_first);
        CHECK(tools.tool_changes == without_brim(config, slice).tool_changes);
    }
    SECTION("With a wipe tower, a soluble support extruder still starts the first layer")
    {
        // The wipe tower requires relative extrusions with a reset at each layer.
        config.printer.items.opt("use_relative_e_distances").set(true);
        config.printer.items.opt("layer_gcode").set(std::string{"G92 E0"});
        config.print.items.opt("wipe_tower").set(true);
        config.filament[0].items.opt("filament_soluble").set(true);
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        // A soluble interface: no gap under the object, which requires synchronized support layers with
        // a wipe tower.
        config.print.items.opt("support_material_contact_distance").set(0.0);
        config.print.items.opt("support_material_synchronize_layers").set(true);
        config.print.items.opt("support_material_extruder").set(1);
        config.print.items.opt("support_material_interface_extruder").set(1);
        config.print.items.opt("perimeter_extruder").set(2);
        config.print.items.opt("infill_extruder").set(2);
        config.print.items.opt("solid_infill_extruder").set(2);
        const auto slice = [](const TestConfig& slice_config)
        { return Slic3r::Test::slice({inverted_l()}, slice_config); };

        const FirstLayerTools tools{collect_first_layer_tools(slice(config))};
        REQUIRE(tools.printing == both_tools);
        CHECK(tools.order == std::vector<int>{0, 1});
        CHECK(tools.brim == std::set<int>{1});
        CHECK(tools.tool_changes == without_brim(config, slice).tool_changes);
    }
    SECTION("Without a brim setting the first layer keeps its order")
    {
        const int variant{GENERATE(0, 1)};
        INFO("variant " << variant);
        if (variant == 0) {
            config.print.items.opt("brim_width").set(0.0);
        } else {
            config.print.items.opt("brim_type").set(Domain::BrimType::NoBrim);
        }
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        config.print.items.opt("support_material_extruder").set(1);
        config.print.items.opt("support_material_interface_extruder").set(1);
        config.print.items.opt("perimeter_extruder").set(2);
        config.print.items.opt("infill_extruder").set(2);
        config.print.items.opt("solid_infill_extruder").set(2);

        const FirstLayerTools tools{
            collect_first_layer_tools(Slic3r::Test::slice({inverted_l()}, config))
        };
        CHECK(tools.printing == both_tools);
        CHECK(tools.brim.empty());
        // The ascending order of the extruders, as without the brim rule.
        CHECK(tools.order == std::vector<int>{0, 1});
    }
    SECTION("A sequential print keeps the brim on the first extruder of the first layer")
    {
        // The sequential tool ordering is built per object and starts the first layer with the last
        // tool of the object, and the brim goes to that tool, as before the brim rule (follow-up #941).
        // Perimeters and infill on different tools put both tools on every layer, so which tool is the
        // last one depends on the number of layers. Of the two assignments, at least one starts the
        // first layer with the infill tool, so the brim tool is not the perimeter extruder there.
        config.print.items.opt("complete_objects").set(true);
        bool is_perimeter_tool_not_first{false};
        for (const int perimeter_tool : {0, 1}) {
            INFO("perimeter tool " << perimeter_tool);
            config.print.items.opt("perimeter_extruder").set(perimeter_tool + 1);
            config.print.items.opt("infill_extruder").set(2 - perimeter_tool);
            config.print.items.opt("solid_infill_extruder").set(2 - perimeter_tool);

            const FirstLayerTools tools{
                collect_first_layer_tools(Slic3r::Test::slice({inverted_l()}, config))
            };
            REQUIRE(tools.printing == both_tools);
            REQUIRE(!tools.order.empty());
            CHECK(tools.brim == std::set<int>{tools.order.front()});
            CHECK(tools.brim_first);
            is_perimeter_tool_not_first =
                is_perimeter_tool_not_first || tools.order.front() != perimeter_tool;
        }
        // Otherwise the section could not tell the sequential case from the brim rule.
        REQUIRE(is_perimeter_tool_not_first);
    }
    SECTION("A single extruder printer prints the brim with its extruder")
    {
        TestConfig single{1};
        single.print.items.opt("skirts").set(0);
        single.print.items.opt("brim_type").set(Domain::BrimType::OuterOnly);
        single.print.items.opt("brim_width").set(5.0);
        single.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);

        const FirstLayerTools tools{
            collect_first_layer_tools(Slic3r::Test::slice({inverted_l()}, single))
        };
        // The G-code of a single extruder printer selects no tool, so all extrusions have the same
        // unknown tool.
        CHECK(tools.printing.size() == 1);
        CHECK(tools.brim == tools.printing);
        CHECK(tools.brim_first);
        CHECK(tools.tool_changes == 0);
    }
}

namespace {

// A 50/50 blend of the two physical extruders, as virtual extruder 3 of a printer with two extruders.
TestConfig virtual_extruder_config()
{
    TestConfig config = walls_between_regions_config();
    config.print.items.opt("mmu_segmented_region_max_width").set(3.);
    config.virtual_extruders = {Domain::VirtualExtruder{
        .id         = 3,
        .color      = std::nullopt,
        .components = {{1, 0.5}, {2, 0.5}},
        .gradient   = std::nullopt,
    }};
    return config;
}

// Paints the side facing +X of a box with the extruder.
void paint_right_side(Domain::ModelVolume& volume, const Domain::TriangleSelector::TriangleStateType state)
{
    const indexed_triangle_set& its = volume.mesh().its;
    Biz::Algorithms::TriangleSelector selector{volume.mesh()};
    for (size_t facet = 0; facet < its.indices.size(); ++facet) {
        const Vec3f& a = its.vertices[its.indices[facet][0]];
        const Vec3f& b = its.vertices[its.indices[facet][1]];
        const Vec3f& c = its.vertices[its.indices[facet][2]];
        if ((b - a).cross(c - a).normalized().x() > 0.99f)
            selector.set_facet(int(facet), state);
    }
    volume.mm_segmentation_facets.set_data(selector.serialize());
}

// The layer region whose slices contain the point, or nullptr.
const LayerRegion* region_at(const Layer& layer, const Point& point)
{
    for (const LayerRegion* layerm : layer.regions())
        for (const Surface& surface : layerm->slices())
            if (Biz::Algorithms::ExPolygon::contains(surface.expolygon, point))
                return layerm;
    return nullptr;
}

// The point 1 mm inside the right side of the box and the center of the box on a layer.
std::pair<Point, Point> right_and_center(const Layer& layer)
{
    const BoundingBox bbox = get_extents(layer.lslices);
    const Point center{Biz::Algorithms::BoundingBox::center(bbox)};
    return {Point{bbox.max.x() - scaled(1.), center.y()}, center};
}

// The layers where the area at the right side of the box is a region of its own.
std::vector<size_t> layers_with_own_right_area(const PrintObject& object)
{
    std::vector<size_t> out;
    for (size_t layer_idx = 0; layer_idx < object.layers().size(); ++layer_idx) {
        const auto [right, center] = right_and_center(*object.layers()[layer_idx]);
        if (region_at(*object.layers()[layer_idx], right) != region_at(*object.layers()[layer_idx], center))
            out.push_back(layer_idx);
    }
    return out;
}

// Checks that the area at the right side of the box, 1 mm inside, is a region of its own with walls on the
// layers (all if empty), which prints with the extruder the virtual extruder 3 resolves to on that layer.
// Returns the number of checked layers where it prints with extruder 1, the extruder of the box.
size_t check_virtual_area_on_every_layer(
    const PrintObject& object,
    const TestConfig& config,
    std::vector<size_t> layers = {}
)
{
    if (layers.empty()) {
        layers.resize(object.layers().size());
        std::iota(layers.begin(), layers.end(), size_t(0));
    }
    std::vector<double> print_z;
    for (const Layer* layer : object.layers())
        print_z.push_back(layer->print_z);
    const std::vector<unsigned int> resolved =
        Feature::VirtualExtruder::resolve_all_layers(config.virtual_extruders.front(), print_z);

    size_t layers_of_box_extruder = 0;
    for (const size_t layer_idx : layers) {
        INFO("layer " << layer_idx << " resolves to extruder " << resolved[layer_idx]);
        const Layer& layer = *object.layers()[layer_idx];
        const auto [right, center] = right_and_center(layer);
        const LayerRegion* box  = region_at(layer, center);
        const LayerRegion* area = region_at(layer, right);
        REQUIRE(box != nullptr);
        REQUIRE(area != nullptr);
        CHECK(box->region().config().get<int>("perimeter_extruder") == 1);
        CHECK(area != box);
        CHECK(!area->perimeters().empty());
        CHECK(unsigned(area->region().config().get<int>("perimeter_extruder")) == resolved[layer_idx]);
        if (resolved[layer_idx] == 1)
            ++layers_of_box_extruder;
    }
    return layers_of_box_extruder;
}

} // namespace

TEST_CASE(
    "The area painted with a virtual extruder is a region with walls on every layer",
    "[Multi][VirtualExtruder]"
)
{
    // On the layers where the virtual extruder resolves to the extruder of the box, the painted area stays a region
    // of its own with its walls, so that the walls of the layers printed with the other extruder stand on walls.
    // The layers are those where the area painted with extruder 2 is a region of its own (the segmentation gives the
    // few layers at the bottom and the top of the box the color of the box).
    const TestConfig config = virtual_extruder_config();
    const auto slice = [&config](const Domain::TriangleSelector::TriangleStateType state, const auto& check)
    {
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        Domain::ModelVolume* volume = add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(20., 20., 4.));
        paint_right_side(*volume, state);
        object->add_instance();
        ensure_on_bed(*object);
        Print print;
        Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
        print.process();
        check(*print.objects().front());
    };
    std::vector<size_t> painted_layers;
    size_t layer_count = 0;
    slice(Domain::TriangleSelector::TriangleStateType::Extruder2, [&](const PrintObject& object) {
        painted_layers = layers_with_own_right_area(object);
        layer_count    = object.layers().size();
    });
    REQUIRE(painted_layers.size() >= layer_count / 2);
    slice(Domain::TriangleSelector::TriangleStateType::Extruder3, [&](const PrintObject& object) {
        REQUIRE(object.layers().size() == layer_count);
        const size_t layers_of_box_extruder = check_virtual_area_on_every_layer(object, config, painted_layers);
        CHECK(layers_of_box_extruder > 0);
        CHECK(layers_of_box_extruder < painted_layers.size());
    });
}

TEST_CASE(
    "The modifier of a virtual extruder is a region with walls on every layer",
    "[Multi][VirtualExtruder]"
)
{
    const TestConfig config = virtual_extruder_config();
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name                = "object.stl";
    add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(20., 20., 4.));
    Domain::ModelVolume* modifier = add_volume(
        object,
        Biz::Algorithms::TriangleMesh::make_cube(3., 20., 4.),
        Domain::ModelVolumeType::PARAMETER_MODIFIER
    );
    translate(*modifier, 17., 0., 0.);
    for (const char* key : {"perimeter_extruder", "infill_extruder", "solid_infill_extruder"})
        modifier->volume_settings.overrides.set(key, 3);
    object->add_instance();
    ensure_on_bed(*object);
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    print.process();
    const size_t layers_of_box_extruder = check_virtual_area_on_every_layer(*print.objects().front(), config);
    CHECK(layers_of_box_extruder > 0);
    CHECK(layers_of_box_extruder < print.objects().front()->layers().size());
}

namespace {

using PaintState = Domain::TriangleSelector::TriangleStateType;

// The sides of a box, by their outward normal.
enum class Side { Right, Left, Back, Front };

Vec3f side_normal(const Side side)
{
    switch (side) {
    case Side::Right: return Vec3f::UnitX();
    case Side::Left: return -Vec3f::UnitX();
    case Side::Back: return Vec3f::UnitY();
    case Side::Front: return -Vec3f::UnitY();
    }
    return Vec3f::Zero();
}

// The point 1 mm inside the side of the box, in the middle of the side.
Point point_inside(const Layer& layer, const Side side)
{
    const BoundingBox bbox = get_extents(layer.lslices);
    const Point center{Biz::Algorithms::BoundingBox::center(bbox)};
    switch (side) {
    case Side::Right: return {bbox.max.x() - scaled(1.), center.y()};
    case Side::Left: return {bbox.min.x() + scaled(1.), center.y()};
    case Side::Back: return {center.x(), bbox.max.y() - scaled(1.)};
    case Side::Front: return {center.x(), bbox.min.y() + scaled(1.)};
    }
    return center;
}

// The facets of the sides of the volume painted with the states, serialized.
auto painted_sides(
    const Domain::ModelVolume& volume,
    const std::vector<std::pair<Side, PaintState>>& sides
)
{
    const indexed_triangle_set& its = volume.mesh().its;
    Biz::Algorithms::TriangleSelector selector{volume.mesh()};
    for (size_t facet = 0; facet < its.indices.size(); ++facet) {
        const Vec3f& a      = its.vertices[its.indices[facet][0]];
        const Vec3f& b      = its.vertices[its.indices[facet][1]];
        const Vec3f& c      = its.vertices[its.indices[facet][2]];
        const Vec3f  normal = (b - a).cross(c - a).normalized();
        for (const auto& [side, state] : sides)
            if (normal.dot(side_normal(side)) > 0.99f)
                selector.set_facet(int(facet), state);
    }
    return selector.serialize();
}

struct PaintedBox
{
    // The sides painted with an extruder (physical or virtual) and their painting state.
    std::vector<std::pair<Side, PaintState>> sides;
    // The sides painted with fuzzy skin.
    std::vector<Side> fuzzy_sides{};
};

// Slices a 20 x 20 x 4 mm box of extruder 1 painted on its sides and calls the check with the sliced object.
template<typename Check> void slice_painted_box(const TestConfig& config, const PaintedBox& box, const Check& check)
{
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name                = "object.stl";
    Domain::ModelVolume* volume = add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(20., 20., 4.));
    volume->mm_segmentation_facets.set_data(painted_sides(*volume, box.sides));
    if (!box.fuzzy_sides.empty()) {
        std::vector<std::pair<Side, PaintState>> fuzzy;
        for (const Side side : box.fuzzy_sides)
            fuzzy.emplace_back(side, PaintState::FUZZY_SKIN);
        volume->fuzzy_skin_facets.triangle_splitting_data = painted_sides(*volume, fuzzy);
        REQUIRE(volume->is_fuzzy_skin_painted());
    }
    object->add_instance();
    ensure_on_bed(*object);
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    print.process();
    check(*print.objects().front());
}

// virtual_extruder_config() for a printer with the number of extruders and the virtual extruders.
TestConfig virtual_extruders_config(const int extruder_count, Domain::VirtualExtruders virtual_extruders)
{
    TestConfig config{extruder_count};
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("top_solid_layers").set(3);
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("fill_density").set(Percentage{20});
    config.print.items.opt("fill_pattern").set(Domain::InfillPattern::ipRectilinear);
    config.print.items.opt("mmu_segmented_region_max_width").set(3.);
    config.virtual_extruders = std::move(virtual_extruders);
    return config;
}

Domain::VirtualExtruder virtual_extruder(
    const unsigned int id,
    Domain::VirtualExtruderComponents components
)
{
    return Domain::VirtualExtruder{
        .id         = id,
        .color      = std::nullopt,
        .components = std::move(components),
        .gradient   = std::nullopt,
    };
}

// The extruder the painting state prints with on each layer of the object: the physical extruder itself, or the one
// the virtual extruder of that id resolves to.
std::vector<unsigned int> resolved_extruders(const PrintObject& object, const TestConfig& config, const PaintState state)
{
    std::vector<double> print_z;
    for (const Layer* layer : object.layers())
        print_z.push_back(layer->print_z);
    const unsigned int id = unsigned(state);
    for (const Domain::VirtualExtruder& virtual_extruder : config.virtual_extruders)
        if (virtual_extruder.id == id)
            return Feature::VirtualExtruder::resolve_all_layers(virtual_extruder, print_z);
    return std::vector<unsigned int>(print_z.size(), id);
}

// The layers where the area 1 mm inside each of the sides is a region other than the one in the middle of the box.
std::vector<size_t> layers_with_own_side_areas(const PrintObject& object, const std::vector<Side>& sides)
{
    std::vector<size_t> out;
    for (size_t layer_idx = 0; layer_idx < object.layers().size(); ++layer_idx) {
        const Layer& layer = *object.layers()[layer_idx];
        const LayerRegion* box =
            region_at(layer, Point{Biz::Algorithms::BoundingBox::center(get_extents(layer.lslices))});
        if (std::ranges::all_of(sides, [&](const Side side) { return region_at(layer, point_inside(layer, side)) != box; }))
            out.push_back(layer_idx);
    }
    return out;
}

// Slices the boxes painted with physical extruders (the references) to find the layers where the painted sides are
// regions of their own, on all of them, then the box painted as given. (Three sides next to each other painted with
// one extruder make the segmentation paint the middle of the box as well, so such sides go to separate references.)
// On these layers, the area 1 mm inside each checked side must be
// a region other than the box, with walls, of the extruder its painting resolves to on the layer, and the areas of two
// sides painted with different states must be different regions. Returns per checked side the number of layers where
// the area prints with extruder 1, the extruder of the box.
std::vector<size_t> check_painted_sides(
    const TestConfig& config,
    const std::vector<PaintedBox>& references,
    const PaintedBox& box,
    const std::vector<Side>& checked_sides
)
{
    std::vector<size_t> layers;
    size_t layer_count = 0;
    for (const PaintedBox& reference : references)
        slice_painted_box(config, reference, [&](const PrintObject& object) {
            std::vector<Side> sides;
            for (const Side side : checked_sides)
                if (std::ranges::any_of(reference.sides, [side](const auto& painted) { return painted.first == side; }))
                    sides.push_back(side);
            std::vector<size_t> own = layers_with_own_side_areas(object, sides);
            if (layer_count == 0) {
                layers = std::move(own);
            } else {
                REQUIRE(object.layers().size() == layer_count);
                std::vector<size_t> both;
                std::ranges::set_intersection(layers, own, std::back_inserter(both));
                layers = std::move(both);
            }
            layer_count = object.layers().size();
        });
    REQUIRE(layers.size() >= layer_count / 2);

    std::vector<size_t> layers_of_box_extruder(checked_sides.size(), 0);
    slice_painted_box(config, box, [&](const PrintObject& object) {
        REQUIRE(object.layers().size() == layer_count);
        std::vector<PaintState> states;
        std::vector<std::vector<unsigned int>> resolved;
        for (const Side side : checked_sides) {
            const auto it = std::ranges::find_if(box.sides, [side](const auto& painted) { return painted.first == side; });
            REQUIRE(it != box.sides.end());
            states.push_back(it->second);
            resolved.push_back(resolved_extruders(object, config, it->second));
        }
        for (const size_t layer_idx : layers) {
            const Layer& layer = *object.layers()[layer_idx];
            const LayerRegion* box_region =
                region_at(layer, Point{Biz::Algorithms::BoundingBox::center(get_extents(layer.lslices))});
            REQUIRE(box_region != nullptr);
            CHECK(box_region->region().config().get<int>("perimeter_extruder") == 1);
            std::vector<const LayerRegion*> areas;
            for (size_t i = 0; i < checked_sides.size(); ++i) {
                INFO("layer " << layer_idx << ", side " << int(checked_sides[i]) << " painted with state "
                              << unsigned(states[i]) << ", resolves to extruder " << resolved[i][layer_idx]);
                const LayerRegion* area = region_at(layer, point_inside(layer, checked_sides[i]));
                REQUIRE(area != nullptr);
                CHECK(area != box_region);
                CHECK(!area->perimeters().empty());
                CHECK(unsigned(area->region().config().get<int>("perimeter_extruder")) == resolved[i][layer_idx]);
                if (resolved[i][layer_idx] == 1)
                    ++layers_of_box_extruder[i];
                areas.push_back(area);
            }
            for (size_t i = 0; i < areas.size(); ++i)
                for (size_t j = i + 1; j < areas.size(); ++j)
                    if (states[i] != states[j]) {
                        INFO("layer " << layer_idx << ", sides " << int(checked_sides[i]) << " and "
                                      << int(checked_sides[j]));
                        CHECK(areas[i] != areas[j]);
                    }
        }
    });
    return layers_of_box_extruder;
}

} // namespace

TEST_CASE(
    "Physical and virtual painting of three extruders keeps every area a region of its own",
    "[Multi][VirtualExtruder]"
)
{
    // Three extruders: the box of extruder 1 is painted with extruder 1 at the back, with the virtual extruder 4 of
    // extruders 2 and 3 on the right and with extruder 3 on the left, so the painted regions of one parent are those
    // of extruder 1, 2 and 3 and the marked ones of extruders 2 and 3 of the virtual extruder, interleaved.
    const TestConfig config = virtual_extruders_config(3, {virtual_extruder(4, {{2, 0.5}, {3, 0.5}})});
    const std::vector<PaintedBox> references{PaintedBox{
        {{Side::Right, PaintState::Extruder2}, {Side::Left, PaintState::Extruder3}, {Side::Back, PaintState::Extruder1}}
    }};
    const PaintedBox box{
        {{Side::Right, PaintState::Extruder4}, {Side::Left, PaintState::Extruder3}, {Side::Back, PaintState::Extruder1}}
    };
    const std::vector<size_t> layers_of_box_extruder =
        check_painted_sides(config, references, box, {Side::Right, Side::Left});
    CHECK(layers_of_box_extruder == std::vector<size_t>{0, 0});
}

TEST_CASE(
    "The area of a virtual extruder of the extruder of the box is a region with walls on every layer",
    "[Multi][VirtualExtruder]"
)
{
    // The virtual extruder 3 has extruder 1 only, the extruder of the box: it resolves to it on every layer.
    const TestConfig config = virtual_extruders_config(2, {virtual_extruder(3, {{1, 1.0}})});
    const std::vector<size_t> layers_of_box_extruder = check_painted_sides(
        config,
        {PaintedBox{{{Side::Right, PaintState::Extruder2}}}},
        PaintedBox{{{Side::Right, PaintState::Extruder3}}},
        {Side::Right}
    );
    REQUIRE(layers_of_box_extruder.size() == 1);
    CHECK(layers_of_box_extruder.front() > 0);
}

TEST_CASE(
    "Areas of two virtual extruders and of a physical extruder next to each other keep their walls",
    "[Multi][VirtualExtruder]"
)
{
    // The right side has the 50/50 virtual extruder 3, the front side (next to it) the virtual extruder 4 of
    // extruder 1 only, the back side (next to the right side too) extruder 2. On the layers where the virtual
    // extruder 3 resolves to extruder 1, its area meets the area of the virtual extruder 4 of the same extruder; on
    // the other layers it meets the area painted with extruder 2. They are different regions with their walls.
    const TestConfig config = virtual_extruders_config(
        2,
        {virtual_extruder(3, {{1, 0.5}, {2, 0.5}}), virtual_extruder(4, {{1, 1.0}})}
    );
    const std::vector<PaintedBox> references{
        PaintedBox{{{Side::Right, PaintState::Extruder2}, {Side::Front, PaintState::Extruder2}}},
        PaintedBox{{{Side::Back, PaintState::Extruder2}}},
    };
    const PaintedBox box{
        {{Side::Right, PaintState::Extruder3}, {Side::Front, PaintState::Extruder4}, {Side::Back, PaintState::Extruder2}}
    };
    const std::vector<size_t> layers_of_box_extruder =
        check_painted_sides(config, references, box, {Side::Right, Side::Front, Side::Back});
    REQUIRE(layers_of_box_extruder.size() == 3);
    CHECK(layers_of_box_extruder[0] > 0);
    CHECK(layers_of_box_extruder[1] > 0);
    CHECK(layers_of_box_extruder[2] == 0);
}

TEST_CASE(
    "Walls of a part of a virtual extruder starting inside the box get a bridge and a solid layer under them",
    "[Multi][VirtualExtruder][Shells][PrintObject]"
)
{
    // As "Walls of a part starting inside another region get a bridge and a solid layer under them", with the part
    // of the 50/50 virtual extruder 3. The part starts on a layer resolving to extruder 2 for one bottom and to
    // extruder 1, the extruder of the box, for the other: there too its walls are walls between two regions.
    const TestConfig config = virtual_extruder_config();
    std::set<unsigned int> start_extruders;
    for (const double part_bottom : {3.0, 3.2}) {
        VolumeSettings part_settings;
        for (const char* key : {"perimeter_extruder", "infill_extruder", "solid_infill_extruder"})
            part_settings.overrides.set(key, 3);
        Domain::Model model;
        Print print;
        process_box_with_part(print, model, config, 6., part_settings, part_bottom, 6.);

        const PrintObject& object = *print.objects().front();
        // The part is in the regions marked with the virtual extruder from the layer where it starts.
        const auto part_slices = [](const Layer& layer) {
            Polygons out;
            for (const LayerRegion* layerm : layer.regions())
                if (layerm->region().source_virtual_extruder_id().has_value())
                    append(out, to_polygons(layerm->slices().surfaces));
            return union_(out);
        };
        size_t start = 0;
        while (start < object.layers().size() && part_slices(*object.layers()[start]).empty())
            ++start;
        INFO("part bottom " << part_bottom << ", the part starts on layer " << start);
        REQUIRE(start >= 4);
        REQUIRE(start < object.layers().size());
        std::vector<double> print_z;
        for (const Layer* layer : object.layers())
            print_z.push_back(layer->print_z);
        const unsigned int start_extruder =
            Feature::VirtualExtruder::resolve_all_layers(config.virtual_extruders.front(), print_z)[start];
        INFO("the start layer resolves to extruder " << start_extruder);
        start_extruders.insert(start_extruder);

        const Polygons footprint = part_slices(*object.layers()[start]);
        const Polygons under_walls =
            diff(expand(footprint, scaled<float>(1.)), shrink(footprint, scaled<float>(1.)));
        const double under_walls_area = Biz::Algorithms::Polygon::area(under_walls);
        REQUIRE(under_walls_area > 0.);
        CHECK(covered_area(*object.layers()[start - 1], under_walls, {stInternalSolid}) > 0.9 * under_walls_area);
        CHECK(
            covered_area(*object.layers()[start - 2], under_walls, {stInternalBridge}) > 0.75 * under_walls_area
        );
        CHECK(
            covered_area(*object.layers()[start - 3], under_walls, {stInternalSolid, stInternalBridge})
            < 0.05 * under_walls_area
        );
    }
    CHECK(start_extruders == std::set<unsigned int>{1, 2});
}
namespace {

// The number of layer regions of the layer which hold perimeters: the sets of regions that share their walls.
size_t regions_with_perimeters(const Layer& layer)
{
    return size_t(std::ranges::count_if(layer.regions(), [](const LayerRegion* layerm) {
        return !layerm->perimeters().empty();
    }));
}

} // namespace

TEST_CASE(
    "Fuzzy skin painted over the area of a virtual extruder shares the walls of the area",
    "[Multi][VirtualExtruder][FuzzySkin]"
)
{
    // The right side is painted with the virtual extruder 3 and with fuzzy skin. The fuzzy part of the area shares
    // the walls of the area, as with the painting of a physical extruder: on every layer, as many sets of walls as
    // with extruder 2 painted on the right side, on the layers of extruder 1 as well.
    const TestConfig config = virtual_extruder_config();
    std::vector<size_t> reference;
    slice_painted_box(
        config,
        PaintedBox{{{Side::Right, PaintState::Extruder2}}, {Side::Right}},
        [&](const PrintObject& object) {
            for (const Layer* layer : object.layers())
                reference.push_back(regions_with_perimeters(*layer));
        }
    );
    slice_painted_box(
        config,
        PaintedBox{{{Side::Right, PaintState::Extruder3}}, {Side::Right}},
        [&](const PrintObject& object) {
            REQUIRE(object.layers().size() == reference.size());
            const std::vector<unsigned int> resolved = resolved_extruders(object, config, PaintState::Extruder3);
            size_t fuzzy_layers           = 0;
            size_t layers_of_box_extruder = 0;
            for (size_t layer_idx = 0; layer_idx < object.layers().size(); ++layer_idx) {
                const Layer& layer = *object.layers()[layer_idx];
                INFO("layer " << layer_idx << " resolves to extruder " << resolved[layer_idx]);
                CHECK(regions_with_perimeters(layer) == reference[layer_idx]);
                const bool fuzzy = std::ranges::any_of(layer.regions(), [](const LayerRegion* layerm) {
                    return !layerm->slices().empty()
                        && layerm->region().config().get<Domain::FuzzySkinType>("fuzzy_skin")
                            != Domain::FuzzySkinType::None;
                });
                if (fuzzy) {
                    ++fuzzy_layers;
                    if (resolved[layer_idx] == 1)
                        ++layers_of_box_extruder;
                }
            }
            CHECK(fuzzy_layers >= object.layers().size() / 2);
            CHECK(layers_of_box_extruder > 0);
        }
    );
}

