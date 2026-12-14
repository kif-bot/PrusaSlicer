#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Directories.hpp"
#include "libslic3r/SequentialArrange.hpp"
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

// A printer without gantry data: a nozzle, a box of the clearance radius at 1 mm and a gantry
// spanning the bed in X at the clearance height.
TestConfig generic_printer(const Vec2d& bed_size = {250., 210.})
{
    TestConfig config;
    config.printer.items.opt("printer_model").set(std::string{});
    config.printer.items.opt("printer_notes").set(std::string{});
    config.printer.items.opt("bed_shape")
        .set(std::vector<Vec2d>{{0., 0.}, {bed_size.x(), 0.}, bed_size, {0., bed_size.y()}});
    config.printer.items.opt("extruder_clearance_radius").set(10.);
    config.printer.items.opt("extruder_clearance_height").set(20.);
    config.print.items.opt("complete_objects").set(true);
    return config;
}

struct Box
{
    std::string name;
    double height;
    double size{20.};
    int instances{1};
    bool printable{true};
    // Size in X when set, otherwise size.
    double length{0.};
    // How far the mesh lies from the origin of its object in X.
    double mesh_x{0.};
};

// One object per box with its instances, all at the same place (as loaded, before arrange).
Domain::Model make_model(const std::vector<Box>& boxes)
{
    Domain::Model model;
    for (const Box& box : boxes) {
        Domain::ModelObject* object = model.add_object();
        object->name                = box.name;
        auto its                    = Biz::Algorithms::TriangleMesh::
            its_make_cube(box.length > 0. ? box.length : box.size, box.size, box.height);
        for (auto& vertex : its.vertices) {
            vertex.x() += float(box.mesh_x);
        }
        add_volume(object, Domain::TriangleMesh{std::move(its)});
        for (int i = 0; i < box.instances; ++i) {
            Domain::ModelInstance* instance = object->add_instance();
            instance->set_offset(Vec3d{100., 100., 0.});
            instance->printable = box.printable;
        }
    }
    return model;
}

std::vector<const Domain::ModelInstance*> all_instances(const Domain::Model& model)
{
    std::vector<const Domain::ModelInstance*> instances;
    for (const Domain::ModelObject* object : model.objects) {
        instances.insert(instances.end(), object->instances.begin(), object->instances.end());
    }
    return instances;
}

const Domain::ModelInstance* find_instance(const Domain::Model& model, const std::size_t id)
{
    for (const Domain::ModelObject* object : model.objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            if (instance->id().id == id) {
                return instance;
            }
        }
    }
    return nullptr;
}

// Object names in print order on one bed.
std::vector<std::string> print_order(
    const Domain::Model& model,
    const SequentialArrangeResult& result,
    const std::size_t bed
)
{
    std::vector<std::string> names;
    for (const SequentialArrangePlacement& placement : result.placements) {
        if (placement.bed == bed) {
            names.push_back(find_instance(model, placement.instance_id)->get_object()->name);
        }
    }
    return names;
}

// The model of one bed as the arrange leaves it: the objects in print order, the instances at
// their arranged position.
Domain::Model
bed_model(const Domain::Model& model, const SequentialArrangeResult& result, const std::size_t bed)
{
    Domain::Model out;
    std::map<const Domain::ModelObject*, Domain::ModelObject*> copies;
    for (const SequentialArrangePlacement& placement : result.placements) {
        if (placement.bed != bed) {
            continue;
        }
        const Domain::ModelInstance* instance = find_instance(model, placement.instance_id);
        const Domain::ModelObject* object     = instance->get_object();
        auto it                               = copies.find(object);
        if (it == copies.end()) {
            Domain::ModelObject* copy = out.add_object();
            copy->name                = object->name;
            add_volume(copy, object->raw_mesh());
            it = copies.emplace(object, copy).first;
        }
        Domain::ModelInstance* copy = it->second->add_instance();
        Domain::Transform3d transformation{Domain::Transform3d::Identity()};
        transformation.translate(Vec3d{placement.position.x(), placement.position.y(), 0.});
        transformation.rotate(Eigen::AngleAxisd(placement.rotation, Vec3d::UnitZ()));
        copy->set_transformation(Domain::Transformation{transformation});
    }
    return out;
}

