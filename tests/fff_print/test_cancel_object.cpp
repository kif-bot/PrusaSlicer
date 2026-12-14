#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include <fstream>
#include <iomanip>

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "libslic3r/GCode.hpp"
#include "test_data.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"

using namespace Slic3r;
using namespace Test;
using namespace Catch;

using Biz::GCodeReader::GCodeReader;
using Biz::Algorithms::ModelObject::add_volume;
using Biz::Algorithms::ModelObject::ensure_on_bed;
using Biz::Algorithms::ModelVolume::translate;
using Biz::Slicing::SerializedConfig;
using Domain::Preset::HwPrinterConfig;

constexpr bool debug_files{false};

std::string remove_object(const std::string &gcode, const int id) {
    std::string result{gcode};
    std::string start_token{"M486 S" + std::to_string(id) + "\n"};
    std::string end_token{"M486 S-1\n"};

    std::size_t start{result.find(start_token)};

    while (start != std::string::npos) {
        std::size_t end_token_start{result.find(end_token, start)};
        std::size_t end{end_token_start + end_token.size()};
        result.replace(start, end - start, "");
        start = result.find(start_token);
    }
    return result;
}

TEST_CASE("Remove object sanity check", "[CancelObject]") {
    // clang-format off
    const std::string gcode{
        "the\n"
        "M486 S2\n"
        "to delete\n"
        "M486 S-1\n"
        "kept\n"
        "M486 S2\n"
        "to also delete\n"
        "M486 S-1\n"
        "lines\n"
    };
    // clang-format on

    const std::string result{remove_object(gcode, 2)};

    // clang-format off
    CHECK(result == std::string{
        "the\n"
        "kept\n"
        "lines\n"
    });
    // clang-format on
}

void check_retraction(const std::string &gcode, double offset = 0.0) {
    GCodeReader parser;
    std::map<int, double> retracted;
    unsigned count{0};
    std::set<int> there_is_unretract;
    int extruder_id{0};

    parser.parse_buffer(
        gcode,
        [&](GCodeReader &self, const GCodeReader::GCodeLine &line) {
            INFO("Line number: " + std::to_string(++count));
            INFO("Extruder id: " + std::to_string(extruder_id));
            if (!line.raw().empty() && line.raw().front() == 'T') {
                extruder_id = std::stoi(std::string{line.raw().back()});
            }
            if (line.dist_XY(self) < std::numeric_limits<double>::epsilon()) {
                if (line.has_e() && line.e() < 0) {
                    retracted[extruder_id] += line.e();
                }
                if (line.has_e() && line.e() > 0) {
                    INFO("Line: " + line.raw());
                    if (there_is_unretract.count(extruder_id) == 0) {
                        there_is_unretract.insert(extruder_id);
                        REQUIRE(retracted[extruder_id] + offset + line.e() == Approx(0.0));
                    } else {
                        REQUIRE(retracted[extruder_id] + line.e() == Approx(0.0));
                    }
                    retracted[extruder_id] = 0.0;
                }
            }
        }
    );
}

void add_object(
    Domain::Model &model, const std::string &name, const int extruder, const Vec3d &offset = Vec3d::Zero()
) {
    std::string extruder_id{std::to_string(extruder)};
    Domain::ModelObject *object = model.add_object();
    object->name = name;
    Domain::ModelVolume *volume = add_volume(object, Test::mesh(Test::TestMesh::cube_20x20x20));
    translate(*volume, offset);

    Domain::VolumeSettings volume_settings;
    volume_settings.overrides.set("extruder", extruder);

    volume->volume_settings = volume_settings;
    object->add_instance();
    ensure_on_bed(*object);
}

class CancelObjectFixture
{
public:
    CancelObjectFixture() {
        config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfMarlinFirmware);
        config.print.items.opt("gcode_label_objects").set(Domain::LabelObjectsStyle::Firmware);
        config.print.items.opt("gcode_comments").set(true);
        config.printer.items.opt("use_relative_e_distances").set(true);
        config.print.items.opt("wipe").set(false);
        config.print.items.opt("skirts").set(0);

        add_object(two_cubes, "no_offset_cube", 0);
        add_object(two_cubes, "offset_cube", 0, {30.0, 0.0, 0.0});

        add_object(multimaterial_cubes, "no_offset_cube", 1);
        add_object(multimaterial_cubes, "offset_cube", 2, {30.0, 0.0, 0.0});

        retract_length = config.print.items.opt("retract_length").get<double>();
        retract_length_toolchange =
            config.print.items.opt("retract_length_toolchange").get<double>();

    }

    TestConfig config;
    Domain::Bed model_bed;
    Domain::BedInstance bed_instance{model_bed};

    Domain::Model two_cubes;
    Domain::Model multimaterial_cubes;

    double retract_length{};
    double retract_length_toolchange{};
};

TEST_CASE_METHOD(CancelObjectFixture, "Single extruder", "[CancelObject]") {
    for (const Domain::ModelObject* object : two_cubes.objects) {
        for (Domain::ModelInstance* instance : object->instances) {
            bed_instance.model_instances.push_back(instance);
        }
    }

    Print print;
    auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
    auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);

    print.update(
        two_cubes,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    );
    print.validate();
    const std::string gcode{Test::gcode(print)};

    if constexpr (debug_files) {
        std::ofstream output{"single_extruder_two.gcode"};
        output << gcode;
    }

    SECTION("One remaining") {
        const std::string removed_object_gcode{remove_object(gcode, 0)};
        REQUIRE(removed_object_gcode.find("M486 S1\n") != std::string::npos);
        if constexpr (debug_files) {
            std::ofstream output{"single_extruder_one.gcode"};
            output << removed_object_gcode;
        }

        check_retraction(removed_object_gcode);
    }

    SECTION("All cancelled") {
        const std::string removed_all_gcode{remove_object(remove_object(gcode, 0), 1)};

        // First retraction is not compensated - set offset.
        check_retraction(removed_all_gcode, retract_length);
    }
}

