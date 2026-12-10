#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "libslic3r/Geometry/ArcWelder.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/libslic3r.h"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"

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

namespace {

const constexpr std::string_view tool_change_marker{"TEST_TOOLCHANGE"};

// Enclose the custom G-code of the tests. The motion check models its moves, but it does not hold them to the
// invariants, they are the responsibility of the author of the custom G-code.
const constexpr std::string_view custom_gcode_start{"TEST_CUSTOM_START"};
const constexpr std::string_view custom_gcode_end{"TEST_CUSTOM_END"};

/**
 * @brief Encloses custom G-code, e.g. a G-code template of a printer profile, in the custom G-code markers.
 */
std::string custom_gcode_block(const std::string_view gcode)
{
    return "; " + std::string{custom_gcode_start} + "\n" + std::string{gcode} + "\n; "
        + std::string{custom_gcode_end} + "\n";
}

std::string custom_gcode(const std::vector<std::string_view>& lines)
{
    std::string gcode;
    for (const std::string_view line : lines) {
        if (!gcode.empty()) {
            gcode += "\n";
        }
        gcode += line;
    }
    return custom_gcode_block(gcode);
}

std::string slice_model(Domain::Model& model, const TestConfig& config)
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
    if (const auto* invalid{std::get_if<Biz::Slicing::ApplyStatus::InvalidData>(&result.status)}) {
        for (const Biz::Slicing::Error& error : invalid->errors) {
            UNSCOPED_INFO("error code " << int(error.code) << " " << boost::algorithm::join(error.item_keys, ","));
        }
    }
    REQUIRE(std::holds_alternative<Biz::Slicing::ApplyStatus::Changed>(result.status));
    print.validate();
    return Test::gcode(print);
}

/**
 * @brief A box printed by one extruder, a part of a model object.
 */
struct Box
{
    double x;
    double z;
    double height;
    // 1-based, as the "extruder" setting.
    int extruder;
};

/**
 * @brief Slices objects, each one a stack of boxes of 20 x 20 mm.
 */
std::string slice_boxes(const TestConfig& config, const std::vector<std::vector<Box>>& objects)
{
    Domain::Model model;
    for (const std::vector<Box>& boxes : objects) {
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        for (const Box& box : boxes) {
            Domain::ModelVolume* volume = add_volume(
                object,
                Test::mesh(
                    Test::TestMesh::cube_20x20x20, Vec3d::Zero(), Vec3d{1., 1., box.height / 20.}
                )
            );
            translate(*volume, box.x, 0., box.z);
            VolumeSettings volume_settings;
            volume_settings.overrides.set("extruder", box.extruder);
            volume->volume_settings = volume_settings;
        }
        object->add_instance();
        ensure_on_bed(*object);
    }

    return slice_model(model, config);
}

std::string slice_two_cubes_with_different_extruders(const TestConfig& config, const double height)
{
    return slice_boxes(config, {{{0., 0., height, 1}}, {{40., 0., height, 2}}});
}

/**
 * @brief An invariant of the motion checked by check_motion().
 */
