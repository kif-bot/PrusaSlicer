#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Directories.hpp"
#include "libslic3r/SequentialClearance.hpp"
#include "libslic3r/SequentialPrint.hpp"
#include "test_data.hpp"

using namespace Slic3r;
using namespace Test;

using Biz::Algorithms::ModelObject::add_volume;
using Catch::Approx;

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

TestConfig printer(const std::string& printer_model, const Vec2d& bed_size)
{
    TestConfig config;
    config.printer.items.opt("printer_model").set(printer_model);
    config.printer.items.opt("printer_notes").set(std::string{});
    config.printer.items.opt("bed_shape")
        .set(std::vector<Vec2d>{{0., 0.}, {bed_size.x(), 0.}, bed_size, {0., bed_size.y()}});
    config.printer.items.opt("extruder_clearance_radius").set(10.);
    config.printer.items.opt("extruder_clearance_height").set(20.);
    config.print.items.opt("complete_objects").set(true);
    return config;
}

// A prism of @p height over the convex polygon @p points (in millimetres, counter-clockwise),
// placed at @p position. With @p top_scale below 1, the top is the polygon scaled about its first
// point, so that the hull of the part above a height shrinks with the height.
Domain::ModelObject* add_prism(
    Domain::Model& model,
    const std::string& name,
    const std::vector<Vec2d>& points,
    const Vec2d& position,
    const double height,
    const double top_scale = 1.
)
{
    auto its       = Biz::Algorithms::TriangleMesh::its_make_cube(1., 1., 1.);
    const int size = int(points.size());
    its.vertices.clear();
    its.indices.clear();
    for (const Vec2d& point : points) {
        its.vertices.emplace_back(float(point.x()), float(point.y()), 0.f);
    }
    for (const Vec2d& point : points) {
        const Vec2d top = points.front() + top_scale * (point - points.front());
        its.vertices.emplace_back(float(top.x()), float(top.y()), float(height));
    }
    for (int i = 1; i + 1 < size; ++i) {
        its.indices.push_back({0, i + 1, i});
        its.indices.push_back({size, size + i, size + i + 1});
    }
    for (int i = 0; i < size; ++i) {
        const int j = (i + 1) % size;
        its.indices.push_back({i, j, size + j});
        its.indices.push_back({i, size + j, size + i});
    }
    Domain::ModelObject* object = model.add_object();
    object->name                = name;
    add_volume(object, Domain::TriangleMesh{std::move(its)});
    object->add_instance()->set_offset(Vec3d{position.x(), position.y(), 0.});
    return object;
}

std::vector<Vec2d> square_mm(const double half)
{
    return {{-half, -half}, {half, -half}, {half, half}, {-half, half}};
}

Domain::Polygon polygon_mm(const std::vector<Vec2d>& points, const Vec2d& position)
{
    Domain::Polygon polygon;
    for (const Vec2d& point : points) {
        polygon.points.emplace_back(scaled(Vec2d{point + position}));
    }
    return polygon;
}

bool overlaps(const Domain::Polygon& polygon, const Domain::Polygons& zone)
{
    return !Biz::Algorithms::ClipperUtils::intersection(polygon, zone).empty();
}

Domain::BoundingBox2d extents_mm(const Domain::Polygons& polygons)
{
    Domain::BoundingBox2d box;
    for (const Domain::Polygon& polygon : polygons) {
        for (const Domain::Point& point : polygon.points) {
            const Vec2d p{unscaled(point.x()), unscaled(point.y())};
            box.min     = box.defined ? Vec2d{box.min.cwiseMin(p)} : p;
            box.max     = box.defined ? Vec2d{box.max.cwiseMax(p)} : p;
            box.defined = true;
        }
    }
    return box;
}

// An asymmetric pentagon of 40 x 35 mm, the tall object.
const std::vector<Vec2d> tall_footprint{{0., 0.}, {40., 0.}, {40., 15.}, {25., 35.}, {0., 20.}};
// A 5 mm square of 1 mm, the short object probing the zones.
const std::vector<Vec2d> probe_footprint = square_mm(2.5);
constexpr double probe_height            = 1.;

// The zones of the tall object: the nozzle-level outline and the zone of each higher slice, in
// the coordinates of its footprint.
struct TallZones
{
    Domain::Polygons outline;
    // Where an object printed before the tall one may not be at the height of the nozzle.
    Domain::Polygons reversed_outline;
    std::vector<Domain::Polygons> slices;

    Domain::Polygons all() const
    {
        Domain::Polygons polygons = outline;
        for (const Domain::Polygons& zone : slices) {
            polygons.insert(polygons.end(), zone.begin(), zone.end());
        }
        return polygons;
    }
};

