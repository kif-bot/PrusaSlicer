// #766 evidence: dumps what the arrangement uses, to compare the base and the head.
// Usage: seq766dump polygons | placements
//  polygons:   for 4000 random hulls (generator of the #736 test) and fixed shapes, the arrange
//              polygon (prepare_PolygonForSequentialSolver, extra safety) and the solver polygons
//              of the arrangement (object polygon and zones) of a low object on the CORE One.
//  placements: sequential arrangement of 24 random sets of 3 to 8 objects on the CORE One:
//              plate, object id, position.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "libseqarrange/seq_interface.hpp"
#include "seq_preprocess.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"

using namespace Sequential;
using Slic3r::Point;

static const coord_t MM = 1000000;

static Slic3r::Polygon rect(double a, double b, double c, double d)
{
    auto r = [](double v) { return coord_t(std::llround(v * MM)); };
    return Slic3r::Polygon{Point(r(a), r(b)), Point(r(c), r(b)), Point(r(c), r(d)), Point(r(a), r(d))};
}

static PrinterGeometry core_one()
{
    PrinterGeometry g;
    g.plate = rect(0., 0., 250., 220.);
    g.convex_heights = {0, 2 * MM, 23 * MM};
    g.box_heights = {33 * MM, 120 * MM, 170 * MM};
    g.extruder_slices[0] = {rect(-33., -37., 27., 19.)};
    g.extruder_slices[2 * MM] = {rect(-40., -69., 27., 20.)};
    g.extruder_slices[23 * MM] = {rect(-44., -52., 35., 23.), rect(-37., -98., 26., -47.)};
    g.extruder_slices[33 * MM] = {rect(-300., -49., 300., -19.)};
    g.extruder_slices[120 * MM] = {rect(-300., -300., 300., 10.)};
    g.extruder_slices[170 * MM] = {rect(-300., -300., 300., 300.)};
    return g;
}

static ObjectToPrint low_object(int id, const Slic3r::Polygon& p, coord_t height = 10 * MM)
{
    ObjectToPrint o;
    o.id = id;
    o.total_height = height;
    o.pgns_at_height = {{0, p}, {2 * MM, p}, {23 * MM, height > 23 * MM ? p : Slic3r::Polygon{}},
                        {33 * MM, height > 33 * MM ? p : Slic3r::Polygon{}},
                        {120 * MM, Slic3r::Polygon{}}, {170 * MM, Slic3r::Polygon{}}};
    return o;
}

static double unit(std::mt19937& g) { return double(g()) / 4294967296.; }

// As make_RandomHulls() of seq_test_preprocess.cpp.
static std::vector<Slic3r::Polygon> random_hulls(int count)
{
    std::mt19937 generator(98);
    std::vector<Slic3r::Polygon> hulls;
    for (int i = 0; i < count; ++i) {
        const double width = 1. + 299. * unit(generator);
        const double height = 1. + 299. * unit(generator);
        const double offset_x = 300. * unit(generator) - 150.;
        const double offset_y = 300. * unit(generator) - 150.;
        Slic3r::Points points;
        if (i % 2 == 0) {
            const int vertices = 3 + int(37 * unit(generator));
            for (int j = 0; j < vertices; ++j) {
                const double x = offset_x + width * (unit(generator) - 0.5);
                const double y = offset_y + height * (unit(generator) - 0.5);
                points.emplace_back(coord_t(x * MM), coord_t(y * MM));
            }
        } else {
            const int vertices = 5 + int(124 * unit(generator));
            const double rotation = 2. * M_PI * unit(generator);
            for (int j = 0; j < vertices; ++j) {
                const double angle = rotation + 2. * M_PI * j / vertices;
                points.emplace_back(coord_t((offset_x + width / 2. * std::cos(angle)) * MM),
                                    coord_t((offset_y + height / 2. * std::sin(angle)) * MM));
            }
        }
        Slic3r::Polygon hull = Slic3r::Biz::Algorithms::Geometry::convex_hull(points);
        if (hull.points.size() >= 3) {
            Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(hull);
            hulls.push_back(hull);
        }
    }
    return hulls;
}

static void print_polygon(const char* tag, const Slic3r::Polygon& p)
{
    std::printf(" %s", tag);
    for (const Point& q : p.points) std::printf(" %lld,%lld", (long long)q.x(), (long long)q.y());
}

