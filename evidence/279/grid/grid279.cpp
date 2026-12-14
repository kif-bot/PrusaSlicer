// #279: time the PolyTree difference of the dense touching grid of the ratio test (the same
// construction), directly on the bundled Clipper, as ClipperUtils::diff_ex() does it: the
// difference into Paths, then a union of the result into a PolyTree. Build with -DCLIPPER_CPP=\"<clipper.cpp>\".
#include CLIPPER_CPP
#include <algorithm>
#include <chrono>
#include <cstdio>
using namespace ClipperLib;

static Path rect(cInt x0, cInt y0, cInt x1, cInt y1) { return {IntPoint(x0, y0), IntPoint(x1, y0), IntPoint(x1, y1), IntPoint(x0, y1)}; }

int main()
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const cInt pitch = 1500000, width = 500000, margin = 1000000;
  double t64 = 0;
  for (int count : {32, 64, 96}) {
    const cInt extent = (count - 1) * pitch + width;
    Paths subject{rect(-margin, -margin, extent + margin, extent + margin)}, clip;
    for (int x = 0; x < count - 1; ++x) { Path s = rect(x * pitch + width, 0, (x + 1) * pitch, extent); std::reverse(s.begin(), s.end()); subject.push_back(s); }
    for (int x = 0; x < count; ++x) for (int y = 0; y < count - 1; ++y) clip.push_back(rect(x * pitch, y * pitch + width, x * pitch + width, (y + 1) * pitch));
    double best = 1e30; size_t top = 0, total = 0;
    for (int rep = 0; rep < 3; ++rep) {
      auto t0 = std::chrono::steady_clock::now();
      Clipper c; c.AddPaths(subject, ptSubject, true); c.AddPaths(clip, ptClip, true);
      Paths diff;
      c.Execute(ctDifference, diff, pftNonZero, pftNonZero);
      Clipper u; u.AddPaths(diff, ptSubject, true);
      PolyTree tree;
      u.Execute(ctUnion, tree, pftNonZero, pftNonZero);
      best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
      top = tree.ChildCount(); total = tree.Total();
    }
    if (count == 64) t64 = best;
    printf("grid %3d: top-level %zu, nodes %zu, %.4f s%s\n", count, top, total, best, count == 96 ? (" ratio 96/64 " + std::to_string(best / t64)).c_str() : "");
  }
}