TEST_CASE_METHOD(CancelObjectFixture, "Sequential print", "[CancelObject]") {
    config.print.items.opt("complete_objects").set(true);

    for (const Domain::ModelObject* object : two_cubes.objects) {
        for (Domain::ModelInstance* instance : object->instances) {
            bed_instance.model_instances.push_back(instance);
        }
    }

    Print print;
    auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
    auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);

    print.update(
        two_cubes,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    );
    print.validate();
    const std::string gcode{Test::gcode(print)};

    if constexpr (debug_files) {
        std::ofstream output{"sequential_print_two.gcode"};
        output << gcode;
    }

    SECTION("One remaining") {
        const std::string removed_object_gcode{remove_object(gcode, 0)};
        REQUIRE(removed_object_gcode.find("M486 S1\n") != std::string::npos);
        if constexpr (debug_files) {
            std::ofstream output{"sequential_print_one.gcode"};
            output << removed_object_gcode;
        }

        check_retraction(removed_object_gcode);
    }

    SECTION("All cancelled") {
        const std::string removed_all_gcode{remove_object(remove_object(gcode, 0), 1)};

        // First retraction is not compensated - set offset.
        check_retraction(removed_all_gcode, retract_length);
    }
}

TEST_CASE_METHOD(
    CancelObjectFixture,
    "Object labels follow the order of the model objects",
    "[CancelObject]"
)
{
    Domain::Model model;
    add_object(model, "", 0);
    add_object(model, "", 0, {30.0, 0.0, 0.0});
    add_object(model, "", 0, {0.0, 30.0, 0.0});

    Print print;
    const auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
    const auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
    const auto update          = [&]()
    {
        Domain::BedInstance bed{model_bed};
        for (const Domain::ModelObject* object : model.objects)
            for (Domain::ModelInstance* instance : object->instances)
                bed.model_instances.push_back(instance);
        print.update(
            model,
            config,
            bed,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );
        print.validate();
    };
    update();

    // The print keeps its copies of the model objects when the objects are reordered, as in the
    // object list. Reorder them in the reverse order of the addresses of these copies, so that
    // labels in the order of the addresses do not follow the order of the model.
    std::map<Domain::ObjectID, const Domain::ModelObject*> copies;
    for (const Domain::ModelObject* copy : print.model().objects)
        copies.emplace(copy->id(), copy);
    std::sort(
        model.objects.begin(),
        model.objects.end(),
        [&copies](const Domain::ModelObject* left, const Domain::ModelObject* right)
        {
            return std::greater<
                const Domain::ModelObject*>{}(copies.at(left->id()), copies.at(right->id()));
        }
    );
    for (size_t i = 0; i < model.objects.size(); ++i)
        model.objects[i]->name = "object " + std::to_string(i);
    update();
    for (size_t i = 0; i < model.objects.size(); ++i)
        REQUIRE(print.model().objects[i] == copies.at(model.objects[i]->id()));
    const std::string gcode{Test::gcode(print)};

    // The labels of the header define the objects with their ids and names, in the order of the labels.
    std::vector<std::string> labels;
    std::istringstream lines{gcode};
    std::string id;
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("M486 A"))
            labels.emplace_back(id + " " + line.substr(6));
        id = line;
    }
    CHECK(
        labels
        == std::vector<std::string>{"M486 S0 object 0", "M486 S1 object 1", "M486 S2 object 2"}
    );
}

TEST_CASE_METHOD(
    CancelObjectFixture,
    "Object labels follow the order of the instances of an object",
    "[CancelObject]"
)
{
    // Instances with different rotations end up in different PrintObjects, in the order of their
    // transformations.
    Domain::Model model;
    add_object(model, "cube", 0);
    Domain::ModelObject& object = *model.objects.front();
    const Vec3d offset          = object.instances.front()->get_offset();
    object.instances.front()->set_rotation(Domain::Z, PI / 2.);
    object.add_instance()->set_offset(offset + Vec3d{30.0, 0.0, 0.0});
    object.add_instance()->set_offset(offset + Vec3d{0.0, 30.0, 0.0});
    object.instances.back()->set_rotation(Domain::Z, PI);

    for (Domain::ModelInstance* instance : object.instances)
        bed_instance.model_instances.push_back(instance);
    Print print;
    const auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
    const auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
    print.update(
        model,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    );
    print.validate();
    const std::string gcode{Test::gcode(print)};

    // The order of the instances in the PrintObjects differs from their order in the model.
    std::vector<size_t> print_object_order;
    for (const PrintObject* print_object : print.objects())
        for (const PrintInstance& instance : print_object->instances())
            print_object_order.push_back(instance.model_instance_index);
    REQUIRE(print_object_order.size() == 3);
    REQUIRE(print_object_order != std::vector<size_t>{0, 1, 2});

    std::vector<std::string> labels;
    std::istringstream lines{gcode};
    std::string id;
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("M486 A"))
            labels.emplace_back(id + " " + line.substr(6));
        id = line;
    }
    CHECK(
        labels
        == std::vector<std::string>{
            "M486 S0 cube (Instance 1)",
            "M486 S1 cube (Instance 2)",
            "M486 S2 cube (Instance 3)"
        }
    );
}

