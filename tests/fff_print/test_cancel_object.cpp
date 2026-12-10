#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <fstream>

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
