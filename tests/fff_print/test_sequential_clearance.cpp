#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "libslic3r/SequentialArrange.hpp"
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

TestConfig printer(
    const std::string& printer_model,
    double clearance_radius = 10.,
    const Vec2d& bed_size   = {250., 220.}
)
{
    TestConfig config;
    config.printer.items.opt("printer_model").set(printer_model);
    config.printer.items.opt("printer_notes").set(std::string{});
    config.printer.items.opt("bed_shape")
        .set(std::vector<Vec2d>{{0., 0.}, {bed_size.x(), 0.}, bed_size, {0., bed_size.y()}});
    config.printer.items.opt("extruder_clearance_radius").set(clearance_radius);
    config.printer.items.opt("extruder_clearance_height").set(20.);
    config.print.items.opt("complete_objects").set(true);
    return config;
}

// A box with its corner of minimum X and Y at @p position.
Domain::ModelObject* add_box(
    Domain::Model& model,
    const std::string& name,
    const Vec2d& position,
    double size   = 20.,
    double height = 20.
)
{
    Domain::ModelObject* object = model.add_object();
    object->name                = name;
    add_volume(
        object,
        Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_cube(size, size, height)}
    );
    object->add_instance()->set_offset(Vec3d{position.x(), position.y(), 0.});
    return object;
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

double area_mm2(const Domain::Polygons& polygons)
{
    double area = 0.;
    for (const Domain::Polygon& polygon : polygons) {
        area += Biz::Algorithms::Polygon::area(polygon);
    }
    return area * SCALING_FACTOR * SCALING_FACTOR;
}

} // namespace