namespace {

// A move of the G-code: its object label (-1 outside every label block), the position before and after it, the axes it
// gives and whether it extrudes.
struct LabelledMove
{
    int label{-1};
    Vec3d from{Vec3d::Zero()};
    Vec3d to{Vec3d::Zero()};
    std::array<bool, 3> has_axis{false, false, false};
    bool extrudes{false};
};

bool has_word(const std::string& line, const char word)
{
    const std::string code{line.substr(0, line.find(';'))};
    return code.find(std::string{" "} + word) != std::string::npos;
}

double word_value(const std::string& line, const char word, const double current)
{
    const std::string code{line.substr(0, line.find(';'))};
    for (std::size_t i{code.find(' ')}; i != std::string::npos && i + 1 < code.size();
         i = code.find(' ', i + 1))
    {
        if (code[i + 1] == word)
            return std::stod(code.substr(i + 2));
    }
    return current;
}

// The moves of a G-code in absolute XYZ and relative E, with the label block of the firmware labels (M486) each is in.
std::vector<LabelledMove> labelled_moves(const std::string& gcode)
{
    std::vector<LabelledMove> moves;
    std::istringstream lines{gcode};
    Vec3d position{Vec3d::Zero()};
    int label{-1};
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("M486 S")) {
            label = std::stoi(line.substr(6));
            continue;
        }
        if (!(line.starts_with("G0 ")
              || line.starts_with("G1 ")
              || line.starts_with("G2 ")
              || line.starts_with("G3 ")))
            continue;
        LabelledMove move;
        move.label = label;
        move.from  = position;
        move.to    = Vec3d{
            word_value(line, 'X', position.x()),
            word_value(line, 'Y', position.y()),
            word_value(line, 'Z', position.z())
        };
        move.has_axis = {has_word(line, 'X'), has_word(line, 'Y'), has_word(line, 'Z')};
        move.extrudes =
            word_value(line, 'E', 0.0) > 0.0 && (move.to - move.from).head<2>().norm() > EPSILON;
        position = move.to;
        moves.push_back(move);
    }
    return moves;
}

// The number of moves which put the nozzle at the start of an object and are not inside the label block of that object:
// the last move in XY before the first extrusion of an object after an extrusion of another one.
std::size_t entries_outside_object_block(const std::vector<LabelledMove>& moves)
{
    std::size_t count{0};
    int last_extrusion_label{-1};
    const LabelledMove* last_xy_move{nullptr};
    for (const LabelledMove& move : moves) {
        if (move.extrudes) {
            if (move.label != last_extrusion_label
                && last_extrusion_label != -1
                && last_xy_move != nullptr
                && last_xy_move->label != move.label)
                ++count;
            last_extrusion_label = move.label;
        } else if ((move.to - move.from).head<2>().norm() > EPSILON) {
            last_xy_move = &move;
        }
    }
    return count;
}

// Simulates a firmware which cancels the object `cancelled`: it skips the moves in its label block, X, Y, Z and E
// (the Prusa firmware drops G0 to G3 while the current object is cancelled). Returns the number of extrusions which
// start elsewhere than the G-code expects, in XY (they extrude across the bed) or, with `check_z`, in Z (too high or
// into the print).
std::size_t extrusions_from_wrong_position(
    const std::vector<LabelledMove>& moves,
    const int cancelled,
    const bool check_z = true
)
{
    std::size_t count{0};
    Vec3d nozzle{Vec3d::Zero()};
    for (const LabelledMove& move : moves) {
        if (move.label == cancelled)
            continue;
        const Vec3d error{nozzle - move.from};
        if (move.extrudes && (check_z ? error.norm() : error.head<2>().norm()) > 0.01)
            ++count;
        // The firmware moves only the axes the line gives.
        for (int axis{0}; axis < 3; ++axis)
            if (move.has_axis[axis])
                nozzle[axis] = move.to[axis];
    }
    return count;
}

} // namespace

