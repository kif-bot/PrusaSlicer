// How far the decimated polygons of the check (decimate_PolygonForSequentialSolver(), no extra
// safety) reach beyond the exact convex hull of the input, under tiny vertex noise (#707).
//
// For every object polygon of a seqdump.hpp dump, the polygon is decimated as is and with
// pseudo-random noise of up to +-<amplitude> scaled units on every vertex (<seeds> seeds). Prints
// one line per polygon:
//   <dump> <id> <height> <n> <R> <r> <off> <kdop> <scale> <stable>
//     n      vertices of the hull
//     R      largest distance of a hull vertex from the center of the bounding box (mm)
//     r      smallest distance of a hull edge line from that center (mm)
//     off    largest distance of a decimated vertex outside the hull (mm), over all seeds
//     kdop   largest excess of a decimated vertex over the hull support in 64 fixed directions (mm)
//     scale  smallest scale of the hull about the center that contains all decimated polygons
//     stable whether all seeds gave the same decimated polygon (up to the noise)
// Usage: seqexcess <dump.txt> [seeds] [amplitude]
#include <libseqarrange/seq_interface.hpp>
#include "seq_preprocess.hpp"
#include "libseqarrange/seqdump.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>

using namespace Sequential;

struct P { double x, y; };

static std::vector<P> hull(std::vector<P> pts)
{
    std::sort(pts.begin(), pts.end(), [](const P& a, const P& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    if (pts.size() < 3) return pts;
    std::vector<P> h(2 * pts.size());
    size_t k = 0;
    auto cross = [](const P& o, const P& a, const P& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    for (size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(h[k - 2], h[k - 1], pts[i]) <= 0) --k;
        h[k++] = pts[i];
    }
    for (size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(h[k - 2], h[k - 1], pts[i - 1]) <= 0) --k;
        h[k++] = pts[i - 1];
    }
    h.resize(k - 1);
    return h; // counter-clockwise
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: seqexcess <dump.txt> [seeds] [amplitude]\n";
        return 2;
    }
    const int seeds = argc > 2 ? std::atoi(argv[2]) : 50;
    const long long amplitude = argc > 3 ? std::atoll(argv[3]) : 100;
    std::ifstream in(argv[1]);
    seqdump::Dump d = seqdump::read(in);
    SolverConfiguration solver_configuration(d.geometry);
    const double mm = 1e6;

    for (const ObjectToPrint& object : d.objects) {
        for (const auto& [height, polygon] : object.pgns_at_height) {
            if (polygon.points.size() < 3) continue;
            std::vector<P> pts;
            for (const auto& pt : polygon.points) pts.push_back({double(pt.x()), double(pt.y())});
            const std::vector<P> H = hull(pts);
            double minx = 1e300, miny = 1e300, maxx = -1e300, maxy = -1e300;
            for (const P& p : pts) {
                minx = std::min(minx, p.x); maxx = std::max(maxx, p.x);
                miny = std::min(miny, p.y); maxy = std::max(maxy, p.y);
            }
            const P c{std::floor((minx + maxx) / 2), std::floor((miny + maxy) / 2)};
            double R = 0, r = 1e300;
            std::vector<P> normals; std::vector<double> dist; // edge normals, distances from c
            for (size_t i = 0; i < H.size(); ++i) {
                const P& a = H[i]; const P& b = H[(i + 1) % H.size()];
                R = std::max(R, std::hypot(a.x - c.x, a.y - c.y));
                double nx = b.y - a.y, ny = -(b.x - a.x), l = std::hypot(nx, ny);
                if (l == 0) continue;
                nx /= l; ny /= l;
                normals.push_back({nx, ny});
                dist.push_back(nx * (a.x - c.x) + ny * (a.y - c.y));
            }
            for (double h : dist) r = std::min(r, h);
            std::vector<P> dirs;
            for (int k = 0; k < 64; ++k) dirs.push_back({std::cos(2 * M_PI * k / 64), std::sin(2 * M_PI * k / 64)});
            std::vector<double> hsup(64, -1e300);
            for (int k = 0; k < 64; ++k)
                for (const P& p : H) hsup[k] = std::max(hsup[k], dirs[k].x * p.x + dirs[k].y * p.y);

            double off = 0, kdop = 0, scale = 0;
            bool stable = true;
            size_t first_n = 0;
            std::vector<P> first;
            for (int seed = 0; seed <= seeds; ++seed) {
                auto jittered = polygon;
                if (seed > 0) {
                    unsigned state = unsigned(seed) * 2654435761u + 1u;
                    auto next = [&state, amplitude]() {
                        state = state * 1664525u + 1013904223u;
                        return seqdump::Coord(static_cast<long long>(state >> 8) % (2 * amplitude + 1) - amplitude);
                    };
                    for (auto& pt : jittered.points) { const auto dx = next(); const auto dy = next(); pt.x() += dx; pt.y() += dy; }
                }
                seqdump::Poly G;
                decimate_PolygonForSequentialSolver(solver_configuration, jittered, G, false);
                std::vector<P> g;
                for (const auto& pt : G.points) g.push_back({double(pt.x()), double(pt.y())});
                if (seed == 0) { first = g; first_n = g.size(); }
                else if (g.size() != first_n) stable = false;
                else {
                    double dev = 0;
                    for (size_t i = 0; i < g.size(); ++i) dev = std::max(dev, std::hypot(g[i].x - first[i].x, g[i].y - first[i].y));
                    if (dev > 4 * amplitude + 1000) stable = false;
                }
                for (const P& p : g) {
                    // Outside distance from the hull (exact for a convex polygon: max over edge lines
                    // is a lower bound; the distance to the nearest edge segment is exact).
                    bool inside = true;
                    double gauge = 0;
                    for (size_t i = 0; i < normals.size(); ++i) {
                        const double s = normals[i].x * (p.x - c.x) + normals[i].y * (p.y - c.y);
                        if (s > dist[i]) inside = false;
                        if (dist[i] > 0) gauge = std::max(gauge, s / dist[i]);
                    }
                    scale = std::max(scale, gauge);
                    if (!inside) {
                        double best = 1e300;
                        for (size_t i = 0; i < H.size(); ++i) {
                            const P& a = H[i]; const P& b = H[(i + 1) % H.size()];
                            const double vx = b.x - a.x, vy = b.y - a.y, l2 = vx * vx + vy * vy;
                            double t = l2 > 0 ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / l2 : 0;
                            t = std::clamp(t, 0.0, 1.0);
                            best = std::min(best, std::hypot(p.x - a.x - t * vx, p.y - a.y - t * vy));
                        }
                        off = std::max(off, best);
                    }
                    for (int k = 0; k < 64; ++k)
                        kdop = std::max(kdop, dirs[k].x * p.x + dirs[k].y * p.y - hsup[k]);
                }
            }
            std::cout << argv[1] << ' ' << object.id << ' ' << height << ' ' << H.size() << ' '
                      << R / mm << ' ' << r / mm << ' ' << off / mm << ' ' << kdop / mm << ' '
                      << scale << ' ' << (stable ? "stable" : "noisy") << '\n';
        }
    }
    return 0;
}
