// ---- #176 stress harness, appended to tests/libslic3r/test_arachne.cpp for the stress runs (not part of the PR) ----
#include <iostream>
#include <iomanip>
#include <random>
namespace {
Polygon rect(double x0, double y0, double x1, double y1)
{
    return Polygon{Point(scaled<coord_t>(x0), scaled<coord_t>(y0)), Point(scaled<coord_t>(x1), scaled<coord_t>(y0)),
                   Point(scaled<coord_t>(x1), scaled<coord_t>(y1)), Point(scaled<coord_t>(x0), scaled<coord_t>(y1))};
}
Polygon rotated(Polygon p, double deg)
{
    const double a = deg * M_PI / 180., c = std::cos(a), s = std::sin(a);
    for (Point &q : p.points) q = Point(coord_t(std::round(c * q.x() - s * q.y())), coord_t(std::round(s * q.x() + c * q.y())));
    return p;
}
Polygons rotated(Polygons ps, double deg) { for (Polygon &p : ps) p = rotated(p, deg); return ps; }
Polygon ngon(double r, int n, double phase = 0.)
{
    Polygon p;
    for (int i = 0; i < n; ++i) { const double a = phase + 2. * M_PI * i / n; p.points.emplace_back(scaled<coord_t>(r * std::cos(a)), scaled<coord_t>(r * std::sin(a))); }
    return p;
}
Polygons ngon_frame(double r_in, double t, int n)
{
    // Inner polygon with inradius r_in, outer with inradius r_in + t.
    const double k = 1. / std::cos(M_PI / n);
    Polygon hole = ngon(r_in * k, n, M_PI / n); std::reverse(hole.points.begin(), hole.points.end());
    return {ngon((r_in + t) * k, n, M_PI / n), hole};
}
Polygons blob(int seed, bool with_hole)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> U(0., 1.);
    const int n = 96;
    double amp[4], ph[4];
    for (int k = 0; k < 4; ++k) { amp[k] = (0.05 + 0.25 * U(rng)) / (k + 1); ph[k] = 2. * M_PI * U(rng); }
    const double r0 = 3. + 6. * U(rng);
    Polygon p;
    double rmin = 1e9;
    for (int i = 0; i < n; ++i) {
        const double a = 2. * M_PI * i / n;
        double r = 1.;
        for (int k = 0; k < 4; ++k) r += amp[k] * std::sin((k + 2) * a + ph[k]);
        r *= r0; rmin = std::min(rmin, r);
        p.points.emplace_back(scaled<coord_t>(r * std::cos(a)), scaled<coord_t>(r * std::sin(a)));
    }
    Polygons out{p};
    if (with_hole) {
        const double hr = rmin * (0.2 + 0.4 * U(rng));
        const double off = (rmin - hr) * 0.6 * U(rng);
        Polygon h = ngon(hr, 64);
        for (Point &q : h.points) q += Point(scaled<coord_t>(off), 0);
        out = diff(out, Polygons{h});
    }
    return out;
}
double retrace_length(const std::vector<VariableWidthLines> &toolpaths)
{
    double len = 0.;
    for (const VariableWidthLines &lines : toolpaths)
        for (const ExtrusionLine &line : lines) {
            const size_t size = line.junctions.size();
            if (size < 3) continue;
            for (size_t i = 0; i < size; ++i) {
                if (!line.is_closed && (i == 0 || i + 1 == size)) continue;
                const Point &prev = line.junctions[(i + size - 1) % size].p;
                const Point &next = line.junctions[(i + 1) % size].p;
                if ((prev - next).cast<double>().norm() < scaled<double>(0.001))
                    len += unscaled((line.junctions[i].p - prev).cast<double>().norm());
            }
        }
    return len;
}
void dump_retraced(const std::string &name, const std::vector<VariableWidthLines> &toolpaths)
{
    for (const VariableWidthLines &lines : toolpaths)
        for (const ExtrusionLine &line : lines) {
            std::vector<VariableWidthLines> one{{line}};
            if (count_retraced_junctions(one) == 0) continue;
            std::cout << "RETRACE\t" << name << "\todd=" << line.is_odd << " closed=" << line.is_closed << " inset=" << line.inset_idx << "\t";
            for (const ExtrusionJunction &j : line.junctions) std::cout << "(" << unscaled(j.p.x()) << "," << unscaled(j.p.y()) << ";" << unscaled(j.w) << ") ";
            std::cout << "\n";
        }
}
void stress_one(const std::string &name, const Polygons &outline, float nozzle, int perimeters)
{
    const FrameWalls walls = walls_of(outline, nozzle, perimeters);
    const float layer = 0.5f * nozzle;
    size_t lines = 0, junctions = 0, nonpos = 0;
    double wmin = 1e9, wmax = 0., flow = 0.;
    for (const VariableWidthLines &ls : walls.toolpaths)
        for (const ExtrusionLine &line : ls) {
            ++lines; junctions += line.junctions.size();
            for (size_t i = 0; i < line.junctions.size(); ++i) {
                const ExtrusionJunction &j = line.junctions[i];
                wmin = std::min(wmin, unscaled(j.w)); wmax = std::max(wmax, unscaled(j.w)); nonpos += j.w <= 0;
                if (i + 1 < line.junctions.size()) {
                    const ExtrusionJunction &k = line.junctions[i + 1];
                    flow += unscaled((k.p - j.p).cast<double>().norm()) * 0.5 * (unscaled(j.w) + unscaled(k.w));
                }
            }
        }
    double largest = 0., total = 0.;
    for (const Pocket &p : walls.pockets) { largest = std::max(largest, p.area); total += p.area; }
    double own = 0.;
    for (const VariableWidthLines &ls : walls.toolpaths)
        for (const ExtrusionLine &line : ls)
            for (const ExPolygon &e : union_ex(arachne_coverage({{line}}, layer))) own += unscaled(unscaled(Biz::Algorithms::ExPolygon::area(e)));
    double uni = 0.;
    for (const ExPolygon &e : union_ex(arachne_coverage(walls.toolpaths, layer))) uni += unscaled(unscaled(Biz::Algorithms::ExPolygon::area(e)));
    double area = 0.;
    for (const ExPolygon &e : union_ex(outline)) area += unscaled(unscaled(Biz::Algorithms::ExPolygon::area(e)));
    const double rl = retrace_length(walls.toolpaths);
    std::cout << "STRESS\t" << name << "\t" << nozzle << "\t" << perimeters << "\t" << lines << "\t" << junctions << "\t" << wmin << "\t" << wmax
              << "\t" << nonpos << "\t" << count_dots(walls.toolpaths) << "\t" << count_retraced_junctions(walls.toolpaths) << "\t" << rl
              << "\t" << count_degenerate_lines(walls.toolpaths) << "\t" << walls.pockets.size() << "\t" << largest << "\t" << total
              << "\t" << flow << "\t" << area << "\t" << (own - uni) << "\n";
    if (rl > 0.) dump_retraced(name + "/" + std::to_string(nozzle) + "/" + std::to_string(perimeters), walls.toolpaths);
}
} // namespace