TEST_CASE("Sequential print order numbers are per bed, in the G-code order", "[SequentialPrint]")
{
    // Objects C, A, B in this model order, two instances each, spread over two beds.
    Domain::Model model;
    Domain::ModelObject* c = add_box(model, "C", {10., 10.});
    Domain::ModelObject* a = add_box(model, "A", {40., 10.});
    Domain::ModelObject* b = add_box(model, "B", {70., 10.});
    for (Domain::ModelObject* object : {c, a, b}) {
        object->add_instance()->set_offset(Vec3d{object->instances[0]->get_offset().x(), 60., 0.});
    }

    Domain::Bed model_bed;
    Domain::BedInstance first_bed{model_bed};
    Domain::BedInstance second_bed{model_bed};
    // The bed lists its instances in another order than the model.
    first_bed
        .model_instances = {b->instances[1], a->instances[0], c->instances[1], b->instances[0]};
    second_bed.model_instances = {a->instances[1], c->instances[0]};

    using Order = std::vector<const Domain::ModelInstance*>;
    CHECK(
        sequential_print_order(model, first_bed)
        == Order{c->instances[1], a->instances[0], b->instances[0], b->instances[1]}
    );
    CHECK(sequential_print_order(model, second_bed) == Order{c->instances[0], a->instances[1]});

    SECTION("An unprintable instance is not printed, so it has no number")
    {
        a->instances[0]->printable = false;
        CHECK(
            sequential_print_order(model, first_bed)
            == Order{c->instances[1], b->instances[0], b->instances[1]}
        );
    }

    SECTION("A bed without instances has no numbers")
    {
        Domain::BedInstance empty_bed{model_bed};
        CHECK(sequential_print_order(model, empty_bed).empty());
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential clearance shape: gantry model or clearance radius",
    "[SequentialPrint]"
)
{
    SECTION("A printer with a gantry model uses its nozzle slice")
    {
        const SequentialClearanceShape shape = sequential_clearance_shape(printer("COREONE"));
        // The slice at the height 0 of the Core One in geometries.json.
        REQUIRE(shape.nozzle_polygons.size() == 1);
        CHECK(
            shape.nozzle_polygons.front()
            == Domain::Polygon{
                scaled(Vec2d{-33., -37.}),
                scaled(Vec2d{27., -37.}),
                scaled(Vec2d{27., 19.}),
                scaled(Vec2d{-33., 19.})
            }
        );
        CHECK(shape.nozzle_polygons == sequential_gantry_nozzle_polygons("COREONE", std::string{}));
    }

    SECTION("Several polygons of the nozzle slice are all kept")
    {
        CHECK(sequential_clearance_shape(printer("MINI")).nozzle_polygons.size() == 3);
    }

    SECTION("A printer without a gantry model uses the clearance radius")
    {
        const SequentialClearanceShape shape = sequential_clearance_shape(printer("UNKNOWN", 35.));
        CHECK(shape.nozzle_polygons.empty());
        CHECK(shape.radius == 35.);
        CHECK(reversed_sequential_clearance_shape(shape) == shape);
    }

    SECTION("Missing gantry data falls back to the clearance radius")
    {
        set_resources_dir((std::filesystem::path{TEST_DATA_DIR} / "no-such-resources").string());
        CHECK(sequential_clearance_shape(printer("COREONE")).nozzle_polygons.empty());
    }
}

TEST_CASE(
    "Sequential clearance hull is in bed orientation, relative to the offset",
    "[SequentialPrint]"
)
{
    Domain::Model model;
    Domain::ModelObject* object     = add_box(model, "box", {100., 50.}, 20., 10.);
    Domain::ModelInstance* instance = object->instances.front();
    const Domain::Polygon hull      = sequential_clearance_hull(*instance);
    const Domain::BoundingBox2d box = extents_mm(Domain::Polygons{hull});
    CHECK(box.min.x() == Approx(0.).margin(1e-3));
    CHECK(box.min.y() == Approx(0.).margin(1e-3));
    CHECK(box.max.x() == Approx(20.).margin(1e-3));
    CHECK(box.max.y() == Approx(20.).margin(1e-3));

    SECTION("Moving the instance in XY does not change the hull")
    {
        instance->set_offset(Vec3d{10., 150., 0.});
        CHECK(sequential_clearance_hull(*instance) == hull);
    }

    SECTION("A rotation about Z turns the hull")
    {
        instance->set_rotation(Domain::Z, M_PI / 4.);
        const Domain::BoundingBox2d rotated =
            extents_mm(Domain::Polygons{sequential_clearance_hull(*instance)});
        CHECK(rotated.max.x() - rotated.min.x() == Approx(20. * std::sqrt(2.)).margin(1e-3));
        CHECK(
            area_mm2(Domain::Polygons{sequential_clearance_hull(*instance)})
            == Approx(400.).margin(0.1)
        );
    }

    SECTION("A sunk instance has the hull of its part above the bed")
    {
        // A box sunk below the bed has nothing above it.
        instance->set_offset(Vec3d{100., 50., -11.});
        CHECK(sequential_clearance_hull(*instance).points.empty());
    }
}

TEST_CASE(
    "Sequential clearance outline grows the hull by the clearance radius",
    "[SequentialPrint]"
)
{
    const Domain::Polygon hull{
        scaled(Vec2d{0., 0.}),
        scaled(Vec2d{20., 0.}),
        scaled(Vec2d{20., 20.}),
        scaled(Vec2d{0., 20.})
    };
    const Domain::Polygons outline =
        sequential_clearance_outline(hull, SequentialClearanceShape{.radius = 10.});
    REQUIRE(outline.size() == 1);
    const Domain::BoundingBox2d box = extents_mm(outline);
    CHECK(box.min.x() == Approx(-10.).margin(0.01));
    CHECK(box.min.y() == Approx(-10.).margin(0.01));
    CHECK(box.max.x() == Approx(30.).margin(0.01));
    CHECK(box.max.y() == Approx(30.).margin(0.01));
    // The square, four sides of 20 x 10 and the round corners, a circle of 10 mm.
    CHECK(area_mm2(outline) == Approx(400. + 800. + M_PI * 100.).epsilon(0.01));

    CHECK(sequential_clearance_outline(Domain::Polygon{}, SequentialClearanceShape{.radius = 10.})
              .empty());
}

TEST_CASE(
    "Sequential clearance outline grows a tip or an edge by the clearance radius",
    "[SequentialPrint]"
)
{
    const SequentialClearanceShape shape{.radius = 10.};
    SECTION("A point")
    {
        const Domain::Polygons outline =
            sequential_clearance_outline(Domain::Polygon{scaled(Vec2d{5., 5.})}, shape);
        const Domain::BoundingBox2d box = extents_mm(outline);
        // A circle of 10 mm, its arcs within 0.1 mm.
        CHECK(box.min.x() == Approx(-5.).margin(0.1));
        CHECK(box.max.y() == Approx(15.).margin(0.1));
        CHECK(area_mm2(outline) == Approx(M_PI * 100.).epsilon(0.03));
    }
    SECTION("A segment")
    {
        const Domain::Polygons outline = sequential_clearance_outline(
            Domain::Polygon{scaled(Vec2d{0., 0.}), scaled(Vec2d{20., 0.})},
            shape
        );
        const Domain::BoundingBox2d box = extents_mm(outline);
        CHECK(box.min.x() == Approx(-10.).margin(0.1));
        CHECK(box.max.x() == Approx(30.).margin(0.1));
        CHECK(box.max.y() == Approx(10.).margin(0.1));
        CHECK(area_mm2(outline) == Approx(20. * 20. + M_PI * 100.).epsilon(0.02));
    }
}

TEST_CASE("Sequential outline keeps the points that have no hull", "[SequentialPrint]")
{
    const Domain::Point a = scaled(Vec2d{1., 2.});
    const Domain::Point b = scaled(Vec2d{-3., 4.});
    const Domain::Point c = scaled(Vec2d{5., 6.});

    CHECK(sequential_outline({}).points.empty());
    CHECK(sequential_outline({a, a, a}) == Domain::Polygon{a});
    // Sorted by X, then Y.
    CHECK(sequential_outline({a, b, a}) == Domain::Polygon{b, a});
    // 3 or more distinct points: the hull, the segment of collinear ones.
    CHECK(
        sequential_outline({a, b, c})
        == Biz::Algorithms::Geometry::convex_hull(Domain::Points{a, b, c})
    );
    const Domain::Point middle = scaled(Vec2d{3., 4.});
    CHECK(sequential_outline({a, middle, c}).points.size() == 2);
}

TEST_CASE("Sequential outline above a height keeps a tip and an edge", "[SequentialPrint]")
{
    using namespace Biz::Algorithms::TriangleMesh;
    const auto pyramid = its_make_pyramid(10.f, 23.f);
    // The edge along Y, from -5 to 5 mm.
    const auto wedge              = its_make_prism(20.f, 10.f, 23.f);
    Domain::Transform3f transform = Domain::Transform3f::Identity();
    transform.translate(Domain::Vec3f{100.f, 50.f, 0.f});

    SECTION("At the height of the top")
    {
        CHECK(its_convex_hull_2d_above(pyramid, transform, 23.f).points.empty());
        CHECK(
            sequential_outline_above(pyramid, transform, 23.f)
            == Domain::Polygon{scaled(Vec2d{100., 50.})}
        );
        CHECK(
            sequential_outline_above(wedge, transform, 23.f)
            == Domain::Polygon{scaled(Vec2d{100., 45.}), scaled(Vec2d{100., 55.})}
        );
    }
    SECTION("Above the top")
    {
        CHECK(sequential_outline_above(pyramid, transform, 23.5f).points.empty());
        CHECK(sequential_outline_above(wedge, transform, 23.5f).points.empty());
    }
    SECTION("Below the top: the hull")
    {
        for (const auto* its : {&pyramid, &wedge}) {
            const Domain::Polygon outline = sequential_outline_above(*its, transform, 10.f);
            CHECK(outline.points.size() == 4);
            CHECK(outline == its_convex_hull_2d_above(*its, transform, 10.f));
        }
    }
}

TEST_CASE("Sequential outline is grown also when it has no hull", "[SequentialPrint]")
{
    const Domain::Polygon point{scaled(Vec2d{0., 0.})};
    const Domain::Polygon segment{scaled(Vec2d{0., 0.}), scaled(Vec2d{20., 0.})};
    const Domain::Polygon square{
        scaled(Vec2d{0., 0.}),
        scaled(Vec2d{20., 0.}),
        scaled(Vec2d{20., 20.}),
        scaled(Vec2d{0., 20.})
    };
    const float delta = float(scaled(5.));

    SECTION("Round")
    {
        CHECK(
            area_mm2(offset_sequential_outline(point, delta, ClipperLib::jtRound, scaled(0.01)))
            == Approx(M_PI * 25.).epsilon(0.01)
        );
        CHECK(
            area_mm2(offset_sequential_outline(segment, delta, ClipperLib::jtRound, scaled(0.01)))
            == Approx(20. * 10. + M_PI * 25.).epsilon(0.01)
        );
    }
    SECTION("Square, containing the round one")
    {
        CHECK(area_mm2(offset_sequential_outline(point, delta)) == Approx(100.).epsilon(1e-6));
        CHECK(area_mm2(offset_sequential_outline(segment, delta)) == Approx(300.).epsilon(1e-6));
    }
    SECTION("A polygon as offset() grows it")
    {
        CHECK(
            offset_sequential_outline(square, delta)
            == Biz::Algorithms::ClipperUtils::offset(square, delta)
        );
    }
    SECTION("Nothing to grow")
    {
        CHECK(offset_sequential_outline(Domain::Polygon{}, delta).empty());
        CHECK(offset_sequential_outline(point, 0.f).empty());
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential clearance outline of a gantry printer is the zone of its nozzle slice",
    "[SequentialPrint]"
)
{
    const TestConfig config              = printer("COREONE");
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    const Domain::Polygon hull{
        scaled(Vec2d{0., 0.}),
        scaled(Vec2d{20., 0.}),
        scaled(Vec2d{20., 20.}),
        scaled(Vec2d{0., 20.})
    };
    // The 20 mm square swept by the nozzle slice of X -33..27 and Y -37..19. The check grows the
    // square by 0.5 % (decimation) and works in steps of 0.1 mm.
    const Domain::Polygons outline = sequential_clearance_outline(hull, shape);
    REQUIRE(outline.size() == 1);
    const Domain::BoundingBox2d box = extents_mm(outline);
    CHECK(box.min.x() == Approx(-33.).margin(0.2));
    CHECK(box.min.y() == Approx(-37.).margin(0.2));
    CHECK(box.max.x() == Approx(47.).margin(0.2));
    CHECK(box.max.y() == Approx(39.).margin(0.2));
    CHECK(area_mm2(outline) == Approx(80. * 76.).epsilon(0.01));

    SECTION("The reversed shape turns the zone")
    {
        const Domain::Polygons reversed =
            sequential_clearance_outline(hull, reversed_sequential_clearance_shape(shape));
        REQUIRE(reversed.size() == 1);
        const Domain::BoundingBox2d reversed_box = extents_mm(reversed);
        CHECK(reversed_box.min.x() == Approx(-27.).margin(0.2));
        CHECK(reversed_box.min.y() == Approx(-19.).margin(0.2));
        CHECK(reversed_box.max.x() == Approx(53.).margin(0.2));
        CHECK(reversed_box.max.y() == Approx(57.).margin(0.2));
        CHECK(area_mm2(reversed) == Approx(80. * 76.).epsilon(0.01));
    }
}

namespace {

// A prism of @p height over the convex polygon @p points (in millimetres, counter-clockwise),
// placed at @p position.
Domain::ModelObject* add_prism(
    Domain::Model& model,
    const std::string& name,
    const std::vector<Vec2d>& points,
    const Vec2d& position,
    double height = 1.
)
{
    auto its       = Biz::Algorithms::TriangleMesh::its_make_cube(1., 1., 1.);
    const int size = int(points.size());
    its.vertices.clear();
    its.indices.clear();
    for (const double z : {0., height}) {
        for (const Vec2d& point : points) {
            its.vertices.emplace_back(float(point.x()), float(point.y()), float(z));
        }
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

std::vector<Vec2d> square_mm(double half)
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

bool overlaps(const Domain::Polygon& polygon, const Domain::Polygons& outline)
{
    return !Biz::Algorithms::ClipperUtils::intersection(polygon, outline).empty();
}

} // namespace

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential clearance outline of a gantry printer agrees with the collision check",
    "[SequentialPrint]"
)
{
    const TestConfig config              = printer("COREONE");
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE_FALSE(shape.nozzle_polygons.empty());

    // Low objects (1 mm) are seen by the nozzle slice only.
    const auto conflict =
        [&](const std::vector<Vec2d>& first,
            const Vec2d& first_position,
            const std::vector<Vec2d>& second,
            const Vec2d& second_position)
    {
        Domain::Model model;
        add_prism(model, "first", first, first_position);
        add_prism(model, "second", second, second_position);
        return check_sequential_conflict(model, config.get_view()).has_value();
    };

    const std::vector<Vec2d> triangle{{0., 0.}, {60., 0.}, {0., 60.}};
    const std::vector<Vec2d> pentagon{{0., 0.}, {40., 0.}, {40., 15.}, {25., 35.}, {0., 20.}};
    const std::vector<Vec2d> small_square = square_mm(2.5);

    SECTION("The check sweeps the bounding rectangle of a triangle, so does the outline")
    {
        // A triangular plate at 100, 100 printed first; a 5 mm square printed after it at X and Y
        // 160..165, beyond the hypotenuse swept by the nozzle slice but inside its rectangle.
        const Vec2d triangle_position{100., 100.};
        const Vec2d square_center{162.5, 162.5};
        CHECK(conflict(triangle, triangle_position, small_square, square_center));
        const Domain::Polygons outline =
            sequential_clearance_outline(polygon_mm(triangle, Vec2d::Zero()), shape);
        CHECK(overlaps(polygon_mm(small_square, square_center - triangle_position), outline));
    }

    // Probes along rays from the stationary object: a 5 mm square whose clear distance from the
    // drawn outline is more than the margin must conflict exactly when it overlaps the outline.
    constexpr double margin = 0.3;
    const auto probe_rays   = [&](const std::vector<Vec2d>& stationary, const bool stationary_first)
    {
        const Domain::Polygons outline = sequential_clearance_outline(
            polygon_mm(stationary, Vec2d::Zero()),
            stationary_first ? shape : reversed_sequential_clearance_shape(shape)
        );
        REQUIRE_FALSE(outline.empty());
        Vec2d center = Vec2d::Zero();
        for (const Vec2d& point : stationary) {
            center += point / double(stationary.size());
        }
        // The center of the stationary object in the middle of the bed (250 x 220).
        const Vec2d stationary_position = Vec2d{125., 110.} - center;
        for (int ray = 0; ray < 16; ++ray) {
            const double angle = 2. * M_PI * (ray + 0.5) / 16.;
            const Vec2d direction{std::cos(angle), std::sin(angle)};
            std::optional<double> last_inside;
            std::optional<double> first_outside;
            // The probes reach past the outline and stay on the bed.
            for (int step = 0; step < 440; ++step) {
                const double distance     = 0.25 * step;
                const Vec2d relative      = center + distance * direction;
                const Vec2d moving_center = stationary_position + relative;
                if (moving_center.x() < 3.
                    || moving_center.x() > 247.
                    || moving_center.y() < 3.
                    || moving_center.y() > 217.)
                {
                    break;
                }
                const bool inside =
                    overlaps(polygon_mm(square_mm(2.5 - margin), relative), outline);
                const bool outside =
                    !overlaps(polygon_mm(square_mm(2.5 + margin), relative), outline);
                // The check is run within 3 mm of the boundary and every 5 mm elsewhere.
                const bool near_boundary = overlaps(polygon_mm(square_mm(5.5), relative), outline)
                    != overlaps(polygon_mm(square_mm(0.5), relative), outline);
                if ((!inside && !outside) || (!near_boundary && step % 20 != 0)) {
                    continue;
                }
                const bool found = stationary_first ?
                    conflict(stationary, stationary_position, small_square, moving_center) :
                    conflict(small_square, moving_center, stationary, stationary_position);
                INFO("ray " << ray << ", distance " << distance);
                CHECK(found == inside);
                if (inside) {
                    last_inside = distance;
                } else if (!first_outside) {
                    first_outside = distance;
                }
            }
            // Both sides of the boundary are probed, close to it.
            REQUIRE(last_inside.has_value());
            REQUIRE(first_outside.has_value());
            CHECK(*first_outside - *last_inside <= 2. * margin + 1.);
        }
    };

    SECTION("Later objects: a triangle (decimated to its rectangle)")
    {
        probe_rays(triangle, true);
    }
    SECTION("Later objects: an asymmetric pentagon")
    {
        probe_rays(pentagon, true);
    }
    SECTION("Earlier objects: the reversed outline of a triangle")
    {
        probe_rays(triangle, false);
    }
    SECTION("Earlier objects: the reversed outline of an asymmetric pentagon")
    {
        probe_rays(pentagon, false);
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential clearance of a hull with a vertex just off a kept diagonal edge",
    "[SequentialPrint]"
)
{
    // The decimation drops the vertex at 50, 50.1 and keeps the edge from 100, 100 to 0, 0, on
    // which the center of the bounding box lies, so growing the decimated hull about that center
    // never covered the vertex and the zone, the check and the arrange did not end.
    const TestConfig config              = printer("COREONE");
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE_FALSE(shape.nozzle_polygons.empty());
    const std::vector<Vec2d> hull{{0., 0.}, {60., 0.}, {100., 25.}, {100., 100.}, {50., 50.1}};
    const Domain::Polygon polygon = polygon_mm(hull, Vec2d::Zero());

    SECTION("The outline contains the hull")
    {
        for (const bool reversed : {false, true}) {
            INFO("reversed " << reversed);
            const Domain::Polygons outline = sequential_clearance_outline(
                polygon,
                reversed ? reversed_sequential_clearance_shape(shape) : shape
            );
            REQUIRE_FALSE(outline.empty());
            CHECK(Biz::Algorithms::ClipperUtils::diff(Domain::Polygons{polygon}, outline).empty());
        }
    }

    SECTION("The check ends")
    {
        // A small square printed after the hull, at the dropped vertex.
        Domain::Model model;
        add_prism(model, "hull", hull, Vec2d{60., 50.});
        add_prism(model, "square", square_mm(2.5), Vec2d{60. + 50., 50. + 52.});
        CHECK(check_sequential_conflict(model, config.get_view()).has_value());
    }

    SECTION("The arrange ends")
    {
        Domain::Model model;
        add_prism(model, "hull", hull, Vec2d{60., 50.});
        add_prism(model, "square", square_mm(2.5), Vec2d{200., 180.});
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : model.objects) {
            instances.push_back(object->instances.front());
        }
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
        const SequentialArrangeResult result       = sequential_arrange(
            sequential_arrange_input(instances, geometry),
            geometry,
            SequentialArrangeOptions{},
            [](int) {},
            []() { return false; }
        );
        CHECK(result.status == SequentialArrangeStatus::Done);
        CHECK(result.placements.size() == 2);
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential clearance of a bed-sized plate with a vertex just off a kept diagonal edge",
    "[SequentialPrint]"
)
{
    // A plate of 240 mm on the CORE One L (300 x 300 mm) whose decimated hull, grown about the
    // center on its kept diagonal, never contains the dropped vertex at 120, 120.1. Growing it
    // until the coordinates run out made the zone with the nozzle slice overflow; the growth now
    // stops 24 mm (10 % of the plate) beyond the hull and falls back to the hull itself.
    const TestConfig config              = printer("COREONEL", 10., {300., 300.});
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE_FALSE(shape.nozzle_polygons.empty());
    const std::vector<Vec2d> plate{{0., 0.}, {144., 0.}, {240., 60.}, {240., 240.}, {120., 120.1}};
    const Domain::Polygon polygon = polygon_mm(plate, Vec2d::Zero());

    SECTION("The outline contains the plate and stays close to it")
    {
        for (const bool reversed : {false, true}) {
            INFO("reversed " << reversed);
            const Domain::Polygons outline = sequential_clearance_outline(
                polygon,
                reversed ? reversed_sequential_clearance_shape(shape) : shape
            );
            REQUIRE_FALSE(outline.empty());
            CHECK(Biz::Algorithms::ClipperUtils::diff(Domain::Polygons{polygon}, outline).empty());
            // The nozzle slice of the CORE One L reaches at most 44 mm from the nozzle.
            const Domain::BoundingBox2d extents = extents_mm(outline);
            CHECK(extents.min.x() > -60.);
            CHECK(extents.min.y() > -60.);
            CHECK(extents.max.x() < 300.);
            CHECK(extents.max.y() < 300.);
        }
    }

    SECTION("The check ends")
    {
        // A small square printed after the plate, at the dropped vertex.
        Domain::Model model;
        add_prism(model, "plate", plate, Vec2d{30., 30.});
        add_prism(model, "square", square_mm(2.5), Vec2d{30. + 120., 30. + 122.});
        CHECK(check_sequential_conflict(model, config.get_view()).has_value());
    }

    SECTION("The arrange ends")
    {
        Domain::Model model;
        add_prism(model, "plate", plate, Vec2d{30., 30.});
        add_prism(model, "square", square_mm(2.5), Vec2d{280., 280.});
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : model.objects) {
            instances.push_back(object->instances.front());
        }
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
        const SequentialArrangeResult result       = sequential_arrange(
            sequential_arrange_input(instances, geometry),
            geometry,
            SequentialArrangeOptions{},
            [](int) {},
            []() { return false; }
        );
        CHECK(result.status == SequentialArrangeStatus::Done);
        CHECK(result.placements.size() == 2);
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential clearance, check and arrange of an object far from its origin",
    "[SequentialPrint]"
)
{
    // A 10 mm square that fits the CORE One bed, but whose mesh lies about 1045 mm from its
    // origin: its hull, relative to the instance, plus the nozzle slice (at most 37 mm) would leave
    // the range of the 32-bit Clipper (about 1073.7 mm). The solver takes it exactly as its mesh
    // translated by 1045 mm, a whole number of its steps (here the square centred on its origin), so
    // the check and the arrange are those of the translated square, moved back by 1045 mm. The
    // outline of the plater, in the coordinates of the instance, stays out of that range, so the
    // plater draws none.
    const TestConfig config              = printer("COREONE");
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE_FALSE(shape.nozzle_polygons.empty());
    const Vec2d distance{1045., 0.};
    const std::vector<Vec2d> far{{1040., -5.}, {1050., -5.}, {1050., 5.}, {1040., 5.}};
    // On the bed at X 120..130, Y 105..115.
    const Vec2d bed_position{125., 110.};

    // The square far from its origin, or translated, followed by a small square.
    const auto make_model = [&](const bool translated, const Vec2d& square_position)
    {
        Domain::Model model;
        if (translated) {
            add_prism(model, "square", square_mm(5.), bed_position);
        } else {
            add_prism(model, "square", far, bed_position - distance);
        }
        add_prism(model, "small", square_mm(2.5), square_position);
        return model;
    };

    SECTION("The check gives the verdicts of the translated square")
    {
        // Far from the square, and close to it on each side.
        int conflicts = 0;
        for (const Vec2d& square_position :
             {Vec2d{40., 40.},
              Vec2d{140., 110.},
              Vec2d{110., 110.},
              Vec2d{125., 135.},
              Vec2d{125., 60.},
              Vec2d{200., 180.}})
        {
            CAPTURE(square_position);
            const auto far_conflict =
                check_sequential_conflict(make_model(false, square_position), config.get_view());
            const auto translated_conflict =
                check_sequential_conflict(make_model(true, square_position), config.get_view());
            CHECK(far_conflict == translated_conflict);
            conflicts += far_conflict.has_value() ? 1 : 0;
        }
        // Both verdicts are tested.
        CHECK(conflicts > 0);
        CHECK(conflicts < 6);
    }

    SECTION("The arrange places it on the bed without a collision")
    {
        // With the timeout of production, two runs of the solver need not give the same
        // placement, so the far square is not compared with the translated one: its position,
        // carried back by the shift, puts it on the bed, and the layout passes the check.
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
        const Domain::Model far_model              = make_model(false, Vec2d{40., 40.});
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : far_model.objects) {
            instances.push_back(object->instances.front());
        }
        const SequentialArrangeResult far_result = sequential_arrange(
            sequential_arrange_input(instances, geometry),
            geometry,
            SequentialArrangeOptions{},
            [](int) {},
            []() { return false; }
        );
        REQUIRE(far_result.status == SequentialArrangeStatus::Done);
        REQUIRE(far_result.bed_count == 1);
        REQUIRE(far_result.placements.size() == 2);
        const std::size_t far_square_id = far_model.objects.front()->instances.front()->id().id;
        // The arranged layout in print order.
        Domain::Model placed;
        int squares = 0;
        for (const SequentialArrangePlacement& placement : far_result.placements) {
            CHECK(placement.bed == 0);
            CHECK(placement.rotation == 0.);
            if (placement.instance_id == far_square_id) {
                ++squares;
                // The mesh, X 1040..1050 and Y -5..5, on the CORE One bed (250 x 220 mm).
                CHECK(placement.position.x() + 1040. > 0.);
                CHECK(placement.position.x() + 1050. < 250.);
                CHECK(placement.position.y() - 5. > 0.);
                CHECK(placement.position.y() + 5. < 220.);
                add_prism(placed, "square", far, placement.position);
            } else {
                add_prism(placed, "small", square_mm(2.5), placement.position);
            }
        }
        CHECK(squares == 1);
        CHECK_FALSE(check_sequential_conflict(placed, config.get_view()).has_value());
    }

    SECTION("The plater draws no outline")
    {
        // The outline is in the coordinates of the instance, out of the range of Clipper.
        const Domain::Model model             = make_model(false, Vec2d{40., 40.});
        const Domain::ModelInstance& instance = *model.objects.front()->instances.front();
        const Domain::Polygon hull            = sequential_clearance_hull(instance);
        REQUIRE_FALSE(hull.points.empty());
        CHECK(sequential_clearance_outline(hull, shape).empty());
        CHECK(
            sequential_clearance_outline(hull, reversed_sequential_clearance_shape(shape)).empty()
        );
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential check of an object close to the range keeps its verdicts",
    "[SequentialPrint]"
)
{
    // A 10 mm square whose mesh lies 1021.03 to 1031.03 mm from its origin, off the 0.1 mm grid of
    // the solver. With the CORE One nozzle slice (at most 37 mm) its zone stays within the range of
    // the 32-bit Clipper, so the check takes it where it is, as the base did. A small square printed
    // after it, swept in steps of 0.05 mm away from it on each side, finds the same positions where
    // the verdict changes as on the base.
    const TestConfig config = printer("COREONE");
    const std::vector<Vec2d>
        boundary{{1021.03, -4.97}, {1031.03, -4.97}, {1031.03, 5.03}, {1021.03, 5.03}};
    // On the bed at X 120..130, Y 105..115.
    const Vec2d position{125. - 1026.03, 110. - 0.03};
    const auto conflicts = [&](const Vec2d& small_position)
    {
        Domain::Model model;
        add_prism(model, "boundary", boundary, position);
        add_prism(model, "small", square_mm(2.5), small_position);
        return check_sequential_conflict(model, config.get_view()).has_value();
    };
    // The first position, going away from the square, from which there is no conflict.
    const auto first_free = [&](const Vec2d& start, const Vec2d& step)
    {
        REQUIRE(conflicts(start));
        for (int i = 1; i <= 2000; ++i) {
            if (!conflicts(start + i * step)) {
                return i;
            }
        }
        return -1;
    };
    const int right = first_free(Vec2d{133., 110.}, Vec2d{0.05, 0.});
    const int left  = first_free(Vec2d{117., 110.}, Vec2d{-0.05, 0.});
    const int up    = first_free(Vec2d{125., 118.}, Vec2d{0., 0.05});
    const int down  = first_free(Vec2d{125., 102.}, Vec2d{0., -0.05});
    WARN(
        "first free step right " << right << ", left " << left << ", up " << up << ", down " << down
    );
    CHECK(right == 530);
    CHECK(left == 651);
    CHECK(up == 370);
    CHECK(down == 729);
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential check and arrange of an object whose zone leaves the range of Clipper",
    "[SequentialPrint]"
)
{
    // A 1000 mm bed without gantry data: the generic gantry spans the bed in X on both sides of
    // the nozzle (1000 mm). A 300 mm square taller than the clearance height fits the bed, but
    // even translated near its origin, its hull at the gantry height plus the gantry leaves the
    // range of the 32-bit Clipper (about 1073.7 mm). The check and the arrange report the range,
    // not the bed.
    const TestConfig config = printer("", 10., Vec2d{1000., 1000.});
    Domain::Model model;
    add_prism(model, "small", square_mm(2.5), Vec2d{40., 40.});
    add_prism(model, "wide", square_mm(150.), Vec2d{300., 300.}, 30.);
    add_prism(model, "other", square_mm(5.), Vec2d{800., 800.});

    SECTION("The check fails for the range, naming the object")
    {
        try {
            check_sequential_conflict(model, config.get_view());
            FAIL("The check did not fail");
        } catch (const Sequential::ObjectOutOfRangeException& error) {
            CHECK(sequential_object_name(model, error.object_id) == "wide");
        }
    }

    SECTION("The arrange fails for the range, giving the instance")
    {
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : model.objects) {
            instances.push_back(object->instances.front());
        }
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
        const SequentialArrangeResult result       = sequential_arrange(
            sequential_arrange_input(instances, geometry),
            geometry,
            SequentialArrangeOptions{},
            [](int) {},
            []() { return false; }
        );
        CHECK(result.status == SequentialArrangeStatus::ObjectOutOfRange);
        REQUIRE(result.out_of_range_instance_id.has_value());
        CHECK(*result.out_of_range_instance_id == model.objects[1]->instances.front()->id().id);
        CHECK(sequential_object_name(model, int(*result.out_of_range_instance_id)) == "wide");
    }

    SECTION("With rotations, the object that no rotation fits is reported")
    {
        // A 180 x 10 mm bar centred on its origin, taller than the clearance height, leaves the
        // range unrotated (90 mm plus the gantry) and fits it at 45 degrees (about 67 mm plus the
        // gantry); the wide square leaves it at every angle. The arrange rotates the bar and then
        // reports the square, not the first failure of the bar.
        Domain::Model rotated;
        add_prism(
            rotated,
            "bar",
            {{-90., -5.}, {90., -5.}, {90., 5.}, {-90., 5.}},
            {300., 300.},
            30.
        );
        add_prism(rotated, "wide", square_mm(150.), Vec2d{600., 600.}, 30.);
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : rotated.objects) {
            instances.push_back(object->instances.front());
        }
        const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
        const std::vector<Sequential::ObjectToPrint> input =
            sequential_arrange_input(instances, geometry);
        // The bar alone is arranged rotated.
        const SequentialArrangeResult bar = sequential_arrange(
            {input.front()},
            geometry,
            SequentialArrangeOptions{.allow_rotations = true},
            [](int) {},
            []() { return false; }
        );
        REQUIRE(bar.status == SequentialArrangeStatus::Done);
        REQUIRE(bar.placements.size() == 1);
        CHECK(std::abs(bar.placements.front().rotation) > 1e-3);
        const SequentialArrangeResult result = sequential_arrange(
            input,
            geometry,
            SequentialArrangeOptions{.allow_rotations = true},
            [](int) {},
            []() { return false; }
        );
        CHECK(result.status == SequentialArrangeStatus::ObjectOutOfRange);
        REQUIRE(result.out_of_range_instance_id.has_value());
        CHECK(sequential_object_name(rotated, int(*result.out_of_range_instance_id)) == "wide");
    }

    SECTION("An offset beyond coord_t is reported for its object")
    {
        // A mesh 2140 mm left of its origin, placed on the bed with its origin at X 2265 mm: the
        // offset does not fit coord_t (about 2147 mm), and the check names the object.
        Domain::Model offset_model;
        add_prism(
            offset_model,
            "far left",
            {{-2145., 105.}, {-2135., 105.}, {-2135., 115.}, {-2145., 115.}},
            Vec2d{2265., 0.}
        );
        add_prism(offset_model, "small", square_mm(2.5), Vec2d{40., 40.});
        try {
            check_sequential_conflict(offset_model, config.get_view());
            FAIL("The check did not fail");
        } catch (const Sequential::ObjectOutOfRangeException& error) {
            CHECK(sequential_object_name(offset_model, error.object_id) == "far left");
        }
    }

    SECTION("An object larger than the bed is still reported as too large")
    {
        Domain::Model large;
        add_prism(large, "large", square_mm(600.), Vec2d{500., 500.}, 30.);
        add_prism(large, "small", square_mm(2.5), Vec2d{40., 40.});
        try {
            check_sequential_conflict(large, config.get_view());
            FAIL("The check did not fail");
        } catch (const Sequential::ObjectOutOfRangeException&) {
            FAIL("Reported as out of range");
        } catch (const Sequential::ObjectTooLargeException&) {
            SUCCEED();
        }
    }
}

TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential check and arrange of a mesh far from its origin, near the end of coord_t",
    "[SequentialPrint]"
)
{
    // The CORE One bed is 250 x 220 mm. Scaled coordinates end at about 2147.48 mm.
    const TestConfig config                    = printer("COREONE");
    const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
    const auto arrange = [&](const Domain::Model& model, const SequentialArrangeOptions& options)
    {
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : model.objects) {
            instances.push_back(object->instances.front());
        }
        return sequential_arrange(
            sequential_arrange_input(instances, geometry),
            geometry,
            options,
            [](int) {},
            []() { return false; }
        );
    };
    const auto id_of = [](const Domain::Model& model, const std::size_t index)
    { return model.objects[index]->instances.front()->id().id; };
    // @p points rotated about the origin of the mesh by @p angle.
    const auto rotated = [](const std::vector<Vec2d>& points, const double angle)
    {
        std::vector<Vec2d> out;
        for (const Vec2d& point : points) {
            out.emplace_back(
                std::cos(angle) * point.x() - std::sin(angle) * point.y(),
                std::sin(angle) * point.x() + std::cos(angle) * point.y()
            );
        }
        return out;
    };
    // The placements of @p result as a model of the meshes of @p model (prisms over @p outlines)
    // rotated and placed; each mesh on the bed.
    const auto placed_model =
        [&](const Domain::Model& model,
            const std::vector<std::vector<Vec2d>>& outlines,
            const SequentialArrangeResult& result)
    {
        Domain::Model placed;
        for (const SequentialArrangePlacement& placement : result.placements) {
            for (std::size_t i = 0; i < model.objects.size(); ++i) {
                if (id_of(model, i) != placement.instance_id) {
                    continue;
                }
                CAPTURE(model.objects[i]->name, placement.position, placement.rotation);
                const std::vector<Vec2d> outline = rotated(outlines[i], placement.rotation);
                for (const Vec2d& point : outline) {
                    CHECK(std::abs(point.x()) < 2147.);
                    CHECK(std::abs(point.y()) < 2147.);
                    CHECK(point.x() + placement.position.x() > -0.1);
                    CHECK(point.x() + placement.position.x() < 250.1);
                    CHECK(point.y() + placement.position.y() > -0.1);
                    CHECK(point.y() + placement.position.y() < 220.1);
                }
                add_prism(placed, model.objects[i]->name, outline, placement.position);
            }
        }
        return placed;
    };
    const auto box_at = [](const Vec2d& min, const Vec2d& size)
    {
        return std::vector<
            Vec2d>{min, {min.x() + size.x(), min.y()}, min + size, {min.x(), min.y() + size.y()}};
    };

    SECTION("A mesh beyond coord_t is reported by name and not wrapped")
    {
        // A 10 mm box 2195 to 2205 mm from its origin, placed on the bed.
        Domain::Model model;
        add_prism(model, "far mesh", box_at({2195., -5.}, {10., 10.}), Vec2d{-2075., 110.});
        add_prism(model, "small", square_mm(2.5), Vec2d{40., 40.});
        try {
            check_sequential_conflict(model, config.get_view());
            FAIL("The check did not fail");
        } catch (const Sequential::ObjectOutOfRangeException& error) {
            CHECK(sequential_object_name(model, error.object_id) == "far mesh");
        }
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : model.objects) {
            instances.push_back(object->instances.front());
        }
        try {
            sequential_arrange_input(instances, geometry);
            FAIL("The input of the arrange did not fail");
        } catch (const Sequential::ObjectOutOfRangeException& error) {
            CHECK(std::size_t(error.object_id) == id_of(model, 0));
        }
    }

    SECTION("An instance taller than coord_t is reported by name")
    {
        // A 1 mm square prism 2200 mm tall: its height does not fit coord_t.
        Domain::Model model;
        add_prism(model, "tall", square_mm(0.5), Vec2d{125., 110.}, 2200.);
        add_prism(model, "small", square_mm(2.5), Vec2d{40., 40.});
        try {
            check_sequential_conflict(model, config.get_view());
            FAIL("The check did not fail");
        } catch (const Sequential::ObjectOutOfRangeException& error) {
            CHECK(sequential_object_name(model, error.object_id) == "tall");
        }
        std::vector<const Domain::ModelInstance*> instances;
        for (const Domain::ModelObject* object : model.objects) {
            instances.push_back(object->instances.front());
        }
        try {
            sequential_arrange_input(instances, geometry);
            FAIL("The input of the arrange did not fail");
        } catch (const Sequential::ObjectOutOfRangeException& error) {
            CHECK(std::size_t(error.object_id) == id_of(model, 0));
        }
    }

    SECTION("A footprint 1.6 m from its origin is not rotated out of coord_t")
    {
        // A 245 x 10 mm bar centred 1600 mm from its origin in X and Y (2263 mm away). It shares
        // the bed only rotated; the roomiest rotations (about 40 degrees) would take it out of
        // coord_t, so the arrange takes another one, at which the mesh stays within it.
        const std::vector<Vec2d> bar = box_at({1600. - 122.5, 1600. - 5.}, {245., 10.});
        Domain::Model model;
        add_prism(model, "bar", bar, Vec2d{125. - 1600., 110. - 1600.});
        add_prism(model, "small", square_mm(2.5), Vec2d{40., 40.});
        const SequentialArrangeResult result =
            arrange(model, SequentialArrangeOptions{.allow_rotations = true});
        REQUIRE(result.status == SequentialArrangeStatus::Done);
        REQUIRE(result.placements.size() == 2);
        const Domain::Model placed = placed_model(model, {bar, square_mm(2.5)}, result);
        REQUIRE(result.bed_count == 1);
        CHECK_FALSE(check_sequential_conflict(placed, config.get_view()).has_value());
    }

    SECTION("An object far from its origin is rotated so that its position fits coord_t")
    {
        // A 20 mm box 1990 to 2010 mm left of its origin: on the bed, the origin is 1990 to
        // 2240 mm right of it, beyond coord_t on part of the bed. Rotated by about 180 degrees, its
        // position fits wherever it goes.
        const std::vector<Vec2d> box = box_at({-2010., -10.}, {20., 20.});
        Domain::Model model;
        add_prism(model, "far box", box, Vec2d{2135., 110.});
        add_prism(model, "small", square_mm(2.5), Vec2d{40., 40.});
        const SequentialArrangeResult rotations =
            arrange(model, SequentialArrangeOptions{.allow_rotations = true});
        REQUIRE(rotations.status == SequentialArrangeStatus::Done);
        REQUIRE(rotations.placements.size() == 2);
        const Domain::Model placed = placed_model(model, {box, square_mm(2.5)}, rotations);
        for (const SequentialArrangePlacement& placement : rotations.placements) {
            if (placement.instance_id == id_of(model, 0)) {
                CHECK(std::abs(placement.rotation) > 1e-3);
                CHECK(std::abs(placement.position.x()) < 2147.);
            }
        }
        REQUIRE(rotations.bed_count == 1);
        CHECK_FALSE(check_sequential_conflict(placed, config.get_view()).has_value());

        // Without rotations, it is arranged at the left of the bed, where its position fits. This
        // pins the placement of the solver, deterministic for a given Z3: the contract also allows
        // ObjectOutOfRange here, when the solver puts it where its position leaves coord_t.
        const SequentialArrangeResult fixed = arrange(model, SequentialArrangeOptions{});
        REQUIRE(fixed.status == SequentialArrangeStatus::Done);
        REQUIRE(fixed.placements.size() == 2);
        REQUIRE(fixed.bed_count == 1);
        const Domain::Model fixed_placed = placed_model(model, {box, square_mm(2.5)}, fixed);
        for (const SequentialArrangePlacement& placement : fixed.placements) {
            if (placement.instance_id == id_of(model, 0)) {
                CHECK(std::abs(placement.rotation) < 1e-9);
                CHECK(placement.position.x() < 2147.);
            }
        }
        CHECK_FALSE(check_sequential_conflict(fixed_placed, config.get_view()).has_value());
    }

    SECTION("The spacing grows an outline far from its origin within the range")
    {
        // A 20 mm box 1890 to 1910 mm from its origin: beyond the range of Clipper, the spacing
        // grows it moved to its center. Then a box whose spacing takes it out of coord_t.
        const std::vector<Vec2d> box = box_at({1890., -10.}, {20., 20.});
        Domain::Model model;
        add_prism(model, "far box", box, Vec2d{125. - 1900., 110.});
        add_prism(model, "small", square_mm(2.5), Vec2d{40., 40.});
        const SequentialArrangeResult result =
            arrange(model, SequentialArrangeOptions{.spacing = 4.});
        REQUIRE(result.status == SequentialArrangeStatus::Done);
        REQUIRE(result.placements.size() == 2);
        const Domain::Model placed = placed_model(model, {box, square_mm(2.5)}, result);
        REQUIRE(result.bed_count == 1);
        CHECK_FALSE(check_sequential_conflict(placed, config.get_view()).has_value());

        Domain::Model edge;
        add_prism(edge, "edge box", box_at({2126.5, -10.}, {20., 20.}), Vec2d{125. - 2136.5, 110.});
        add_prism(edge, "small", square_mm(2.5), Vec2d{40., 40.});
        const SequentialArrangeResult edge_result =
            arrange(edge, SequentialArrangeOptions{.spacing = 6.});
        CHECK(edge_result.status == SequentialArrangeStatus::ObjectOutOfRange);
        CHECK(edge_result.out_of_range_instance_id == std::optional<std::size_t>{id_of(edge, 0)});
    }

    SECTION("At the limit of the range of the zones the check accepts what the arrange returns")
    {
        // A 20 mm box whose far edge is swept across the band where the arrange moves it about
        // its center while the check alone would take it where it is (the nozzle slice of the
        // CORE One reaches 37 mm, the range about 1073.7 mm), arranged with a small square.
        for (const double far : {1030., 1032., 1033.5, 1034.5, 1035.5, 1036.5, 1038.}) {
            CAPTURE(far);
            const std::vector<Vec2d> box = box_at({far - 20., -10.}, {20., 20.});
            Domain::Model model;
            add_prism(model, "far box", box, Vec2d{125. - far, 110.});
            add_prism(model, "small", square_mm(2.5), Vec2d{40., 40.});
            const SequentialArrangeResult result = arrange(model, SequentialArrangeOptions{});
            REQUIRE(result.status == SequentialArrangeStatus::Done);
            REQUIRE(result.bed_count == 1);
            const Domain::Model placed = placed_model(model, {box, square_mm(2.5)}, result);
            CHECK_FALSE(check_sequential_conflict(placed, config.get_view()).has_value());
        }
    }
}