enum class MotionRule
{
    // An extrusion starts and ends at a known absolute XY and Z position, at the Z of its layer.
    extrusion_position,
    // An XY move starts and ends at a known absolute Z.
    xy_move_at_unknown_z,
    // An XY move stays above the first layer, before the first extrusion at the travel height above it.
    xy_move_height,
    // An XY move runs at a feed rate chosen for it, the first XY move after a tool change at the travel feed rate.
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

const constexpr std::array all_motion_rules{
    MotionRule::extrusion_position,
    MotionRule::xy_move_at_unknown_z,
    MotionRule::xy_move_height,
    MotionRule::feed_rate,
    MotionRule::lift_after_tool_change,
    MotionRule::travel_from_wipe_tower,
    MotionRule::travel_to_wipe_tower,
    MotionRule::travel_across_tool_change,
    MotionRule::travel
};

std::string_view to_string(const MotionRule rule)
{
    switch (rule) {
    case MotionRule::extrusion_position:
        return "extrusion position";
    case MotionRule::xy_move_at_unknown_z:
        return "XY move at an unknown Z";
    case MotionRule::xy_move_height:
        return "XY move height";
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
    // The effective feed rate of the first generated XY move after each tool change of a tool changer, in mm/min.
    std::vector<std::optional<double>> feed_rates_after_tool_change;
    // Physical Z of the first generated XY move, none if unknown.
    std::optional<double> first_xy_move_z;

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
 * @brief The travel lift of one tool, see GCodeGenerator::travel_to().
 */
struct ToolLift
{
    // retract_lift, or travel_max_lift with travel_ramping_lift.
    double lift{0.};
    // Tangent of travel_slope of a ramping lift, none for a vertical lift.
    std::optional<double> slope;
    double lift_above{0.};
    double lift_below{0.};
    // Whether a travel longer than retract_before_travel retracts, by the slicer or by the firmware.
    bool retracts{false};
    double retract_before_travel{0.};

    /**
     * @brief The lift of a retracted travel starting at the given Z, zero if the travel is not lifted.
     */
    double lift_at(const double z) const
    {
        if (!retracts || (lift_above > 0. && z < lift_above) || (lift_below > 0. && z > lift_below)) {
            return 0.;
        }
        return lift;
    }
};

/**
 * @brief What the configuration promises about the motion, see check_motion().
 */
struct MotionExpectations
{
    // In mm/min.
    double travel_feed_rate{0.};
    // Z of the first layer including z_offset, nothing is printed below it. None does not check the height of the
    // XY moves.
    std::optional<double> first_layer_z;
    // Indexed by the tool.
    std::vector<ToolLift> tools;
    // A tool changer parks the old tool and picks the new one, which then travels over the print. A single extruder
    // multi material printer changes the filament at the current position.
    bool is_tool_changer{false};
    // The object extrusions are at the Z of their layer. Not true for the spiral vase.
    bool is_planar{true};
    // Z hop of the firmware retraction, the firmware lifts by it on G10 and lowers on G11.
    double firmware_hop{0.};
    // The custom tool change G-code primes the new tool before its travel, e.g. at the cleaning station of the
    // CORE One INDX. The travel after the tool change is not retracted then, see #485.
    bool tool_change_gcode_primes{false};

    const ToolLift& tool(const int index) const
    {
        static const ToolLift no_lift;
        return index >= 0 && std::size_t(index) < tools.size() ? tools[index] : no_lift;
    }
};

template<class T>
T get_tool_value(const TestConfig& config, const std::size_t tool, const std::string& key)
{
    if (const std::optional<Domain::ConfigItem> value{config.tool.at(tool).overrides.get(key)}) {
        return value->get<T>();
    }
    return config.print.items.opt(key).get<T>();
}

MotionExpectations get_motion_expectations(const TestConfig& config)
{
    MotionExpectations expected;
    expected.travel_feed_rate = config.print.items.opt("travel_speed").get<double>() * 60.;
    expected.first_layer_z =
        config.print.items.opt("first_layer_height").get<FloatOrPercentage>().get_abs_value(1.)
        + config.printer.items.opt("z_offset").get<double>();
    expected.is_tool_changer =
        config.tool.size() > 1 && !config.printer.items.opt("single_extruder_multi_material").get<bool>();
    expected.is_planar = !config.print.items.opt("spiral_vase").get<bool>();

    const bool firmware_retraction{config.printer.items.opt("use_firmware_retraction").get<bool>()};
    for (std::size_t tool = 0; tool < config.tool.size(); ++tool) {
        ToolLift lift;
        const bool ramping{get_tool_value<bool>(config, tool, "travel_ramping_lift")};
        lift.lift = ramping ? get_tool_value<double>(config, tool, "travel_max_lift") :
                              get_tool_value<double>(config, tool, "retract_lift");
        const double slope_degrees{get_tool_value<double>(config, tool, "travel_slope")};
        if (ramping && slope_degrees > 0. && slope_degrees < 90.) {
            lift.slope = std::tan(slope_degrees * M_PI / 180.);
        }
        lift.lift_above = get_tool_value<double>(config, tool, "retract_lift_above");
        lift.lift_below = get_tool_value<double>(config, tool, "retract_lift_below");
        lift.retracts =
            firmware_retraction || get_tool_value<double>(config, tool, "retract_length") > 0.;
        lift.retract_before_travel = get_tool_value<double>(config, tool, "retract_before_travel");
        expected.tools.push_back(lift);
    }
    return expected;
}

/**
 * @brief Checks the invariants of the motion around tool changes, the wipe tower and the travels.
 *
 * The check models the position the way a printer does: G90 / G91, G92 on all axes, M82 / M83, the arcs G2 / G3,
 * the firmware retraction with an optional firmware Z hop. Homing, other G commands, the M commands moving the head
 * and commands of other letters (e.g. P0, parking a tool) make the position unknown. A tool change of a tool changer
 * makes the position and the feed rate unknown: it parks the old tool and picks the new one, the custom G-code may
 * move any axis and leave any feed rate active. A single extruder multi material printer changes the filament at the
 * current position. The custom G-code of the tests (between the custom G-code markers) moves the print head, but it
 * is not held to the invariants.
 *
 * - An extrusion starts at a known absolute XY and Z position. An object extrusion of a planar print starts and ends
 *   exactly at the Z of its layer. A wipe tower extrusion is above the bed and at most one layer above the current
 *   layer (the final purge). Before the first layer, the priming lines are at the first layer Z.
 * - An XY move starts and ends at a known absolute Z, not below the first layer Z including z_offset. Before the first
 *   extrusion, e.g. after the start G-code or before the priming, it is at least the travel lift of the tool above
 *   the first layer Z.
 * - An XY move runs at a feed rate chosen for it: either its own F, or the F of a previous generated XY move.
 *   A feed rate set by a retraction, a Z move or by custom G-code is inherited only if it is the travel feed rate,
 *   the G-code generator drops the F of a move when it is the same as the current one. An extrusion may also inherit
 *   the feed rate of a generated deretraction, which is the same as its own. The first XY move of a tool changer
 *   after a tool change runs exactly at the travel feed rate.
 * - The first travel of a tool changer after a tool change starts at an explicitly emitted Z at least the travel
 *   lift of the new tool above the print, i.e. above the last extrusion before the tool change and the previous
 *   layer. The tool changes priming the tools before the first layer are checked as well, except the first one.
 * - A travel between two extrusions which is longer than retract_before_travel, or which crosses a tool change of a
 *   tool changer, is retracted (the move inwards and the wipe before the retraction may stay unretracted) and stays at
 *   the travel height during each of its XY moves: at least the lift of the tool above the print. The print is the
 *   Z of the extrusion the travel starts from, and the previous layer. A ramping lift with a travel_slope may climb
 *   at that slope from the start of the travel, the rounding of the top of its ramp may stay below it by a quarter
 *   of the lift. After a tool change or custom G-code the travel does not know its distance from the start and has
 *   to be at the full lift. A travel inside the wipe tower is not checked: the moves between two points over the
 *   wipe tower (its extrusions, found by a first pass over the G-code) clear no print. A travel continuing from the
 *   wipe tower at its height climbs from there. The travels between the priming lines on the empty bed are not
 *   checked, the travel from the priming lines to the first layer is.
 */
/**
 * @brief Bounding box of the XY moves of the wipe tower extrusions.
 */
struct WipeTowerBox
{
    Vec2d min;
    Vec2d max;
};

class MotionChecker
{
public:
    explicit MotionChecker(const MotionExpectations& expected, const std::optional<WipeTowerBox>& wipe_tower = {})
        : m_expected{expected}
    {
        if (wipe_tower) {
            m_wipe_tower_min = wipe_tower->min;
            m_wipe_tower_max = wipe_tower->max;
        }
    }

    MotionCheck check(const std::string_view gcode)
    {
        GCodeReader parser;
        parser.parse_buffer(
            std::string{gcode},
            [this](GCodeReader&, const GCodeReader::GCodeLine& line)
            {
                ++m_line_number;
                this->process(line);
            }
        );
        return std::move(m_result);
    }

    /**
     * @brief Bounding box of the wipe tower extrusions seen by the check, none without a wipe tower.
     */
    std::optional<WipeTowerBox> get_wipe_tower() const
    {
        if ((m_wipe_tower_min.array() > m_wipe_tower_max.array()).any()) {
            return std::nullopt;
        }
        return WipeTowerBox{m_wipe_tower_min, m_wipe_tower_max};
    }

private:
    enum class FeedRate
    {
        unknown,
        set_for_xy,
        // Set by a generated move of the extruder only, i.e. a retraction or a deretraction.
        set_for_e,
        set_for_other_axis
    };

    struct TravelSegment
    {
        // Distance of the start and the end of the move from the start of the travel, none after a jump.
        std::optional<double> start_distance;
        std::optional<double> end_distance;
        // Physical Z, including the firmware hop.
        std::optional<double> start_z;
        std::optional<double> end_z;
        // Z of the print to clear.
        double reference_z{0.};
        // Z of the layer of the travel, the lift limits apply to it as in GCodeGenerator::travel_to().
        double layer_z{0.};
        // The move goes between two points over the wipe tower.
        bool is_over_wipe_tower{false};
        int tool{-1};
        std::size_t line_number{0};
        std::string line;
    };

    struct Travel
    {
        std::optional<double> start_z;
        int start_tool{-1};
        bool from_wipe_tower{false};
        // The priming before the first layer travels on the empty bed.
        bool from_priming{false};
        bool across_tool_change{false};
        double length{0.};
        bool has_unknown_length{false};
        // The length travelled before the retraction, e.g. the move inwards before the retraction.
        double unretracted_length{0.};
        bool has_unretracted_move_of_unknown_length{false};
        // The travel proper starts with the first XY move after the retraction, a wipe precedes it.
        bool is_retracted{false};
        // Distance from the start of the travel proper, none after a tool change or custom XY moves.
        std::optional<double> distance{0.};
        std::vector<TravelSegment> segments;
    };

    using Position = std::array<std::optional<double>, 3>;

    void add_violation(const MotionRule rule, const GCodeReader::GCodeLine& line, std::string reason)
    {
        m_result.violations.push_back({rule, m_line_number, line.raw(), std::move(reason)});
    }

    std::optional<double> physical_z(const std::optional<double>& z) const
    {
        if (!z) {
            return std::nullopt;
        }
        return *z + (m_is_firmware_retracted ? m_expected.firmware_hop : 0.);
    }

    double print_z(const std::optional<double>& z) const
    {
        return std::max(z.value_or(0.), m_previous_layer_z.value_or(0.));
    }

    void forget_position()
    {
        m_position.fill(std::nullopt);
        m_feed_rate = FeedRate::unknown;
        if (m_travel) {
            m_travel->distance = std::nullopt;
        }
    }

    void process_comment(const std::string_view comment)
    {
        if (comment.find(custom_gcode_start) != std::string_view::npos) {
            m_is_custom = true;
        } else if (comment.find(custom_gcode_end) != std::string_view::npos) {
            m_is_custom = false;
        } else if (boost::starts_with(comment, "LAYER_CHANGE")) {
            m_is_printing = true;
        } else if (boost::starts_with(comment, "Z:")) {
            const double z{std::atof(std::string{comment.substr(2)}.c_str())};
            m_previous_layer_z = m_layer_z;
            if (m_previous_layer_z && z < *m_previous_layer_z - EPSILON) {
                // The next object of a sequential print starts on the bed.
                m_previous_layer_z = std::nullopt;
                if (m_travel) {
                    // The generator plans the travel to the next object from the origin of its first layer.
                    m_travel->distance = 0.;
                }
            }
            m_layer_z      = z;
            m_layer_height = 0.;
        } else if (boost::starts_with(comment, "HEIGHT:")) {
            m_layer_height =
                std::max(m_layer_height, std::atof(std::string{comment.substr(7)}.c_str()));
        } else if (boost::starts_with(comment, "TYPE:")) {
            m_is_wipe_tower = comment.substr(5) == "Wipe tower";
        }
    }

    void change_tool(const int tool)
    {
        if (m_expected.is_tool_changer) {
            m_tool_change_z = m_extrusion_z;
            forget_position();
        } else {
            // The filament changes at the current position.
            m_feed_rate = FeedRate::unknown;
        }
        if (m_travel) {
            m_travel->across_tool_change = true;
        }
        m_is_after_tool_change = m_has_selected_tool;
        m_has_selected_tool    = true;
        m_tool                 = tool;
    }

    void set_position(const GCodeReader::GCodeLine& line)
    {
        const bool has_xyz{line.has_x() || line.has_y() || line.has_z()};
        if (line.has_e()) {
            m_e = line.e();
        }
        if (!has_xyz && line.has_e()) {
            return;
        }
        // G92 without coordinates sets all of them to zero.
        const std::array<bool, 3> has{line.has_x() || !has_xyz, line.has_y() || !has_xyz, line.has_z() || !has_xyz};
        const std::array<float, 3> value{line.x(), line.y(), line.z()};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            if (has[axis]) {
                m_offset[axis] = m_position[axis] ?
                    std::optional<double>{*m_position[axis] - (has_xyz ? value[axis] : 0.)} :
                    std::nullopt;
            }
        }
    }

    void home(const GCodeReader::GCodeLine& line)
    {
        const bool has_xyz{line.has_x() || line.has_y() || line.has_z()};
        const std::array<bool, 3> has{line.has_x(), line.has_y(), line.has_z()};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            if (!has_xyz || has[axis]) {
                m_position[axis] = std::nullopt;
                m_offset[axis]   = 0.;
            }
        }
        m_feed_rate = FeedRate::unknown;
        if (m_travel) {
            m_travel->distance = std::nullopt;
        }
    }

    void process(const GCodeReader::GCodeLine& line)
    {
        const std::string_view cmd{line.cmd()};
        if (cmd.empty()) {
            this->process_comment(line.comment());
            return;
        }

        const char letter{char(std::toupper(static_cast<unsigned char>(cmd.front())))};
        int code{-1};
        const auto [code_end, error]{std::from_chars(cmd.data() + 1, cmd.data() + cmd.size(), code)};
        const bool has_code{error == std::errc{} && code_end == cmd.data() + cmd.size()};

        if (letter == 'T' && has_code) {
            this->change_tool(code);
            return;
        }
        if (letter == 'G' && has_code) {
            switch (code) {
            case 0:
            case 1:
            case 2:
            case 3:
                this->move(line, code >= 2, code == 3);
                return;
            case 4: // Dwell.
            case 17: // Arc plane.
            case 18:
            case 19:
            case 21: // Millimeters.
                return;
            case 10:
            case 11:
                m_is_firmware_retracted = code == 10;
                return;
            case 28:
                this->home(line);
                return;
            case 90:
            case 91:
                m_is_relative_xyz = code == 91;
                return;
            case 92:
                this->set_position(line);
                return;
            default:
                // Probing, parking, cleaning, ...
                this->forget_position();
                return;
            }
        }
        if (letter == 'M' && has_code) {
            switch (code) {
            case 82:
            case 83:
                m_is_relative_e = code == 83;
                return;
            case 0: // Stop, the user may move the print head.
            case 1:
            case 25: // Pause.
            case 125: // Park.
            case 226: // Pause.
            case 600: // Filament change.
            case 601: // Pause.
            case 701: // Load filament.
            case 702: // Unload filament.
                this->forget_position();
                return;
            default:
                return;
            }
        }
        // E.g. P0 parking the tool of a tool changer.
        this->forget_position();
    }

    std::optional<double>
    new_coordinate(const std::size_t axis, const bool has, const double value) const
    {
        if (!has) {
            return m_position[axis];
        }
        if (m_is_relative_xyz) {
            return m_position[axis] ? std::optional<double>{*m_position[axis] + value} : std::nullopt;
        }
        return m_offset[axis] ? std::optional<double>{value + *m_offset[axis]} : std::nullopt;
    }

    void move(const GCodeReader::GCodeLine& line, const bool is_arc, const bool is_ccw)
    {
        const Position new_position{
            new_coordinate(0, line.has_x(), line.x()),
            new_coordinate(1, line.has_y(), line.y()),
            new_coordinate(2, line.has_z(), line.z())
        };
        const auto moves{
            [](const bool has, const std::optional<double>& from, const std::optional<double>& to)
            { return has && (!from || !to || std::abs(*to - *from) > EPSILON); }
        };
        const bool moves_xy{
            moves(line.has_x(), m_position[0], new_position[0])
            || moves(line.has_y(), m_position[1], new_position[1])
            // A full circle.
            || (is_arc && (line.has('I') || line.has('J') || line.has('R')))
        };

        std::optional<double> xy_distance;
        if (m_position[0] && m_position[1] && new_position[0] && new_position[1]) {
            const Vec2d start{*m_position[0], *m_position[1]};
            const Vec2d end{*new_position[0], *new_position[1]};
            xy_distance = (end - start).norm();
            if (is_arc) {
                float i{0.f};
                float j{0.f};
                float radius{0.f};
                if (line.has_value('R', radius)) {
                    xy_distance = Geometry::ArcWelder::arc_length(start, end, double(radius));
                } else {
                    line.has_value('I', i);
                    line.has_value('J', j);
                    xy_distance = Geometry::ArcWelder::arc_length(
                        start, end, Vec2d{start + Vec2d{i, j}}, is_ccw
                    );
                }
            }
        }

        double e_distance{0.};
        if (line.has_e()) {
            e_distance = m_is_relative_e ? line.e() : line.e() - m_e;
            m_e        = m_is_relative_e ? m_e : line.e();
        }
        const bool is_extrusion{moves_xy && e_distance > 0.};
        const std::optional<double> effective_feed_rate{
            line.has_f() ? std::optional<double>{line.f()} : m_feed_rate_value
        };

        if (moves_xy && !m_is_custom) {
            this->check_feed_rate(line, is_extrusion);
            this->check_known_z(line, new_position[2]);
            this->check_xy_move_height(line, is_extrusion, new_position[2]);
            if (m_is_after_tool_change) {
                this->check_first_move_after_tool_change(line, is_extrusion, effective_feed_rate);
            }
        }
        if (is_extrusion && !m_is_custom) {
            this->check_extrusion(line, new_position);
        }

        // Custom extrusions, e.g. a purge of the tool change G-code, do not end a travel.
        if (is_extrusion && !m_is_custom) {
            if (m_travel) {
                this->finish_travel(*m_travel, m_is_wipe_tower, line);
            }
            m_travel                  = Travel{};
            m_travel->start_z         = new_position[2];
            m_travel->start_tool      = m_tool;
            m_travel->from_wipe_tower = m_is_wipe_tower;
            m_travel->from_priming    = !m_is_printing;
        } else if (m_travel && moves_xy) {
            this->add_travel_move(line, new_position, xy_distance, e_distance);
        }

        if (is_extrusion && !m_is_custom) {
            m_extrusion_z = new_position[2];
            // The priming lines are not a part of the wipe tower.
            if (m_is_wipe_tower && m_is_printing && m_position[0] && m_position[1] && new_position[0]
                && new_position[1])
            {
                const Vec2d start{*m_position[0], *m_position[1]};
                const Vec2d end{*new_position[0], *new_position[1]};
                m_wipe_tower_min = m_wipe_tower_min.cwiseMin(start).cwiseMin(end);
                m_wipe_tower_max = m_wipe_tower_max.cwiseMax(start).cwiseMax(end);
            }
        }
        if (e_distance < 0.) {
            m_is_retracted = true;
        } else if (e_distance > 0.) {
            m_is_retracted = false;
        }
        m_position = new_position;
        if (line.has_f()) {
            const bool is_xy_feed_rate{
                !m_is_custom && (line.has_x() || line.has_y() || (!line.has_e() && !line.has_z()))
            };
            const bool is_e_feed_rate{!m_is_custom && line.has_e() && !line.has_x() && !line.has_y() && !line.has_z()};
            m_feed_rate = is_xy_feed_rate ? FeedRate::set_for_xy :
                is_e_feed_rate            ? FeedRate::set_for_e :
                                            FeedRate::set_for_other_axis;
            m_feed_rate_value = line.f();
        }
    }

    void check_feed_rate(const GCodeReader::GCodeLine& line, const bool is_extrusion)
    {
        ++m_result.checked[MotionRule::feed_rate];
        const bool is_travel_feed_rate{
            m_feed_rate != FeedRate::unknown && m_feed_rate_value
            && is_approx(*m_feed_rate_value, m_expected.travel_feed_rate)
        };
        // The generator drops the F of an extrusion when the deretraction before it left the same one.
        const bool is_deretraction_feed_rate{is_extrusion && m_feed_rate == FeedRate::set_for_e};
        if (!line.has_f() && m_feed_rate != FeedRate::set_for_xy && !is_travel_feed_rate
            && !is_deretraction_feed_rate)
        {
            this->add_violation(
                MotionRule::feed_rate,
                line,
                m_feed_rate == FeedRate::unknown ?
                    "XY move at an unknown feed rate" :
                    "XY move at the feed rate of a retraction, a Z move or custom G-code"
            );
        }
    }

    void check_known_z(const GCodeReader::GCodeLine& line, const std::optional<double>& end_z)
    {
        ++m_result.checked[MotionRule::xy_move_at_unknown_z];
        if (!m_position[2] || !end_z) {
            this->add_violation(
                MotionRule::xy_move_at_unknown_z,
                line,
                m_position[2] ? "XY move to an unknown Z" : "XY move from an unknown Z"
            );
        }
    }

    void check_xy_move_height(
        const GCodeReader::GCodeLine& line,
        const bool is_extrusion,
        const std::optional<double>& end_z
    )
    {
        const std::optional<double> start_z{this->physical_z(m_position[2])};
        if (!m_has_moved_xy) {
            m_has_moved_xy           = true;
            m_result.first_xy_move_z = start_z;
        }
        if (!m_expected.first_layer_z || !start_z || !end_z) {
            return;
        }

        // Before the first extrusion, the print head comes from an unknown height, nothing is printed yet.
        const bool is_start{!m_extrusion_z && !is_extrusion};
        const double height{
            *m_expected.first_layer_z
            + (is_start ? m_expected.tool(m_tool).lift_at(*m_expected.first_layer_z) : 0.)
        };
        ++m_result.checked[MotionRule::xy_move_height];
        const double z{std::min(*start_z, *this->physical_z(end_z))};
        if (z < height - tolerance) {
            std::ostringstream reason;
            reason
                << "XY move at Z"
                << z
                << " below "
                << (is_start ? "the travel height Z" : "the first layer Z")
                << height;
            this->add_violation(MotionRule::xy_move_height, line, reason.str());
        }
    }

    void check_first_move_after_tool_change(
        const GCodeReader::GCodeLine& line,
        const bool is_extrusion,
        const std::optional<double>& effective_feed_rate
    )
    {
        m_is_after_tool_change = false;
        if (!m_expected.is_tool_changer || is_extrusion) {
            // If the new tool extrudes first, it did not travel anywhere.
            return;
        }

        m_result.feed_rates_after_tool_change.push_back(effective_feed_rate);
        ++m_result.checked[MotionRule::feed_rate];
        if (!effective_feed_rate || !is_approx(*effective_feed_rate, m_expected.travel_feed_rate)) {
            std::ostringstream reason;
            reason
                << "the first XY move after the tool change runs at "
                << (effective_feed_rate ? "F" + std::to_string(*effective_feed_rate) : "an unknown feed rate")
                << ", not at the travel feed rate F"
                << m_expected.travel_feed_rate;
            this->add_violation(MotionRule::feed_rate, line, reason.str());
        }

        if (!m_tool_change_z) {
            return;
        }
        const double reference_z{this->print_z(m_tool_change_z)};
        const double lift{m_expected.tool(m_tool).lift_at(reference_z)};
        ++m_result.checked[MotionRule::lift_after_tool_change];
        const std::optional<double> z{this->physical_z(m_position[2])};
        if (!z || *z < reference_z + lift - tolerance) {
            std::ostringstream reason;
            reason
                << "travel after the tool change, printing at Z"
                << reference_z
                << ", starts at "
                << (z ? "Z" + std::to_string(*z) : std::string{"an unknown Z"})
                << " below Z"
                << reference_z + lift;
            this->add_violation(MotionRule::lift_after_tool_change, line, reason.str());
        }
    }

    void check_extrusion(const GCodeReader::GCodeLine& line, const Position& new_position)
    {
        ++m_result.checked[MotionRule::extrusion_position];
        if (!m_position[0] || !m_position[1]) {
            this->add_violation(MotionRule::extrusion_position, line, "extrusion from an unknown XY position");
        }
        if (!m_position[2] || !new_position[2]) {
            this->add_violation(MotionRule::extrusion_position, line, "extrusion at an unknown Z");
            return;
        }
        const double start_z{*m_position[2]};
        const double end_z{*new_position[2]};
        bool is_wrong{false};
        if (!m_is_printing) {
            // The priming lines.
            if (!m_expected.first_layer_z) {
                return;
            }
            is_wrong = std::abs(start_z - *m_expected.first_layer_z) > tolerance
                || std::abs(end_z - *m_expected.first_layer_z) > tolerance;
        } else if (!m_layer_z) {
            return;
        } else if (m_is_wipe_tower) {
            // The final purge may print the next layer of the wipe tower above the last layer. Without the sparse
            // layers, the wipe tower may be lower than the print.
            is_wrong = std::min(start_z, end_z) <= 0.
                || std::max(start_z, end_z) > *m_layer_z + m_layer_height + tolerance;
        } else if (m_expected.is_planar) {
            is_wrong = std::abs(start_z - *m_layer_z) > tolerance || std::abs(end_z - *m_layer_z) > tolerance;
        } else {
            is_wrong = std::min(start_z, end_z) < *m_layer_z - m_layer_height - tolerance
                || std::max(start_z, end_z) > *m_layer_z + tolerance;
        }
        if (is_wrong) {
            std::ostringstream reason;
            reason
                << "extrusion from Z"
                << start_z
                << " to Z"
                << end_z
                << (!m_is_printing      ? " of the priming lines at Z" :
                        m_is_wipe_tower ? " on the wipe tower layer at Z" :
                                          " on the layer at Z")
                << (m_is_printing ? *m_layer_z : *m_expected.first_layer_z);
            this->add_violation(MotionRule::extrusion_position, line, reason.str());
        }
    }

    bool is_over_wipe_tower(const Vec2d& point) const
    {
        constexpr double margin{1.};
        return (point.array() >= m_wipe_tower_min.array() - margin).all()
            && (point.array() <= m_wipe_tower_max.array() + margin).all();
    }

    void add_travel_move(
        const GCodeReader::GCodeLine& line,
        const Position& new_position,
        const std::optional<double>& xy_distance,
        const double e_distance
    )
    {
        Travel& travel{*m_travel};
        if (m_is_custom) {
            // The generator plans its travel from where it believes the print head is.
            travel.distance = std::nullopt;
            if (xy_distance) {
                travel.length += *xy_distance;
            } else {
                travel.has_unknown_length = true;
            }
            return;
        }

        const bool was_retracted{m_is_retracted || m_is_firmware_retracted};
        if (e_distance < 0.) {
            // A wipe, it retracts while it moves over the last extrusion.
            return;
        }
        if (!was_retracted) {
            if (xy_distance) {
                if (!(m_position[0] && m_position[1] && is_over_wipe_tower({*m_position[0], *m_position[1]})
                      && is_over_wipe_tower({*new_position[0], *new_position[1]})))
                {
                    travel.unretracted_length += *xy_distance;
                }
            } else {
                travel.has_unretracted_move_of_unknown_length = true;
            }
        }
        if (xy_distance) {
            travel.length += *xy_distance;
        } else {
            travel.has_unknown_length = true;
        }

        if (!travel.is_retracted && was_retracted) {
            travel.is_retracted = true;
        }
        if (!travel.is_retracted) {
            // The move inwards before the retraction.
            return;
        }

        if (m_position[0] && m_position[1] && this->is_over_wipe_tower({*m_position[0], *m_position[1]})
            && m_position[2] && *this->physical_z(m_position[2]) < m_layer_z.value_or(0.) + tolerance)
        {
            // The generator plans the rest of the travel from the wipe tower, at the height of the wipe tower.
            travel.distance = 0.;
        }

        TravelSegment segment;
        segment.start_distance = travel.distance;
        if (travel.distance && xy_distance) {
            travel.distance = *travel.distance + *xy_distance;
        } else {
            travel.distance = std::nullopt;
        }
        segment.end_distance = travel.distance;
        segment.start_z      = this->physical_z(m_position[2]);
        segment.end_z        = this->physical_z(new_position[2]);
        segment.reference_z  = this->print_z(travel.start_z);
        segment.layer_z      = m_layer_z.value_or(segment.reference_z);
        segment.tool         = m_tool;
        segment.line_number  = m_line_number;
        segment.line         = line.raw();
        const bool ends_over_wipe_tower{
            new_position[0] && new_position[1] && this->is_over_wipe_tower({*new_position[0], *new_position[1]})
        };
        segment.is_over_wipe_tower = ends_over_wipe_tower && m_position[0] && m_position[1]
            && this->is_over_wipe_tower({*m_position[0], *m_position[1]});
        travel.segments.push_back(std::move(segment));
    }

    /**
     * @brief The lowest Z allowed at the given distance from the start of the travel.
     */
    double get_travel_height(const TravelSegment& segment, const std::optional<double>& distance) const
    {
        const ToolLift& tool{m_expected.tool(segment.tool)};
        const double lift{tool.lift_at(segment.layer_z)};
        if (!tool.slope || !distance) {
            return segment.reference_z + lift;
        }
        const double slope_end{lift / *tool.slope};
        // The ramp is rounded at its top, see ElevatedTravelFormula.
        const double rounding{*distance < 2. * slope_end ? lift / 4. : 0.};
        return segment.reference_z + std::min(lift, *distance * *tool.slope) - rounding;
    }

    void finish_travel(const Travel& finished, const bool to_wipe_tower, const GCodeReader::GCodeLine& line)
    {
        if ((finished.from_priming && !m_is_printing)
            || (finished.from_wipe_tower && to_wipe_tower && !finished.across_tool_change))
        {
            // The travels between the priming lines and inside the wipe tower.
            return;
        }
        const bool is_across_tool_change{finished.across_tool_change && m_expected.is_tool_changer};
        const double retract_before_travel{m_expected.tool(finished.start_tool).retract_before_travel};
        if (!is_across_tool_change
            && !finished.has_unknown_length
            && finished.length <= retract_before_travel + travel_length_margin)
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
        ++m_result.checked[rule];

        std::ostringstream travel_description;
        travel_description << "the travel of " << finished.length << " mm ending here";
        const bool is_primed_by_tool_change{is_across_tool_change && m_expected.tool_change_gcode_primes};
        if (m_expected.tool(finished.start_tool).retracts && !is_primed_by_tool_change
            && (finished.has_unretracted_move_of_unknown_length
                || finished.unretracted_length > travel_length_margin))
        {
            std::ostringstream reason;
            reason << travel_description.str() << " is not retracted for " << finished.unretracted_length << " mm";
            this->add_violation(rule, line, reason.str());
        }

        for (const TravelSegment& segment : finished.segments) {
            if (segment.is_over_wipe_tower) {
                continue;
            }
            constexpr int samples{8};
            for (int sample = 0; sample <= samples; ++sample) {
                const double t{double(sample) / samples};
                std::optional<double> distance;
                if (segment.start_distance && segment.end_distance) {
                    distance = *segment.start_distance + t * (*segment.end_distance - *segment.start_distance);
                }
                const double travel_height{this->get_travel_height(segment, distance)};
                std::optional<double> z;
                if (segment.start_z && segment.end_z) {
                    z = *segment.start_z + t * (*segment.end_z - *segment.start_z);
                }
                if (!z || *z < travel_height - tolerance) {
                    std::ostringstream reason;
                    reason
                        << travel_description.str()
                        << " moves at "
                        << (z ? "Z" + std::to_string(*z) : std::string{"an unknown Z"})
                        << ", below the travel height Z"
                        << travel_height
                        << " over the print at Z"
                        << segment.reference_z
                        << ", on line "
                        << segment.line_number
                        << " \""
                        << segment.line
                        << "\"";
                    this->add_violation(rule, line, reason.str());
                    break;
                }
            }
        }
    }

    // Margin over retract_before_travel for travels which surely retract.
    static constexpr double travel_length_margin{1.};
    static constexpr double tolerance{1e-3};

    const MotionExpectations& m_expected;
    MotionCheck m_result;
    std::size_t m_line_number{0};

    // Physical position, none if unknown.
    Position m_position;
    // Physical position minus the G-code coordinate, set by G92.
    Position m_offset{0., 0., 0.};
    bool m_is_relative_xyz{false};
    bool m_is_relative_e{false};
    double m_e{0.};
    bool m_is_retracted{false};
    bool m_is_firmware_retracted{false};
    FeedRate m_feed_rate{FeedRate::unknown};
    std::optional<double> m_feed_rate_value;
    bool m_is_custom{false};

    std::optional<double> m_layer_z;
    std::optional<double> m_previous_layer_z;
    double m_layer_height{0.};
    bool m_is_wipe_tower{false};
    // Before the first layer, the tools are primed outside of the print.
    bool m_is_printing{false};
    // The first tool is active until a tool is selected, a single extruder print selects none.
    int m_tool{0};
    bool m_has_selected_tool{false};
    bool m_is_after_tool_change{false};
    bool m_has_moved_xy{false};
    // Z of the last extrusion, the height of the print the travel after a tool change has to clear.
    std::optional<double> m_extrusion_z;
    std::optional<double> m_tool_change_z;
    std::optional<Travel> m_travel;
    // Bounding box of the wipe tower extrusions, the moves inside it do not travel over the print.
    Vec2d m_wipe_tower_min{Vec2d::Constant(std::numeric_limits<double>::max())};
    Vec2d m_wipe_tower_max{Vec2d::Constant(std::numeric_limits<double>::lowest())};
};

MotionCheck check_motion(const std::string_view gcode, const MotionExpectations& expected)
{
    // The first pass finds the wipe tower, the travels to it before its first extrusion know it then.
    MotionChecker first_pass{expected};
    first_pass.check(gcode);
    return MotionChecker{expected, first_pass.get_wipe_tower()}.check(gcode);
}

/**
 * @brief The first violations, one per line, for the message of a failed check.
 */
std::string describe_violations(const MotionCheck& check)
{
    constexpr std::size_t reported_violations{20};
    std::ostringstream description;
    for (std::size_t index = 0; index < std::min(check.violations.size(), reported_violations); ++index) {
        description << check.violations[index] << "\n";
    }
    return description.str();
}

/**
 * @brief Writes the G-code to the directory given by the MOTION_DUMP_DIR environment variable, if set.
 */
void dump_gcode(const std::string& name, const std::string& gcode)
{
    const char* const directory{std::getenv("MOTION_DUMP_DIR")};
    if (directory == nullptr) {
        return;
    }
    std::string file_name{name};
    for (char& character : file_name) {
        if (!std::isalnum(static_cast<unsigned char>(character))) {
            character = '-';
        }
    }
    std::ofstream{std::filesystem::path{directory} / (file_name + ".gcode")} << gcode;
}

/**
 * @brief The models of the motion tests. Low objects keep the configuration matrix fast, they still have a first,
 * a last and middle layers.
 */
enum class Fixture
{
    // Two cubes of the same height, each printed by its own tool.
    two_cubes,
    // The second tool finishes its cube earlier.
    unequal_cubes,
    // The second tool prints the bottom and the top of its object, the first one the middle.
    intermittent_tool,
    // The second tool prints only a band at the top of its object, above several millimeters of single tool
    // layers.
    late_tool_band,
    // One cube printed by one tool.
    single_cube,
    // Two cubes printed by one tool one after the other.
    sequential_cubes,
    // A pyramid, its layers start at different points.
    pyramid
};

std::string_view to_string(const Fixture fixture)
{
    switch (fixture) {
    case Fixture::two_cubes:
        return "two cubes";
    case Fixture::unequal_cubes:
        return "unequal cubes";
    case Fixture::intermittent_tool:
        return "intermittent tool";
    case Fixture::late_tool_band:
        return "late tool band";
    case Fixture::single_cube:
        return "single cube";
    case Fixture::sequential_cubes:
        return "sequential cubes";
    case Fixture::pyramid:
        return "pyramid";
    }
    return "unknown fixture";
}

std::string slice_fixture(const TestConfig& config, const Fixture fixture)
{
    constexpr double height{3.};
    switch (fixture) {
    case Fixture::two_cubes:
        return slice_two_cubes_with_different_extruders(config, height);
    case Fixture::unequal_cubes:
        return slice_boxes(config, {{{0., 0., height, 1}}, {{40., 0., 1.4, 2}}});
    case Fixture::intermittent_tool:
        return slice_boxes(
            config, {{{0., 0., height, 1}}, {{40., 0., 1., 2}, {40., 1., 1., 1}, {40., 2., 1., 2}}}
        );
    case Fixture::late_tool_band:
        return slice_boxes(config, {{{0., 0., 6., 1}}, {{40., 0., 4., 1}, {40., 4., 1., 2}}});
    case Fixture::single_cube:
        return slice_boxes(config, {{{0., 0., height, 1}}});
    case Fixture::sequential_cubes:
        return slice_boxes(config, {{{0., 0., height, 1}}, {{40., 0., height, 1}}});
    case Fixture::pyramid: {
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        add_volume(object, Test::mesh(Test::TestMesh::pyramid, Vec3d::Zero(), Vec3d{1., 1., 0.25}));
        object->add_instance();
        ensure_on_bed(*object);
        return slice_model(model, config);
    }
    }
    return {};
}

MotionCheck check_fixture_motion(const TestConfig& config, const Fixture fixture, const std::string& name = {})
{
    INFO(name);
    const std::string gcode{slice_fixture(config, fixture)};
    if (!name.empty()) {
        dump_gcode(name, gcode);
    }
    return check_motion(gcode, get_motion_expectations(config));
}

MotionCheck check_two_cubes_motion(const TestConfig& config, const std::string& name = {})
{
    return check_fixture_motion(config, Fixture::two_cubes, name);
}

void require_safe_motion(const TestConfig& config, const Fixture fixture = Fixture::two_cubes)
{
    const MotionCheck check{check_fixture_motion(config, fixture)};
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
    // Homing leaves the print head at an unknown position.
    config.printer.items.opt("start_gcode").set(custom_gcode({"G28"}));
    config.printer.items.opt("end_gcode").set(custom_gcode({"M84"}));

    return config;
}

TestConfig single_tool_config()
{
    TestConfig config{1};

    config.printer.items.opt("use_relative_e_distances").set(true);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("travel_speed").set(250.);
    config.printer.items.opt("start_gcode").set(custom_gcode({"G28"}));
    config.printer.items.opt("end_gcode").set(custom_gcode({"M84"}));
    // Short travels between the layers of the pyramid retract as well.
    config.print.items.opt("retract_before_travel").set(0.1);

    return config;
}

/**
 * @brief The travel lift of a configuration of the motion matrix.
 */
enum class Lift
{
    none,
    plain,
    // A ramping lift with travel_slope 0, i.e. a vertical one.
    ramping_vertical,
    ramping_sloped
};

std::string_view to_string(const Lift lift)
{
    switch (lift) {
    case Lift::none:
        return "no lift";
    case Lift::plain:
        return "lift";
    case Lift::ramping_vertical:
        return "vertical ramping lift";
    case Lift::ramping_sloped:
        return "sloped ramping lift";
    }
    return "unknown lift";
}

void set_lift(TestConfig& config, const Lift lift)
{
    if (lift == Lift::plain) {
        config.print.items.opt("retract_lift").set(0.6);
    } else if (lift == Lift::ramping_vertical || lift == Lift::ramping_sloped) {
        config.print.items.opt("travel_ramping_lift").set(true);
        config.print.items.opt("travel_max_lift").set(1.5);
        config.print.items.opt("travel_slope").set(lift == Lift::ramping_sloped ? 30. : 0.);
    }
}

enum class Retraction
{
    slicer,
    firmware,
    // Zero retraction length.
    none
};

std::string_view to_string(const Retraction retraction)
{
    switch (retraction) {
    case Retraction::slicer:
        return "slicer retraction";
    case Retraction::firmware:
        return "firmware retraction";
    case Retraction::none:
        return "no retraction";
    }
    return "unknown retraction";
}

void set_retraction(TestConfig& config, const Retraction retraction)
{
    if (retraction == Retraction::firmware) {
        // The firmware ignores the retraction length.
        config.printer.items.opt("use_firmware_retraction").set(true);
        config.print.items.opt("retract_length").set(0.);
    } else if (retraction == Retraction::none) {
        config.print.items.opt("retract_length").set(0.);
    }
}

/**
 * @brief One configuration of the multi tool motion matrix.
 */
struct MotionVariant
{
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
    Retraction retraction;
    bool absolute_e;
    bool custom_gcode_with_relative_moves;
    Machine machine;
    Fixture fixture{Fixture::two_cubes};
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
    return stream
        << to_string(variant.fixture)
        << ", "
        << to_string(variant.machine)
        << ", "
        << (variant.cyclic_ordering ? "cyclic" : "optimized")
        << " ordering, "
        << (variant.wipe_tower ? "wipe tower" : "no wipe tower")
        << (variant.ramming ? " with ramming" : "")
        << ", "
        << to_string(variant.lift)
        << ", "
        << to_string(variant.retraction)
        << ", "
        << (variant.absolute_e ? "absolute E" : "relative E")
        << (variant.custom_gcode_with_relative_moves ? ", custom G-code with relative moves" : "");
}

TestConfig motion_config(const MotionVariant& variant)
{
    using Machine = MotionVariant::Machine;

    TestConfig config{tool_changer_config(variant.wipe_tower)};
    config.print.items.opt("toolchange_ordering")
        .set(
            variant.cyclic_ordering ? Domain::ToolChangeOrderingType::Cyclic :
                                      Domain::ToolChangeOrderingType::Optimized
        );
    for (auto& filament_settings : config.filament) {
        filament_settings.items.opt("filament_multitool_ramming").set(variant.ramming);
    }
    set_lift(config, variant.lift);
    set_retraction(config, variant.retraction);
    config.printer.items.opt("use_relative_e_distances").set(!variant.absolute_e);
    if (variant.custom_gcode_with_relative_moves) {
        config.printer.items.opt("start_gcode").set(custom_gcode({"G28", "G91", "G1 Z5 F600", "G90"}));
        config.printer.items.opt("end_gcode")
            .set(custom_gcode({"G91", "G1 Z10 F600", "G90", "G1 X0 Y200 F3000", "M84"}));
        config.printer.items.opt("toolchange_gcode")
            .set(
                custom_gcode({"G91", "G1 Z1 F300", "G90", "G1 F600"}) + "T[next_extruder] ; "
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
    using Machine = MotionVariant::Machine;

    std::vector<MotionVariant> variants;
    const auto add_variants{[&](const Fixture fixture, const bool full) {
        for (const Machine machine :
             {Machine::tool_changer, Machine::tool_changer_with_offsets, Machine::single_extruder_multi_material})
        {
            for (const bool wipe_tower : {false, true}) {
                for (const bool ramming : {false, true}) {
                    // Multi-tool ramming applies to a tool changer with a wipe tower.
                    if (ramming && (!wipe_tower || machine == Machine::single_extruder_multi_material)) {
                        continue;
                    }
                    for (const bool absolute_e : {false, true}) {
                        // The wipe tower requires relative extrusion distances.
                        if ((absolute_e && wipe_tower) || (absolute_e && !full)) {
                            continue;
                        }
                        for (const bool cyclic_ordering : {false, true}) {
                            for (const Lift lift :
                                 {Lift::none, Lift::plain, Lift::ramping_vertical, Lift::ramping_sloped})
                            {
                                for (const Retraction retraction : {Retraction::slicer, Retraction::firmware}) {
                                    if (retraction == Retraction::firmware && !full) {
                                        continue;
                                    }
                                    for (const bool custom_gcode : {false, true}) {
                                        if (custom_gcode && !full) {
                                            continue;
                                        }
                                        variants.push_back(
                                            {cyclic_ordering,
                                             wipe_tower,
                                             ramming,
                                             lift,
                                             retraction,
                                             absolute_e,
                                             custom_gcode,
                                             machine,
                                             fixture}
                                        );
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }};
    add_variants(Fixture::two_cubes, true);
    add_variants(Fixture::unequal_cubes, false);
    add_variants(Fixture::intermittent_tool, false);
    return variants;
}

/**
 * @brief A value of a bundled printer profile, see read_bundled_value().
 */
struct BundledValue
{
    std::string file;
    std::string variant_id;
    std::string key;
};

/**
 * @brief Reads a value of a variant of a bundled Prusa Research profile.
 *
 * Supports the subset of YAML the profiles use for the values: plain scalars and literal block scalars.
 */
std::optional<std::string> read_bundled_value(const BundledValue& value)
{
    const std::filesystem::path path{
        std::filesystem::path{TEST_DATA_DIR} / ".." / ".." / "resources" / "presets" / "prusa-research-fff"
        / "PrusaResearch" / value.file
    };
    std::ifstream file{path};
    REQUIRE(file.good());
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) {
        lines.push_back(line);
    }
    const auto indentation{[](const std::string& line) { return line.find_first_not_of(' '); }};

    // The keys of the variant are at the indentation of its id.
    const auto id_line{std::find_if(lines.begin(), lines.end(), [&](const std::string& line) {
        return boost::trim_copy(line) == "id: " + value.variant_id
            || boost::trim_copy(line) == "- id: " + value.variant_id;
    })};
    REQUIRE(id_line != lines.end());
    const std::size_t variant_indentation{
        boost::starts_with(boost::trim_copy(*id_line), "-") ? indentation(*id_line) + 2 : indentation(*id_line)
    };
    auto line{std::next(id_line)};
    for (; line != lines.end() && (boost::trim_copy(*line).empty() || indentation(*line) >= variant_indentation);
         ++line)
    {
        if (indentation(*line) == variant_indentation && boost::trim_copy(*line) == "values:") {
            break;
        }
    }
    if (line == lines.end() || boost::trim_copy(*line) != "values:") {
        return std::nullopt;
    }

    const std::size_t value_indentation{variant_indentation + 2};
    const std::string key_prefix{value.key + ":"};
    for (++line; line != lines.end(); ++line) {
        const std::string trimmed{boost::trim_copy(*line)};
        if (trimmed.empty() || trimmed.front() == '#') {
            continue;
        }
        if (indentation(*line) < value_indentation) {
            break;
        }
        if (indentation(*line) != value_indentation || !boost::starts_with(trimmed, key_prefix)) {
            continue;
        }
        const std::string scalar{boost::trim_copy(trimmed.substr(key_prefix.size()))};
        if (!boost::starts_with(scalar, "|")) {
            return scalar;
        }
        // A literal block scalar, its lines are indented more than the key.
        std::string block;
        std::optional<std::size_t> block_indentation;
        for (++line; line != lines.end(); ++line) {
            if (boost::trim_copy(*line).empty()) {
                block += "\n";
                continue;
            }
            if (indentation(*line) <= value_indentation) {
                break;
            }
            if (!block_indentation) {
                block_indentation = indentation(*line);
            }
            block += line->substr(std::min(*block_indentation, indentation(*line))) + "\n";
        }
        return block;
    }
    return std::nullopt;
}

/**
 * @brief Applies the travel and retraction settings of a bundled tool profile to all tools.
 *
 * @param variant_ids The common variant first, then the variant of the nozzle diameter.
 */
void set_bundled_tool_values(
    TestConfig& config,
    const std::string& file,
    const std::vector<std::string>& variant_ids
)
{
    const std::vector<std::string> double_keys{
        "retract_length",
        "retract_lift",
        "retract_speed",
        "deretract_speed",
        "retract_lift_above",
        "retract_lift_below",
        "retract_before_travel",
        "travel_slope",
        "travel_max_lift"
    };
    const std::vector<std::string> bool_keys{"retract_layer_change", "travel_ramping_lift", "wipe"};
    for (const std::string& variant_id : variant_ids) {
        for (auto& tool : config.tool) {
            for (const std::string& key : double_keys) {
                if (const std::optional<std::string> value{read_bundled_value({file, variant_id, key})}) {
                    tool.overrides.set(key, std::stod(*value));
                }
            }
            for (const std::string& key : bool_keys) {
                if (const std::optional<std::string> value{read_bundled_value({file, variant_id, key})}) {
                    tool.overrides.set(key, *value == "1" || *value == "true");
                }
            }
        }
    }
}

enum class Vendor
{
    xl,
    core_one_indx,
    mk4s_mmu3
};

std::string_view to_string(const Vendor vendor)
{
    switch (vendor) {
    case Vendor::xl:
        return "XL";
    case Vendor::core_one_indx:
        return "CORE One INDX";
    case Vendor::mk4s_mmu3:
        return "MK4S MMU3";
    }
    return "unknown vendor";
}

/**
 * @brief Two tools with the 0.4 mm nozzle settings of a bundled printer profile and its tool change G-code.
 *
 * The XL and the MMU3 profiles have no tool change G-code, the firmware handles the T command. The tool change
 * G-code of the INDX uses global variables defined by its start G-code, the test starts with them and homes.
 */
TestConfig vendor_config(const Vendor vendor, const bool wipe_tower)
{
    TestConfig config{tool_changer_config(wipe_tower)};
    config.printer.items.opt("toolchange_gcode").set(std::string{});
    config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfMarlinFirmware);
    // Required with the relative extrusion distances by the Marlin flavor, as in the bundled profiles.
    config.printer.items.opt("layer_gcode").set("G92 E0");
    switch (vendor) {
    case Vendor::xl:
        set_bundled_tool_values(
            config, "preset-tool-xl.yaml", {"ZF5PygNTQPqt3LbpIDGsQA", "46v6eMOKT8Sr5zPHo2fR5g"}
        );
        break;
    case Vendor::core_one_indx: {
        set_bundled_tool_values(
            config, "preset-tool-coreone-indx.yaml", {"B63MAtyaT72IDauPaq2ytw", "C+GslPRzSJmmqzPWnB8tUQ"}
        );
        const std::optional<std::string> toolchange_gcode{
            read_bundled_value({"preset-printer-coreone-indx.yaml", "8gQ0vRqlQQ++NPeD9RwmhQ", "toolchange_gcode"})
        };
        const std::optional<std::string> start_gcode{
            read_bundled_value({"preset-printer-coreone-indx.yaml", "8gQ0vRqlQQ++NPeD9RwmhQ", "start_gcode"})
        };
        REQUIRE(toolchange_gcode);
        REQUIRE(start_gcode);
        // The first code block of the start G-code defines the global variables.
        const std::size_t globals_end{start_gcode->find('}')};
        REQUIRE(globals_end != std::string::npos);
        config.printer.items.opt("start_gcode")
            .set(custom_gcode_block(start_gcode->substr(0, globals_end + 1) + "\nG28"));
        config.printer.items.opt("toolchange_gcode").set(custom_gcode_block(*toolchange_gcode));
        break;
    }
    case Vendor::mk4s_mmu3:
        // The MK4S takes the travel lift from the filament profile, the common PLA profile ramps the lift.
        config.printer.items.opt("single_extruder_multi_material").set(true);
        set_bundled_tool_values(config, "preset-filament-common-pla.yaml", {"'*PLA*'"});
        for (const std::string key :
             {"cooling_tube_retraction", "cooling_tube_length", "parking_pos_retraction", "extra_loading_move"})
        {
            const std::optional<std::string> value{
                read_bundled_value({"preset-printer-mk4.yaml", "2SjSwcEZSUKeNdw+2IkE5w", key})
            };
            REQUIRE(value);
            config.printer.items.opt(key).set(std::stod(boost::trim_copy_if(*value, boost::is_any_of("'"))));
        }
        break;
    }
    return config;
}

/**
 * @brief Checks a list of configurations, reports each violating one by its description.
 */
struct MatrixResult
{
    std::size_t configurations{0};
    std::size_t failed_configurations{0};
    // The rules checked in any configuration, with the number of configurations violating them.
    std::map<MotionRule, std::size_t> configurations_per_rule;
    std::vector<std::string> summaries;

    void add(const std::string& description, const MotionCheck& check)
    {
        ++configurations;
        for (const auto& checked_rule : check.checked) {
            configurations_per_rule.try_emplace(checked_rule.first, 0);
        }
        if (check.violations.empty()) {
            return;
        }

        ++failed_configurations;
        std::map<MotionRule, std::size_t> rules;
        for (const MotionViolation& violation : check.violations) {
            ++rules[violation.rule];
        }
        for (const auto& [rule, count] : rules) {
            ++configurations_per_rule[rule];
        }
        std::ostringstream summary;
        summary << "VIOLATED " << description << ":";
        for (const auto& [rule, count] : rules) {
            summary << " [" << to_string(rule) << " x" << count << "]";
        }
        summary << " first: " << check.violations.front();
        summaries.push_back(summary.str());
    }

    std::string report() const
    {
        std::ostringstream report;
        for (const std::string& summary : summaries) {
            report << summary << "\n";
        }
        report << failed_configurations << " of " << configurations << " configurations violate a motion invariant.";
        for (const auto& [rule, count] : configurations_per_rule) {
            report << " " << to_string(rule) << ": " << count << ".";
        }
        return report.str();
    }
};

} // namespace

TEST_CASE("Motion checker", "[ToolChangeMotion][MotionChecker]")
{
    MotionExpectations expected;
    expected.travel_feed_rate = 15000.;
    expected.tools            = {ToolLift{0.6, std::nullopt, 0., 0., true, 2.}};
    const std::string layer{";LAYER_CHANGE\n;Z:0.4\n;HEIGHT:0.2\n;TYPE:External perimeter\n"};
    // Relative extrusion distances, as in the configurations checked.
    const std::string printed{"M83\nG28\nG1 Z0.4 F600\nG1 X0 Y0 F15000\n" + layer + "G1 X10 Y0 E1 F1200\n"};

    SECTION("an extrusion a layer below its layer Z")
    {
        const MotionCheck check{check_motion("M83\nG28\nG1 Z0.2 F600\nG1 X0 Y0 F15000\n" + layer + "G1 X10 Y0 E1 F1200\n", expected)};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::extrusion_position) == 1);
    }

    SECTION("an arc extrusion at an unknown Z")
    {
        MotionExpectations tool_changer{expected};
        tool_changer.is_tool_changer = true;
        const MotionCheck check{
            check_motion(printed + "T0\nG1 X0 Y0 F15000\nG2 X10 Y0 I5 J0 E1 F1200\n", tool_changer)
        };
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::extrusion_position) == 1);
    }

    SECTION("an arc travel ends at its end point")
    {
        // The arc is a half circle of 15.7 mm, the travel needs a lift.
        const MotionCheck check{check_motion(
            printed + "G1 E-1 F2100\nG2 X0 Y0 I-5 J0 F15000\nG1 E1 F2100\nG1 X1 Y0 E1 F1200\n", expected
        )};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::travel) == 1);
        CHECK(check.count(MotionRule::extrusion_position) == 0);
    }

    SECTION("a G92 of Z shifts the following absolute Z")
    {
        const MotionCheck check{check_motion(printed + "G92 Z5\nG1 Z5.4\nG1 X0 Y0 E1 F1200\n", expected)};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::extrusion_position) == 1);
    }

