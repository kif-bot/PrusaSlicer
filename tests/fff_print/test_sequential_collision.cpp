#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Directories.hpp"
#include "libslic3r/SequentialPrint.hpp"
#include "test_data.hpp"

using namespace Slic3r;
using namespace Test;

using Biz::Algorithms::ModelObject::add_volume;

namespace {

// The resources of the source tree hold the printer gantry geometries.
class ResourcesFixture
{
public:
    ResourcesFixture() : m_previous{resources_dir()}
    {
        set_resources_dir(
            (std::filesystem::path{TEST_DATA_DIR} / ".." / ".." / "resources").string()
        );
    }

    ~ResourcesFixture()
    {
        set_resources_dir(m_previous);
    }

private:
    std::string m_previous;
};

// A printer without gantry data: the extruder is modelled by the clearance radius and height.
TestConfig generic_printer(double clearance_radius = 10., double clearance_height = 20.)
{
    TestConfig config;
    config.printer.items.opt("printer_model").set(std::string{});
    config.printer.items.opt("printer_notes").set(std::string{});
    config.printer.items.opt("bed_shape")
        .set(std::vector<Vec2d>{{0., 0.}, {250., 0.}, {250., 210.}, {0., 210.}});
    config.printer.items.opt("extruder_clearance_radius").set(clearance_radius);
    config.printer.items.opt("extruder_clearance_height").set(clearance_height);
    config.print.items.opt("complete_objects").set(true);
    return config;
}

struct Box
{
    std::string name;
    // Corner with the minimum X and Y on the bed.
    Vec2d position;
    double height;
    double size{20.};
    bool printable{true};
};

// One object per box, in the given order (the print order).
Domain::Model make_model(const std::vector<Box>& boxes)
{
    Domain::Model model;
    for (const Box& box : boxes) {
        Domain::ModelObject* object = model.add_object();
        object->name                = box.name;
        add_volume(
            object,
            Domain::TriangleMesh{
                Biz::Algorithms::TriangleMesh::its_make_cube(box.size, box.size, box.height)
            }
        );
        Domain::ModelInstance* instance = object->add_instance();
        instance->set_offset(Vec3d{box.position.x(), box.position.y(), 0.});
        instance->printable = box.printable;
    }
    return model;
}

std::optional<std::pair<std::string, std::string>>
conflict(const std::vector<Box>& boxes, const TestConfig& config)
{
    return check_sequential_conflict(make_model(boxes), config.get_view());
}

using Names = std::optional<std::pair<std::string, std::string>>;

// Heights of the extruder slices in millimetres.
std::set<double> slice_heights(const Sequential::PrinterGeometry& geometry)
{
    std::set<double> heights;
    for (const auto& [height, polygons] : geometry.extruder_slices) {
        heights.insert(unscaled(height));
    }
    return heights;
}

} // namespace

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential printer geometry is chosen by printer model",
    "[SequentialPrint]"
)
{
    // The highest slice of each gantry model, as in the 2.9.7 data.
    const std::map<std::string, double> top_slice{
        {"COREONE", 170.},
        {"COREONEMMU3", 170.},
        {"COREONEOAK", 170.},
        {"COREONE_INDX", 170.},
        {"COREONE_INDX4T", 170.},
        {"COREONE_INDX8T", 170.},
        {"COREONEL", 185.},
        {"MINI", 100.},
        {"MINIIS", 100.},
        {"MK3", 17.},
        {"MK3S", 17.},
        {"MK3.5", 17.},
        {"MK3.9", 22.},
        {"MK4", 22.},
        {"MK4IS", 22.},
        {"MK3.9S", 32.},
        {"MK4S", 32.},
        {"XL", 280.},
        {"XL5IS", 280.},
    };
    for (const auto& [model, top] : top_slice) {
        TestConfig config = generic_printer();
        config.printer.items.opt("printer_model").set(model);
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config.get_view());
        INFO("printer_model " << model);
        REQUIRE(!slice_heights(geometry).empty());
        CHECK(*slice_heights(geometry).rbegin() == top);
        CHECK(geometry.convex_heights.count(0) == 1);
    }

    SECTION("A profile derived from 2.x is matched by its printer notes")
    {
        TestConfig config = generic_printer();
        config.printer.items.opt("printer_model").set(std::string{"MY_MK4S"});
        config.printer.items.opt("printer_notes")
            .set(std::string{"PRINTER_VENDOR_PRUSA3D\nPRINTER_MODEL_MK4S\n"});
        CHECK(
            slice_heights(sequential_printer_geometry(config.get_view()))
            == std::set<double>{0., 5., 7., 11., 12., 32.}
        );
    }

    SECTION("The printer model decides over the printer notes")
    {
        TestConfig config = generic_printer();
        config.printer.items.opt("printer_model").set(std::string{"COREONE"});
        config.printer.items.opt("printer_notes")
            .set(std::string{"PRINTER_VENDOR_PRUSA3D\nPRINTER_MODEL_MK4S\n"});
        CHECK(*slice_heights(sequential_printer_geometry(config.get_view())).rbegin() == 170.);
    }

    SECTION("An unknown printer uses the clearance radius and height")
    {
        TestConfig config = generic_printer(10., 25.);
        config.printer.items.opt("printer_model").set(std::string{"UNKNOWN"});
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config.get_view());
        CHECK(slice_heights(geometry) == std::set<double>{0., 1., 25.});
        CHECK(geometry.convex_heights == std::set<coord_t>{0});
    }

    SECTION("Missing gantry data falls back to the clearance radius and height")
    {
        set_resources_dir((std::filesystem::path{TEST_DATA_DIR} / "no-such-resources").string());
        TestConfig config = generic_printer(10., 25.);
        config.printer.items.opt("printer_model").set(std::string{"MK4S"});
        CHECK(
            slice_heights(sequential_printer_geometry(config.get_view()))
            == std::set<double>{0., 1., 25.}
        );
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Every bundled FFF printer model has its gantry geometry or uses the clearance model",
    "[SequentialPrint]"
)
{
    // The printer models of the bundled printers, as the printer configurations set them.
    const std::filesystem::path vendor{
        std::filesystem::path{resources_dir()}
        / "presets"
        / "prusa-research-fff"
        / "PrusaResearch"
        / "vendor.yaml"
    };
    std::ifstream in{vendor};
    REQUIRE(in);
    const std::regex legacy_models{R"(^legacy_printer_model:\s*\[([^\]]*)\])"};
    std::set<std::string> models;
    for (std::string line; std::getline(in, line);) {
        std::smatch match;
        if (std::regex_search(line, match, legacy_models)) {
            std::stringstream list{match[1].str()};
            for (std::string model; std::getline(list, model, ',');) {
                model.erase(0, model.find_first_not_of(' '));
                model.erase(model.find_last_not_of(' ') + 1);
                models.insert(model);
            }
        }
    }
    REQUIRE(models.count("MK4S") == 1);

    // No gantry data in 2.9.7 (MK2.x) or not confirmed (XL+).
    const std::set<std::string>
        clearance_model{"MK2.5", "MK2.5S", "MK2.5SMMU2S", "MK2S", "XLP1T", "XLP2T", "XLP5T"};
    for (const std::string& model : models) {
        TestConfig config = generic_printer(10., 25.);
        config.printer.items.opt("printer_model").set(model);
        INFO("printer_model " << model);
        const bool generic = slice_heights(sequential_printer_geometry(config.get_view()))
            == std::set<double>{0., 1., 25.};
        CHECK(generic == (clearance_model.count(model) == 1));
    }
}

