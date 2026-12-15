// Local fuzz harness for the order of open paths clipped by ClipperLib_Z (#175). Not part of the PR.
#include "clipper/clipper_z.hpp"
#include <cstdio>
#include <cmath>
#include <random>
#include <vector>
#include <algorithm>
#include <string>
#include <functional>
#include <cstdlib>

using namespace ClipperLib_Z;
using P = IntPoint;

static double seglen(const P &a, const P &b) { return std::hypot(double(b.x() - a.x()), double(b.y() - a.y())); }

// Position of q along the polyline s (arc length of its projection), and distance.
static std::pair<double, double> project(const Path &s, const P &q)
{
    double best = 1e300, pos = 0, acc = 0;
    for (size_t i = 1; i < s.size(); ++i) {
        double ax = s[i - 1].x(), ay = s[i - 1].y(), bx = s[i].x(), by = s[i].y();
        double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy, t = 0;
        if (l2 > 0) t = std::clamp(((q.x() - ax) * dx + (q.y() - ay) * dy) / l2, 0., 1.);
        double px = ax + t * dx, py = ay + t * dy, d = std::hypot(q.x() - px, q.y() - py);
        if (d < best - 1e-9) { best = d; pos = acc + t * std::sqrt(l2); }
        acc += std::sqrt(l2);
    }
    return {pos, best};
}
static double length(const Path &p) { double l = 0; for (size_t i = 1; i < p.size(); ++i) l += seglen(p[i - 1], p[i]); return l; }

static bool segs_cross(const P &a, const P &b, const P &c, const P &d)
{
    auto orient = [](const P &p, const P &q, const P &r) { double v = double(q.x() - p.x()) * (r.y() - p.y()) - double(q.y() - p.y()) * (r.x() - p.x()); return (v > 0) - (v < 0); };
    int o1 = orient(a, b, c), o2 = orient(a, b, d), o3 = orient(c, d, a), o4 = orient(c, d, b);
    if (o1 != o2 && o3 != o4) return true;
    auto on = [](const P &p, const P &q, const P &r) { return std::min(p.x(), q.x()) <= r.x() && r.x() <= std::max(p.x(), q.x()) && std::min(p.y(), q.y()) <= r.y() && r.y() <= std::max(p.y(), q.y()); };
    if (o1 == 0 && on(a, b, c)) return true;
    if (o2 == 0 && on(a, b, d)) return true;
    if (o3 == 0 && on(c, d, a)) return true;
    if (o4 == 0 && on(c, d, b)) return true;
    return false;
}
static bool simple(const Path &s)
{
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i] == s[i - 1]) return false;
        for (size_t j = i + 2; j < s.size(); ++j)
            if (segs_cross(s[i - 1], s[i], s[j - 1], s[j])) return false;
        if (i >= 2) { // no exact fold back onto the previous segment
            double cx = double(s[i - 1].x() - s[i - 2].x()) * (s[i].y() - s[i - 1].y()) - double(s[i - 1].y() - s[i - 2].y()) * (s[i].x() - s[i - 1].x());
            double dot = double(s[i - 1].x() - s[i - 2].x()) * (s[i].x() - s[i - 1].x()) + double(s[i - 1].y() - s[i - 2].y()) * (s[i].y() - s[i - 1].y());
            if (cx == 0 && dot < 0) return false;
        }
    }
    return true;
}

using ClipFn = std::function<Paths(const Path &, const Paths &, ClipType)>;

Paths clip_plain(const Path &subject, const Paths &clip, ClipType type)
{
    Clipper c;
    c.ZFillFunction([](const P &, const P &, const P &, const P &, P &pt) { pt.z() = 1; });
    c.AddPath(subject, ptSubject, false);
    c.AddPaths(clip, ptClip, true);
    PolyTree t;
    c.Execute(type, t, pftNonZero, pftNonZero);
    Paths out;
    PolyTreeToPaths(std::move(t), out);
    return out;
}