TEST_CASE_METHOD(
    CancelObjectFixture,
    "The ramping layer change into an object belongs to the label block of the object",
    "[CancelObject][RampingLift]"
)
{
    // Three objects, so that a layer ends with an object which differs from the one which starts the next layer.
    Domain::Model model;
    add_object(model, "first", 0);
    add_object(model, "second", 0, {30.0, 0.0, 0.0});
    add_object(model, "third", 0, {15.0, 30.0, 0.0});
    for (const Domain::ModelObject* object : model.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);

    bool ramping_lift{true};
    SECTION("Ramping lift")
    {
        config.print.items.opt("wipe").set(false);
    }
    SECTION("Ramping lift with avoid crossing perimeters")
    {
        // The layer change starts at the origin of the first object, the end of the ramp then differs from the first
        // point by a rounding error of the scaled coordinates.
        config.print.items.opt("avoid_crossing_perimeters").set(true);
    }
    SECTION("Ramping lift with avoid crossing perimeters and a skirt")
    {
        config.print.items.opt("avoid_crossing_perimeters").set(true);
        config.print.items.opt("skirts").set(1);
        config.print.items.opt("skirt_height").set(3);
    }
    SECTION("Ramping lift with wipe")
    {
        config.print.items.opt("wipe").set(true);
    }
    SECTION("Without ramping lift")
    {
        ramping_lift = false;
    }
    config.print.items.opt("travel_ramping_lift").set(ramping_lift);
    config.print.items.opt("travel_max_lift").set(1.5);
    config.print.items.opt("travel_slope").set(3.);

    Print print;
    const auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
    const auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
    print.update(
        model,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    );
    print.validate();
    const std::string gcode{Test::gcode(print)};
    const std::vector<LabelledMove> moves{labelled_moves(gcode)};
    if (ramping_lift)
        REQUIRE(gcode.find("; layer change") != std::string::npos);

    CHECK(entries_outside_object_block(moves) == 0);
    for (const int cancelled : {0, 1, 2}) {
        INFO("Cancelled object " << cancelled);
        // Without the ramping lift and without a lift of the travel, the plain layer change (`G1 Z`) stays in the block
        // of the last object of the previous layer, and the next object starts at the Z of that layer when it is
        // cancelled. That is not a ramping layer change and not changed here: only XY is checked then.
        CHECK(extrusions_from_wrong_position(moves, cancelled, ramping_lift) == 0);
    }
}

TEST_CASE_METHOD(
    CancelObjectFixture,
    "A layer starts at its first point after a layer G-code which moves the nozzle",
    "[CancelObject][RampingLift]"
)
{
    config.print.items.opt("travel_ramping_lift").set(true);
    config.print.items.opt("travel_max_lift").set(1.5);
    config.print.items.opt("travel_slope").set(3.);

    for (const Domain::ModelObject* object : two_cubes.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);

    const auto slice = [&](const std::string& layer_gcode)
    {
        config.printer.items.opt("layer_gcode").set(layer_gcode);
        Print print;
        const auto preset_metadata =
            create_dummy_selected_preset_metadata(create_dummy_hw_config());
        const auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        print.update(
            two_cubes,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );
        print.validate();
        return Test::gcode(print);
    };

    // The start of the first extrusion after every layer change.
    const auto layer_starts = [](const std::string& gcode)
    {
        std::vector<Vec2d> starts;
        std::istringstream lines{gcode};
        Vec2d position{Vec2d::Zero()};
        bool layer_started{false};
        for (std::string line; std::getline(lines, line);) {
            if (line.starts_with(";LAYER_CHANGE"))
                layer_started = true;
            // Arcs (G2, G3) end at their X and Y as well.
            if (!(line.starts_with("G0 ")
                  || line.starts_with("G1 ")
                  || line.starts_with("G2 ")
                  || line.starts_with("G3 ")))
                continue;
            const Vec2d
                to{word_value(line, 'X', position.x()), word_value(line, 'Y', position.y())};
            if (layer_started
                && word_value(line, 'E', 0.0) > 0.0
                && (to - position).norm() > EPSILON)
            {
                starts.push_back(position);
                layer_started = false;
            }
            position = to;
        }
        return starts;
    };

    // A parking move, e.g. for a time-lapse photo.
    const std::string parking{"G1 X5 Y5 F6000 ; park"};
    const std::string parked_gcode{slice(parking)};
    REQUIRE(parked_gcode.find("; layer change") != std::string::npos);
    REQUIRE(parked_gcode.find(parking) != std::string::npos);
    const std::vector<Vec2d> expected{layer_starts(slice(";AFTER_LAYER_CHANGE"))};
    const std::vector<Vec2d> starts{layer_starts(parked_gcode)};
    REQUIRE(starts.size() == expected.size());
    std::size_t parked_starts{0};
    for (std::size_t i{0}; i < starts.size(); ++i) {
        INFO("Layer " << i << " starts at " << starts[i].x() << ", " << starts[i].y());
        CHECK((starts[i] - expected[i]).norm() < 0.01);
        if ((starts[i] - Vec2d{5., 5.}).norm() < 0.01)
            ++parked_starts;
    }
    CHECK(parked_starts == 0);
}