TallZones tall_zones(const SequentialClearanceShape& shape, const double height)
{
    Domain::Model model;
    const Domain::ModelInstance& tall =
        *add_prism(model, "tall", tall_footprint, Vec2d::Zero(), height)->instances.front();
    TallZones zones{
        sequential_clearance_outline(tall, shape),
        sequential_clearance_outline(tall, reversed_sequential_clearance_shape(shape)),
        {}
    };
    // The hulls of the plater, from one pass over the mesh.
    std::vector<coord_t> heights;
    for (const SequentialGantrySlice& slice : shape.higher_slices) {
        heights.push_back(slice.height);
    }
    const std::vector<Domain::Polygon> hulls = sequential_clearance_hulls(tall, heights);
    for (std::size_t i = 0; i < shape.higher_slices.size(); ++i) {
        zones.slices.push_back(
            sequential_gantry_zone(hulls[i], shape.higher_slices[i], shape.plate)
        );
    }
    return zones;
}

// The zones of a tall object printed before a short one, compared with the collision check on a
// printer with a gantry model, for objects of each height in @p heights.
void check_zones_against_check(
    const std::string& printer_model,
    const Vec2d& bed_size,
    const std::vector<double>& heights
)
{
    const TestConfig config              = printer(printer_model, bed_size);
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE_FALSE(shape.nozzle_polygons.empty());
    REQUIRE_FALSE(shape.higher_slices.empty());

    // The tall object in the middle of the bed.
    Vec2d center = Vec2d::Zero();
    for (const Vec2d& point : tall_footprint) {
        center += point / double(tall_footprint.size());
    }
    const Vec2d tall_position = 0.5 * bed_size - center;

    const auto conflict =
        [&](const double tall_height, const Vec2d& probe_position, bool tall_first)
    {
        Domain::Model model;
        if (tall_first) {
            add_prism(model, "tall", tall_footprint, tall_position, tall_height);
        }
        add_prism(model, "probe", probe_footprint, probe_position, probe_height);
        if (!tall_first) {
            add_prism(model, "tall", tall_footprint, tall_position, tall_height);
        }
        return check_sequential_conflict(model, config.get_view()).has_value();
    };

    std::set<std::size_t> probed;
    for (const double height : heights) {
        INFO(printer_model << ", tall object of " << height << " mm");
        const TallZones zones = tall_zones(shape, height);

        // A zone for each slice the object reaches, and none for the others.
        for (std::size_t i = 0; i < shape.higher_slices.size(); ++i) {
            const SequentialGantrySlice& slice = shape.higher_slices[i];
            INFO("slice at " << unscaled(slice.height) << " mm");
            CHECK(zones.slices[i].empty() == (height < unscaled(slice.height)));
        }

        // Each zone that adds a place to the others: a probe there conflicts, and it does not
        // when the object is lower than that slice (only the zones of the lower slices remain).
        using namespace Biz::Algorithms::ClipperUtils;
        std::optional<std::size_t> highest;
        std::optional<std::size_t> highest_probed;
        for (std::size_t i = 0; i < shape.higher_slices.size(); ++i) {
            if (zones.slices[i].empty()) {
                continue;
            }
            highest = i;
            // Also away from the reversed outline, as the probe is printed first below as well.
            Domain::Polygons others = zones.outline;
            others
                .insert(others.end(), zones.reversed_outline.begin(), zones.reversed_outline.end());
            for (std::size_t j = 0; j < zones.slices.size(); ++j) {
                if (j != i) {
                    others.insert(others.end(), zones.slices[j].begin(), zones.slices[j].end());
                }
            }
            // Places of the probe within this zone only, away from the other zones and the edges
            // of the bed.
            Domain::Polygons only =
                diff(shrink(zones.slices[i], float(scaled(3.))), expand(others, float(scaled(3.))));
            only = intersection(
                only,
                Domain::Polygons{polygon_mm(
                    {{5., 5.},
                     {bed_size.x() - 5., 5.},
                     bed_size - Vec2d{5., 5.},
                     {5., bed_size.y() - 5.}},
                    -tall_position
                )}
            );
            const double slice_height = unscaled(shape.higher_slices[i].height);
            INFO("slice at " << slice_height << " mm");
            if (only.empty()) {
                // The zone is covered by the others; the probes along the rays check it.
                continue;
            }
            // A vertex of the places shrunk a little more lies inside them.
            only = shrink(only, float(scaled(0.5)));
            if (only.empty()) {
                continue;
            }
            const Domain::Polygon& place = *std::max_element(
                only.begin(),
                only.end(),
                [](const auto& a, const auto& b)
                { return Biz::Algorithms::Polygon::area(a) < Biz::Algorithms::Polygon::area(b); }
            );
            const Domain::Point& vertex = place.points.front();
            const Vec2d probe = tall_position + Vec2d{unscaled(vertex.x()), unscaled(vertex.y())};
            CHECK(conflict(height, probe, true));
            CHECK_FALSE(conflict(slice_height - 0.5, probe, true));
            // Printed after the short probe, the tall object does not trap it there.
            CHECK_FALSE(conflict(height, probe, false));
            highest_probed = i;
            probed.insert(i);
        }
        // The highest slice the object reaches adds a place of its own on these printers.
        CHECK(highest_probed == highest);

        // Probes along rays from the tall object: a probe whose clear distance from the boundary
        // of all zones is more than the margin conflicts exactly when it overlaps them.
        const Domain::Polygons all = zones.all();
        constexpr double margin    = 0.3;
        for (int ray = 0; ray < 12; ++ray) {
            const double angle = 2. * M_PI * (ray + 0.5) / 12.;
            const Vec2d direction{std::cos(angle), std::sin(angle)};
            bool found_inside = false;
            for (int step = 0;; ++step) {
                const double distance = 0.25 * step;
                const Vec2d relative  = center + distance * direction;
                const Vec2d probe     = tall_position + relative;
                if (probe.x() < 3.
                    || probe.x() > bed_size.x() - 3.
                    || probe.y() < 3.
                    || probe.y() > bed_size.y() - 3.)
                {
                    break;
                }
                const bool inside  = overlaps(polygon_mm(square_mm(2.5 - margin), relative), all);
                const bool outside = !overlaps(polygon_mm(square_mm(2.5 + margin), relative), all);
                // The check is run within 3 mm of a boundary and every 10 mm elsewhere.
                const bool near_boundary = overlaps(polygon_mm(square_mm(5.5), relative), all)
                    != overlaps(polygon_mm(square_mm(0.5), relative), all);
                if ((!inside && !outside) || (!near_boundary && step % 40 != 0)) {
                    continue;
                }
                INFO("ray " << ray << ", distance " << distance);
                CHECK(conflict(height, probe, true) == inside);
                found_inside = found_inside || inside;
            }
            CHECK(found_inside);
        }
    }
    // Each slice adds a place of its own at one of the heights at least.
    CHECK(probed.size() == shape.higher_slices.size());
}

} // namespace

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential clearance shape lists the higher slices of the gantry model",
    "[SequentialPrint]"
)
{
    SECTION("CORE One")
    {
        const SequentialClearanceShape shape =
            sequential_clearance_shape(printer("COREONE", {250., 220.}));
        // geometries.json: convex at 2 and 23 (two polygons), boxes at 33, 120 and 170 mm.
        REQUIRE(shape.higher_slices.size() == 5);
        const std::vector<double> heights{2., 23., 33., 120., 170.};
        const std::vector<bool> boxes{false, false, true, true, true};
        const std::vector<std::size_t> counts{1, 2, 1, 1, 1};
        for (std::size_t i = 0; i < heights.size(); ++i) {
            INFO("slice " << i);
            CHECK(shape.higher_slices[i].height == scaled(heights[i]));
            CHECK(shape.higher_slices[i].box == boxes[i]);
            CHECK(shape.higher_slices[i].polygons.size() == counts[i]);
        }
        // The box of 120 mm, the gantry over the front of the bed.
        CHECK(
            shape.higher_slices[3].polygons.front()
            == Domain::Polygon{
                scaled(Vec2d{-300., -300.}),
                scaled(Vec2d{300., -300.}),
                scaled(Vec2d{300., 10.}),
                scaled(Vec2d{-300., 10.})
            }
        );
    }

    SECTION("MK4S")
    {
        const SequentialClearanceShape shape =
            sequential_clearance_shape(printer("MK4S", {250., 210.}));
        // Convex at 5, 7 and 32 mm, boxes at 11 and 12 mm, in the order of the heights.
        REQUIRE(shape.higher_slices.size() == 5);
        const std::vector<double> heights{5., 7., 11., 12., 32.};
        const std::vector<bool> boxes{false, false, true, true, false};
        for (std::size_t i = 0; i < heights.size(); ++i) {
            INFO("slice " << i);
            CHECK(shape.higher_slices[i].height == scaled(heights[i]));
            CHECK(shape.higher_slices[i].box == boxes[i]);
        }
    }

    SECTION("A printer without a gantry model has the generic box at the clearance height")
    {
        // The generic model of the check: the nozzle at 0, a box of the clearance radius at 1 mm
        // and a box over the whole bed at extruder_clearance_height (20 mm), its depth twice the
        // clearance radius (10 mm). Only the last one is drawn as a higher slice, the others are
        // the nozzle-level outline.
        const TestConfig config              = printer("UNKNOWN", {250., 220.});
        const SequentialClearanceShape shape = sequential_clearance_shape(config);
        CHECK(shape.radius == Approx(10.));
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config.get_view());
        CHECK(shape.nozzle_polygons == geometry.extruder_slices.at(0));
        REQUIRE(shape.nozzle_boxes.size() == 1);
        CHECK(shape.nozzle_boxes.front().height == scaled(1.));
        CHECK(shape.nozzle_boxes.front().box);
        CHECK(shape.nozzle_boxes.front().polygons == geometry.extruder_slices.at(scaled(1.)));
        CHECK(shape.plate == geometry.plate);
        REQUIRE(shape.higher_slices.size() == 1);
        const SequentialGantrySlice& slice = shape.higher_slices.front();
        CHECK(slice.height == scaled(20.));
        CHECK(slice.box);
        CHECK(slice.polygons == geometry.extruder_slices.at(scaled(20.)));
        CHECK(
            slice.polygons
            == std::vector<Domain::Polygon>{Domain::Polygon{
                scaled(Vec2d{-250., -10.}),
                scaled(Vec2d{250., -10.}),
                scaled(Vec2d{250., 10.}),
                scaled(Vec2d{-250., 10.})
            }}
        );
    }

    SECTION("The generic box is there for any extruder_clearance_height")
    {
        // The check's generic model puts its box at max(0.1 mm, the clearance height).
        for (const double height : {-5., 0., 0.05, 0.1, 0.5, 1., 1.5, 20., 300.}) {
            INFO("extruder_clearance_height " << height);
            TestConfig config = printer("UNKNOWN", {250., 220.});
            config.printer.items.opt("extruder_clearance_height").set(height);
            const SequentialClearanceShape shape = sequential_clearance_shape(config);
            REQUIRE(shape.higher_slices.size() == 1);
            CHECK(shape.higher_slices.front().height == scaled(std::max(0.1, height)));
            CHECK(shape.higher_slices.front().box);
            CHECK(
                shape.higher_slices.front().polygons
                == sequential_printer_geometry(config.get_view())
                       .extruder_slices.at(scaled(std::max(0.1, height)))
            );
        }
    }

    SECTION("The shape and the check agree on which printers have a gantry model")
    {
        struct Case
        {
            std::string printer_model;
            std::string printer_notes;
            bool gantry_model;
        };

        for (const Case& test :
             std::vector<Case>{
                 {"COREONE", "", true},
                 {"MK3S", "", true},
                 {"MK2.5S", "", false},
                 {"UNKNOWN", "", false},
                 {"", "", false},
                 // An entry matched by its regular expression on the printer notes only.
                 {"", "PRINTER_MODEL_HT90", true},
                 {"UNKNOWN", "PRINTER_MODEL_HT90", true},
             })
        {
            INFO(
                "printer_model '" << test.printer_model << "', notes '" << test.printer_notes << "'"
            );
            TestConfig config = printer(test.printer_model, {250., 220.});
            config.printer.items.opt("printer_notes").set(test.printer_notes);
            CHECK(
                sequential_printer_has_gantry_model(test.printer_model, test.printer_notes)
                == test.gantry_model
            );
            const SequentialClearanceShape shape = sequential_clearance_shape(config);
            const Sequential::PrinterGeometry geometry =
                sequential_printer_geometry(config.get_view());
            // The generic model of the check has its gantry box at extruder_clearance_height
            // (20 mm): the shape draws exactly that box, and the slices of a gantry model above
            // its nozzle level otherwise.
            const bool generic_geometry = geometry.extruder_slices.size() == 3
                && geometry.box_heights.contains(scaled(20.))
                && geometry.extruder_slices.at(scaled(20.)).front()
                    == Domain::Polygon{
                        scaled(Vec2d{-250., -10.}),
                        scaled(Vec2d{250., -10.}),
                        scaled(Vec2d{250., 10.}),
                        scaled(Vec2d{-250., 10.})
                    };
            CHECK(generic_geometry == !test.gantry_model);
            if (test.gantry_model) {
                CHECK(shape.higher_slices.size() + 1 == geometry.extruder_slices.size());
            } else {
                REQUIRE(shape.higher_slices.size() == 1);
                CHECK(shape.higher_slices.front().height == scaled(20.));
            }
        }
    }

    SECTION("The generic box follows extruder_clearance_height, also at the box of 1 mm")
    {
        TestConfig config = printer("UNKNOWN", {250., 220.});
        config.printer.items.opt("extruder_clearance_height").set(1.);
        const SequentialClearanceShape shape = sequential_clearance_shape(config);
        REQUIRE(shape.higher_slices.size() == 1);
        // Both boxes of the check at that height, as the check sweeps them.
        CHECK(shape.higher_slices.front().height == scaled(1.));
        CHECK(shape.higher_slices.front().box);
        CHECK(shape.higher_slices.front().polygons.size() == 2);
        // So the nozzle-level outline has the nozzle only.
        CHECK(shape.nozzle_boxes.empty());
    }

    SECTION("The reversed shape keeps them")
    {
        const SequentialClearanceShape shape =
            sequential_clearance_shape(printer("COREONE", {250., 220.}));
        CHECK(reversed_sequential_clearance_shape(shape).higher_slices == shape.higher_slices);
    }
}