    SECTION("a G92 of Z keeps the following relative Z")
    {
        const MotionCheck check{
            check_motion(printed + "G92 Z5\nG91\nG1 Z0\nG90\nG1 X0 Y0 E1 F1200\n", expected)
        };
        INFO(describe_violations(check));
        CHECK(check.violations.empty());
    }

    SECTION("a G92 of XY at an unknown position keeps it unknown")
    {
        MotionExpectations tool_changer{expected};
        tool_changer.is_tool_changer = true;
        const MotionCheck check{
            check_motion("T0\n" + printed + "T0\nG92 X0 Y0\nG1 Z0.4 F600\nG1 X10 Y0 E1 F1200\n", tool_changer)
        };
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::extrusion_position) == 1);
    }

    SECTION("an XY move after homing at an unknown Z")
    {
        const MotionCheck check{check_motion("M83\nG28\nG1 X0 Y0 F15000\nG1 Z0.4 F600\n" + layer + "G1 X10 Y0 E1\n", expected)};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::xy_move_at_unknown_z) == 1);
    }

    SECTION("an XY move after homing at a known Z below the travel height")
    {
        MotionExpectations calibrated{expected};
        calibrated.first_layer_z = 0.4;
        const std::string lowered{
            "M83\nG28\nG1 Z0 F600\nG1 X0 Y0 F15000\nG1 Z0.4 F600\n" + layer + "G1 X10 Y0 E1 F1200\n"
        };
        const MotionCheck check{check_motion(lowered, calibrated)};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::xy_move_height) == 1);
        REQUIRE(check.first_xy_move_z);
        CHECK(*check.first_xy_move_z == 0.);
        // Without the expected first layer Z, the height is not checked.
        CHECK(check_motion(lowered, expected).violations.empty());
        const std::string lifted{
            "M83\nG28\nG1 Z1 F600\nG1 X0 Y0 F15000\nG1 Z0.4 F600\n" + layer + "G1 X10 Y0 E1 F1200\n"
        };
        CHECK(check_motion(lifted, calibrated).violations.empty());
    }

    SECTION("a priming line below the first layer")
    {
        MotionExpectations calibrated{expected};
        calibrated.first_layer_z = 0.4;
        const MotionCheck check{check_motion(
            "M83\nG28\nG1 Z1 F600\nG1 X0 Y0 F15000\nG1 Z0.2 F600\nG1 X10 Y0 E1 F1200\nG1 Z0.4 F600\n"
                + layer
                + "G1 X10 Y1 E1 F1200\n",
            calibrated
        )};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::extrusion_position) == 1);
        CHECK(check.count(MotionRule::xy_move_height) == 1);
    }

    SECTION("a travel after a priming tool change below the travel height")
    {
        MotionExpectations tool_changer{expected};
        tool_changer.is_tool_changer = true;
        tool_changer.first_layer_z   = 0.4;
        tool_changer.tools.push_back(tool_changer.tools.front());
        const MotionCheck check{check_motion(
            "M83\nT0\nG28\nG1 Z1 F600\nG1 X0 Y0 F15000\nG1 Z0.4 F600\nG1 X10 Y0 E1 F1200\nG1 E-1 F2100\nT1\n"
            "G1 Z0.4 F600\nG1 X10 Y0 F15000\nG1 E1 F2100\nG1 X20 Y0 E1 F1200\n",
            tool_changer
        )};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::lift_after_tool_change) == 1);
    }

    SECTION("a travel at the print Z hopping only at its end")
    {
        const MotionCheck check{check_motion(
            printed + "G1 E-1 F2100\nG1 X50 Y0 F15000\nG1 Z1 F600\nG1 Z0.4 F600\nG1 E1 F2100\nG1 X51 Y0 E1 F1200\n",
            expected
        )};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::travel) == 1);
    }

    SECTION("a lifted travel")
    {
        const MotionCheck check{check_motion(
            printed + "G1 E-1 F2100\nG1 Z1 F600\nG1 X50 Y0 F15000\nG1 Z0.4 F600\nG1 E1 F2100\nG1 X51 Y0 E1 F1200\n",
            expected
        )};
        INFO(describe_violations(check));
        CHECK(check.checked.at(MotionRule::travel) == 1);
        CHECK(check.violations.empty());
    }

    SECTION("a travel lifted by the firmware hop")
    {
        const std::string gcode{printed + "G10\nG1 X50 Y0 F15000\nG11\nG1 X51 Y0 E1 F1200\n"};
        CHECK(check_motion(gcode, expected).count(MotionRule::travel) == 1);
        MotionExpectations with_hop{expected};
        with_hop.firmware_hop = 0.6;
        CHECK(check_motion(gcode, with_hop).violations.empty());
    }

    SECTION("a sloped ramp may climb from the start of the travel")
    {
        MotionExpectations ramping{expected};
        // 45 degrees.
        ramping.tools.front().slope = 1.;
        const std::string ramp{
            printed + "G1 E-1 F2100\nG1 X10.6 Y0 Z1 F15000\nG1 X50 Y0\nG1 Z0.4 F600\nG1 E1 F2100\nG1 X51 Y0 E1 F1200\n"
        };
        CHECK(check_motion(ramp, ramping).violations.empty());
        CHECK(check_motion(ramp, expected).count(MotionRule::travel) == 1);
        const std::string flat_start{
            printed + "G1 E-1 F2100\nG1 X20 Y0 F15000\nG1 X21 Y0 Z1\nG1 X50 Y0\nG1 Z0.4 F600\nG1 E1 F2100\nG1 X51 Y0 E1 F1200\n"
        };
        // Both the flat move and the climb starting at the print Z are below the ramp.
        CHECK(check_motion(flat_start, ramping).count(MotionRule::travel) == 2);
    }

    SECTION("custom extrusions do not end a travel")
    {
        const MotionCheck check{check_motion(
            printed + "G1 E-1 F2100\nG1 X50 Y0 F15000\n; TEST_CUSTOM_START\nG1 X51 Y0 E1 F600\n; TEST_CUSTOM_END\n"
                      "G1 X52 Y0 E1 F1200\n",
            expected
        )};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::travel) == 1);
    }

    SECTION("a travel after a tool change at the feed rate of the tool change G-code")
    {
        MotionExpectations tool_changer{expected};
        tool_changer.is_tool_changer = true;
        tool_changer.tools.push_back(tool_changer.tools.front());
        const std::string tool_change{
            "T0\n" + printed + "G1 E-1 F2100\nT1\nG1 Z1 F600\nG1 X50 Y0 F600\nG1 Z0.4 F600\nG1 E1 F2100\nG1 X51 Y0 E1 F1200\n"
        };
        const MotionCheck check{check_motion(tool_change, tool_changer)};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::feed_rate) == 1);
        REQUIRE(check.feed_rates_after_tool_change.size() == 1);
        CHECK(check.feed_rates_after_tool_change.front() == 600.);
    }

    SECTION("a travel after a tool change below the travel height")
    {
        MotionExpectations tool_changer{expected};
        tool_changer.is_tool_changer = true;
        tool_changer.tools.push_back(tool_changer.tools.front());
        const MotionCheck check{check_motion(
            "T0\n" + printed + "G1 E-1 F2100\nT1\nG1 Z0.4 F600\nG1 X50 Y0 F15000\nG1 E1 F2100\nG1 X51 Y0 E1 F1200\n",
            tool_changer
        )};
        INFO(describe_violations(check));
        CHECK(check.count(MotionRule::lift_after_tool_change) == 1);
        CHECK(check.count(MotionRule::travel_across_tool_change) == 1);
    }
}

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

    const MotionCheck check{check_two_cubes_motion(config, "tower-exit")};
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

    SECTION("relative moves")
    {
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("start_filament_gcode").set(custom_gcode({"G91", "G1 Z0.2 F15000", "G90"}));
        }
    }

    SECTION("an indented relative move after a known Z")
    {
        // The firmware executes the indented move as well.
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("start_filament_gcode")
                .set(custom_gcode({"G1 Z0.2 F15000", "G91", " G1 Z0.2 F15000", "G90"}));
        }
    }

    const MotionCheck check{check_two_cubes_motion(config, "filament-gcode")};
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
            .set(custom_gcode({"G1 F600"}) + "T[next_extruder] ; " + std::string{tool_change_marker});
    }

    const MotionCheck check{check_two_cubes_motion(config, "offsets")};
    INFO(describe_violations(check));
    // The compensation is the first XY move after each tool change, at exactly the travel feed rate.
    REQUIRE(!check.feed_rates_after_tool_change.empty());
    for (const std::optional<double>& feed_rate : check.feed_rates_after_tool_change) {
        REQUIRE(feed_rate);
        CHECK(*feed_rate == 250. * 60.);
    }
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

    const MotionCheck check{check_two_cubes_motion(config, "firmware-retraction")};
    INFO(describe_violations(check));
    CHECK(check.checked.count(MotionRule::lift_after_tool_change) > 0);
    CHECK(check.count(MotionRule::lift_after_tool_change) == 0);
    CHECK(check.violations.empty());
}

