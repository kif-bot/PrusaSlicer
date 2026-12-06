#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <ostream>
#include <sstream>

#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/Geometry/ConvexHull.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/libslic3r.h"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

#include "test_data.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"

#include "boost/algorithm/string.hpp"

using namespace Slic3r;
using namespace std::literals;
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
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config)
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

std::string
slice_two_cubes_with_different_extruders(const TestConfig& config, const double height = 20.)
{
    Domain::Model model;

    for (int object_index = 0; object_index < 2; ++object_index) {
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        Domain::ModelVolume* volume = add_volume(
            object,
            Test::mesh(Test::TestMesh::cube_20x20x20, Vec3d::Zero(), Vec3d{1., 1., height / 20.})
        );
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

// Marks the lines of the custom G-code of the tests, the motion check does not hold them to the invariants.
const constexpr std::string_view custom_gcode_marker{"TEST_CUSTOM"};

/**
 * @brief An invariant of the motion checked by check_motion().
 */
enum class MotionRule
{
    // An extrusion starts at a known absolute XY position and at a known absolute Z at the height of its layer.
    extrusion_position,
    // An XY move runs at a feed rate chosen for it.
    feed_rate,
    // The first travel of a tool changer after a tool change starts at the travel height.
    lift_after_tool_change,
    // A travel from the last extrusion of the wipe tower to the print is retracted and lifted.
    travel_from_wipe_tower,
    // A travel from the print to the wipe tower is retracted and lifted.
    travel_to_wipe_tower,
    // A travel between two extrusions of different tools is retracted and lifted.
    travel_across_tool_change,
    // Any other travel over the print is retracted and lifted.
    travel
};

std::string_view to_string(const MotionRule rule)
{
    switch (rule) {
    case MotionRule::extrusion_position:
        return "extrusion position";
    case MotionRule::feed_rate:
        return "feed rate";
    case MotionRule::lift_after_tool_change:
        return "lift after a tool change";
    case MotionRule::travel_from_wipe_tower:
        return "travel from the wipe tower";
    case MotionRule::travel_to_wipe_tower:
        return "travel to the wipe tower";
    case MotionRule::travel_across_tool_change:
        return "travel across a tool change";
    case MotionRule::travel:
        return "travel";
    }
    return "unknown rule";
}

/**
 * @brief A G-code line which breaks a motion invariant checked by check_motion().
 */
struct MotionViolation
{
    MotionRule rule;
    std::size_t line_number;
    std::string line;
    std::string reason;
};

std::ostream& operator<<(std::ostream& stream, const MotionViolation& violation)
{
    return stream
        << to_string(violation.rule)
        << ": line "
        << violation.line_number
        << " \""
        << violation.line
        << "\": "
        << violation.reason;
}

struct MotionCheck
{
    std::vector<MotionViolation> violations;
    // How many times each rule was checked, a rule which was never checked proves nothing.
    std::map<MotionRule, std::size_t> checked;

    std::size_t count(const MotionRule rule) const
    {
        return std::count_if(
            violations.begin(),
            violations.end(),
            [rule](const MotionViolation& violation) { return violation.rule == rule; }
        );
    }
};

/**
 * @brief What the configuration promises about the motion, see check_motion().
 */
struct MotionExpectations
{
    // In mm/min.
    double travel_feed_rate;
    // Lift of a retracted travel, the maximum one of a ramping lift, zero if travels are not lifted.
    double travel_lift;
    // Whether a travel longer than retract_before_travel retracts, by the slicer or by the firmware.
    bool retracts;
    double retract_before_travel;
    // A tool changer parks the old tool and picks the new one, which then travels over the print.
    bool is_tool_changer;
};

MotionExpectations get_motion_expectations(const TestConfig& config)
{
    const bool firmware_retraction{config.printer.items.opt("use_firmware_retraction").get<bool>()};
    const bool retracts{
        firmware_retraction || config.print.items.opt("retract_length").get<double>() > 0.
    };
    const double lift{
        config.print.items.opt("travel_ramping_lift").get<bool>() ?
            config.print.items.opt("travel_max_lift").get<double>() :
            config.print.items.opt("retract_lift").get<double>()
    };
    return {
        config.print.items.opt("travel_speed").get<double>() * 60.,
        retracts ? lift : 0.,
        retracts,
        config.print.items.opt("retract_before_travel").get<double>(),
        !config.printer.items.opt("single_extruder_multi_material").get<bool>()
    };
}

/**
 * @brief Checks the invariants of the motion around tool changes and the wipe tower.
 *
 * The check models the position the way a printer does: G90 / G91, G92, M82 / M83, the firmware retraction. A tool
 * change and homing make the position unknown: a tool changer may park the head and move Z, the custom G-code may
 * move any axis and leave any feed rate active. The lines of the custom G-code of the tests (marked by
 * custom_gcode_marker) move the model, but they are not held to the invariants.
 *
 * - An extrusion starts at a known absolute XY position, at a known absolute Z at the height of its layer. The
 *   final purge may print the next layer of the wipe tower.
 * - An XY move runs at a feed rate chosen for it: either its own F, or the F of a previous generated XY move.
 *   A feed rate set by a retraction, a Z move or by custom G-code is inherited only if it is the travel feed rate,
 *   the G-code generator drops the F of a move when it is the same as the current one. The feed rate is unknown
 *   after a tool change.
 * - The first travel of a tool changer after a tool change starts at an explicitly emitted Z at least the travel
 *   lift above the last extrusion before the tool change. Priming the tools before the first layer is not a tool change.
 * - A travel between two extrusions which is longer than retract_before_travel is retracted (the move inwards
 *   before the retraction and a move over the wipe tower may stay unretracted) and reaches the travel lift above
 *   the Z it started at, except a travel inside the wipe tower.
 */
MotionCheck check_motion(const std::string& gcode, const MotionExpectations& expected)
{
    enum class FeedRate
    {
        unknown,
        set_for_xy,
        set_for_other_axis
    };

    struct Travel
    {
        double start_z{0.};
        bool from_wipe_tower{false};
        bool across_tool_change{false};
        double length{0.};
        bool has_unknown_length{false};
        double max_z{0.};
        // The length travelled before the retraction, e.g. the move inwards before the retraction.
        double unretracted_length{0.};
        bool has_unretracted_move_of_unknown_length{false};
    };

    // Margin over retract_before_travel for travels which surely retract.
    constexpr double travel_length_margin{1.};
    constexpr double tolerance{1e-3};

    MotionCheck result;
    GCodeReader parser;
    std::size_t line_number{0};

    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> z;
    bool relative_xyz{false};
    bool relative_e{false};
    double e{0.};
    bool is_retracted{false};
    FeedRate feed_rate{FeedRate::unknown};
    double feed_rate_value{0.};
    std::optional<double> layer_z;
    double layer_height{0.};
    bool is_wipe_tower{false};
    // Before the first layer, the tools are primed outside of the print.
    bool is_printing{false};
    bool has_tool{false};
    bool is_after_tool_change{false};
    // Z of the last extrusion, the height of the print the travel after a tool change has to clear.
    std::optional<double> extrusion_z;
    std::optional<double> tool_change_z;
    std::optional<Travel> travel;
    // Bounding box of the wipe tower extrusions, the moves inside it do not travel over the print.
    Vec2d wipe_tower_min{Vec2d::Constant(std::numeric_limits<double>::max())};
    Vec2d wipe_tower_max{Vec2d::Constant(std::numeric_limits<double>::lowest())};
    const auto is_over_wipe_tower{
        [&](const Vec2d& point)
        {
            constexpr double margin{1.};
            return (point.array() >= wipe_tower_min.array() - margin).all()
                && (point.array() <= wipe_tower_max.array() + margin).all();
        }
    };

    const auto add_violation{
        [&](const MotionRule rule, const GCodeReader::GCodeLine& line, std::string reason)
        { result.violations.push_back({rule, line_number, line.raw(), std::move(reason)}); }
    };

    const auto check_travel{
        [&](const Travel& finished, const bool to_wipe_tower, const GCodeReader::GCodeLine& line)
        {
            if (finished.from_wipe_tower && to_wipe_tower) {
                // The travels inside the wipe tower.
                return;
            }
            if (!finished.has_unknown_length
                && finished.length <= expected.retract_before_travel + travel_length_margin)
            {
                return;
            }

            MotionRule rule{MotionRule::travel};
            if (finished.from_wipe_tower) {
                rule = MotionRule::travel_from_wipe_tower;
            } else if (to_wipe_tower) {
                rule = MotionRule::travel_to_wipe_tower;
            } else if (finished.across_tool_change) {
                rule = MotionRule::travel_across_tool_change;
            }
            ++result.checked[rule];

            std::ostringstream travel_description;
            travel_description << "the travel of " << finished.length << " mm ending here";
            if (expected.retracts
                && (finished.has_unretracted_move_of_unknown_length
                    || finished.unretracted_length > travel_length_margin))
            {
                std::ostringstream reason;
                reason
                    << travel_description.str()
                    << " is not retracted for "
                    << finished.unretracted_length
                    << " mm";
                add_violation(rule, line, reason.str());
            }
            if (finished.max_z < finished.start_z + expected.travel_lift - tolerance) {
                std::ostringstream reason;
                reason
                    << travel_description.str()
                    << " reaches Z"
                    << finished.max_z
                    << ", below the lift height Z"
                    << finished.start_z + expected.travel_lift;
                add_violation(rule, line, reason.str());
            }
        }
    };

    parser.parse_buffer(
        gcode,
        [&](GCodeReader&, const GCodeReader::GCodeLine& line)
        {
            ++line_number;
            const std::string_view cmd{line.cmd()};
            const std::string_view comment{line.comment()};
            const bool is_custom{comment.find(custom_gcode_marker) != std::string_view::npos};

            if (cmd.empty()) {
                if (boost::starts_with(comment, "LAYER_CHANGE")) {
                    is_printing = true;
                } else if (boost::starts_with(comment, "Z:")) {
                    layer_z      = std::atof(std::string{comment.substr(2)}.c_str());
                    layer_height = 0.;
                } else if (boost::starts_with(comment, "HEIGHT:")) {
                    layer_height =
                        std::max(layer_height, std::atof(std::string{comment.substr(7)}.c_str()));
                } else if (boost::starts_with(comment, "TYPE:")) {
                    is_wipe_tower = comment.substr(5) == "Wipe tower";
                }
                return;
            }

            if (cmd == "M82" || cmd == "M83") {
                relative_e = cmd == "M83";
                return;
            }
            if (cmd == "G90" || cmd == "G91") {
                relative_xyz = cmd == "G91";
                return;
            }
            if (cmd == "G10" || cmd == "G11") {
                is_retracted = cmd == "G10";
                return;
            }
            if (cmd == "G28") {
                x = y = z = std::nullopt;
                return;
            }
            if (cmd == "G92") {
                // Only the extruder position is reset by the generated G-code.
                if (line.has_e()) {
                    e = line.e();
                }
                return;
            }
            if (cmd.size() > 1
                && cmd.front() == 'T'
                && std::isdigit(static_cast<unsigned char>(cmd[1])))
            {
                tool_change_z = extrusion_z;
                x = y = z            = std::nullopt;
                is_after_tool_change = has_tool && is_printing;
                has_tool             = true;
                feed_rate            = FeedRate::unknown;
                if (travel) {
                    travel->across_tool_change = true;
                }
                return;
            }
            if (cmd != "G1" && cmd != "G0") {
                return;
            }

            const auto new_coordinate{
                [&](const bool has, const float value, const std::optional<double>& current)
                    -> std::optional<double>
                {
                    if (!has) {
                        return current;
                    }
                    if (relative_xyz) {
                        return current ? std::optional<double>{*current + value} : std::nullopt;
                    }
                    return value;
                }
            };
            const std::optional<double> new_x{new_coordinate(line.has_x(), line.x(), x)};
            const std::optional<double> new_y{new_coordinate(line.has_y(), line.y(), y)};
            const std::optional<double> new_z{new_coordinate(line.has_z(), line.z(), z)};
            const auto moves{
                [](const bool has,
                   const std::optional<double>& from,
                   const std::optional<double>& to)
                { return has && (!from || !to || std::abs(*to - *from) > EPSILON); }
            };
            const bool moves_xy{moves(line.has_x(), x, new_x) || moves(line.has_y(), y, new_y)};
            const std::optional<double> xy_distance{
                x && y && new_x && new_y ?
                    std::optional<double>{std::hypot(*new_x - *x, *new_y - *y)} :
                    std::nullopt
            };
            double e_distance{0.};
            if (line.has_e()) {
                e_distance = relative_e ? line.e() : line.e() - e;
                e          = relative_e ? e : line.e();
            }
            const bool is_extrusion{moves_xy && e_distance > 0.};

            if (moves_xy && !is_custom) {
                ++result.checked[MotionRule::feed_rate];
                const bool is_travel_feed_rate{
                    feed_rate == FeedRate::set_for_other_axis
                    && is_approx(feed_rate_value, expected.travel_feed_rate)
                };
                if (!line.has_f() && feed_rate != FeedRate::set_for_xy && !is_travel_feed_rate) {
                    add_violation(
                        MotionRule::feed_rate,
                        line,
                        feed_rate == FeedRate::unknown ?
                            "XY move at an unknown feed rate" :
                            "XY move at the feed rate of a retraction, a Z move or custom G-code"
                    );
                }
            }

            if (is_extrusion) {
                ++result.checked[MotionRule::extrusion_position];
                if (!x || !y) {
                    add_violation(
                        MotionRule::extrusion_position,
                        line,
                        "extrusion from an unknown XY position"
                    );
                }
                if (!new_z) {
                    add_violation(
                        MotionRule::extrusion_position,
                        line,
                        "extrusion at an unknown Z"
                    );
                } else if (layer_z
                           && (*new_z > *layer_z + (is_wipe_tower ? layer_height : 0.) + tolerance
                               || *new_z < *layer_z - layer_height - tolerance))
                {
                    // The final purge may print the next layer of the wipe tower above the last layer.
                    std::ostringstream reason;
                    reason << "extrusion at Z" << *new_z << " on the layer at Z" << *layer_z;
                    add_violation(MotionRule::extrusion_position, line, reason.str());
                }
            }

            if (moves_xy && is_after_tool_change && !is_custom) {
                is_after_tool_change = false;
                // If the new tool extrudes first, it did not travel anywhere.
                if (!is_extrusion
                    && expected.is_tool_changer
                    && expected.travel_lift > 0.
                    && tool_change_z)
                {
                    ++result.checked[MotionRule::lift_after_tool_change];
                    if (!z || *z < *tool_change_z + expected.travel_lift - tolerance) {
                        std::ostringstream reason;
                        reason
                            << "travel after the tool change, printing at Z"
                            << *tool_change_z
                            << ", starts at "
                            << (z ? "Z" + std::to_string(*z) : std::string{"an unknown Z"});
                        add_violation(MotionRule::lift_after_tool_change, line, reason.str());
                    }
                }
            }

            if (is_extrusion) {
                if (travel) {
                    check_travel(*travel, is_wipe_tower, line);
                }
                travel                  = Travel{};
                travel->start_z         = new_z.value_or(0.);
                travel->max_z           = travel->start_z;
                travel->from_wipe_tower = is_wipe_tower;
            } else if (travel) {
                if (moves_xy) {
                    const bool is_unretracted{!is_retracted && e_distance >= 0.};
                    if (xy_distance) {
                        travel->length += *xy_distance;
                        if (is_unretracted
                            && !(
                                is_over_wipe_tower({*x, *y}) && is_over_wipe_tower({*new_x, *new_y})
                            ))
                        {
                            travel->unretracted_length += *xy_distance;
                        }
                    } else {
                        travel->has_unknown_length = true;
                        travel->has_unretracted_move_of_unknown_length |= is_unretracted;
                    }
                }
                if (new_z) {
                    travel->max_z = std::max(travel->max_z, *new_z);
                }
            }

            if (is_extrusion) {
                extrusion_z = new_z;
                // The priming lines are not a part of the wipe tower.
                if (is_wipe_tower && is_printing && x && y && new_x && new_y) {
                    wipe_tower_min =
                        wipe_tower_min.cwiseMin(Vec2d{*x, *y}).cwiseMin(Vec2d{*new_x, *new_y});
                    wipe_tower_max =
                        wipe_tower_max.cwiseMax(Vec2d{*x, *y}).cwiseMax(Vec2d{*new_x, *new_y});
                }
            }
            if (e_distance < 0.) {
                is_retracted = true;
            } else if (e_distance > 0.) {
                is_retracted = false;
            }
            x = new_x;
            y = new_y;
            z = new_z;
            if (line.has_f()) {
                const bool is_xy_feed_rate{
                    !is_custom && (line.has_x() || line.has_y() || (!line.has_e() && !line.has_z()))
                };
                feed_rate = is_xy_feed_rate ? FeedRate::set_for_xy : FeedRate::set_for_other_axis;
                feed_rate_value = line.f();
            }
        }
    );

    return result;
}

/**
 * @brief The first violations, one per line, for the message of a failed check.
 */
std::string describe_violations(const MotionCheck& check)
{
    constexpr std::size_t reported_violations{20};
    std::ostringstream description;
    for (std::size_t index = 0; index < std::min(check.violations.size(), reported_violations);
         ++index)
    {
        description << check.violations[index] << "\n";
    }
    return description.str();
}

MotionCheck check_two_cubes_motion(const TestConfig& config)
{
    // Low cubes keep the configuration matrix fast, they still have a first, a last and middle layers.
    constexpr double cube_height{3.};
    return check_motion(
        slice_two_cubes_with_different_extruders(config, cube_height),
        get_motion_expectations(config)
    );
}

void require_safe_motion(const TestConfig& config)
{
    const MotionCheck check{check_two_cubes_motion(config)};
    INFO(describe_violations(check));
    CHECK(check.violations.empty());
}

TestConfig tool_changer_config(const bool wipe_tower)
{
    TestConfig config{2};

    config.print.items.opt("wipe_tower").set(wipe_tower);
    config.print.items.opt("support_material_extruder").set(0);
    config.print.items.opt("support_material_interface_extruder").set(0);
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("travel_speed").set(250.);
    config.print.items.opt("retract_speed").set(35.);
    config.print.items.opt("deretract_speed").set(25.);
    config.printer.items.opt("toolchange_gcode")
        .set("T[next_extruder] ; " + std::string{tool_change_marker});
    config.printer.items.opt("start_gcode").set("G28 ; " + std::string{custom_gcode_marker});
    config.printer.items.opt("end_gcode").set("M84 ; " + std::string{custom_gcode_marker});

    return config;
}

/**
 * @brief Prefixes each line of the G-code with the custom G-code marker.
 */
std::string custom_gcode(const std::vector<std::string_view>& lines)
{
    std::string gcode;
    for (const std::string_view line : lines) {
        gcode += std::string{line} + " ; " + std::string{custom_gcode_marker} + "\n";
    }
    return gcode;
}

/**
 * @brief One configuration of the motion matrix.
 */
struct MotionVariant
{
    enum class Lift
    {
        none,
        plain,
        ramping
    };
    enum class Machine
    {
        tool_changer,
        // Different XY offsets of the tools and a slow Z axis.
        tool_changer_with_offsets,
        single_extruder_multi_material
    };

    bool cyclic_ordering;
    bool wipe_tower;
    bool ramming;
    Lift lift;
    bool firmware_retraction;
    bool absolute_e;
    bool custom_gcode_with_relative_moves;
    Machine machine;
};

std::string_view to_string(const MotionVariant::Machine machine)
{
    switch (machine) {
    case MotionVariant::Machine::tool_changer:
        return "tool changer";
    case MotionVariant::Machine::tool_changer_with_offsets:
        return "tool changer with offsets and slow Z";
    case MotionVariant::Machine::single_extruder_multi_material:
        return "single extruder MM";
    }
    return "unknown machine";
}

std::ostream& operator<<(std::ostream& stream, const MotionVariant& variant)
{
    using Lift    = MotionVariant::Lift;
    using Machine = MotionVariant::Machine;
    return stream
        << to_string(variant.machine)
        << ", "
        << (variant.cyclic_ordering ? "cyclic" : "optimized")
        << " ordering, "
        << (variant.wipe_tower ? "wipe tower" : "no wipe tower")
        << (variant.ramming ? " with ramming" : "")
        << ", "
        << (variant.lift == Lift::none ?
                "no lift" :
                variant.lift == Lift::plain ?
                "lift" :
                "ramping lift")
        << ", "
        << (variant.firmware_retraction ? "firmware retraction" : "slicer retraction")
        << ", "
        << (variant.absolute_e ? "absolute E" : "relative E")
        << (variant.custom_gcode_with_relative_moves ? ", custom G-code with relative moves" : "");
}

TestConfig motion_config(const MotionVariant& variant)
{
    using Lift    = MotionVariant::Lift;
    using Machine = MotionVariant::Machine;

    TestConfig config{tool_changer_config(variant.wipe_tower)};
    config.print.items.opt("toolchange_ordering")
        .set(
            variant.cyclic_ordering ?
                Domain::ToolChangeOrderingType::Cyclic :
                Domain::ToolChangeOrderingType::Optimized
        );
    for (auto& filament_settings : config.filament) {
        filament_settings.items.opt("filament_multitool_ramming").set(variant.ramming);
    }
    if (variant.lift == Lift::plain) {
        config.print.items.opt("retract_lift").set(0.6);
    } else if (variant.lift == Lift::ramping) {
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
    }
    if (variant.firmware_retraction) {
        // The firmware ignores the retraction length.
        config.printer.items.opt("use_firmware_retraction").set(true);
        config.print.items.opt("retract_length").set(0.);
    }
    config.printer.items.opt("use_relative_e_distances").set(!variant.absolute_e);
    if (variant.custom_gcode_with_relative_moves) {
        config.printer.items.opt("start_gcode")
            .set(custom_gcode({"G28", "G91", "G1 Z5 F600", "G90"}));
        config.printer.items.opt("end_gcode")
            .set(custom_gcode({"G91", "G1 Z10 F600", "G90", "G1 X0 Y200 F3000", "M84"}));
        config.printer.items.opt("toolchange_gcode")
            .set(
                custom_gcode({"G91", "G1 Z1 F300", "G90", "G1 F600"})
                + "T[next_extruder] ; "
                + std::string{tool_change_marker}
            );
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("start_filament_gcode")
                .set(custom_gcode({"G91", "G1 Z0.2 F15000", "G90"}));
            filament_settings.items.opt("end_filament_gcode")
                .set(custom_gcode({"G91", "G1 Z0.4 F600", "G90"}));
        }
    }
    if (variant.machine == Machine::tool_changer_with_offsets) {
        config.printer.items.opt("extruder_offset").set(std::vector{Vec2d{0., 0.}, Vec2d{3., -2.}});
        config.print.items.opt("travel_speed_z").set(10.);
    } else if (variant.machine == Machine::single_extruder_multi_material) {
        config.printer.items.opt("single_extruder_multi_material").set(true);
    }

    return config;
}

std::vector<MotionVariant> motion_matrix()
{
    using Lift    = MotionVariant::Lift;
    using Machine = MotionVariant::Machine;

    std::vector<MotionVariant> variants;
    for (const Machine machine :
         {Machine::tool_changer,
          Machine::tool_changer_with_offsets,
          Machine::single_extruder_multi_material})
    {
        for (const bool wipe_tower : {false, true}) {
            for (const bool ramming : {false, true}) {
                // Multi-tool ramming applies to a tool changer with a wipe tower.
                if (ramming && (!wipe_tower || machine == Machine::single_extruder_multi_material))
                {
                    continue;
                }
                for (const bool absolute_e : {false, true}) {
                    // The wipe tower requires relative extrusion distances.
                    if (absolute_e && wipe_tower) {
                        continue;
                    }
                    for (const bool cyclic_ordering : {false, true}) {
                        for (const Lift lift : {Lift::none, Lift::plain, Lift::ramping}) {
                            for (const bool firmware_retraction : {false, true}) {
                                for (const bool custom_gcode : {false, true}) {
                                    variants.push_back(
                                        {cyclic_ordering,
                                         wipe_tower,
                                         ramming,
                                         lift,
                                         firmware_retraction,
                                         absolute_e,
                                         custom_gcode,
                                         machine}
                                    );
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return variants;
}

} // namespace

TEST_CASE("Tool change leaves the G-code at a known Z and feed rate", "[Multi][ToolChangeMotion]")
{
    SECTION("tool changer without a wipe tower")
    {
        require_safe_motion(tool_changer_config(false));
    }

    SECTION("tool changer with a wipe tower")
    {
        require_safe_motion(tool_changer_config(true));
    }

    SECTION("tool changer with a travel lift without a wipe tower")
    {
        TestConfig config{tool_changer_config(false)};
        config.print.items.opt("retract_lift").set(0.6);
        require_safe_motion(config);
    }

    SECTION("tool changer with a travel lift and a wipe tower")
    {
        TestConfig config{tool_changer_config(true)};
        config.print.items.opt("retract_lift").set(0.6);
        require_safe_motion(config);
    }

    SECTION("tool changer with a ramping travel lift and a wipe tower")
    {
        TestConfig config{tool_changer_config(true)};
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        require_safe_motion(config);
    }

    SECTION("tool changer with a ramping travel lift without a wipe tower")
    {
        TestConfig config{tool_changer_config(false)};
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        require_safe_motion(config);
    }

    SECTION("single extruder multi material with a ramping travel lift")
    {
        TestConfig config{tool_changer_config(true)};
        config.printer.items.opt("single_extruder_multi_material").set(true);
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        require_safe_motion(config);
    }

    SECTION("tool changer with a wipe tower and a slow Z travel speed")
    {
        TestConfig config{tool_changer_config(true)};
        config.print.items.opt("travel_speed_z").set(10.);
        require_safe_motion(config);
    }

    SECTION("tool changer with a wipe tower and multi-tool ramming")
    {
        TestConfig config{tool_changer_config(true)};
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("filament_multitool_ramming").set(true);
        }
        require_safe_motion(config);
    }

    SECTION("single extruder multi material without cooling moves")
    {
        TestConfig config{tool_changer_config(true)};
        config.printer.items.opt("single_extruder_multi_material").set(true);
        config.printer.items.opt("cooling_tube_length").set(0.);
        config.printer.items.opt("cooling_tube_retraction").set(0.);
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("filament_cooling_moves").set(0);
        }
        require_safe_motion(config);
    }

    SECTION("single extruder multi material with cooling moves")
    {
        TestConfig config{tool_changer_config(true)};
        config.printer.items.opt("single_extruder_multi_material").set(true);
        require_safe_motion(config);
    }
}

TEST_CASE(
    "Travel from the wipe tower after a tool change without ramming is retracted and lifted",
    "[Multi][ToolChangeMotion]"
)
{
    // Each layer ends with T1 and the next one starts with T0. Without ramming, the tool change does not travel to
    // the wipe tower first and the wipe tower block ends at a known position.
    TestConfig config{tool_changer_config(true)};
    config.print.items.opt("toolchange_ordering").set(Domain::ToolChangeOrderingType::Cyclic);
    config.print.items.opt("travel_ramping_lift").set(true);
    config.print.items.opt("travel_max_lift").set(1.5);

    const MotionCheck check{check_two_cubes_motion(config)};
    INFO(describe_violations(check));
    // The travel from the actual last extrusion of each wipe tower block, finishing included, to the object.
    CHECK(check.checked.count(MotionRule::travel_from_wipe_tower) > 0);
    CHECK(check.count(MotionRule::travel_from_wipe_tower) == 0);
    CHECK(check.violations.empty());
}

TEST_CASE(
    "Relative moves of the filament start G-code do not cancel the Z restored after a tool change",
    "[Multi][ToolChangeMotion]"
)
{
    TestConfig config{tool_changer_config(false)};
    config.print.items.opt("travel_speed_z").set(250.);
    for (auto& filament_settings : config.filament) {
        filament_settings.items.opt("start_filament_gcode")
            .set(custom_gcode({"G91", "G1 Z0.2 F15000", "G90"}));
    }

    const MotionCheck check{check_two_cubes_motion(config)};
    INFO(describe_violations(check));
    // Every extrusion is at the Z of its layer.
    CHECK(check.checked.count(MotionRule::extrusion_position) > 0);
    CHECK(check.count(MotionRule::extrusion_position) == 0);
    CHECK(check.violations.empty());
}

TEST_CASE(
    "Wipe tower travel compensating different tool offsets has its own feed rate",
    "[Multi][ToolChangeMotion]"
)
{
    TestConfig config{tool_changer_config(true)};
    config.printer.items.opt("extruder_offset").set(std::vector{Vec2d{0., 0.}, Vec2d{3., -2.}});
    config.print.items.opt("travel_speed_z").set(10.);

    SECTION("after the lift")
    {
        config.print.items.opt("retract_lift").set(0.6);
    }

    SECTION("after a feed rate of the tool change G-code")
    {
        config.printer.items.opt("toolchange_gcode")
            .set(
                custom_gcode({"G1 F600"}) + "T[next_extruder] ; " + std::string{tool_change_marker}
            );
    }

    const MotionCheck check{check_two_cubes_motion(config)};
    INFO(describe_violations(check));
    CHECK(check.count(MotionRule::feed_rate) == 0);
    CHECK(check.violations.empty());
}

TEST_CASE(
    "Travel after a tool change is lifted with the firmware retraction",
    "[Multi][ToolChangeMotion]"
)
{
    TestConfig config{tool_changer_config(false)};
    config.printer.items.opt("use_firmware_retraction").set(true);
    config.print.items.opt("retract_length").set(0.);
    config.print.items.opt("retract_lift").set(0.6);

    const MotionCheck check{check_two_cubes_motion(config)};
    INFO(describe_violations(check));
    CHECK(check.checked.count(MotionRule::lift_after_tool_change) > 0);
    CHECK(check.count(MotionRule::lift_after_tool_change) == 0);
    CHECK(check.violations.empty());
}

TEST_CASE(
    "Motion invariants hold over the tool change configuration matrix",
    "[Multi][ToolChangeMotion][MotionMatrix]"
)
{
    const std::vector<MotionVariant> variants{motion_matrix()};
    std::size_t failed_variants{0};
    // The rules checked in any configuration, with the number of configurations violating them.
    std::map<MotionRule, std::size_t> variants_per_rule;
    std::vector<std::string> summaries;
    for (const MotionVariant& variant : variants) {
        const MotionCheck check{check_two_cubes_motion(motion_config(variant))};
        for (const auto& checked_rule : check.checked) {
            variants_per_rule.try_emplace(checked_rule.first, 0);
        }
        if (check.violations.empty()) {
            continue;
        }

        ++failed_variants;
        std::map<MotionRule, std::size_t> variant_rules;
        for (const MotionViolation& violation : check.violations) {
            ++variant_rules[violation.rule];
        }
        for (const auto& [rule, count] : variant_rules) {
            ++variants_per_rule[rule];
        }
        std::ostringstream summary;
        summary << "VIOLATED " << variant << ":";
        for (const auto& [rule, count] : variant_rules) {
            summary << " [" << to_string(rule) << " x" << count << "]";
        }
        summary << " first: " << check.violations.front();
        summaries.push_back(summary.str());
    }

    std::ostringstream report;
    for (const std::string& summary : summaries) {
        report << summary << "\n";
    }

    std::ostringstream totals;
    totals
        << failed_variants
        << " of "
        << variants.size()
        << " configurations violate a motion invariant.";
    for (const auto& [rule, count] : variants_per_rule) {
        totals << " " << to_string(rule) << ": " << count << ".";
    }
    INFO(report.str() << totals.str());
    CHECK(failed_variants == 0);

    // Each invariant was checked in some configuration, the matrix does not pass vacuously.
    for (const MotionRule rule :
         {MotionRule::extrusion_position,
          MotionRule::feed_rate,
          MotionRule::lift_after_tool_change,
          MotionRule::travel_from_wipe_tower,
          MotionRule::travel_to_wipe_tower,
          MotionRule::travel_across_tool_change,
          MotionRule::travel})
    {
        INFO(to_string(rule));
        CHECK(variants_per_rule.count(rule) == 1);
    }
}

TEST_CASE(
    "Wipe tower extruder without object extrusions stays at the wipe tower",
    "[Multi][ToolChangeMotion]"
)
{
    // The objects are printed by the first two extruders, the third one prints only the wipe tower.
    TestConfig config{3};
    config.print.items.opt("wipe_tower").set(true);
    config.print.items.opt("wipe_tower_extruder").set(3);
    config.print.items.opt("support_material_extruder").set(0);
    config.print.items.opt("support_material_interface_extruder").set(0);
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.printer.items.opt("toolchange_gcode")
        .set("T[next_extruder] ; " + std::string{tool_change_marker});

    const std::string gcode{slice_two_cubes_with_different_extruders(config)};

    constexpr int wipe_tower_tool{2};
    // Bounding box of the extrusions of the wipe tower extruder, i.e. of the wipe tower.
    Vec2d extrusions_min{Vec2d::Constant(std::numeric_limits<double>::max())};
    Vec2d extrusions_max{Vec2d::Constant(std::numeric_limits<double>::lowest())};
    std::vector<std::pair<std::size_t, Vec2d>> wipe_tower_tool_moves;

    GCodeReader parser;
    int tool{-1};
    std::size_t line_number{0};
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            ++line_number;
            const std::string_view cmd{line.cmd()};
            if (cmd == "M83" || cmd == "M82") {
                self.set_use_relative_e_distances(cmd == "M83");
            } else if (cmd.size() > 1
                       && cmd.front() == 'T'
                       && std::isdigit(static_cast<unsigned char>(cmd[1])))
            {
                tool = std::atoi(cmd.data() + 1);
            } else if (tool == wipe_tower_tool && line.cmd_is("G1") && line.dist_XY(self) > 0.f) {
                const Vec2d destination{line.new_X(self), line.new_Y(self)};
                if (line.extruding(self)) {
                    for (const Vec2d& point : {Vec2d{self.x(), self.y()}, destination}) {
                        extrusions_min = extrusions_min.cwiseMin(point);
                        extrusions_max = extrusions_max.cwiseMax(point);
                    }
                }
                wipe_tower_tool_moves.emplace_back(line_number, destination);
            }
        }
    );

    REQUIRE(extrusions_min.x() <= extrusions_max.x());
    constexpr double margin{2.};
    std::vector<std::size_t> moves_off_wipe_tower;
    for (const auto& [move_line_number, destination] : wipe_tower_tool_moves) {
        if ((destination.array() < extrusions_min.array() - margin).any()
            || (destination.array() > extrusions_max.array() + margin).any())
        {
            UNSCOPED_INFO(
                "line "
                << move_line_number
                << " moves T"
                << wipe_tower_tool
                << " off the wipe tower to "
                << destination.x()
                << ", "
                << destination.y()
            );
            moves_off_wipe_tower.push_back(move_line_number);
        }
    }
    CHECK(moves_off_wipe_tower.empty());
}
