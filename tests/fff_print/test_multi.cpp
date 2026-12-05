#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <limits>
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

/**
 * @brief A G-code line which breaks the motion invariant checked by check_tool_change_motion().
 */
struct MotionViolation
{
    std::size_t line_number;
    std::string line;
    std::string reason;
};

std::ostream& operator<<(std::ostream& stream, const MotionViolation& violation)
{
    return stream
        << "line "
        << violation.line_number
        << " \""
        << violation.line
        << "\": "
        << violation.reason;
}

/**
 * @brief Checks the invariant of the G-code after every tool change and around the wipe tower.
 *
 * A tool change is opaque: a tool changer may park the head, lower the bed or move Z, and the
 * custom tool change G-code may leave any feed rate active. After it, the position and the feed
 * rate are unknown until the G-code sets them explicitly again.
 *
 * - An extrusion happens only at an explicitly emitted absolute Z, i.e. Z is emitted again after
 *   every tool change before the new tool extrudes.
 * - The travel after a tool change happens at an explicitly emitted Z at least the travel lift
 *   above the Z of the tool change, as any other lifted travel over the print. The initial tool
 *   selection is not a tool change.
 * - The travel from the wipe tower to the next extrusion reaches the travel lift above the last
 *   extrusion, unless it is short.
 * - An XY move runs at a feed rate chosen for it: either its own F, or the F of a previous XY move.
 *   The feed rate is unknown after a tool change. A feed rate set by a retraction, a de-retraction
 *   or a Z move is inherited by an XY move only if it is the travel feed rate, the G-code
 *   generator drops the F of a move when it is the same as the current one.
 */
std::vector<MotionViolation> check_tool_change_motion(
    const std::string& gcode,
    const double travel_feed_rate,
    const double tool_change_lift,
    const double travel_lift
)
{
    enum class FeedRate
    {
        unknown,
        set_for_xy,
        set_for_other_axis
    };

    std::vector<MotionViolation> violations;
    GCodeReader parser;
    std::size_t line_number{0};
    std::optional<double> z;
    std::optional<double> tool_change_z;
    bool has_tool{false};
    bool is_after_tool_change{false};
    FeedRate feed_rate{FeedRate::unknown};
    double feed_rate_value{0.};
    std::optional<double> extrusion_z;
    bool is_after_wipe_tower{false};
    double travel_from_wipe_tower{0.};
    double max_z_after_wipe_tower{0.};
    // A travel this short may stay at the height of the print.
    constexpr double short_travel{10.};

    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            ++line_number;
            const std::string_view cmd{line.cmd()};

            if (cmd == "M83" || cmd == "M82") {
                self.set_use_relative_e_distances(cmd == "M83");
                return;
            }

            if (line.raw().find("; CP TOOLCHANGE END") != std::string_view::npos) {
                is_after_wipe_tower    = true;
                travel_from_wipe_tower = 0.;
                max_z_after_wipe_tower = z.value_or(0.);
                return;
            }

            if (cmd.size() > 1
                && cmd.front() == 'T'
                && std::isdigit(static_cast<unsigned char>(cmd[1])))
            {
                tool_change_z        = z;
                z                    = std::nullopt;
                is_after_tool_change = has_tool;
                has_tool             = true;
                feed_rate            = FeedRate::unknown;
                return;
            }

            if (!line.cmd_is("G1")) {
                return;
            }

            const bool moves_xy{line.dist_XY(self) > 0.f};
            if (moves_xy && line.extruding(self) && !z) {
                violations.push_back({line_number, line.raw(), "extrusion at an unknown Z"});
            }
            if (moves_xy && is_after_tool_change) {
                // If the new tool extrudes first, it did not travel anywhere.
                is_after_tool_change = false;
                if (!line.extruding(self)
                    && tool_change_lift > 0.
                    && tool_change_z
                    && (!z || *z < *tool_change_z + tool_change_lift - EPSILON))
                {
                    violations.push_back(
                        {line_number,
                         line.raw(),
                         "travel after a tool change below the lift height"}
                    );
                }
            }
            const bool is_travel_feed_rate{
                feed_rate == FeedRate::set_for_other_axis
                && is_approx(feed_rate_value, travel_feed_rate)
            };
            if (moves_xy
                && !line.has_f()
                && feed_rate != FeedRate::set_for_xy
                && !is_travel_feed_rate)
            {
                violations.push_back(
                    {line_number,
                     line.raw(),
                     feed_rate == FeedRate::unknown ?
                         "XY move at an unknown feed rate" :
                         "XY move at the feed rate of a retraction or a Z move"}
                );
            }

            if (is_after_wipe_tower && moves_xy && line.extruding(self)) {
                // A ramping travel reaches the lift height only in its middle.
                is_after_wipe_tower = false;
                if (travel_lift > 0.
                    && extrusion_z
                    && travel_from_wipe_tower > short_travel
                    && max_z_after_wipe_tower < *extrusion_z + travel_lift - EPSILON)
                {
                    violations.push_back(
                        {line_number,
                         line.raw(),
                         "travel from the wipe tower below the lift height"}
                    );
                }
            } else if (is_after_wipe_tower && moves_xy) {
                travel_from_wipe_tower += line.dist_XY(self);
            }

            if (line.has_z()) {
                z = line.z();
            }
            if (is_after_wipe_tower && z) {
                max_z_after_wipe_tower = std::max(max_z_after_wipe_tower, *z);
            }
            if (moves_xy && line.extruding(self) && z) {
                extrusion_z = z;
            }
            if (line.has_f()) {
                const bool is_xy_feed_rate{
                    line.has_x() || line.has_y() || (!line.has_e() && !line.has_z())
                };
                feed_rate = is_xy_feed_rate ? FeedRate::set_for_xy : FeedRate::set_for_other_axis;
                feed_rate_value = line.f();
            }
        }
    );

    return violations;
}