TEST_CASE(
    "Sequential clearance hull at a height is the hull of the check at that slice",
    "[SequentialPrint]"
)
{
    // A frustum whose top is half of its base: the hull shrinks with the height.
    Domain::Model model;
    Domain::ModelObject* object =
        add_prism(model, "frustum", square_mm(20.), {100., 100.}, 100., 0.5);
    Domain::ModelInstance& instance = *object->instances.front();
    instance.set_rotation(Domain::Z, 0.3);
    instance.set_offset(Vec3d{100., 100., 0.});

    Sequential::PrinterGeometry geometry;
    for (const double height : {0., 2., 23., 33., 99., 120.}) {
        geometry.extruder_slices[scaled(height)] = {};
    }
    const std::vector<Sequential::ObjectToPrint> objects =
        sequential_objects_to_print(std::vector<const Domain::ModelInstance*>{&instance}, geometry);
    REQUIRE(objects.size() == 1);
    for (const auto& [height, hull] : objects.front().pgns_at_height) {
        INFO("height " << unscaled(height));
        CHECK(sequential_clearance_hull(instance, height) == hull);
    }
    CHECK(sequential_clearance_hull(instance) == objects.front().pgns_at_height.front().second);
    // Above the object.
    CHECK(sequential_clearance_hull(instance, scaled(120.)).points.empty());
    // The part above 99 mm is about the top, a quarter of the base in area.
    CHECK(
        Biz::Algorithms::Polygon::area(sequential_clearance_hull(instance, scaled(99.)))
        < 0.3 * Biz::Algorithms::Polygon::area(sequential_clearance_hull(instance))
    );
}