TEST_CASE_METHOD(
    CancelObjectFixture,
    "A layer G-code which reports the position it moves to drops the pending layer change",
    "[CancelObject][RampingLift]"
)
{
    config.print.items.opt("travel_ramping_lift").set(true);
    config.print.items.opt("travel_max_lift").set(1.5);
    config.print.items.opt("travel_slope").set(3.);

    for (const Domain::ModelObject* object : two_cubes.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);

    const auto slice = [&](const std::string& layer_gcode)
    {
        config.printer.items.opt("layer_gcode").set(layer_gcode);
        Print print;
        const auto preset_metadata =
            create_dummy_selected_preset_metadata(create_dummy_hw_config());
        const auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        print.update(
            two_cubes,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );
        print.validate();
        return labelled_moves(Test::gcode(print));
    };

    // The moves from the end of the layer G-code (the move to `end`) to the first extrusion after it, for every layer.
    const auto travels_after = [](const std::vector<LabelledMove>& moves, const Vec2d& end)
    {
        std::vector<std::vector<LabelledMove>> out;
        std::optional<std::vector<LabelledMove>> current;
        for (const LabelledMove& move : moves) {
            if (current) {
                if (move.extrudes) {
                    current->push_back(move);
                    out.push_back(std::move(*current));
                    current.reset();
                    continue;
                }
                current->push_back(move);
            } else if (move.has_axis[0] && (move.to.head<2>() - end).norm() < EPSILON) {
                current.emplace();
            }
        }
        return out;
    };

    // A parking move which reports where it parks: the rest of the ramping layer change is dropped, the travel to the
    // first point starts at the parking position. The marker move of the reference starts the same search.
    const std::vector<LabelledMove> parked{
        slice("G1 X5 Y5 F6000 ; park\n{position[0] = 5}{position[1] = 5}")
    };
    const std::vector<LabelledMove> reference{slice("G1 X5 Y5 F6000 ; park")};
    const std::vector<std::vector<LabelledMove>> travels{travels_after(parked, Vec2d{5., 5.})};
    const std::vector<std::vector<LabelledMove>> expected{travels_after(reference, Vec2d{5., 5.})};
    REQUIRE(travels.size() > 2);
    REQUIRE(travels.size() == expected.size());
    // The first layer starts without a ramping layer change.
    for (std::size_t i{1}; i < travels.size(); ++i) {
        INFO("Layer " << i);
        const LabelledMove& first_extrusion{travels[i].back()};
        REQUIRE(travels[i].size() > 1);
        // The travel starts at the reported position and reaches the first point of the layer.
        CHECK((travels[i].front().from.head<2>() - Vec2d{5., 5.}).norm() < EPSILON);
        CHECK((first_extrusion.from - expected[i].back().from).norm() < 0.01);
        // It is a travel of its own, planned from the parking position, not the end of the dropped ramp. Both
        // are lifted, go along the line to the first point and end there; what differs is that the planned travel
        // is a ramp of several XY moves (in this configuration: retraction, lift and slope as set above, the
        // parking position far from the objects), while the rest of the old ramp is a single move.
        std::vector<const LabelledMove*> xy_moves;
        for (const LabelledMove& move : travels[i])
            if (!move.extrudes && (move.to - move.from).head<2>().norm() > EPSILON)
                xy_moves.push_back(&move);
        CHECK(xy_moves.size() > 1);
    }
}

namespace {
struct SequentialLine
{
    std::string text;
    // The position before and after the line.
    Vec3d from;
    Vec3d to;
    bool moves_xy{false};
    bool extrudes{false};
    // The label of the object block the line is in, empty outside of every block.
    std::string block;
};

std::vector<SequentialLine> sequential_lines(const std::string& gcode)
{
    std::vector<SequentialLine> out;
    Vec3d position{Vec3d::Zero()};
    std::string block;
    std::istringstream lines{gcode};
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("M486 S")) {
            const std::string id{line.substr(6, line.find_first_of(" ;", 6) - 6)};
            block = id == "-1" ? std::string{} : id;
        } else if (line.starts_with("; printing object ")) {
            block = line.substr(18);
        } else if (line.starts_with("; stop printing object ")) {
            block.clear();
        }
        SequentialLine current{line, position, position, false, false, block};
        const std::string code{line.substr(0, line.find(';'))};
        std::istringstream words{code};
        std::string command;
        words >> command;
        if (command == "G0" || command == "G1" || command == "G2" || command == "G3") {
            for (std::string word; words >> word;) {
                const double value{word.size() > 1 ? std::stod(word.substr(1)) : 0.};
                switch (word.front()) {
                case 'X':
                    current.to.x() = value;
                    break;
                case 'Y':
                    current.to.y() = value;
                    break;
                case 'Z':
                    current.to.z() = value;
                    break;
                case 'E':
                    current.extrudes = value > 0.;
                    break;
                default:
                    break;
                }
            }
            current.moves_xy = (current.to.head<2>() - current.from.head<2>()).norm() > 1e-6;
            current.extrudes = current.extrudes && current.moves_xy;
            position         = current.to;
        }
        out.push_back(std::move(current));
    }
    return out;
}

// The index of the first extrusion of the second object: the first extrusion well below the
// previous one.
std::size_t second_object_start(const std::vector<SequentialLine>& lines)
{
    std::optional<double> previous_z;
    for (std::size_t i{0}; i < lines.size(); ++i) {
        if (!lines[i].extrudes)
            continue;
        if (previous_z && lines[i].from.z() < *previous_z - 1.)
            return i;
        previous_z = lines[i].from.z();
    }
    return lines.size();
}

std::size_t find_line(
    const std::vector<SequentialLine>& lines,
    const std::size_t begin,
    const std::size_t end,
    const std::function<bool(const SequentialLine&)>& predicate
)
{
    for (std::size_t i{begin}; i < end; ++i)
        if (predicate(lines[i]))
            return i;
    return end;
}
} // namespace

