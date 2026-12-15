#include "clipper/clipper_z.hpp"
#include <cstdio>
#include <string>
using namespace ClipperLib_Z; using P = IntPoint;
Paths clip_candidate(const Path &, const Paths &, ClipType, const std::string &);
Paths clip_plain(const Path &s, const Paths &c, ClipType t) { return clip_candidate(s, c, t, "plain"); }
static void show(const char *name, const Paths &ps) { printf("  %s:", name); for (auto &p : ps) { printf(" {"); for (auto &q : p) printf(" (%.3f,%.3f)", q.x() / 1e6, q.y() / 1e6); printf(" }"); } printf("\n"); }
static P mm(double x, double y) { return P(cInt(x * 1e6), cInt(y * 1e6), 450000); }
static P cm(double x, double y) { return P(cInt(x * 1e6), cInt(y * 1e6), 0); }
static void run(const char *title, Path s, Paths c) {
    printf("%s\n", title);
    for (const char *m : {"plain", "endshear"}) { printf(" %s\n", m); show("inter", clip_candidate(s, c, ctIntersection, m)); show("diff", clip_candidate(s, c, ctDifference, m)); }
}
int main() {
    Paths big{{cm(-100, -100), cm(100, -100), cm(100, 100), cm(-100, 100)}};
    run("horizontal L->R", {mm(0, 0), mm(1, 0), mm(2, 0), mm(3, 0)}, big);
    run("horizontal R->L", {mm(3, 0), mm(2, 0), mm(1, 0), mm(0, 0)}, big);
    run("horizontal L->R half clipped x<=1.5", {mm(0, 0), mm(1, 0), mm(2, 0), mm(3, 0)}, {{cm(-100, -100), cm(1.5, -100), cm(1.5, 100), cm(-100, 100)}});
    run("vertical up", {mm(0, 0), mm(0, 1), mm(0, 2)}, big);
    run("vertical down", {mm(0, 2), mm(0, 1), mm(0, 0)}, big);
    run("diag", {mm(0, 0), mm(1, 1), mm(2, 2)}, big);
    run("diag rev", {mm(2, 2), mm(1, 1), mm(0, 0)}, big);
}