TEST_CASE(
    "First travel of a single tool print after homing starts at a known Z",
    "[ToolChangeMotion]"
)
{
    TestConfig config{single_tool_config()};

    SECTION("without the lift")
    {
    }

    SECTION("with the lift disabled by its limit")
    {
        config.print.items.opt("retract_lift").set(0.6);
        config.print.items.opt("retract_lift_above").set(1.);
    }

    const MotionCheck check{check_fixture_motion(config, Fixture::single_cube, "single-tool-first-travel")};
    INFO(describe_violations(check));
    CHECK(check.checked.count(MotionRule::xy_move_at_unknown_z) > 0);
    CHECK(check.count(MotionRule::xy_move_at_unknown_z) == 0);
    CHECK(check.violations.empty());
}

namespace {

/**
 * @brief Index of the first line at or after the given one which starts with the prefix, the line count if none.
 */
std::size_t find_line(
    const std::vector<std::string>& lines,
    const std::size_t from,
    const std::string_view prefix
)
{
    for (std::size_t index = from; index < lines.size(); ++index) {
        if (boost::starts_with(lines[index], prefix)) {
            return index;
        }
    }
    return lines.size();
}

std::vector<std::string> split_lines(const std::string& gcode)
{
    std::vector<std::string> lines;
    boost::split(lines, gcode, boost::is_any_of("\n"));
    return lines;
}

std::string join_lines(const std::vector<std::string>& lines)
{
    return boost::join(lines, "\n");
}

/**
 * @brief The first layer at 0.2 mm, calibrated by z_offset 0.3 mm. The start G-code leaves the print head at Z5.
 */
void set_calibrated_first_layer(TestConfig& config)
{
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.printer.items.opt("z_offset").set(0.3);
    config.printer.items.opt("start_gcode").set(custom_gcode({"G28", "G1 Z5 F600"}));
}

constexpr double calibrated_first_layer_z{0.5};

} // namespace