SequentialArrangeResult arrange(
    const Domain::Model& model,
    const TestConfig& config,
    const SequentialArrangeOptions& options = {}
)
{
    const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
    return sequential_arrange(
        sequential_arrange_input(all_instances(model), geometry),
        geometry,
        options,
        [](int) {},
        []() { return false; }
    );
}

// The bounding boxes in XY of the instances of one bed, as arranged.
std::vector<Domain::BoundingBox2d>
footprints(const Domain::Model& model, const SequentialArrangeResult& result, const std::size_t bed)
{
    std::vector<Domain::BoundingBox2d> out;
    const Domain::Model arranged = bed_model(model, result, bed);
    for (const Domain::ModelObject* object : arranged.objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            const Domain::BoundingBox3d box =
                Biz::Algorithms::ModelObject::instance_bounding_box(*object, *instance);
            out.emplace_back(box.min.head<2>(), box.max.head<2>());
        }
    }
    return out;
}

void check_printable_in_order(
    const Domain::Model& model,
    const SequentialArrangeResult& result,
    const TestConfig& config
)
{
    for (std::size_t bed = 0; bed < result.bed_count; ++bed) {
        INFO("bed " << bed);
        CHECK(
            check_sequential_conflict(bed_model(model, result, bed), config.get_view())
            == std::nullopt
        );
    }
}

} // namespace

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange prints a tall object last",
    "[SequentialArrange]"
)
{
    // The bed is too narrow in Y to keep the other objects out of the reach of the gantry, which
    // is above the short objects and below the tall one.
    const TestConfig config   = generic_printer({250., 40.});
    const Domain::Model model = make_model({{"Tall", 30.}, {"Short A", 10.}, {"Short B", 10.}});
    const SequentialArrangeResult result = arrange(model, config);

    REQUIRE(result.status == SequentialArrangeStatus::Done);
    REQUIRE(result.bed_count == 1);
    const std::vector<std::string> order = print_order(model, result, 0);
    REQUIRE(order.size() == 3);
    CHECK(order.back() == "Tall");
    check_printable_in_order(model, result, config);

    // Without the arrange, the given order hits the tall object.
    Domain::Model tall_first = make_model({{"Tall", 30.}, {"Short", 10.}});
    tall_first.objects[0]->instances[0]->set_offset(Vec3d{20., 10., 0.});
    tall_first.objects[1]->instances[0]->set_offset(Vec3d{200., 10., 0.});
    CHECK(check_sequential_conflict(tall_first, config.get_view()).has_value());
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange keeps the instances of an object together",
    "[SequentialArrange]"
)
{
    const TestConfig config   = generic_printer();
    const Domain::Model model = make_model({{"A", 10., 20., 3}, {"B", 10.}, {"C", 15., 20., 2}});
    const SequentialArrangeResult result = arrange(model, config);

    REQUIRE(result.status == SequentialArrangeStatus::Done);
    REQUIRE(result.bed_count == 1);
    REQUIRE(result.placements.size() == 6);

    // The instances of each object follow one another, in the order of the object.
    std::vector<std::size_t> order;
    for (const SequentialArrangePlacement& placement : result.placements) {
        order.push_back(placement.instance_id);
    }
    for (const Domain::ModelObject* object : model.objects) {
        const auto first =
            std::ranges::find(order, object->instances.front()->id().id) - order.begin();
        for (std::size_t i = 0; i < object->instances.size(); ++i) {
            INFO("object " << object->name << " instance " << i);
            REQUIRE(first + i < order.size());
            CHECK(order[first + i] == object->instances[i]->id().id);
        }
    }
    check_printable_in_order(model, result, config);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange puts what does not fit on further beds",
    "[SequentialArrange]"
)
{
    const TestConfig config              = generic_printer({120., 120.});
    const Domain::Model model            = make_model({{"A", 10., 40., 6}});
    const SequentialArrangeResult result = arrange(model, config);

    REQUIRE(result.status == SequentialArrangeStatus::Done);
    CHECK(result.bed_count > 1);
    CHECK(result.placements.size() == 6);
    check_printable_in_order(model, result, config);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange is deterministic and does not arrange unprintable instances",
    "[SequentialArrange]"
)
{
    const TestConfig config = generic_printer();
    const Domain::Model model =
        make_model({{"A", 25., 30.}, {"B", 5., 15., 2}, {"C", 12.}, {"Hidden", 5., 20., 1, false}});
    const SequentialArrangeResult first  = arrange(model, config);
    const SequentialArrangeResult second = arrange(model, config);

    REQUIRE(first.status == SequentialArrangeStatus::Done);
    CHECK(first.placements.size() == 4);
    REQUIRE(first.placements.size() == second.placements.size());
    for (std::size_t i = 0; i < first.placements.size(); ++i) {
        CHECK(first.placements[i].instance_id == second.placements[i].instance_id);
        CHECK(first.placements[i].bed == second.placements[i].bed);
        CHECK(first.placements[i].position.isApprox(second.placements[i].position));
    }
    for (const std::string& name : print_order(model, first, 0)) {
        CHECK(name != "Hidden");
    }
    check_printable_in_order(model, first, config);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange of a printer with gantry data",
    "[SequentialArrange]"
)
{
    TestConfig config = generic_printer();
    config.printer.items.opt("printer_model").set(std::string{"MK4S"});
    const Domain::Model model = make_model({{"Tall", 40.}, {"A", 10.}, {"B", 20.}, {"C", 5.}});
    const SequentialArrangeResult result = arrange(model, config);

    REQUIRE(result.status == SequentialArrangeStatus::Done);
    CHECK(result.placements.size() == 4);
    check_printable_in_order(model, result, config);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange reports an object too large for the bed",
    "[SequentialArrange]"
)
{
    const TestConfig config              = generic_printer();
    const Domain::Model model            = make_model({{"Huge", 10., 300.}, {"A", 10.}});
    const SequentialArrangeResult result = arrange(model, config);
    CHECK(result.status == SequentialArrangeStatus::ObjectTooLarge);
    CHECK(result.placements.empty());
}