TEST_CASE("Stress 176", "[Stress176]")
{
    const std::vector<double> ts{0.8, 1.0, 1.3, 1.7, 2.0, 2.4, 3.1, 3.8, 4.5, 5.5, 7.0, 9.0};
    std::cout << std::setprecision(6);
    for (const float nozzle : {0.4f, 0.8f})
        for (const int per : {2, 3, 5, 8}) {
            for (const double t : ts) {
                char tb[32]; snprintf(tb, sizeof tb, "%.2f", t);
                const std::string ts_ = tb;
                stress_one("frame_t" + ts_, square_frame(20., t), nozzle, per);
                stress_one("frame23_t" + ts_, rotated(square_frame(20., t), 23.), nozzle, per);
                stress_one("L_t" + ts_, union_(Polygons{rect(0, 0, 15, t), rect(0, 0, t, 15)}), nozzle, per);
                stress_one("T_t" + ts_, union_(Polygons{rect(-8, 0, 8, t), rect(-t / 2, -12, t / 2, t)}), nozzle, per);
                stress_one("plus_t" + ts_, cross(16., t), nozzle, per);
                stress_one("plusS_t" + ts_, cross(10., t), nozzle, per);
                stress_one("Y_t" + ts_, union_(Polygons{rotated(rect(0, -t / 2, 10, t / 2), 90.), rotated(rect(0, -t / 2, 10, t / 2), 210.), rotated(rect(0, -t / 2, 10, t / 2), 330.)}), nozzle, per);
                stress_one("bar_t" + ts_, Polygons{rect(0, 0, 20, t)}, nozzle, per);
                stress_one("ring_t" + ts_, ngon_frame(8., t, 128), nozzle, per);
                stress_one("disc_r" + ts_, Polygons{ngon(t, 128)}, nozzle, per);
                for (const int n : {3, 5, 6, 8})
                    stress_one("poly" + std::to_string(n) + "_t" + ts_, ngon_frame(10., t, n), nozzle, per);
            }
            for (int b = 0; b < 40; ++b) {
                char nb[16]; snprintf(nb, sizeof nb, "blob%02d%s", b, b % 2 ? "h" : "");
                stress_one(nb, blob(1000 + b, b % 2 == 1), nozzle, per);
            }
        }
}