TEST_CASE(
    "First travel starts at the travel height above the first layer shifted by z_offset",
    "[ToolChangeMotion]"
)
{
    TestConfig config{single_tool_config()};
    set_calibrated_first_layer(config);
    double lift{0.};

    SECTION("without the lift")
    {
    }

    SECTION("with the lift")
    {
        lift = 0.6;
        config.print.items.opt("retract_lift").set(lift);
    }

    const std::string gcode{slice_fixture(config, Fixture::single_cube)};
    const MotionExpectations expected{get_motion_expectations(config)};
    const MotionCheck check{check_motion(gcode, expected)};
    INFO(describe_violations(check));
    REQUIRE(check.first_xy_move_z);
    CHECK(std::abs(*check.first_xy_move_z - (calibrated_first_layer_z + lift)) < EPSILON);
    CHECK(check.violations.empty());

    // The first generated Z lowered to the bed, restored only after the first XY move.
    std::vector<std::string> lines{split_lines(gcode)};
    const std::size_t start_end{find_line(lines, 0, "; " + std::string{custom_gcode_end})};
    const std::size_t first_z{find_line(lines, start_end, "G1 Z")};
    const std::size_t first_xy{find_line(lines, first_z, "G1 X")};
    REQUIRE(first_xy < lines.size());
    lines[first_z] = "G1 Z0";
    lines.insert(lines.begin() + first_xy + 1, "G1 Z" + std::to_string(calibrated_first_layer_z));
    const MotionCheck lowered{check_motion(join_lines(lines), expected)};
    INFO(describe_violations(lowered));
    CHECK(lowered.count(MotionRule::xy_move_height) == 1);
}

