// Whether the polygons that the 3.0 check uses (the envelope) contain the polygons that the 2.9.7
// check used (the decimated polygons), for the same layout (#707).
//
// Reads a 2.9.7 dump and a 3.0 dump of the same layout (seqdump.hpp); the objects are matched by
// their order and the polygons by their height. The 2.9.7 polygons are decimated as 2.9.7 did
// (decimate_PolygonForSequentialSolver() without extra safety, the same algorithm), from the 2.9.7
// input as is and with noise of up to +-<amplitude> units (<seeds> seeds); the 3.0 envelope is
// computed from the 3.0 input. Prints one line per polygon:
//   <index> <height> <contained> <outside> <mean> <min>
//     contained  yes if every decimated polygon lies within the envelope
//     outside    largest distance of a decimated vertex outside the envelope (mm)
//     mean, min  mean and smallest difference of the support of the envelope and of the
//                decimated polygon over 64 directions, over all seeds (mm): how much more cautious
//                the envelope is
// and a last line "layout <contained polygons>/<polygons> <largest outside> <mean of means>".
// Usage: seqcontain <dump297.txt> <dump30.txt> [seeds] [amplitude]
#include <libseqarrange/seq_interface.hpp>
#include "seq_preprocess.hpp"
#include "libseqarrange/seqdump.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>

using namespace Sequential;

static double support(const seqdump::Poly& p, double angle, double cx, double cy)
{
    double s = -std::numeric_limits<double>::infinity();
    for (const auto& pt : p.points)
        s = std::max(s, std::cos(angle) * (pt.x() - cx) + std::sin(angle) * (pt.y() - cy));
    return s;
}

static double outside_distance(const seqdump::Poly& polygon, double x, double y)
{
    // Distance from a point outside a convex counter-clockwise polygon, 0 inside.
    bool inside = true;
    const size_t n = polygon.points.size();
    for (size_t i = 0; i < n; ++i) {
        const auto& a = polygon.points[i];
        const auto& b = polygon.points[(i + 1) % n];
        const double cross = double(b.x() - a.x()) * (y - a.y()) - double(b.y() - a.y()) * (x - a.x());
        if (cross < 0) inside = false;
    }
    if (inside) return 0.;
    double best = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < n; ++i) {
        const auto& a = polygon.points[i];
        const auto& b = polygon.points[(i + 1) % n];
        const double vx = double(b.x() - a.x()), vy = double(b.y() - a.y()), l2 = vx * vx + vy * vy;
        double t = l2 > 0 ? ((x - a.x()) * vx + (y - a.y()) * vy) / l2 : 0.;
        t = std::clamp(t, 0., 1.);
        best = std::min(best, std::hypot(x - a.x() - t * vx, y - a.y() - t * vy));
    }
    return best;
}

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::cerr << "usage: seqcontain <dump297.txt> <dump30.txt> [seeds] [amplitude]\n";
        return 2;
    }
    const int seeds = argc > 3 ? std::atoi(argv[3]) : 20;
    const long long amplitude = argc > 4 ? std::atoll(argv[4]) : 100;
    std::ifstream in297(argv[1]), in30(argv[2]);
    const seqdump::Dump d297 = seqdump::read(in297);
    const seqdump::Dump d30 = seqdump::read(in30);
    const SolverConfiguration solver_configuration(d30.geometry);
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(solver_configuration.decimation_precision);
    const double mm = 1e6;

    // The objects are matched by their place in the schedule (the print order of the plate).
    const auto scheduled = [](const seqdump::Dump& d) {
        std::vector<const ObjectToPrint*> objects;
        for (const auto& s : d.plate.scheduled_objects)
            for (const auto& object : d.objects)
                if (object.id == s.id) objects.push_back(&object);
        return objects;
    };
    const std::vector<const ObjectToPrint*> objects297 = scheduled(d297), objects30 = scheduled(d30);
    if (objects297.size() != objects30.size()) {
        std::cout << "layout scheduled objects differ " << objects297.size() << ' ' << objects30.size() << '\n';
        return 1;
    }
    int polygons = 0, contained_polygons = 0;
    double largest_outside = 0., sum_means = 0.;
    for (size_t o = 0; o < objects30.size(); ++o) {
        for (const auto& [height, polygon30] : objects30[o]->pgns_at_height) {
            if (polygon30.points.empty()) continue;
            const auto it = std::find_if(
                objects297[o]->pgns_at_height.begin(), objects297[o]->pgns_at_height.end(),
                [h = height](const auto& entry) { return entry.first == h; });
            if (it == objects297[o]->pgns_at_height.end() || it->second.points.empty()) continue;
            const seqdump::Poly envelope = calc_PolygonSequentialEnvelope(tolerance, polygon30);
            double outside = 0., mean = 0., min_gap = std::numeric_limits<double>::infinity();
            int samples = 0;
            std::mt19937 generator(unsigned(o * 1000 + height / 1000));
            std::uniform_int_distribution<long long> noise(-amplitude, amplitude);
            for (int seed = 0; seed <= seeds; ++seed) {
                seqdump::Poly input = it->second;
                if (seed > 0)
                    for (auto& pt : input.points) {
                        pt.x() += seqdump::Coord(noise(generator));
                        pt.y() += seqdump::Coord(noise(generator));
                    }
                seqdump::Poly decimated;
                decimate_PolygonForSequentialSolver(tolerance, input, decimated, false);
                for (const auto& pt : decimated.points)
                    outside = std::max(outside, outside_distance(envelope, double(pt.x()), double(pt.y())));
                for (int k = 0; k < 64; ++k) {
                    const double angle = 2. * M_PI * (k + 0.5) / 64;
                    const double gap = support(envelope, angle, 0, 0) - support(decimated, angle, 0, 0);
                    mean += gap;
                    min_gap = std::min(min_gap, gap);
                    ++samples;
                }
            }
            mean /= samples;
            ++polygons;
            contained_polygons += outside == 0.;
            largest_outside = std::max(largest_outside, outside);
            sum_means += mean;
            std::cout << o << ' ' << height << ' ' << (outside == 0. ? "yes" : "NO") << ' '
                      << outside / mm << ' ' << mean / mm << ' ' << min_gap / mm << '\n';
        }
    }
    std::cout << "layout " << contained_polygons << '/' << polygons << ' ' << largest_outside / mm
              << ' ' << (polygons ? sum_means / polygons / mm : 0.) << '\n';
    return 0;
}