TEST_CASE_METHOD(ResourcesFixture, "Sequential collision check", "[SequentialPrint]")
{
    // Clearance radius 10 mm, gantry at 20 mm spanning the bed in X.
    const TestConfig config = generic_printer(10., 20.);

    SECTION("Short objects far apart")
    {
        CHECK(conflict({{"A", {20., 20.}, 10.}, {"B", {150., 20.}, 10.}}, config) == Names{});
    }

    SECTION("Short objects closer than the clearance radius")
    {
        CHECK(
            conflict({{"A", {20., 20.}, 10.}, {"B", {45., 20.}, 10.}}, config) == Names{{"A", "B"}}
        );
    }

    SECTION("A tall object printed first is hit by the gantry")
    {
        // Same Y, far apart in X: only the gantry reaches the first object.
        CHECK(
            conflict({{"Tall", {20., 100.}, 30.}, {"Short", {200., 100.}, 10.}}, config)
            == Names{{"Tall", "Short"}}
        );
    }

    SECTION("The same objects printed in the other order")
    {
        CHECK(
            conflict({{"Short", {200., 100.}, 10.}, {"Tall", {20., 100.}, 30.}}, config) == Names{}
        );
    }

    SECTION("A tall object out of the gantry's reach")
    {
        CHECK(
            conflict({{"Tall", {20., 20.}, 30.}, {"Short", {200., 150.}, 10.}}, config) == Names{}
        );
    }

    SECTION("A single object")
    {
        CHECK(conflict({{"A", {20., 20.}, 50.}}, config) == Names{});
    }

    SECTION("A long object on a bed deeper than wide")
    {
        // 180 x 250 mm bed: the 200 mm long object fits its depth, not its width.
        TestConfig deep_bed = generic_printer(10., 20.);
        deep_bed.printer.items.opt("bed_shape")
            .set(std::vector<Vec2d>{{0., 0.}, {180., 0.}, {180., 250.}, {0., 250.}});
        Domain::Model model = make_model({{"Long", {20., 20.}, 10.}, {"Cube", {150., 20.}, 10.}});
        Domain::ModelObject* long_object = model.objects.front();
        long_object->clear_volumes();
        add_volume(
            long_object,
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_cube(20., 200., 10.)}
        );
        CHECK(check_sequential_conflict(model, deep_bed.get_view()) == Names{});
    }

    SECTION("An object almost as wide as the bed")
    {
        // 249 mm on a 250 mm bed: the polygon of the solver is grown a little to contain the
        // object, the object itself fits.
        Domain::Model model = make_model({{"Rail", {0.5, 20.}, 10.}, {"Cube", {120., 120.}, 10.}});
        Domain::ModelObject* rail = model.objects.front();
        rail->clear_volumes();
        add_volume(
            rail,
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_cube(249., 20., 10.)}
        );
        CHECK(check_sequential_conflict(model, config.get_view()) == Names{});
    }

    SECTION("A clearance height in tenths of a millimetre")
    {
        // 16.1 mm is not exactly representable: the heights of the objects must use the same
        // scaled value as the extruder model.
        CHECK(
            conflict({{"A", {20., 20.}, 20.}, {"B", {45., 20.}, 20.}}, generic_printer(10., 16.1))
            == Names{{"A", "B"}}
        );
    }

    SECTION("An unprintable instance is not printed")
    {
        CHECK(
            conflict({{"A", {20., 20.}, 10., 20., false}, {"B", {45., 20.}, 10.}}, config)
            == Names{}
        );
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential collision check of instances of one object",
    "[SequentialPrint]"
)
{
    const TestConfig config = generic_printer(10., 20.);
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name                = "Box";
    add_volume(
        object,
        Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_cube(20., 20., 10.)}
    );
    object->add_instance()->set_offset(Vec3d{20., 20., 0.});
    Domain::ModelInstance* second = object->add_instance();

    SECTION("Far apart")
    {
        second->set_offset(Vec3d{150., 20., 0.});
        CHECK(check_sequential_conflict(model, config.get_view()) == Names{});
    }
    SECTION("Too close")
    {
        second->set_offset(Vec3d{45., 20., 0.});
        CHECK(check_sequential_conflict(model, config.get_view()) == Names{{"Box", "Box"}});
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential collision check with degenerate input",
    "[SequentialPrint]"
)
{
    SECTION("Empty model")
    {
        CHECK(check_sequential_conflict(Domain::Model{}, generic_printer().get_view()) == Names{});
    }
    SECTION("Zero clearance radius and height")
    {
        const TestConfig config = generic_printer(0., 0.);
        CHECK_NOTHROW(conflict({{"A", {20., 20.}, 10.}, {"B", {45., 20.}, 10.}}, config));
    }
    SECTION("Negative clearance radius and height")
    {
        const TestConfig config = generic_printer(-5., -5.);
        CHECK_NOTHROW(conflict({{"A", {20., 20.}, 10.}, {"B", {45., 20.}, 10.}}, config));
    }
    SECTION("Circular bed")
    {
        TestConfig config = generic_printer();
        std::vector<Vec2d> circle;
        for (int i = 0; i < 64; ++i) {
            const double a = 2. * M_PI * i / 64.;
            circle.emplace_back(100. + 100. * std::cos(a), 100. + 100. * std::sin(a));
        }
        config.printer.items.opt("bed_shape").set(circle);
        CHECK_NOTHROW(conflict({{"A", {60., 60.}, 10.}, {"B", {120., 60.}, 10.}}, config));
    }
    SECTION("Object larger than the bed")
    {
        // The solver cannot check it. Print reports that as a warning of its own.
        CHECK_THROWS(
            conflict({{"A", {0., 0.}, 10., 400.}, {"B", {45., 20.}, 10.}}, generic_printer())
        );
    }
    SECTION("Very flat object")
    {
        CHECK_NOTHROW(
            conflict({{"A", {20., 20.}, 0.01}, {"B", {45., 20.}, 10.}}, generic_printer())
        );
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Print reports a sequential collision as a warning",
    "[SequentialPrint]"
)
{
    auto warnings_of = [](TestConfig config, const std::vector<Box>& boxes)
    {
        Domain::Model model = make_model(boxes);
        Domain::Bed bed;
        Domain::BedInstance bed_instance{bed};
        for (const Domain::ModelObject* object : model.objects) {
            for (Domain::ModelInstance* instance : object->instances) {
                bed_instance.model_instances.push_back(instance);
            }
        }
        Print print;
        const auto preset_metadata =
            create_dummy_selected_preset_metadata(create_dummy_hw_config());
        const auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        print.update(
            model,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );
        print.validate();
        std::vector<Biz::Slicing::Warning> warnings;
        print.append_warning_callback = [&warnings](Biz::Slicing::Warning warning)
        { warnings.push_back(std::move(warning)); };
        print.process();
        std::vector<Biz::Slicing::Warning> collisions;
        for (Biz::Slicing::Warning& warning : warnings) {
            if (warning.code == Biz::Slicing::WarningCode::SequentialCollision
                || warning.code == Biz::Slicing::WarningCode::SequentialCollisionCheckFailed)
            {
                collisions.push_back(std::move(warning));
            }
        }
        return collisions;
    };
    const std::vector<Box> colliding{{"Tall", {20., 100.}, 30.}, {"Short", {200., 100.}, 10.}};

    SECTION("Sequential print")
    {
        const std::vector<Biz::Slicing::Warning> collisions =
            warnings_of(generic_printer(10., 20.), colliding);
        REQUIRE(collisions.size() == 1);
        CHECK(collisions.front().code == Biz::Slicing::WarningCode::SequentialCollision);
        CHECK(collisions.front().severity == Biz::Slicing::WarningSeverity::HIGH);
        const auto& payload =
            std::get<Biz::Slicing::SequentialCollisionWarningPayload>(collisions.front().payload);
        CHECK(payload.object_names == std::array<std::string, 2>{"Tall", "Short"});
    }
    SECTION("Sequential print without collision")
    {
        CHECK(warnings_of(generic_printer(10., 20.), {colliding[1], colliding[0]}).empty());
    }
    SECTION("A check that cannot be done")
    {
        // The solver refuses an object larger than the bed. The slicing goes on with a warning.
        const std::vector<Biz::Slicing::Warning> warnings = warnings_of(
            generic_printer(10., 20.),
            {{"Large", {0., 0.}, 10., 400.}, {"Small", {200., 100.}, 10.}}
        );
        REQUIRE(warnings.size() == 1);
        CHECK(warnings.front().code == Biz::Slicing::WarningCode::SequentialCollisionCheckFailed);
        CHECK(warnings.front().severity == Biz::Slicing::WarningSeverity::HIGH);
        CHECK(std::holds_alternative<std::monostate>(warnings.front().payload));
    }
    SECTION("A check that cannot be done for the range of the coordinates")
    {
        // On a 1000 mm bed, the generic gantry spans 1000 mm on each side of the nozzle. A 300 mm
        // box taller than the clearance height fits the bed, but with the gantry it leaves the
        // range of the coordinates of the check. The warning names it.
        TestConfig config = generic_printer(10., 20.);
        config.printer.items.opt("bed_shape")
            .set(std::vector<Vec2d>{{0., 0.}, {1000., 0.}, {1000., 1000.}, {0., 1000.}});
        const std::vector<Biz::Slicing::Warning> warnings =
            warnings_of(config, {{"Wide", {100., 100.}, 30., 300.}, {"Small", {700., 700.}, 10.}});
        REQUIRE(warnings.size() == 1);
        CHECK(warnings.front().code == Biz::Slicing::WarningCode::SequentialCollisionCheckFailed);
        CHECK(warnings.front().severity == Biz::Slicing::WarningSeverity::HIGH);
        const auto* payload = std::get_if<Biz::Slicing::SequentialCheckOutOfRangeWarningPayload>(
            &warnings.front().payload
        );
        REQUIRE(payload != nullptr);
        CHECK(payload->object_name == "Wide");

        // Without a name, the generic warning, as the arrange gives it.
        const std::vector<Biz::Slicing::Warning> unnamed =
            warnings_of(config, {{"", {100., 100.}, 30., 300.}, {"Small", {700., 700.}, 10.}});
        REQUIRE(unnamed.size() == 1);
        CHECK(unnamed.front().code == Biz::Slicing::WarningCode::SequentialCollisionCheckFailed);
        CHECK(std::holds_alternative<std::monostate>(unnamed.front().payload));
    }
    SECTION("Not a sequential print")
    {
        TestConfig config = generic_printer(10., 20.);
        config.print.items.opt("complete_objects").set(false);
        CHECK(warnings_of(config, colliding).empty());
    }
}