TEST_CASE_METHOD(
    CancelObjectFixture,
    "Sequential print runs the between objects G-code before the travel to the next object",
    "[CancelObject]"
)
{
    const Domain::LabelObjectsStyle label_style{GENERATE(
        Domain::LabelObjectsStyle::Firmware,
        Domain::LabelObjectsStyle::Octoprint,
        Domain::LabelObjectsStyle::Disabled
    )};
    const bool ramping_lift{GENERATE(false, true)};
    CAPTURE(int(label_style), ramping_lift);

    config.print.items.opt("complete_objects").set(true);
    config.print.items.opt("gcode_label_objects").set(label_style);
    config.print.items.opt("travel_ramping_lift").set(ramping_lift);
    config.print.items.opt("travel_max_lift").set(1.5);
    config.print.items.opt("retract_lift").set(0.6);
    // The z-hop of a travel: the ramp height with ramping lift, the lift height without.
    const double lift{ramping_lift ? 1.5 : 0.6};
    config.filament.at(0).items.opt("temperature").set(200);
    config.filament.at(0).items.opt("first_layer_temperature").set(215);
    config.filament.at(0).items.opt("bed_temperature").set(60);
    config.filament.at(0).items.opt("first_layer_bed_temperature").set(70);

    for (const Domain::ModelObject* object : two_cubes.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);

    const auto slice = [&](const std::string& between_objects_gcode)
    {
        config.printer.items.opt("between_objects_gcode").set(between_objects_gcode);
        Print print;
        auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
        auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        print.update(
            two_cubes,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );
        print.validate();
        return sequential_lines(Test::gcode(print));
    };

    // The G-code moves the head down, next to the finished object, without reporting it.
    const std::vector<SequentialLine> lines{
        slice("; BETWEEN_OBJECTS_START\nG1 X5 Y5 Z1 F6000\n; BETWEEN_OBJECTS_END")
    };
    const std::vector<SequentialLine> reference{slice("")};

    const std::size_t next_start{second_object_start(lines)};
    REQUIRE(next_start < lines.size());
    std::size_t last_extrusion{next_start - 1};
    while (!lines[last_extrusion].extrudes)
        --last_extrusion;
    double clearing_z{0.};
    for (std::size_t i{0}; i < next_start; ++i)
        if (lines[i].extrudes)
            clearing_z = std::max(clearing_z, lines[i].to.z());

    const std::size_t marker{find_line(
        lines,
        0,
        lines.size(),
        [](const SequentialLine& line) { return line.text == "; BETWEEN_OBJECTS_START"; }
    )};
    const std::size_t marker_end{find_line(
        lines,
        0,
        lines.size(),
        [](const SequentialLine& line) { return line.text == "; BETWEEN_OBJECTS_END"; }
    )};
    REQUIRE(marker > last_extrusion);
    REQUIRE(marker_end < next_start);

    SECTION("The G-code runs after the clearing lift, before the travel")
    {
        // Only the lift moved the head since the end of the finished object.
        CHECK(lines[marker].from.head<2>().isApprox(lines[last_extrusion].to.head<2>()));
        CHECK(lines[marker].from.z() >= clearing_z);
        if (label_style != Domain::LabelObjectsStyle::Disabled)
            CHECK(lines[marker].block.empty());
    }

    SECTION("The G-code runs with the z-hop of the travel above the clearing height")
    {
        // The head is lifted by the z-hop of the travel before the G-code, as a move of Z only.
        CHECK(lines[marker].from.z() >= clearing_z + lift - 1e-6);
        std::size_t lift_move{marker};
        while (lift_move > last_extrusion && lines[lift_move].to == lines[lift_move].from)
            --lift_move;
        REQUIRE(lift_move > last_extrusion);
        INFO(lines[lift_move].text);
        CHECK(lines[lift_move].text.starts_with("G1 Z"));
        CHECK(!lines[lift_move].moves_xy);
    }

    SECTION("The transition gets no higher than with an empty G-code")
    {
        // The travel after the G-code does not lift the head once more: it goes at the height of the G-code and
        // descends at the origin of the next object. The highest point is the one of the travel with an empty
        // G-code, the clearing height and the z-hop.
        const auto peak = [](const std::vector<SequentialLine>& output)
        {
            const std::size_t start{second_object_start(output)};
            std::size_t finished{start - 1};
            while (!output[finished].extrudes)
                --finished;
            double z{0.};
            for (std::size_t i{finished + 1}; i < start; ++i)
                z = std::max(z, output[i].to.z());
            return z;
        };
        CHECK(peak(lines) == Approx(clearing_z + lift));
        CHECK(peak(lines) == Approx(peak(reference)));
    }

    SECTION("The travel to the next object returns to the clearing height first")
    {
        const std::size_t travel{find_line(
            lines,
            marker_end,
            next_start,
            [](const SequentialLine& line) { return line.moves_xy; }
        )};
        REQUIRE(travel < next_start);
        INFO(lines[travel].text);
        CHECK(lines[travel].from.z() >= clearing_z);
        CHECK(lines[travel].to.z() >= clearing_z);
        if (label_style != Domain::LabelObjectsStyle::Disabled)
            CHECK(lines[travel].block.empty());
    }

    SECTION("The next object starts at its first point")
    {
        const std::size_t reference_start{second_object_start(reference)};
        REQUIRE(reference_start < reference.size());
        CHECK(lines[next_start].from.isApprox(reference[reference_start].from, 1e-6));
        CHECK(lines[next_start].to.isApprox(reference[reference_start].to, 1e-6));
    }

    SECTION("An empty G-code adds no move")
    {
        // Between the first layer temperatures and the travel, the reference has no move at the clearing height:
        // the travel starts as before, with its lift or with nothing. A non-empty G-code adds the forced move
        // to the clearing height there (with ramping lift, where the travel does not start with a lift).
        const std::size_t start{second_object_start(reference)};
        std::size_t finished{start - 1};
        while (!reference[finished].extrudes)
            --finished;
        const std::size_t travel{find_line(
            reference,
            finished + 1,
            start,
            [](const SequentialLine& line) { return line.moves_xy; }
        )};
        const std::size_t set{find_line(
            reference,
            finished + 1,
            start,
            [](const SequentialLine& line) { return line.text.starts_with("M104 S215"); }
        )};
        REQUIRE(set < travel);
        for (std::size_t i{set + 1}; i < travel; ++i) {
            INFO(reference[i].text);
            if (reference[i].to != reference[i].from || reference[i].text.starts_with("G1 Z"))
                CHECK(reference[i].to.z() > clearing_z + 1e-6);
        }
    }

    SECTION("The first layer temperatures are set before the travel")
    {
        for (const std::vector<SequentialLine>* output : {&lines, &reference}) {
            const std::size_t start{second_object_start(*output)};
            std::size_t finished{start - 1};
            while (!(*output)[finished].extrudes)
                --finished;
            const std::size_t travel{find_line(
                *output,
                finished + 1,
                start,
                [](const SequentialLine& line) { return line.moves_xy; }
            )};
            for (const std::string temperature : {"M104 S215", "M140 S70"}) {
                INFO(temperature);
                const std::size_t set{find_line(
                    *output,
                    finished + 1,
                    start,
                    [&](const SequentialLine& line) { return line.text.starts_with(temperature); }
                )};
                REQUIRE(set < start);
                CHECK(set < travel);
                CHECK((*output)[set].from.z() >= clearing_z);
            }
        }
    }
}