TEST_CASE(
    "Sequential clearance hulls from one pass are the hulls at each height",
    "[SequentialPrint]"
)
{
    // The heights of the slices of the CORE One, one exactly at the top of the object, and one
    // above it.
    const std::vector<coord_t>
        heights{scaled(2.), scaled(23.), scaled(33.), scaled(100.), scaled(120.), scaled(170.)};
    // The hull of all points of the check at a height (the vertices at or above it and the
    // crossings of the edges with it), collected in one piece.
    const auto exact_hull = [](const Domain::ModelInstance& instance, const coord_t height)
    {
        Domain::Points points;
        Biz::Algorithms::TriangleMesh::its_collect_mesh_projection_points_above(
            instance.get_object()->raw_mesh().its,
            instance.get_matrix_no_offset().cast<float>(),
            float(unscaled(height) - instance.get_offset().z()),
            points
        );
        return Biz::Algorithms::Geometry::convex_hull(std::move(points));
    };
    const auto check = [&](const Domain::ModelInstance& instance, const bool as_check)
    {
        // Ranges as TBB splits them, and ranges of one triangle: on the frustum, a side triangle
        // whose crossing at 33 mm is its vertex has fewer than three distinct points.
        for (const std::size_t range_size : {std::size_t{0}, std::size_t{1}}) {
            INFO("range size " << range_size);
            const std::vector<Domain::Polygon> hulls =
                sequential_clearance_hulls(instance, heights, range_size);
            REQUIRE(hulls.size() == heights.size());
            for (std::size_t i = 0; i < heights.size(); ++i) {
                INFO("height " << unscaled(heights[i]));
                CHECK(hulls[i] == exact_hull(instance, heights[i]));
                // The check takes the hull of each range of triangles first, and loses a range
                // with fewer than three distinct points: its hull may lack a point on the meshes
                // of a few triangles, but it never reaches out of this one.
                const Domain::Polygon check_hull = sequential_clearance_hull(instance, heights[i]);
                CHECK(Biz::Algorithms::ClipperUtils::diff(check_hull, hulls[i]).empty());
                if (as_check) {
                    CHECK(hulls[i] == check_hull);
                }
            }
        }
    };

    Domain::Model model;
    Domain::ModelInstance& frustum =
        *add_prism(model, "frustum", square_mm(20.), {100., 100.}, 100., 0.5)->instances.front();
    SECTION("A rotated frustum")
    {
        frustum.set_rotation(Domain::Z, 0.3);
        check(frustum, false);
        CHECK(sequential_clearance_hulls(frustum, heights)[4].points.empty());
    }
    SECTION("A tilted frustum, partly sunk below the bed")
    {
        frustum.set_rotation(Vec3d{0.4, -0.2, 0.7});
        frustum.set_offset(Vec3d{100., 100., -12.5});
        check(frustum, false);
    }
    SECTION("A scaled sphere")
    {
        Domain::ModelObject* object = model.add_object();
        add_volume(
            object,
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_sphere(50., 0.1)}
        );
        Domain::ModelInstance& sphere = *object->add_instance();
        sphere.set_scaling_factor(Vec3d{1., 0.8, 1.8});
        sphere.set_rotation(Vec3d{0.1, 0.2, 0.3});
        sphere.set_offset(Vec3d{120., 110., 90.});
        check(sphere, true);
    }
    SECTION("No heights")
    {
        CHECK(sequential_clearance_hulls(frustum, {}).empty());
    }
    SECTION("Heights in any order")
    {
        frustum.set_rotation(Domain::Z, 0.3);
        const std::vector<coord_t> shuffled{heights[3], heights[0], heights[5], heights[2]};
        const std::vector<Domain::Polygon> hulls = sequential_clearance_hulls(frustum, shuffled);
        REQUIRE(hulls.size() == shuffled.size());
        for (std::size_t i = 0; i < shuffled.size(); ++i) {
            INFO("height " << unscaled(shuffled[i]));
            CHECK(hulls[i] == exact_hull(frustum, shuffled[i]));
        }
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential gantry zone of a box slice sweeps the bounding boxes",
    "[SequentialPrint]"
)
{
    const SequentialClearanceShape shape =
        sequential_clearance_shape(printer("COREONE", {250., 220.}));
    REQUIRE(shape.higher_slices.size() == 5);
    const Domain::Polygon hull = polygon_mm(square_mm(10.), Vec2d::Zero());

    // The gantry box of 120 mm (X -300..300, Y -300..10) around a 20 mm square: the check grows
    // the square a little (decimation) and works in steps of 0.1 mm.
    const Domain::Polygons zone = sequential_gantry_zone(hull, shape.higher_slices[3], shape.plate);
    REQUIRE_FALSE(zone.empty());
    const Domain::BoundingBox2d box = extents_mm(zone);
    CHECK(box.min.x() == Approx(-310.).margin(0.3));
    CHECK(box.max.x() == Approx(310.).margin(0.3));
    CHECK(box.min.y() == Approx(-310.).margin(0.3));
    CHECK(box.max.y() == Approx(20.).margin(0.3));

    SECTION("An empty hull, an object lower than the slice, has no zone")
    {
        CHECK(
            sequential_gantry_zone(Domain::Polygon{}, shape.higher_slices[3], shape.plate).empty()
        );
    }

    SECTION("A hull that does not fit the plate has no zone, the check rejects it")
    {
        CHECK(sequential_gantry_zone(
                  polygon_mm(square_mm(200.), Vec2d::Zero()),
                  shape.higher_slices[3],
                  shape.plate
        )
                  .empty());
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential gantry zones of the CORE One agree with the collision check",
    "[SequentialPrint]"
)
{
    // Lower than every slice, then above each slice in turn (2, 23, 33, 120 and 170 mm).
    check_zones_against_check("COREONE", {250., 220.}, {1.5, 10., 26., 50., 150., 200.});
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential gantry zones of the MK4S agree with the collision check",
    "[SequentialPrint]"
)
{
    // Lower than every slice, then above each slice in turn (5, 7, 11, 12 and 32 mm).
    check_zones_against_check("MK4S", {250., 210.}, {3., 6., 9., 11.5, 20., 40.});
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential gantry zone of a printer without a gantry model agrees with the collision check",
    "[SequentialPrint]"
)
{
    // A custom printer has no gantry model: the check uses the generic model with the box over
    // the whole bed at extruder_clearance_height (20 mm), 20 mm deep (twice the clearance radius
    // of 10 mm).
    const Vec2d bed_size{250., 210.};
    const TestConfig config              = printer("", bed_size);
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE(shape.nozzle_boxes.size() == 1);
    REQUIRE(shape.higher_slices.size() == 1);
    CHECK(shape.higher_slices.front().height == scaled(20.));
    // The tall object near the middle of the bed, its footprint 40 x 35 mm.
    const Vec2d tall_position{105., 85.};

    const auto conflict = [&](const double tall_height, const Vec2d& probe, const bool tall_first)
    {
        Domain::Model model;
        if (tall_first) {
            add_prism(model, "tall", tall_footprint, tall_position, tall_height);
        }
        add_prism(model, "probe", probe_footprint, tall_position + probe, probe_height);
        if (!tall_first) {
            add_prism(model, "tall", tall_footprint, tall_position, tall_height);
        }
        return check_sequential_conflict(model, config.get_view()).has_value();
    };

    // Probes 40 mm left and right of the object, away from its zones at the lower heights (the
    // nozzle and the box of 1 mm, the nozzle-level outline), in the band of the box and below and
    // above it.
    const Vec2d left_in{-40., 17.5};
    const Vec2d right_in{80., 17.5};
    const Vec2d above_out{-40., 60.};
    const Vec2d below_out{80., -30.};

    for (const double height : {30., 20.}) {
        // At 20 mm, the top of the object lies exactly at the height of the box.
        INFO("tall object of " << height << " mm");
        const TallZones zones = tall_zones(shape, height);
        REQUIRE(zones.slices.size() == 1);
        const Domain::Polygons& zone = zones.slices.front();
        REQUIRE_FALSE(zone.empty());
        // The bounding box of the footprint (0..40 x 0..35 mm) swept by the box (+-250 x +-10 mm),
        // a little larger from the decimation of the check.
        const Domain::BoundingBox2d box = extents_mm(zone);
        CHECK(box.min.x() == Approx(-250.).margin(0.5));
        CHECK(box.max.x() == Approx(290.).margin(0.5));
        CHECK(box.min.y() == Approx(-10.).margin(0.5));
        CHECK(box.max.y() == Approx(45.).margin(0.5));

        for (const Vec2d& probe : {left_in, right_in}) {
            INFO("probe at " << probe.x() << ", " << probe.y());
            CHECK(overlaps(polygon_mm(probe_footprint, probe), zone));
            CHECK_FALSE(overlaps(polygon_mm(probe_footprint, probe), zones.outline));
            CHECK(conflict(height, probe, true));
            // Printed after the probe, the tall object does not trap it.
            CHECK_FALSE(conflict(height, probe, false));
        }
        for (const Vec2d& probe : {above_out, below_out}) {
            INFO("probe at " << probe.x() << ", " << probe.y());
            CHECK_FALSE(overlaps(polygon_mm(probe_footprint, probe), zone));
            CHECK_FALSE(conflict(height, probe, true));
        }

        // Probes along a line across the band: a probe whose clear distance from the boundary of
        // the zone is more than the margin conflicts exactly when it overlaps the zone.
        constexpr double margin = 0.3;
        std::set<bool> seen;
        for (int step = 0;; ++step) {
            const Vec2d relative{-40., -80. + 0.25 * step};
            if (tall_position.y() + relative.y() > bed_size.y() - 3.) {
                break;
            }
            const bool inside  = overlaps(polygon_mm(square_mm(2.5 - margin), relative), zone);
            const bool outside = !overlaps(polygon_mm(square_mm(2.5 + margin), relative), zone);
            // The check is run within 3 mm of a boundary and every 10 mm elsewhere.
            const bool near_boundary = overlaps(polygon_mm(square_mm(5.5), relative), zone)
                != overlaps(polygon_mm(square_mm(0.5), relative), zone);
            if ((!inside && !outside) || (!near_boundary && step % 40 != 0)) {
                continue;
            }
            INFO("probe at " << relative.x() << ", " << relative.y());
            CHECK(conflict(height, relative, true) == inside);
            seen.insert(inside);
        }
        CHECK(seen.size() == 2);

        // Printed after the probe, the tall object traps it nowhere along the line: the zone is
        // only where an object printed after it may not be.
        int probed_after = 0;
        for (int step = 0;; step += 8) {
            const Vec2d relative{-40., -80. + 0.25 * step};
            if (tall_position.y() + relative.y() > bed_size.y() - 3.) {
                break;
            }
            INFO("probe printed first at " << relative.x() << ", " << relative.y());
            CHECK_FALSE(conflict(height, relative, false));
            ++probed_after;
        }
        CHECK(probed_after > 50);
    }

    SECTION("An object lower than the clearance height has no zone and traps nothing")
    {
        const TallZones zones = tall_zones(shape, 15.);
        REQUIRE(zones.slices.size() == 1);
        CHECK(zones.slices.front().empty());
        CHECK_FALSE(conflict(15., left_in, true));
        CHECK_FALSE(conflict(15., right_in, true));
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential gantry zones: a short object printed first adds nothing",
    "[SequentialPrint]"
)
{
    // A short object and a tall one at a place that the 120 mm gantry zone of the tall one covers:
    // with the tall one first, the gantry passes over the short one; printed after it, the tall
    // one is clear, as the short one has no higher zones.
    const TestConfig config              = printer("COREONE", {250., 220.});
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    const Vec2d tall_position{100., 120.};
    const Vec2d short_position{150., 40.};

    const auto conflict = [&](const bool tall_first)
    {
        Domain::Model model;
        if (tall_first) {
            add_prism(model, "tall", tall_footprint, tall_position, 150.);
        }
        add_prism(model, "short", probe_footprint, short_position, probe_height);
        if (!tall_first) {
            add_prism(model, "tall", tall_footprint, tall_position, 150.);
        }
        return check_sequential_conflict(model, config.get_view()).has_value();
    };
    CHECK(conflict(true));
    CHECK_FALSE(conflict(false));

    // The zones say the same.
    Domain::Model model;
    const Domain::ModelInstance& short_instance =
        *add_prism(model, "short", probe_footprint, Vec2d::Zero(), probe_height)->instances.front();
    for (const SequentialGantrySlice& slice : shape.higher_slices) {
        CHECK(sequential_gantry_zone(
                  sequential_clearance_hull(short_instance, slice.height),
                  slice,
                  shape.plate
        )
                  .empty());
    }
    const TallZones zones = tall_zones(shape, 150.);
    CHECK(overlaps(polygon_mm(probe_footprint, short_position - tall_position), zones.all()));
    CHECK_FALSE(
        overlaps(polygon_mm(probe_footprint, short_position - tall_position), zones.outline)
    );
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential check keeps a clearance for a tip or an edge exactly at a slice height",
    "[SequentialPrint]"
)
{
    // The slices of the CORE One reach in -Y from what they sweep: the nozzle 37 mm, the slice at
    // 2 mm 69 mm, the slice at 23 mm 47 to 98 mm (X -37 to 26 mm there), the box of 33 mm 19 to
    // 49 mm across the whole bed. A 5 mm square probe, printed after a pyramid of a 10 mm base or a
    // wedge of 20 x 10 mm whose tip or edge lies exactly at a slice height, is placed where only the
    // zone of that slice reaches it.
    //
    // The edge of the wedge is 10 mm long. Its zone reaches 5 mm beyond the zone of its midpoint
    // at either end: in -Y to 103 mm at 23 mm and to 74 mm at 2 mm, along its length. A probe whose
    // near side lies in that band (100.5 to 105.5 mm, 71.5 to 76.5 mm from the edge, the probe
    // being 5 mm wide) is reached by the zone of the whole edge only: the probes lie in the middle
    // of the band, 2.5 mm off either side, more than the margins of the check. The same along X
    // for an edge turned by 90 degrees: X 26 to 31 mm from the slice at 23 mm, the probe at 31 mm.
    const TestConfig config              = printer("COREONE", {250., 220.});
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE(shape.higher_slices.size() == 5);
    const Vec2d tall_position{125., 150.};

    struct Case
    {
        std::string name;
        double height;
        // The index of the slice at the height in shape.higher_slices.
        std::size_t slice;
        // The position of the probe relative to the object.
        Vec2d probe_offset;
        // The rotation of the object about Z.
        double rotation{0.};
    };

    // The wedge has its edge along Y, 10 mm long, before the rotation.
    const auto object_mesh = [](const std::string& name, const double height)
    {
        return name == "pyramid" ?
            Biz::Algorithms::TriangleMesh::its_make_pyramid(10.f, float(height)) :
            Biz::Algorithms::TriangleMesh::its_make_prism(20.f, 10.f, float(height));
    };
    const auto add_object =
        [&](Domain::Model& model, const Case& test, const double height, const Vec2d& position)
    {
        Domain::ModelObject* object = model.add_object();
        object->name                = test.name;
        add_volume(object, Domain::TriangleMesh{object_mesh(test.name, height)});
        Domain::ModelInstance* instance = object->add_instance();
        instance->set_rotation(Domain::Z, test.rotation);
        instance->set_offset(Vec3d{position.x(), position.y(), 0.});
        return instance;
    };

    for (const Case& test :
         std::vector<Case>{
             {"pyramid", 2., 0, {0., -55.}},
             {"pyramid", 23., 1, {0., -85.}},
             {"pyramid", 33., 2, {100., -34.}},
             {"wedge", 2., 0, {0., -74.}},
             {"wedge", 23., 1, {0., -103.}},
             {"wedge", 23., 1, {31., -85.}, M_PI / 2.},
         })
    {
        INFO(test.name << " of " << test.height << " mm, turned by " << test.rotation);
        REQUIRE(shape.higher_slices[test.slice].height == scaled(test.height));
        const Vec2d probe_position = tall_position + test.probe_offset;
        const auto conflict        = [&](const double height)
        {
            Domain::Model model;
            add_object(model, test, height, tall_position);
            add_prism(model, "probe", probe_footprint, probe_position, probe_height);
            return check_sequential_conflict(model, config.get_view());
        };
        CHECK(
            conflict(test.height)
            == std::optional<std::pair<std::string, std::string>>{{test.name, "probe"}}
        );
        // Lower than the slice, only the zones of the lower slices are left.
        CHECK_FALSE(conflict(test.height - 0.5).has_value());

        // The plater draws the zone of the slice from the same outline as the check.
        Domain::Model model;
        const Domain::ModelInstance& tall = *add_object(model, test, test.height, Vec2d::Zero());
        std::vector<coord_t> heights;
        for (const SequentialGantrySlice& slice : shape.higher_slices) {
            heights.push_back(slice.height);
        }
        const std::vector<Domain::Polygon> hulls = sequential_clearance_hulls(tall, heights);
        const Domain::Polygon& top_hull          = hulls[test.slice];
        CHECK(top_hull.points.size() == (test.name == "pyramid" ? 1u : 2u));
        CHECK(top_hull == sequential_clearance_hull(tall, scaled(test.height)));
        Sequential::PrinterGeometry geometry;
        geometry.extruder_slices[scaled(test.height)] = {};
        const std::vector<Sequential::ObjectToPrint> objects =
            sequential_objects_to_print(std::vector<const Domain::ModelInstance*>{&tall}, geometry);
        REQUIRE(objects.size() == 1);
        CHECK(objects.front().pgns_at_height.front().second == top_hull);
        const SequentialGantrySlice& slice = shape.higher_slices[test.slice];
        const Domain::Polygon probe        = polygon_mm(probe_footprint, test.probe_offset);
        CHECK(overlaps(probe, sequential_gantry_zone(top_hull, slice, shape.plate)));
        if (test.name == "wedge" && top_hull.points.size() == 2) {
            // The zone of the midpoint of the edge alone does not reach the probe.
            const Domain::Point midpoint = (top_hull.points[0] + top_hull.points[1]) / 2;
            CHECK_FALSE(overlaps(
                probe,
                sequential_gantry_zone(Domain::Polygon{midpoint}, slice, shape.plate)
            ));
        }
    }
}