TEST_CASE(
    "Priming starts at the travel height above the priming lines shifted by z_offset",
    "[Multi][ToolChangeMotion]"
)
{
    TestConfig config{tool_changer_config(true)};
    set_calibrated_first_layer(config);
    double lift{0.};

    SECTION("single extruder multi material")
    {
        config.printer.items.opt("single_extruder_multi_material").set(true);
    }

    SECTION("single extruder multi material with the lift")
    {
        config.printer.items.opt("single_extruder_multi_material").set(true);
        lift = 0.6;
        set_lift(config, Lift::plain);
    }

    SECTION("tool changer with the lift")
    {
        lift = 0.6;
        set_lift(config, Lift::plain);
    }

    REQUIRE(config.print.items.opt("single_extruder_multi_material_priming").get<bool>());
    const std::string gcode{slice_fixture(config, Fixture::two_cubes)};
    const MotionExpectations expected{get_motion_expectations(config)};
    const MotionCheck check{check_motion(gcode, expected)};
    INFO(describe_violations(check));
    REQUIRE(check.first_xy_move_z);
    CHECK(std::abs(*check.first_xy_move_z - (calibrated_first_layer_z + lift)) < EPSILON);
    CHECK(check.checked.count(MotionRule::extrusion_position) > 0);
    CHECK(check.violations.empty());

    if (expected.is_tool_changer) {
        // The travel after the second priming tool change lowered to the priming lines.
        std::vector<std::string> lines{split_lines(gcode)};
        const std::size_t first_tool_change{find_line(lines, 0, "T")};
        const std::size_t second_tool_change{find_line(lines, first_tool_change + 1, "T")};
        REQUIRE(second_tool_change < find_line(lines, 0, ";LAYER_CHANGE"));
        const std::size_t lift_line{find_line(lines, second_tool_change, "G1 Z")};
        REQUIRE(lift_line < lines.size());
        lines[lift_line] = "G1 Z" + std::to_string(calibrated_first_layer_z);
        const MotionCheck lowered{check_motion(join_lines(lines), expected)};
        INFO(describe_violations(lowered));
        CHECK(lowered.count(MotionRule::lift_after_tool_change) == 1);
    }
}