TEST_CASE_METHOD(
    CancelObjectFixture,
    "Sequential print travels to the next object from the position the between objects G-code reports",
    "[CancelObject]"
)
{
    config.print.items.opt("complete_objects").set(true);
    config.print.items.opt("travel_ramping_lift").set(true);
    config.print.items.opt("travel_max_lift").set(1.5);
    config.print.items.opt("travel_slope").set(3.);

    for (const Domain::ModelObject* object : two_cubes.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);

    const auto slice = [&](const std::string& between_objects_gcode)
    {
        config.printer.items.opt("between_objects_gcode").set(between_objects_gcode);
        Print print;
        auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
        auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        print.update(
            two_cubes,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );
        print.validate();
        return sequential_lines(Test::gcode(print));
    };

    // The G-code parks the head next to the finished object, down at Z 1, and reports where.
    const std::vector<SequentialLine> lines{slice(
        "; BETWEEN_OBJECTS_START\nG1 X5 Y5 Z1 F6000\n{position[0] = 5}{position[1] = 5}{position[2] = 1}\n"
        "; BETWEEN_OBJECTS_END"
    )};
    const std::vector<SequentialLine> reference{slice("")};

    const std::size_t next_start{second_object_start(lines)};
    REQUIRE(next_start < lines.size());
    double clearing_z{0.};
    for (std::size_t i{0}; i < next_start; ++i)
        if (lines[i].extrudes)
            clearing_z = std::max(clearing_z, lines[i].to.z());
    const std::size_t marker_end{find_line(
        lines,
        0,
        lines.size(),
        [](const SequentialLine& line) { return line.text == "; BETWEEN_OBJECTS_END"; }
    )};
    REQUIRE(marker_end < next_start);

    // The travel to the origin of the next object: the XY moves after the G-code, before the label block of the
    // next object starts.
    const std::size_t block_start{find_line(
        lines,
        marker_end,
        next_start,
        [](const SequentialLine& line) { return !line.block.empty(); }
    )};
    std::vector<const SequentialLine*> travel;
    for (std::size_t i{marker_end}; i < block_start; ++i)
        if (lines[i].moves_xy)
            travel.push_back(&lines[i]);
    REQUIRE(!travel.empty());

    const Vec2d parked{5., 5.};
    const Vec2d origin{travel.back()->to.head<2>()};
    // It starts at the reported position, after the forced move back to the height the G-code started at: the
    // clearing height and the z-hop of the travel (1.5). It does not lift the head again.
    CHECK((travel.front()->from.head<2>() - parked).norm() < EPSILON);
    CHECK(travel.front()->from.z() == Approx(clearing_z + 1.5));
    for (const SequentialLine* move : travel)
        CHECK(move->to.z() <= clearing_z + 1.5 + 1e-6);
    // It follows the line from the reported position to the next object.
    const Vec2d direction{(origin - parked).normalized()};
    for (const SequentialLine* move : travel) {
        INFO(move->text);
        const Vec2d offset{move->to.head<2>() - parked};
        CHECK(std::abs(offset.x() * direction.y() - offset.y() * direction.x()) < 0.01);
    }
    // And the next object starts at its first point.
    const std::size_t reference_start{second_object_start(reference)};
    REQUIRE(reference_start < reference.size());
    CHECK(lines[next_start].from.isApprox(reference[reference_start].from, 1e-6));
}