TEST_CASE_METHOD(ResourcesFixture, "Sequential arrange can be canceled", "[SequentialArrange]")
{
    const TestConfig config                    = generic_printer();
    const Domain::Model model                  = make_model({{"A", 10., 20., 4}, {"B", 10.}});
    const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);

    int progress_calls                   = 0;
    const SequentialArrangeResult result = sequential_arrange(
        sequential_arrange_input(all_instances(model), geometry),
        geometry,
        {},
        [&](int) { ++progress_calls; },
        [&]() { return progress_calls > 0; }
    );
    CHECK(progress_calls > 0);
    CHECK(result.status == SequentialArrangeStatus::Canceled);
    CHECK(result.placements.empty());
}

TEST_CASE("Sequential arrange of nothing", "[SequentialArrange]")
{
    const TestConfig config                    = generic_printer();
    const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
    const SequentialArrangeResult result =
        sequential_arrange({}, geometry, {}, [](int) {}, []() { return false; });
    CHECK(result.status == SequentialArrangeStatus::Done);
    CHECK(result.bed_count == 0);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange rotates an object that fits the bed only rotated, when allowed",
    "[SequentialArrange]"
)
{
    // A thin bar longer than the bed fits only diagonally.
    const TestConfig config   = generic_printer({250., 210.});
    const Domain::Model model = make_model({{"Bar", 2., 5., 1, true, 275.}, {"A", 10.}});

    CHECK(arrange(model, config).status == SequentialArrangeStatus::ObjectTooLarge);

    const SequentialArrangeResult result = arrange(model, config, {.allow_rotations = true});
    REQUIRE(result.status == SequentialArrangeStatus::Done);
    REQUIRE(result.bed_count == 1);
    REQUIRE(result.placements.size() == 2);
    for (const SequentialArrangePlacement& placement : result.placements) {
        const bool is_bar =
            find_instance(model, placement.instance_id)->get_object()->name == "Bar";
        INFO((is_bar ? "Bar" : "A"));
        // Only what does not fit is rotated.
        CHECK((std::abs(placement.rotation) > 1e-3) == is_bar);
    }
    for (const Domain::BoundingBox2d& box : footprints(model, result, 0)) {
        CHECK(box.min.x() >= -1e-3);
        CHECK(box.min.y() >= -1e-3);
        CHECK(box.max.x() <= 250. + 1e-3);
        CHECK(box.max.y() <= 210. + 1e-3);
    }
    check_printable_in_order(model, result, config);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange rotates a glued group that can share a bed only rotated, when allowed",
    "[SequentialArrange]"
)
{
    // Two instances (a glued group) of a thin bar 1 mm shorter than the bed. As they are, each
    // fits the bed only alone: the polygon of the arrangement is wider than the bed. Rotated, it
    // can share a bed, so the arrange rotates the group. With this printer, the solver still puts
    // the two rotated bars on two beds: the test pins the rotation, not a gain of beds.
    const TestConfig config   = generic_printer({250., 210.});
    const Domain::Model model = make_model({{"Bar", 2., 20., 2, true, 249.}});

    SECTION("Without rotations, each instance goes alone on a bed of its own, in order")
    {
        const SequentialArrangeResult result = arrange(model, config);
        REQUIRE(result.status == SequentialArrangeStatus::Done);
        CHECK(result.bed_count == 2);
        REQUIRE(result.placements.size() == 2);
        CHECK(result.placements[0].bed == 0);
        CHECK(result.placements[1].bed == 1);
        CHECK(result.placements[0].instance_id < result.placements[1].instance_id);
        check_printable_in_order(model, result, config);
    }

    SECTION("With rotations, the group is rotated")
    {
        const SequentialArrangeResult result = arrange(model, config, {.allow_rotations = true});
        REQUIRE(result.status == SequentialArrangeStatus::Done);
        REQUIRE(result.placements.size() == 2);
        for (const SequentialArrangePlacement& placement : result.placements) {
            CHECK(std::abs(placement.rotation) > 1e-3);
        }
        for (std::size_t bed = 0; bed < result.bed_count; ++bed) {
            for (const Domain::BoundingBox2d& box : footprints(model, result, bed)) {
                CHECK(box.min.x() >= -1e-3);
                CHECK(box.min.y() >= -1e-3);
                CHECK(box.max.x() <= 250. + 1e-3);
                CHECK(box.max.y() <= 210. + 1e-3);
            }
        }
        check_printable_in_order(model, result, config);
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange of a glued group far from its origin that can share a bed only rotated",
    "[SequentialArrange]"
)
{
    // As above, with the meshes 1100 mm from the origin of their object: their zones leave the
    // range of the coordinates where they are, so the arrange solves them about their center.
    const TestConfig config   = generic_printer({250., 210.});
    const Domain::Model model = make_model({
        {"Bar", 2., 20., 2, true, 249., 1100.},
        {"Small", 5.},
    });

    // Every instance within the bed, as arranged.
    const auto check_within_bed{
        [&](const SequentialArrangeResult& result)
        {
            for (std::size_t bed = 0; bed < result.bed_count; ++bed) {
                for (const Domain::BoundingBox2d& box : footprints(model, result, bed)) {
                    CHECK(box.min.x() >= -1e-3);
                    CHECK(box.min.y() >= -1e-3);
                    CHECK(box.max.x() <= 250. + 1e-3);
                    CHECK(box.max.y() <= 210. + 1e-3);
                }
            }
        }
    };

    SECTION("Without rotations, each bar goes alone on a bed of its own after the small box")
    {
        const SequentialArrangeResult result = arrange(model, config);
        REQUIRE(result.status == SequentialArrangeStatus::Done);
        CHECK(result.bed_count == 3);
        CHECK(print_order(model, result, 0) == std::vector<std::string>{"Small"});
        CHECK(print_order(model, result, 1) == std::vector<std::string>{"Bar"});
        CHECK(print_order(model, result, 2) == std::vector<std::string>{"Bar"});
        check_within_bed(result);
        check_printable_in_order(model, result, config);
    }

    SECTION("With rotations, the group is rotated")
    {
        const SequentialArrangeResult result = arrange(model, config, {.allow_rotations = true});
        REQUIRE(result.status == SequentialArrangeStatus::Done);
        REQUIRE(result.placements.size() == 3);
        for (const SequentialArrangePlacement& placement : result.placements) {
            if (find_instance(model, placement.instance_id)->get_object()->name == "Bar") {
                CHECK(std::abs(placement.rotation) > 1e-3);
            } else {
                CHECK(placement.rotation == 0.);
            }
        }
        check_within_bed(result);
        check_printable_in_order(model, result, config);
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange keeps the spacing between the objects and from the bed edge",
    "[SequentialArrange]"
)
{
    const TestConfig config   = generic_printer({250., 210.});
    const Domain::Model model = make_model({{"A", 5.}, {"B", 5.}, {"C", 5.}});
    const double spacing      = 30.;
    const double margin       = 25.;

    const SequentialArrangeResult result =
        arrange(model, config, {.spacing = spacing, .bed_margin = margin});
    REQUIRE(result.status == SequentialArrangeStatus::Done);
    REQUIRE(result.bed_count == 1);
    const std::vector<Domain::BoundingBox2d> boxes = footprints(model, result, 0);
    REQUIRE(boxes.size() == 3);
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        INFO("object " << i);
        CHECK(boxes[i].min.x() >= margin - 0.1);
        CHECK(boxes[i].min.y() >= margin - 0.1);
        CHECK(boxes[i].max.x() <= 250. - margin + 0.1);
        CHECK(boxes[i].max.y() <= 210. - margin + 0.1);
        for (std::size_t j = i + 1; j < boxes.size(); ++j) {
            const double gap = std::max(
                std::max(boxes[j].min.x() - boxes[i].max.x(), boxes[i].min.x() - boxes[j].max.x()),
                std::max(boxes[j].min.y() - boxes[i].max.y(), boxes[i].min.y() - boxes[j].max.y())
            );
            INFO("and object " << j);
            CHECK(gap >= spacing - 0.1);
        }
    }
    check_printable_in_order(model, result, config);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange keeps the objects inside the contour of a custom bed",
    "[SequentialArrange]"
)
{
    // An L-shaped 200 x 200 mm bed with arms 40 mm wide. The solver sees the bounding square.
    const TestConfig config = generic_printer({200., 200.});
    const std::vector<Domain::Vec2d> l_shape =
        {{0., 0.}, {200., 0.}, {200., 40.}, {40., 40.}, {40., 200.}, {0., 200.}};
    const std::vector<Domain::Vec2d> rectangle = {{0., 0.}, {200., 0.}, {200., 200.}, {0., 200.}};
    const Domain::Model model                  = make_model({{"Box", 10.}});

    SECTION("The full rectangle accepts the arrange")
    {
        const SequentialArrangeResult result = arrange(model, config, {.bed_contour = rectangle});
        CHECK(result.status == SequentialArrangeStatus::Done);
    }

    SECTION("An object outside the L shape is refused")
    {
        const SequentialArrangeResult result = arrange(model, config, {.bed_contour = l_shape});
        if (result.status == SequentialArrangeStatus::Done) {
            // Accepted only inside the arms.
            for (const Domain::BoundingBox2d& box : footprints(model, result, 0)) {
                CHECK((box.max.x() <= 40. + 1e-3 || box.max.y() <= 40. + 1e-3));
            }
        } else {
            CHECK(result.status == SequentialArrangeStatus::OutsideBed);
            CHECK(result.placements.empty());
        }
        // The solver centers the box on the bounding square, outside the L.
        CHECK(result.status == SequentialArrangeStatus::OutsideBed);
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange keeps the objects inside a round bed off the origin",
    "[SequentialArrange]"
)
{
    // A round bed of 200 mm, centered at (150, 150) and given by 72 points, as the bed shape
    // dialog makes it.
    const Vec2d center{150., 150.};
    const double radius{100.};
    std::vector<Vec2d> circle;
    for (int i = 0; i < 72; ++i) {
        const double angle = 2. * M_PI * i / 72.;
        circle.emplace_back(center + radius * Vec2d{std::cos(angle), std::sin(angle)});
    }
    TestConfig config = generic_printer();
    config.printer.items.opt("bed_shape").set(circle);
    const Domain::Model model = make_model({{"Tall", 30.}, {"Short A", 10.}, {"Short B", 10.}});

    const SequentialArrangeResult result = arrange(
        model,
        config,
        {.bed_contour = std::vector<Domain::Vec2d>(circle.begin(), circle.end())}
    );

    REQUIRE(result.status == SequentialArrangeStatus::Done);
    REQUIRE(result.bed_count == 1);
    for (const Domain::BoundingBox2d& box : footprints(model, result, 0)) {
        INFO("object at " << box.min.transpose() << " - " << box.max.transpose());
        for (const Vec2d& corner :
             {box.min, box.max, Vec2d{box.min.x(), box.max.y()}, Vec2d{box.max.x(), box.min.y()}})
        {
            CHECK((corner - center).norm() <= radius + 1e-3);
        }
    }
    // The collision check of the slicing still works on this bed.
    check_printable_in_order(model, result, config);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential arrange keeps the clearance of a tip exactly at a slice height",
    "[SequentialArrange]"
)
{
    // Two pyramids whose apex lies exactly at the slice of 23 mm of the CORE One, and a box. While
    // an object is printed after a pyramid, the slice of 23 mm must not reach the apex: the
    // footprint of that object stays out of the zone of the apex, the slice moved to it. With a
    // spacing, the outline of the apex is grown by half the spacing too, so the footprint, grown
    // by the other half, keeps the whole spacing from that zone.
    TestConfig config = generic_printer({250., 220.});
    config.printer.items.opt("printer_model").set(std::string{"COREONE"});
    const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
    const std::vector<Domain::Polygon>& slice  = geometry.extruder_slices.at(scaled(23.));
    REQUIRE(slice.size() == 2);

    Domain::Model model = make_model({{"Box", 5.}});
    for (const std::string name : {"Pyramid A", "Pyramid B"}) {
        Domain::ModelObject* object = model.add_object();
        object->name                = name;
        add_volume(
            object,
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_pyramid(10.f, 23.f)}
        );
        object->add_instance()->set_offset(Vec3d{100., 100., 0.});
    }

    for (const double spacing : {0., 6.}) {
        INFO("spacing " << spacing);
        const SequentialArrangeResult result = arrange(model, config, {.spacing = spacing});
        REQUIRE(result.status == SequentialArrangeStatus::Done);
        REQUIRE(result.bed_count == 1);
        check_printable_in_order(model, result, config);

        // The objects of the bed in print order.
        const Domain::Model arranged                    = bed_model(model, result, 0);
        std::vector<const Domain::ModelInstance*> order = all_instances(arranged);
        REQUIRE(order.size() == 3);
        int pairs = 0;
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (order[i]->get_object()->name == "Box") {
                continue;
            }
            // The pyramid has its apex above the offset of its instance.
            const Domain::Point apex = scaled(Vec2d{order[i]->get_offset().head<2>()});
            Domain::Polygons zone;
            for (Domain::Polygon polygon : slice) {
                polygon.translate(apex);
                zone.push_back(std::move(polygon));
            }
            if (spacing > 0.) {
                zone = Biz::Algorithms::ClipperUtils::offset(zone, float(scaled(spacing - 0.1)));
            }
            for (std::size_t j = i + 1; j < order.size(); ++j) {
                INFO(order[i]->get_object()->name << " before " << order[j]->get_object()->name);
                const Domain::BoundingBox3d box = Biz::Algorithms::ModelObject::
                    instance_bounding_box(*order[j]->get_object(), *order[j]);
                const Domain::Polygon footprint{
                    scaled(Vec2d{box.min.x(), box.min.y()}),
                    scaled(Vec2d{box.max.x(), box.min.y()}),
                    scaled(Vec2d{box.max.x(), box.max.y()}),
                    scaled(Vec2d{box.min.x(), box.max.y()})
                };
                CHECK(Biz::Algorithms::ClipperUtils::intersection(footprint, zone).empty());
                ++pairs;
            }
        }
        // At least the first pyramid is printed before another object.
        CHECK(pairs > 0);
    }
}