TEST_CASE(
    "Tool change below the print without sparse wipe tower layers returns at the travel height of the print",
    "[Multi][ToolChangeMotion]"
)
{
    // The second tool starts after 4 mm of single tool layers, the wipe tower is 0.2 mm high then. The tool
    // changer picks the tool far from the wipe tower.
    TestConfig config{tool_changer_config(true)};
    config.print.items.opt("wipe_tower_no_sparse_layers").set(true);
    config.print.items.opt("retract_lift").set(0.6);
    config.printer.items.opt("toolchange_gcode")
        .set(
            custom_gcode({"G1 X5 Y195 F15000"}) + "T[next_extruder] ; " + std::string{tool_change_marker}
        );

    const MotionCheck check{check_fixture_motion(config, Fixture::late_tool_band, "no-sparse-layers")};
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
    MatrixResult result;
    for (const MotionVariant& variant : motion_matrix()) {
        std::ostringstream description;
        description << variant;
        result.add(
            description.str(), check_fixture_motion(motion_config(variant), variant.fixture, description.str())
        );
    }

    INFO(result.report());
    CHECK(result.failed_configurations == 0);

    // Each invariant was checked in some configuration, the matrix does not pass vacuously.
    for (const MotionRule rule : all_motion_rules) {
        INFO(to_string(rule));
        CHECK(result.configurations_per_rule.count(rule) == 1);
    }
}