void require_safe_tool_change_motion(const TestConfig& config)
{
    const std::string gcode{slice_two_cubes_with_different_extruders(config)};
    const double travel_feed_rate{config.print.items.opt("travel_speed").get<double>() * 60.};
    const double travel_lift{
        config.print.items.opt("travel_ramping_lift").get<bool>() ?
            config.print.items.opt("travel_max_lift").get<double>() :
            config.print.items.opt("retract_lift").get<double>()
    };
    // A tool changer lifts the travel after a tool change, the single extruder stays where it is.
    const double tool_change_lift{
        config.printer.items.opt("single_extruder_multi_material").get<bool>() ? 0. : travel_lift
    };
    const std::vector<MotionViolation> violations{
        check_tool_change_motion(gcode, travel_feed_rate, tool_change_lift, travel_lift)
    };
    constexpr std::size_t reported_violations{20};
    for (std::size_t index = 0; index < std::min(violations.size(), reported_violations); ++index) {
        UNSCOPED_INFO(violations[index]);
    }
    CHECK(violations.empty());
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

    return config;
}

} // namespace

TEST_CASE("Tool change leaves the G-code at a known Z and feed rate", "[Multi][ToolChangeMotion]")
{
    SECTION("tool changer without a wipe tower")
    {
        require_safe_tool_change_motion(tool_changer_config(false));
    }

    SECTION("tool changer with a wipe tower")
    {
        require_safe_tool_change_motion(tool_changer_config(true));
    }

    SECTION("tool changer with a travel lift without a wipe tower")
    {
        TestConfig config{tool_changer_config(false)};
        config.print.items.opt("retract_lift").set(0.6);
        require_safe_tool_change_motion(config);
    }

    SECTION("tool changer with a travel lift and a wipe tower")
    {
        TestConfig config{tool_changer_config(true)};
        config.print.items.opt("retract_lift").set(0.6);
        require_safe_tool_change_motion(config);
    }

    SECTION("tool changer with a ramping travel lift and a wipe tower")
    {
        TestConfig config{tool_changer_config(true)};
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        require_safe_tool_change_motion(config);
    }

    SECTION("tool changer with a ramping travel lift without a wipe tower")
    {
        TestConfig config{tool_changer_config(false)};
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        require_safe_tool_change_motion(config);
    }

    SECTION("single extruder multi material with a ramping travel lift")
    {
        TestConfig config{tool_changer_config(true)};
        config.printer.items.opt("single_extruder_multi_material").set(true);
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        require_safe_tool_change_motion(config);
    }

    SECTION("tool changer with a wipe tower and a slow Z travel speed")
    {
        TestConfig config{tool_changer_config(true)};
        config.print.items.opt("travel_speed_z").set(10.);
        require_safe_tool_change_motion(config);
    }

    SECTION("tool changer with a wipe tower and multi-tool ramming")
    {
        TestConfig config{tool_changer_config(true)};
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("filament_multitool_ramming").set(true);
        }
        require_safe_tool_change_motion(config);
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
        require_safe_tool_change_motion(config);
    }

    SECTION("single extruder multi material with cooling moves")
    {
        TestConfig config{tool_changer_config(true)};
        config.printer.items.opt("single_extruder_multi_material").set(true);
        require_safe_tool_change_motion(config);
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