TEST_CASE_METHOD(
    CancelObjectFixture,
    "Sequential print does not repeat the move to the next object which the between objects G-code reports",
    "[CancelObject]"
)
{
    const bool ramping_lift{GENERATE(false, true)};
    CAPTURE(ramping_lift);
    config.print.items.opt("complete_objects").set(true);
    config.print.items.opt("travel_ramping_lift").set(ramping_lift);
    config.print.items.opt("travel_max_lift").set(1.5);
    config.print.items.opt("retract_lift").set(0.6);
    config.print.items.opt("travel_slope").set(3.);

    for (const Domain::ModelObject* object : two_cubes.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);

    const auto slice = [&](const std::string& between_objects_gcode)
    {
        config.printer.items.opt("between_objects_gcode").set(between_objects_gcode);
        Print print;
        auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
        auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        print.update(
            two_cubes,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );
        print.validate();
        return sequential_lines(Test::gcode(print));
    };
    // The origin of the next object: the end of the travel from the finished object, which descends there (the
    // travel is lifted in both configurations) from the height of the travel to the clearing height.
    const auto origin_of_next_object = [](const std::vector<SequentialLine>& output)
    {
        const std::size_t start{second_object_start(output)};
        REQUIRE(start < output.size());
        std::size_t finished{start - 1};
        while (!output[finished].extrudes)
            --finished;
        // The travel to the origin is the first XY move after the first layer temperature of the next object.
        const std::size_t set{find_line(
            output,
            finished + 1,
            start,
            [](const SequentialLine& line) { return line.text.starts_with("M104"); }
        )};
        const std::size_t travel{find_line(
            output,
            set,
            start,
            [](const SequentialLine& line) { return line.moves_xy; }
        )};
        REQUIRE(travel < start);
        const std::size_t descent{find_line(
            output,
            travel,
            start,
            [](const SequentialLine& line) { return !line.moves_xy && line.to.z() < line.from.z() - 1e-6; }
        )};
        REQUIRE(descent < start);
        return output[descent].to.head<2>().eval();
    };

    // With an empty G-code, the travel to the next object ends at its origin.
    const Vec2d origin{origin_of_next_object(slice(""))};
    std::ostringstream gcode;
    gcode << std::fixed << std::setprecision(3) << "; BETWEEN_OBJECTS_START\nG1 X" << origin.x() << " Y" << origin.y()
          << " F6000\n{position[0] = " << origin.x() << "}{position[1] = " << origin.y()
          << "}\n; BETWEEN_OBJECTS_END";
    // The G-code moves the head to the origin of the next object and reports it: the head is there, the G-code
    // writer knows it, and the travel to the next object has no XY move to make. Without the report, the writer
    // would believe the head is at the end of the finished object and would write the move to the origin again.
    const std::vector<SequentialLine> lines{slice(gcode.str())};
    const std::size_t next_start{second_object_start(lines)};
    REQUIRE(next_start < lines.size());
    const std::size_t marker_end{find_line(
        lines,
        0,
        lines.size(),
        [](const SequentialLine& line) { return line.text == "; BETWEEN_OBJECTS_END"; }
    )};
    REQUIRE(marker_end < next_start);
    // Up to the travel to the first point of the next object, which starts at the origin.
    const std::size_t first_point_travel{find_line(
        lines,
        marker_end,
        next_start,
        [&](const SequentialLine& line) { return line.moves_xy; }
    )};
    REQUIRE(first_point_travel < next_start);
    CHECK((lines[first_point_travel].from.head<2>() - origin).norm() < 0.01);
    for (std::size_t i{marker_end + 1}; i < first_point_travel; ++i) {
        INFO(lines[i].text);
        const std::string code{lines[i].text.substr(0, lines[i].text.find(';'))};
        const bool g1{code.starts_with("G1 ") || code.starts_with("G0 ")};
        CHECK(!(g1 && (code.find(" X") != std::string::npos || code.find(" Y") != std::string::npos)));
    }
}

TEST_CASE_METHOD(
    CancelObjectFixture,
    "Sequential print without a z-hop runs the between objects G-code at the clearing height",
    "[CancelObject]"
)
{
    const bool ramping_lift{GENERATE(false, true)};
    CAPTURE(ramping_lift);
    config.print.items.opt("complete_objects").set(true);
    config.print.items.opt("travel_ramping_lift").set(ramping_lift);
    config.print.items.opt("travel_max_lift").set(0.);
    config.print.items.opt("retract_lift").set(0.);
    config.filament.at(0).items.opt("temperature").set(200);
    config.filament.at(0).items.opt("first_layer_temperature").set(215);

    for (const Domain::ModelObject* object : two_cubes.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);

    config.printer.items.opt("between_objects_gcode").set(std::string{"; BETWEEN_OBJECTS_START\nG92 E0"});
    Print print;
    auto preset_metadata = create_dummy_selected_preset_metadata(create_dummy_hw_config());
    auto metadata        = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
    print.update(
        two_cubes,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    );
    print.validate();
    const std::vector<SequentialLine> lines{sequential_lines(Test::gcode(print))};

    const std::size_t next_start{second_object_start(lines)};
    REQUIRE(next_start < lines.size());
    double clearing_z{0.};
    for (std::size_t i{0}; i < next_start; ++i)
        if (lines[i].extrudes)
            clearing_z = std::max(clearing_z, lines[i].to.z());
    const std::size_t marker{find_line(
        lines,
        0,
        lines.size(),
        [](const SequentialLine& line) { return line.text == "; BETWEEN_OBJECTS_START"; }
    )};
    // The first layer temperature of the next object: the last one before the G-code (the start G-code sets it too).
    std::size_t set{marker};
    for (std::size_t i{marker}; i-- > 0;)
        if (lines[i].text.starts_with("M104 S215")) {
            set = i;
            break;
        }
    std::size_t last_extrusion{next_start - 1};
    while (!lines[last_extrusion].extrudes)
        --last_extrusion;
    REQUIRE(set < marker);
    REQUIRE(set > last_extrusion);
    // Nothing to lift by: no move between the first layer temperatures and the G-code, which runs at the clearing
    // height.
    for (std::size_t i{set + 1}; i < marker; ++i) {
        INFO(lines[i].text);
        CHECK(lines[i].to == lines[i].from);
    }
    CHECK(lines[marker].from.z() == Approx(clearing_z));
}