// Checks one clip result. Returns an empty string if every piece runs along the subject in order, without a shortcut
// or a retrace, and the pieces of intersection and difference together cover the subject once.
static std::string check(const Path &s, const Paths &inter, const Paths &diff)
{
    const double L = length(s), tol = 3.;
    std::vector<std::pair<double, double>> spans;
    for (const Paths *ps : {&inter, &diff})
        for (const Path &p : *ps) {
            if (p.size() < 2) return "piece<2";
            std::vector<double> pos;
            for (const P &q : p) {
                auto [x, d] = project(s, q);
                if (d > tol) return "off";
                pos.push_back(x);
            }
            double dir = pos.back() - pos.front();
            if (std::abs(dir) <= tol) { if (length(p) > 10 * tol) return "ends-coincide"; continue; }
            for (size_t i = 1; i < pos.size(); ++i)
                if ((pos[i] - pos[i - 1]) * (dir > 0 ? 1 : -1) < -tol) return "order";
            if (std::abs(length(p) - std::abs(dir)) > tol) return "length";
            spans.push_back({std::min(pos.front(), pos.back()), std::max(pos.front(), pos.back())});
        }
    std::sort(spans.begin(), spans.end());
    double covered = 0, last = 0;
    for (auto [a, b] : spans) {
        if (a < last - tol) return "overlap";
        covered += b - a;
        last = b;
    }
    if (std::abs(covered - L) > tol * (spans.size() + 1)) return "coverage";
    return "";
}