TEST_CASE(
    "Motion invariants hold over targeted tool change configurations",
    "[Multi][ToolChangeMotion][MotionMatrix]"
)
{
    MatrixResult result;
    const auto add{[&](const std::string& description,
                       const TestConfig& config,
                       const Fixture fixture,
                       const bool tool_change_gcode_primes = false) {
        MotionExpectations expected{get_motion_expectations(config)};
        expected.tool_change_gcode_primes = tool_change_gcode_primes;
        INFO(description);
        const std::string gcode{slice_fixture(config, fixture)};
        dump_gcode(description, gcode);
        result.add(description, check_motion(gcode, expected));
    }};

    for (const bool wipe_tower : {false, true}) {
        const std::string tower{wipe_tower ? "wipe tower" : "no wipe tower"};

        // The lift limits, the cubes are 3 mm high.
        for (const Lift lift : {Lift::plain, Lift::ramping_sloped}) {
            TestConfig above{tool_changer_config(wipe_tower)};
            set_lift(above, lift);
            above.print.items.opt("retract_lift_above").set(1.);
            add("lift above 1 mm, " + std::string{to_string(lift)} + ", " + tower, above, Fixture::two_cubes);

            TestConfig below{tool_changer_config(wipe_tower)};
            set_lift(below, lift);
            below.print.items.opt("retract_lift_below").set(1.);
            add("lift below 1 mm, " + std::string{to_string(lift)} + ", " + tower, below, Fixture::two_cubes);
        }

        // Different lift settings of the tools.
        for (const bool cyclic : {false, true}) {
            TestConfig config{tool_changer_config(wipe_tower)};
            config.print.items.opt("toolchange_ordering")
                .set(cyclic ? Domain::ToolChangeOrderingType::Cyclic : Domain::ToolChangeOrderingType::Optimized);
            config.tool.at(0).overrides.set("retract_lift", 0.4);
            config.tool.at(1).overrides.set("travel_ramping_lift", true);
            config.tool.at(1).overrides.set("travel_max_lift", 1.2);
            config.tool.at(1).overrides.set("travel_slope", 30.);
            config.tool.at(1).overrides.set("retract_lift_below", 2.);
            add("per tool lift, " + std::string{cyclic ? "cyclic" : "optimized"} + " ordering, " + tower,
                config,
                Fixture::intermittent_tool);
        }

        // The vendor profiles.
        for (const Vendor vendor : {Vendor::xl, Vendor::core_one_indx, Vendor::mk4s_mmu3}) {
            if (vendor == Vendor::mk4s_mmu3 && !wipe_tower) {
                // A single extruder multi material printer needs the wipe tower.
                continue;
            }
            for (const Fixture fixture : {Fixture::two_cubes, Fixture::intermittent_tool}) {
                add(std::string{to_string(vendor)} + ", " + tower + ", " + std::string{to_string(fixture)},
                    vendor_config(vendor, wipe_tower),
                    fixture,
                    vendor == Vendor::core_one_indx);
            }
        }

        // Arc fitting.
        TestConfig arcs{tool_changer_config(wipe_tower)};
        arcs.print.items.opt("arc_fitting").set(Domain::ArcFittingType::EmitCenter);
        set_lift(arcs, Lift::plain);
        add("arc fitting, lift, " + tower, arcs, Fixture::two_cubes);
    }

    // Priming the tools on the first layer calibrated by z_offset, the start G-code ends above it. The Marlin flavor
    // pauses after the priming.
    for (const bool single_extruder_multi_material : {false, true}) {
        for (const Lift lift : {Lift::none, Lift::plain, Lift::ramping_sloped}) {
            for (const bool marlin : {false, true}) {
                TestConfig config{tool_changer_config(true)};
                set_calibrated_first_layer(config);
                config.printer.items.opt("single_extruder_multi_material")
                    .set(single_extruder_multi_material);
                set_lift(config, lift);
                if (marlin) {
                    config.printer.items.opt("gcode_flavor")
                        .set(Domain::GCodeFlavor::gcfMarlinFirmware);
                    config.printer.items.opt("layer_gcode").set("G92 E0");
                }
                add("priming, z_offset, "
                        + std::string{to_string(lift)}
                        + (single_extruder_multi_material ?
                               ", single extruder MM" :
                               ", tool changer")
                        + (marlin ? ", Marlin" : ""),
                    config,
                    Fixture::two_cubes);
            }
        }
    }

    // The wipe tower without sparse layers below a later band of the second tool.
    for (const Lift lift : {Lift::none, Lift::plain, Lift::ramping_sloped}) {
        for (const bool single_extruder_multi_material : {false, true}) {
            TestConfig config{tool_changer_config(true)};
            config.print.items.opt("wipe_tower_no_sparse_layers").set(true);
            config.printer.items.opt("single_extruder_multi_material").set(single_extruder_multi_material);
            set_lift(config, lift);
            config.printer.items.opt("toolchange_gcode")
                .set(custom_gcode({"G1 X5 Y195 F15000"}) + "T[next_extruder] ; " + std::string{tool_change_marker});
            add("no sparse layers, " + std::string{to_string(lift)}
                    + (single_extruder_multi_material ? ", single extruder MM" : ", tool changer"),
                config,
                Fixture::late_tool_band);
        }
    }

    INFO(result.report());
    CHECK(result.failed_configurations == 0);
}

TEST_CASE("Motion invariants hold over single tool configurations", "[ToolChangeMotion][MotionMatrix]")
{
    MatrixResult result;
    for (const Fixture fixture : {Fixture::single_cube, Fixture::sequential_cubes, Fixture::pyramid}) {
        for (const bool spiral_vase : {false, true}) {
            if (spiral_vase && fixture != Fixture::pyramid) {
                continue;
            }
            for (const Lift lift : {Lift::none, Lift::plain, Lift::ramping_vertical, Lift::ramping_sloped}) {
                for (const Retraction retraction : {Retraction::slicer, Retraction::firmware, Retraction::none}) {
                    TestConfig config{single_tool_config()};
                    set_lift(config, lift);
                    set_retraction(config, retraction);
                    if (fixture == Fixture::sequential_cubes) {
                        config.print.items.opt("complete_objects").set(true);
                        config.printer.items.opt("extruder_clearance_radius").set(10.);
                    }
                    if (spiral_vase) {
                        config.print.items.opt("spiral_vase").set(true);
                        config.print.items.opt("perimeters").set(1);
                        config.print.items.opt("fill_density").set(Percentage{0});
                        config.print.items.opt("top_solid_layers").set(0);
                        config.print.items.opt("bottom_solid_layers").set(3);
                    }
                    const std::string description{
                        std::string{to_string(fixture)} + (spiral_vase ? ", spiral vase, " : ", ")
                        + std::string{to_string(lift)} + ", " + std::string{to_string(retraction)}
                    };
                    result.add(description, check_fixture_motion(config, fixture, description));
                }
            }
        }
    }
    for (const Lift lift : {Lift::plain, Lift::ramping_sloped}) {
        for (const bool above : {false, true}) {
            TestConfig config{single_tool_config()};
            set_lift(config, lift);
            config.print.items.opt(above ? "retract_lift_above" : "retract_lift_below").set(1.);
            const std::string description{
                std::string{"single cube, "} + std::string{to_string(lift)} + (above ? " above" : " below") + " 1 mm"
            };
            result.add(description, check_fixture_motion(config, Fixture::single_cube, description));
        }
    }
    TestConfig arcs{single_tool_config()};
    arcs.print.items.opt("arc_fitting").set(Domain::ArcFittingType::EmitCenter);
    set_lift(arcs, Lift::plain);
    result.add("single cube, arc fitting, lift", check_fixture_motion(arcs, Fixture::single_cube));

    INFO(result.report());
    CHECK(result.failed_configurations == 0);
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

    const std::string gcode{slice_two_cubes_with_different_extruders(config, 20.)};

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

TEST_CASE(
    "A negative extra length on restart after a tool change keeps the de-retraction in place",
    "[Multi][ToolChangeMotion][retraction]"
)
{
    // The wipe tower spreads the de-retraction over the start of the purge line only when it pushes filament back.
    // With an extra length longer than the retraction nothing is pushed back, the wipe tower travels to the purge
    // start as without spreading.
    const auto configure = [](const double restart_extra, const double spread_ratio)
    {
        TestConfig config{tool_changer_config(true)};
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("filament_multitool_ramming").set(true);
        }
        // Only the tool changes retract.
        config.print.items.opt("retract_length").set(0.);
        config.print.items.opt("retract_length_toolchange").set(1.0);
        config.print.items.opt("retract_restart_extra_toolchange").set(restart_extra);
        config.print.items.opt("wipe_tower_deretraction_spread_ratio").set(spread_ratio);
        return config;
    };
    const auto count_spreads = [](const std::string& gcode)
    {
        const std::string spread_tag{
            ";"
            + std::
                string{Biz::libpgcode::reserved_tag(Biz::libpgcode::Tags::Moving_Unretract_Start)}
        };
        std::size_t spreads{0};
        for (std::size_t position{gcode.find(spread_tag)}; position != std::string::npos;
             position = gcode.find(spread_tag, position + 1))
        {
            ++spreads;
        }
        return spreads;
    };
    // After each tool change: the end of the last travel before the first extrusion, if any, and the start of the
    // first extrusion, the purge start.
    const auto purge_starts = [](const std::string& gcode)
    {
        std::vector<std::array<double, 4>> starts;
        GCodeReader parser;
        parser.set_use_relative_e_distances(true);
        bool after_tool_change{false};
        std::optional<Vec2d> travel_end;
        int stationary_deretractions{0};
        parser.parse_buffer(
            gcode,
            [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
            {
                if (line.raw().find(tool_change_marker) != std::string_view::npos) {
                    after_tool_change = true;
                    travel_end.reset();
                } else if (after_tool_change && line.cmd_is("G1")) {
                    const double dE{line.dist_E(self)};
                    const bool moves_xy{line.dist_XY(self) > 0.};
                    if (dE > 0. && !moves_xy) {
                        ++stationary_deretractions;
                    } else if (dE == 0. && moves_xy) {
                        travel_end = Vec2d{line.new_X(self), line.new_Y(self)};
                    } else if (dE > 0. && moves_xy) {
                        // No travel when the tool change leaves the head at the purge start already.
                        const Vec2d travel{travel_end.value_or(Vec2d{-1., -1.})};
                        starts.push_back({travel.x(), travel.y(), self.x(), self.y()});
                        after_tool_change = false;
                    }
                }
            }
        );
        CHECK(stationary_deretractions == 0);
        return starts;
    };

    // The configuration spreads the de-retraction at all.
    CHECK(count_spreads(slice_two_cubes_with_different_extruders(configure(0., 1.), 2.)) > 0);

    const std::string gcode{slice_two_cubes_with_different_extruders(configure(-1.5, 1.), 2.)};
    REQUIRE(gcode.find(tool_change_marker) != std::string::npos);
    CHECK(count_spreads(gcode) == 0);
    // The same travels and purge starts as without spreading.
    const std::vector<std::array<double, 4>> starts{purge_starts(gcode)};
    CHECK(!starts.empty());
    CHECK(
        starts == purge_starts(slice_two_cubes_with_different_extruders(configure(-1.5, 0.), 2.))
    );
}
