#include "clipper/clipper_z.hpp"
#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>
#include <utility>
#include <cstdint>
#include <string>
#include <cassert>
typedef int64_t coord_t;
std::vector<int64_t> g_ks;
// clipfn.inc: clip_extrusion() copied verbatim from PerimeterGenerator.cpp (up to the z == 0 repair loop), with
// the list {0, 1, -1} replaced by g_ks.
#include "clipfn.inc"
using namespace ClipperLib_Z;
static IntPoint zp(double x, double y, double w = 0) { return IntPoint(cInt(llround(x * 1e6)), cInt(llround(y * 1e6)), cInt(llround(w * 1e6))); }
static Path rect(double x0, double y0, double x1, double y1) { return {zp(x0, y0), zp(x1, y0), zp(x1, y1), zp(x0, y1)}; }
static bool same(const Paths &ps, const Paths &ex) {
    if (ps.size() != ex.size()) return false;
    std::vector<bool> used(ex.size());
    for (auto &p : ps) { bool f = false;
        for (size_t i = 0; i < ex.size() && !f; ++i) { if (used[i] || ex[i].size() != p.size()) continue;
            for (bool r : {false, true}) { bool ok = true;
                for (size_t j = 0; j < p.size() && ok; ++j) { auto &e = ex[i][r ? p.size() - 1 - j : j]; ok = std::llabs(p[j].x() - e.x()) <= 1 && std::llabs(p[j].y() - e.y()) <= 1; }
                if (ok) { f = used[i] = true; break; } } }
        if (!f) return false; }
    return true; }
static std::string str(const Paths &ps) { std::string s; char b[64]; for (auto &p : ps) { s += "{"; for (auto &q : p) { snprintf(b, 64, " (%.3f,%.3f)", q.x() / 1e6, q.y() / 1e6); s += b; } s += " } "; } return s; }
static Path rev(Path p, bool r) { if (r) std::reverse(p.begin(), p.end()); return p; }
int main() {
    const Path tip{zp(-10, 0, 0.4), zp(0, 0, 0.5), zp(2, -5, 0.5), zp(0, 20, 0.5)};
    const Path chamfer{zp(0, 0, 0.45), zp(4, 0, 0.45), zp(4, -2, 0.45), zp(3, -1, 0.45), zp(0, -1, 0.45), zp(-2, 1, 0.45)};
    const Path retrace{zp(0, 0, 0.5), zp(10, 0, 0.5), zp(5, 0, 0.5), zp(5, 5, 0.5)};
    for (auto ks : std::vector<std::vector<int64_t>>{{0, 1, -1}, {0, 1}, {0}}) {
        g_ks = ks; printf("=== ks size %zu\n", ks.size());
        for (bool r : {false, true}) {
            auto t = [&](const char *name, const Path &s, const Paths &clip, const Paths &ein, const Paths &eout) {
                Paths in = clip_extrusion(s, clip, ctIntersection), out = clip_extrusion(s, clip, ctDifference);
                bool ok = same(in, ein) && same(out, eout);
                printf("%s rev=%d %s%s\n", name, r, ok ? "ok" : "RED  ", ok ? "" : (str(in) + "| " + str(out)).c_str());
                return std::make_pair(in, out);
            };
            t("tip whole", rev(tip, r), {rect(-100, -100, 100, 100)}, {tip}, {});
            t("chamfer whole", rev(chamfer, r), {rect(-100, -100, 100, 100)}, {chamfer}, {});
            for (double cut : {-9., -7., -5., -2.}) {
                char n[64]; snprintf(n, 64, "tip cut %g", cut);
                auto [in, out] = t(n, rev(tip, r), {rect(cut, -100, 100, 100)}, {{zp(cut, 0), zp(0, 0), zp(2, -5), zp(0, 20)}}, {{zp(cut, 0), zp(-10, 0)}});
                double w = 0.4 + 0.1 * (cut + 10) / 10, emax = 0;
                for (auto *ps : {&in, &out}) for (auto &p : *ps) for (auto &q : p) if (q.x() == llround(cut * 1e6)) emax = std::max(emax, std::fabs(q.z() / 1e6 - w));
                printf("    width error max %.6f\n", emax);
            }
            for (double cut : {0.5, 1.5, 2.5}) {
                char n[64]; snprintf(n, 64, "chamfer cut %g", cut);
                t(n, rev(chamfer, r), {rect(cut, -100, 100, 100)}, {{zp(cut, 0), zp(4, 0), zp(4, -2), zp(3, -1), zp(cut, -1)}}, {{zp(0, 0), zp(cut, 0)}, {zp(cut, -1), zp(0, -1), zp(-2, 1)}});
            }
            t("retrace", rev(retrace, r), {rect(3, -100, 100, 100)}, {{zp(3, 0), zp(10, 0), zp(5, 0), zp(5, 5)}}, {{zp(0, 0), zp(3, 0)}});
        }
    }
}