int main(int argc, char **argv)
{
    const int    N    = argc > 1 ? atoi(argv[1]) : 20000;
    const std::string mode = argc > 2 ? argv[2] : "plain";
    std::mt19937 rng(argc > 3 ? atoi(argv[3]) : 1);
    auto         R = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); };
    extern Paths clip_candidate(const Path &, const Paths &, ClipType, const std::string &);
    int bad = 0, total = 0, printed = 0; int cmp[4] = {0, 0, 0, 0};
    std::vector<std::pair<std::string, int>> reasons;
    int hz_first = 0, hz_last = 0, hz_mid = 0, hz_none = 0;
    for (int it = 0; it < N; ++it) {
        Path s;
        const int n = R(2, getenv("NMAX") ? atoi(getenv("NMAX")) : 8);
        const int scale = getenv("SCALE") ? atoi(getenv("SCALE")) : 1000;
        P cur(R(-10, 10) * scale, R(-10, 10) * scale, 1);
        s.push_back(cur);
        for (int i = 1; i < n; ++i) {
            int kind = R(0, 3);
            int dx = R(-8, 8) * scale + (getenv("JIT") ? R(-scale/3, scale/3) : 0), dy = R(-8, 8) * scale + (getenv("JIT") ? R(-scale/3, scale/3) : 0);
            if (kind == 0) dy = 0; // horizontal edge
            if (kind == 1) dx = 0; // vertical edge
            cur = P(cur.x() + dx, cur.y() + dy, 1);
            s.push_back(cur);
        }
        if (! simple(s)) continue;
        if (getenv("CLOSED")) { if (s.size() < 3) continue; Path t = s; t.push_back(s.front()); bool ok = true; for (size_t j = 2; j + 1 < s.size(); ++j) ok &= ! segs_cross(s.back(), s.front(), s[j - 1], s[j]); if (! ok) continue; s = t; }
        Paths clip;
        int nc = R(1, 2);
        for (int k = 0; k < nc; ++k) {
            if (R(0, 1)) {
                int x0 = R(-20, 15) * scale + R(0, scale - 1), y0 = R(-20, 15) * scale + R(0, scale - 1), w = R(1, 15) * scale + R(0, scale - 1), h = R(1, 15) * scale + R(0, scale - 1);
                clip.push_back({P(x0, y0, 0), P(x0 + w, y0, 0), P(x0 + w, y0 + h, 0), P(x0, y0 + h, 0)});
            } else {
                Path tri;
                for (int j = 0; j < 3; ++j) tri.push_back(P(R(-20, 20) * scale + R(0, scale - 1), R(-20, 20) * scale + R(0, scale - 1), 0));
                clip.push_back(tri);
            }
        }
        ++total;
        Paths inter = clip_candidate(s, clip, ctIntersection, mode);
        Paths diff  = clip_candidate(s, clip, ctDifference, mode);
        std::string why = getenv("CLOSED") ? std::string() : check(s, inter, diff);
        if (mode != "plain") {
            // Compare with plain Clipper: same pieces up to reversal, points within 2 units.
            auto same = [](const Paths &a, const Paths &b) {
                if (a.size() != b.size()) return 0;
                int maxd = 0;
                std::vector<bool> used(b.size());
                for (const Path &p : a) {
                    bool found = false;
                    for (size_t j = 0; j < b.size() && ! found; ++j) {
                        if (used[j] || b[j].size() != p.size()) continue;
                        for (int rev = 0; rev < 2 && ! found; ++rev) {
                            int md = 0; bool ok = true;
                            for (size_t i = 0; i < p.size() && ok; ++i) {
                                const P &q = rev ? b[j][p.size() - 1 - i] : b[j][i];
                                int d = std::max(std::abs(int(p[i].x() - q.x())), std::abs(int(p[i].y() - q.y())));
                                md = std::max(md, d); ok = d <= 2;
                            }
                            if (ok) { found = true; used[j] = true; maxd = std::max(maxd, md); }
                        }
                    }
                    if (! found) return 0;
                }
                return 1 + maxd; // 1 = identical, 2..3 = within 1..2 units
            };
            Paths pi = clip_candidate(s, clip, ctIntersection, "plain"), pd = clip_candidate(s, clip, ctDifference, "plain");
            int a = same(pi, inter), b = same(pd, diff);
            int c = (a == 0 || b == 0) ? 0 : std::max(a, b);
            ++cmp[c > 3 ? 3 : c];
            if (getenv("CLOSED") && c == 0 && ++printed <= (argc > 4 ? atoi(argv[4]) : 0)) {
                printf("DIFF closed subject:"); for (auto &q : s) printf(" (%lld,%lld)", (long long)q.x(), (long long)q.y());
                for (auto *ps : {&pi, &inter, &pd, &diff}) { printf("\n  :"); for (auto &p : *ps) { printf(" {"); for (auto &q : p) printf(" (%lld,%lld)", (long long)q.x(), (long long)q.y()); printf(" }"); } }
                printf("\n");
            }
        }
        if (! why.empty()) {
            ++bad;
            auto f = std::find_if(reasons.begin(), reasons.end(), [&](auto &r) { return r.first == why; });
            if (f == reasons.end()) reasons.push_back({why, 1}); else ++f->second;
            bool hf = s[0].y() == s[1].y(), hl = s[s.size() - 2].y() == s.back().y(), hm = false;
            for (size_t i = 2; i + 1 < s.size(); ++i) hm |= s[i - 1].y() == s[i].y();
            hz_first += hf && !hl; hz_last += hl && !hf; hz_mid += hf && hl; hz_none += ! hf && ! hl;
            if (argc > 4 && (argc > 5 ? (why == argv[5] || std::string(argv[5]) == "neither" && !hf && !hl || std::string(argv[5]) == "lastonly" && hl && !hf) : true) && ++printed <= atoi(argv[4])) {
                printf("BAD %s subject:", why.c_str());
                for (auto &q : s) printf(" (%lld,%lld)", (long long)q.x(), (long long)q.y());
                printf("\n  clip:");
                for (auto &c : clip) { printf(" ["); for (auto &q : c) printf(" (%lld,%lld)", (long long)q.x(), (long long)q.y()); printf(" ]"); }
                for (auto *ps : {&inter, &diff}) { printf("\n  %s:", ps == &inter ? "inter" : "diff"); for (auto &p : *ps) { printf(" {"); for (auto &q : p) printf(" (%lld,%lld)", (long long)q.x(), (long long)q.y()); printf(" }"); } }
                printf("\n");
            }
        }
    }
    printf("mode %s: %d bad of %d", mode.c_str(), bad, total);
    if (mode != "plain") printf(" | vs plain: different %d, identical %d, within 1 unit %d, within 2 units %d |", cmp[0], cmp[1], cmp[2], cmp[3]);
    for (auto &r : reasons) printf("  %s=%d", r.first.c_str(), r.second);
    printf("\n  bad: first only %d, last only %d, both %d, neither end %d\n", hz_first, hz_last, hz_mid, hz_none);
}
