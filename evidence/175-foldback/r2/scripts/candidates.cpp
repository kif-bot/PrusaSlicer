// Candidate ways to clip an open path with ClipperLib_Z (#175 harness). Not part of the PR.
#include "clipper/clipper_z.hpp"
#include <string>
#include <algorithm>

using namespace ClipperLib_Z;
using P = IntPoint;

Paths clip_plain(const Path &subject, const Paths &clip, ClipType type);

static Paths run(const Path &subject, const Paths &clip, ClipType type)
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

// Exact linear map that leaves no edge horizontal: (x, y) -> (x, M y + x) with M larger than every |dx|.
static Paths run_sheared(const Path &subject, const Paths &clip, ClipType type)
{
    cInt minx = subject.front().x(), maxx = minx;
    auto upd = [&](const P &p) { minx = std::min(minx, p.x()); maxx = std::max(maxx, p.x()); };
    for (auto &p : subject) upd(p);
    for (auto &c : clip) for (auto &p : c) upd(p);
    const cInt M = maxx - minx + 1;
    auto fwd = [&](const P &p) { return P(p.x(), M * p.y() + p.x(), p.z()); };
    Path s; for (auto &p : subject) s.push_back(fwd(p));
    Paths cl; for (auto &c : clip) { Path q; for (auto &p : c) q.push_back(fwd(p)); cl.push_back(q); }
    Paths out = run(s, cl, type);
    for (auto &p : out) for (auto &q : p) {
        // y = (y' - x) / M, rounded to nearest
        cInt num = q.y() - q.x();
        cInt y = num >= 0 ? (num + M / 2) / M : -((-num + M / 2) / M);
        q = P(q.x(), y, q.z());
    }
    return out;
}

// Exact 90 degree rotation (x, y) -> (-y, x), and back.
static Paths run_rot90(const Path &subject, const Paths &clip, ClipType type)
{
    auto fwd = [](const P &p) { return P(-p.y(), p.x(), p.z()); };
    Path s; for (auto &p : subject) s.push_back(fwd(p));
    Paths cl; for (auto &c : clip) { Path q; for (auto &p : c) q.push_back(fwd(p)); cl.push_back(q); }
    Paths out = run(s, cl, type);
    for (auto &p : out) for (auto &q : p) q = P(q.y(), -q.x(), q.z());
    return out;
}

static Paths run_reversed(const Path &subject, const Paths &clip, ClipType type)
{
    Path s(subject.rbegin(), subject.rend());
    Paths out = run(s, clip, type);
    for (auto &p : out) std::reverse(p.begin(), p.end());
    return out;
}

// Shear (x, y) -> (x, y + k x), exact and area preserving; k is the first of 0, 1, -1 that leaves neither end edge
// of the subject horizontal.
static Paths run_end_shear(const Path &subject, const Paths &clip, ClipType type)
{
    auto end_edge = [&](bool front) {
        // The first edge of non-zero length from that end.
        if (front) { for (size_t i = 1; i < subject.size(); ++i) if (subject[i] != subject[0]) return std::make_pair(subject[0], subject[i]); }
        else { for (size_t i = subject.size() - 1; i-- > 0;) if (subject[i] != subject.back()) return std::make_pair(subject.back(), subject[i]); }
        return std::make_pair(subject[0], subject[0]);
    };
    auto [a0, a1] = end_edge(true);
    auto [b0, b1] = end_edge(false);
    long long k = 0;
    for (long long kk : {0LL, 1LL, -1LL}) { k = kk;
        auto horizontal = [k](const P &p, const P &q) { return (q.y() - p.y()) + k * (q.x() - p.x()) == 0 && p != q; };
        if (! horizontal(a0, a1) && ! horizontal(b0, b1)) break;
    }
    if (k == 0) return run(subject, clip, type);
    long long minx = subject[0].x(), maxx = minx, miny = subject[0].y(), maxy = miny;
    for (auto &p : subject) { minx = std::min<long long>(minx, p.x()); maxx = std::max<long long>(maxx, p.x()); miny = std::min<long long>(miny, p.y()); maxy = std::max<long long>(maxy, p.y()); }
    long long cx = (minx + maxx) / 2, cy = (miny + maxy) / 2;
    auto fwd = [k, cx, cy](const P &p) { long long x = p.x() - cx; return P(x, p.y() - cy + k * x, p.z()); };
    Path s; for (auto &p : subject) s.push_back(fwd(p));
    Paths cl; for (auto &c : clip) { Path q; for (auto &p : c) q.push_back(fwd(p)); cl.push_back(q); }
    Paths out = run(s, cl, type);
    for (auto &p : out) for (auto &q : p) { long long x = q.x(); q = P(x + cx, q.y() - k * x + cy, q.z()); }
    return out;
}

Paths clip_candidate(const Path &subject, const Paths &clip, ClipType type, const std::string &mode)
{
    if (mode == "shear") return run_sheared(subject, clip, type);
    if (mode == "endshear") return run_end_shear(subject, clip, type);
    if (mode == "rot90") return run_rot90(subject, clip, type);
    if (mode == "reversed") return run_reversed(subject, clip, type);
    if (mode == "rot90-if-horizontal-end") {
        bool hf = subject[0].y() == subject[1].y(), hl = subject[subject.size() - 2].y() == subject.back().y();
        return (hf || hl) ? run_rot90(subject, clip, type) : run(subject, clip, type);
    }
    return run(subject, clip, type);
}