static void dump_polygons()
{
    const PrinterGeometry geometry = core_one();
    const SolverConfiguration configuration(geometry);
    std::vector<Slic3r::Polygon> hulls = random_hulls(4000);
    // The fixed shapes of the #766 tests.
    hulls.push_back(Slic3r::Polygon{Point(-3224558, 265986), Point(-2310559, -788222), Point(913999, -1054209),
                                    Point(3224558, -265986), Point(2310559, 788222), Point(-913999, 1054209)});
    hulls.push_back(Slic3r::Polygon{Point(-20 * MM, 0), Point(0, -650000), Point(20 * MM, 0), Point(5 * MM, 3 * MM), Point(-5 * MM, 3 * MM)});
    hulls.push_back(Slic3r::Polygon{Point(-20 * MM, 0), Point(0, -650000), Point(20 * MM, 0), Point(0, 3 * MM)});
    for (size_t h = 0; h < hulls.size(); ++h) {
        std::printf("hull %zu", h);
        Slic3r::Polygon arrange;
        prepare_PolygonForSequentialSolver(configuration, hulls[h], arrange, true);
        print_polygon("arrange", arrange);
        // Solver polygons of a low object about the origin of the plate (as the solver sees it);
        // objects out of the range or too large are reported as such.
        try {
            std::vector<Slic3r::Polygon> cl, bl;
            std::vector<std::vector<Slic3r::Polygon>> cr, br, ec, eb;
            Slic3r::Polygon shifted = hulls[h];
            const BoundingBox box = get_extents(shifted);
            const Point center((box.min.x() / 2 + box.max.x() / 2) / 100000 * 100000,
                               (box.min.y() / 2 + box.max.y() / 2) / 100000 * 100000);
            for (Point& q : shifted.points) q -= center;
            prepare_ExtruderPolygons(configuration, geometry, low_object(0, shifted), cl, bl, cr, br, ec, eb, true);
            Slic3r::Polygon footprint;
            std::vector<Slic3r::Polygon> zones;
            prepare_ObjectPolygons(configuration, cl, bl, cr, br, ec, eb, footprint, zones);
            print_polygon("solver", footprint);
            for (const Slic3r::Polygon& z : zones) print_polygon("zone", z);
        } catch (const std::exception& e) {
            std::printf(" exception %s", e.what());
        }
        std::printf("\n");
    }
}

static void dump_placements()
{
    const PrinterGeometry geometry = core_one();
    const SolverConfiguration configuration(geometry);
    std::mt19937 generator(766);
    for (int set = 0; set < 24; ++set) {
        std::vector<ObjectToPrint> objects;
        const int count = 3 + int(generator() % 6);
        for (int i = 0; i < count; ++i) {
            Slic3r::Points points;
            const double sx = 5. + 55. * unit(generator), sy = 5. + 55. * unit(generator);
            const int kind = int(generator() % 3);
            if (kind == 0) { // irregular
                const int n = 3 + int(generator() % 12);
                for (int j = 0; j < n; ++j)
                    points.emplace_back(coord_t(sx * (unit(generator) - 0.5) * MM), coord_t(sy * (unit(generator) - 0.5) * MM));
            } else if (kind == 1) { // ellipse
                const int n = 6 + int(generator() % 100);
                for (int j = 0; j < n; ++j)
                    points.emplace_back(coord_t(sx / 2 * std::cos(2 * M_PI * j / n) * MM), coord_t(sy / 2 * std::sin(2 * M_PI * j / n) * MM));
            } else { // symmetric hexagon, elongated
                points = {Point(coord_t(-sx / 2 * MM), 0), Point(coord_t(-sx / 4 * MM), coord_t(-sy / 6 * MM)),
                          Point(coord_t(sx / 4 * MM), coord_t(-sy / 6 * MM)), Point(coord_t(sx / 2 * MM), 0),
                          Point(coord_t(sx / 4 * MM), coord_t(sy / 6 * MM)), Point(coord_t(-sx / 4 * MM), coord_t(sy / 6 * MM))};
            }
            Slic3r::Polygon hull = Slic3r::Biz::Algorithms::Geometry::convex_hull(points);
            const coord_t height = coord_t((5. + 60. * unit(generator)) * MM);
            objects.push_back(low_object(i, hull, height));
        }
        std::vector<ScheduledPlate> plates;
        try {
            plates = schedule_ObjectsForSequentialPrint(configuration, geometry, objects);
        } catch (const std::exception& e) {
            std::printf("set %d exception %s\n", set, e.what());
            continue;
        }
        for (size_t p = 0; p < plates.size(); ++p)
            for (const ScheduledObject& o : plates[p].scheduled_objects)
                std::printf("set %d plate %zu object %d at %lld %lld\n", set, p, o.id, (long long)o.x, (long long)o.y);
        std::fflush(stdout);
    }
}

int main(int argc, char** argv)
{
    if (argc > 1 && std::strcmp(argv[1], "polygons") == 0) dump_polygons();
    else if (argc > 1 && std::strcmp(argv[1], "placements") == 0) dump_placements();
    else { std::fprintf(stderr, "usage: seq766dump polygons|placements\n"); return 2; }
    return 0;
}
