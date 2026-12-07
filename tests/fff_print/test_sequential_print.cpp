#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <sstream>
#include <string>
#include <vector>

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "libslic3r/GCode.hpp"
#include "test_data.hpp"

using namespace Slic3r;
using namespace Test;

using Biz::Algorithms::ModelObject::add_volume;
using Biz::Algorithms::ModelObject::ensure_on_bed;

namespace {

// Labels of the object instances in the order in which they are printed. Only label blocks with
// an extrusion count (the header at the start declares every object with an empty block), and
// consecutive blocks of one instance (one per layer) are merged.
std::vector<std::string> printed_instance_order(const std::string& gcode)
{
    const std::string start_token{"; printing object "};
    const std::string stop_token{"; stop printing object "};
    std::vector<std::string> order;
    std::string current;
    bool extruded = false;
    std::istringstream stream{gcode};
    for (std::string line; std::getline(stream, line);) {
        if (line.rfind(start_token, 0) == 0) {
            current  = line.substr(start_token.size());
            extruded = false;
        } else if (line.rfind(stop_token, 0) == 0) {
            if (extruded && (order.empty() || order.back() != current)) {
                order.push_back(current);
            }
            current.clear();
        } else if (!current.empty()
                   && line.rfind("G1 ", 0) == 0
                   && line.find(" E") != std::string::npos)
        {
            extruded = true;
        }
    }
    return order;
}

} // namespace

TEST_CASE("Sequential print follows the model object order", "[SequentialPrint]")
{
    TestConfig config;
    config.print.items.opt("complete_objects").set(true);
    config.print.items.opt("gcode_label_objects").set(Domain::LabelObjectsStyle::Octoprint);
    config.print.items.opt("skirts").set(0);

    // Three objects with two instances each. The objects are added in the order C, A, B, at the
    // X positions of the columns 1, 2, 0, and the first instance of each object is behind the
    // second one, so that neither the names nor the positions agree with the model order. The
    // second instance is rotated, so the two instances of an object belong to two PrintObjects,
    // and the PrintObject of the second instance comes first in Print::objects().
    Domain::Model model;
    const std::vector<std::pair<std::string, double>> objects{{"C", 1.}, {"A", 2.}, {"B", 0.}};
    for (const auto& [name, column] : objects) {
        Domain::ModelObject* object = model.add_object();
        object->name                = name;
        add_volume(object, Test::mesh(TestMesh::cube_20x20x20));
        object->add_instance()->set_offset(Vec3d{40. + 70. * column, 140., 0.});
        Domain::ModelInstance* second = object->add_instance();
        second->set_offset(Vec3d{40. + 70. * column, 40., 0.});
        second->set_rotation(Domain::Z, M_PI / 2.);
        ensure_on_bed(*object);
    }

    Domain::Bed model_bed;
    Domain::BedInstance bed_instance{model_bed};
    for (const Domain::ModelObject* object : model.objects) {
        for (Domain::ModelInstance* instance : object->instances) {
            bed_instance.model_instances.push_back(instance);
        }
    }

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

    // Each instance is printed completely, object by object in the model order,
    // and the instances of one object in their order.
    CHECK(
        printed_instance_order(gcode)
        == std::vector<std::string>{
            "C id:0 copy 0",
            "C id:0 copy 1",
            "A id:1 copy 0",
            "A id:1 copy 1",
            "B id:2 copy 0",
            "B id:2 copy 1"
        }
    );
}
