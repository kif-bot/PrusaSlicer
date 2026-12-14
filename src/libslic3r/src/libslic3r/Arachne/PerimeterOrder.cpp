#include <stack>
#include <queue>
#include <cassert>
#include <numeric>
#include <functional>
#include <algorithm>
#include <cmath>

#include "Slic3r/Biz/Algorithms/AABBTreeIndirect.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/Line.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "PerimeterOrder.hpp"
#include "libslic3r/Arachne/WallToolPaths.hpp"
#include "libslic3r/Arachne/utils/ExtrusionJunction.hpp"
#include "libslic3r/Line.hpp"
#include "libslic3r/Point.hpp"

using namespace Slic3r::Biz;

namespace Slic3r::Arachne::PerimeterOrder {

using namespace Arachne;

static size_t get_extrusion_lines_count(const Perimeters &perimeters) {
    size_t extrusion_lines_count = 0;
    for (const Perimeter &perimeter : perimeters)
        extrusion_lines_count += perimeter.size();

    return extrusion_lines_count;
}

static PerimeterExtrusions get_sorted_perimeter_extrusions_by_area(const Perimeters &perimeters) {
    PerimeterExtrusions sorted_perimeter_extrusions;
    sorted_perimeter_extrusions.reserve(get_extrusion_lines_count(perimeters));

    for (const Perimeter &perimeter : perimeters) {
        for (const ExtrusionLine &extrusion_line : perimeter) {
            if (extrusion_line.empty())
                continue; // This shouldn't ever happen.

            const BoundingBox bbox    = get_extents(extrusion_line);
            // Be aware that Arachne produces contours with clockwise orientation and holes with counterclockwise orientation.
            const double      area    = std::abs(extrusion_line.area());
            const Polygon     polygon = extrusion_line.is_closed ? to_polygon(extrusion_line) : Polygon{};

            sorted_perimeter_extrusions.emplace_back(extrusion_line, area, polygon, bbox);
        }
    }

    // Open extrusions have an area equal to zero, so sorting based on the area ensures that open extrusions will always be before closed ones.
    std::sort(sorted_perimeter_extrusions.begin(), sorted_perimeter_extrusions.end(),
              [](const PerimeterExtrusion &l, const PerimeterExtrusion &r) { return l.area < r.area; });

    return sorted_perimeter_extrusions;
}

// Functions fill adjacent_perimeter_extrusions field for every PerimeterExtrusion by pointers to PerimeterExtrusions that contain or are inside this PerimeterExtrusion.
static void construct_perimeter_extrusions_adjacency_graph(PerimeterExtrusions &sorted_perimeter_extrusions) {
    // Construct a graph (defined using adjacent_perimeter_extrusions field) where two PerimeterExtrusion are adjacent when one is inside the other.
    std::vector<bool> root_candidates(sorted_perimeter_extrusions.size(), false);
    for (PerimeterExtrusion &perimeter_extrusion : sorted_perimeter_extrusions) {
        const size_t perimeter_extrusion_idx = &perimeter_extrusion - sorted_perimeter_extrusions.data();

        if (!perimeter_extrusion.is_closed()) {
            root_candidates[perimeter_extrusion_idx] = true;
            continue;
        }

        for (PerimeterExtrusion &root_candidate : sorted_perimeter_extrusions) {
            const size_t root_candidate_idx = &root_candidate - sorted_perimeter_extrusions.data();

            if (!root_candidates[root_candidate_idx])
                continue;

            if (perimeter_extrusion.bbox.contains(root_candidate.bbox) && Algorithms::Polygon::contains(perimeter_extrusion.polygon, root_candidate.extrusion.junctions.front().p)) {
                perimeter_extrusion.adjacent_perimeter_extrusions.emplace_back(&root_candidate);
                root_candidate.adjacent_perimeter_extrusions.emplace_back(&perimeter_extrusion);
                root_candidates[root_candidate_idx] = false;
            }
        }

        root_candidates[perimeter_extrusion_idx] = true;
    }
}

// Perform the depth-first search to assign the nearest external perimeter for every PerimeterExtrusion.
// When some PerimeterExtrusion is achievable from more than one external perimeter, then we choose the
// one that comes from a contour.
static void assign_nearest_external_perimeter(PerimeterExtrusions &sorted_perimeter_extrusions) {
    std::stack<PerimeterExtrusion *> stack;
    for (PerimeterExtrusion &perimeter_extrusion : sorted_perimeter_extrusions) {
        if (perimeter_extrusion.is_external_perimeter()) {
            perimeter_extrusion.depth                      = 0;
            perimeter_extrusion.nearest_external_perimeter = &perimeter_extrusion;
            stack.push(&perimeter_extrusion);
        }
    }

    while (!stack.empty()) {
        PerimeterExtrusion *current_extrusion = stack.top();
        stack.pop();

        for (PerimeterExtrusion *adjacent_extrusion : current_extrusion->adjacent_perimeter_extrusions) {
            const size_t adjacent_extrusion_depth = current_extrusion->depth + 1;
            // Update depth when the new depth is smaller or when we can achieve the same depth from a contour.
            // This will ensure that the internal perimeter will be extruded before the outer external perimeter
            // when there are two external perimeters and one internal.
            if (adjacent_extrusion_depth < adjacent_extrusion->depth) {
                adjacent_extrusion->nearest_external_perimeter = current_extrusion->nearest_external_perimeter;
                adjacent_extrusion->depth                      = adjacent_extrusion_depth;
                stack.push(adjacent_extrusion);
            } else if (adjacent_extrusion_depth == adjacent_extrusion->depth && !adjacent_extrusion->nearest_external_perimeter->is_contour() && current_extrusion->is_contour()) {
                adjacent_extrusion->nearest_external_perimeter = current_extrusion->nearest_external_perimeter;
                stack.push(adjacent_extrusion);
            }
        }
    }
}

inline Point get_end_position(const ExtrusionLine &extrusion) {
    if (extrusion.is_closed)
        return extrusion.junctions[0].p; // We ended where we started.
    else
        return extrusion.junctions.back().p; // Pick the other end from where we started.
}

// Returns ordered extrusions.
static std::vector<const PerimeterExtrusion *> ordered_perimeter_extrusions_to_minimize_distances(Point current_position, std::vector<const PerimeterExtrusion *> extrusions) {
    // Ensure that open extrusions will be placed before the closed one.
    std::sort(extrusions.begin(), extrusions.end(),
              [](const PerimeterExtrusion *l, const PerimeterExtrusion *r) -> bool { return l->is_closed() < r->is_closed(); });

    std::vector<const PerimeterExtrusion *> ordered_extrusions;
    std::vector<bool> already_selected(extrusions.size(), false);
    while (ordered_extrusions.size() < extrusions.size()) {
        double nearest_distance_sqr  = std::numeric_limits<double>::max();
        size_t nearest_extrusion_idx = 0;
        bool   is_nearest_closed     = false;

        for (size_t extrusion_idx = 0; extrusion_idx < extrusions.size(); ++extrusion_idx) {
            if (already_selected[extrusion_idx])
                continue;

            const ExtrusionLine &extrusion_line           = extrusions[extrusion_idx]->extrusion;
            const Point         &extrusion_start_position = extrusion_line.junctions.front().p;
            const double         distance_sqr             = (current_position - extrusion_start_position).cast<double>().squaredNorm();
            if (distance_sqr < nearest_distance_sqr) {
                if (extrusion_line.is_closed || (!extrusion_line.is_closed && nearest_distance_sqr == std::numeric_limits<double>::max()) || (!extrusion_line.is_closed && !is_nearest_closed)) {
                    nearest_extrusion_idx = extrusion_idx;
                    nearest_distance_sqr  = distance_sqr;
                    is_nearest_closed     = extrusion_line.is_closed;
                }
            }
        }

        already_selected[nearest_extrusion_idx]     = true;
        const PerimeterExtrusion *nearest_extrusion = extrusions[nearest_extrusion_idx];
        current_position                            = get_end_position(nearest_extrusion->extrusion);
        ordered_extrusions.emplace_back(nearest_extrusion);
    }

    return ordered_extrusions;
}

struct GroupedPerimeterExtrusions
{
    GroupedPerimeterExtrusions() = delete;
    explicit GroupedPerimeterExtrusions(const PerimeterExtrusion *external_perimeter_extrusion)
        : external_perimeter_extrusion(external_perimeter_extrusion) {}

    std::vector<const PerimeterExtrusion *> extrusions;
    const PerimeterExtrusion               *external_perimeter_extrusion  = nullptr;
};

// Returns vector of indexes that represent the order of grouped extrusions in grouped_extrusions.
static std::vector<size_t> order_of_grouped_perimeter_extrusions_to_minimize_distances(const std::vector<GroupedPerimeterExtrusions> &grouped_extrusions, Point current_position) {
    std::vector<size_t> grouped_extrusions_sorted_indices(grouped_extrusions.size());
    std::iota(grouped_extrusions_sorted_indices.begin(), grouped_extrusions_sorted_indices.end(), 0);

    // Ensure that holes will be placed before contour and open extrusions before the closed one.
    std::sort(grouped_extrusions_sorted_indices.begin(), grouped_extrusions_sorted_indices.end(), [&grouped_extrusions = std::as_const(grouped_extrusions)](const size_t l_idx, const size_t r_idx) -> bool {
        const GroupedPerimeterExtrusions &l = grouped_extrusions[l_idx];
        const GroupedPerimeterExtrusions &r = grouped_extrusions[r_idx];
        return (l.external_perimeter_extrusion->is_contour() <  r.external_perimeter_extrusion->is_contour()) ||
               (l.external_perimeter_extrusion->is_contour() == r.external_perimeter_extrusion->is_contour()  && l.external_perimeter_extrusion->is_closed() < r.external_perimeter_extrusion->is_closed());
    });

    const size_t holes_cnt = std::count_if(grouped_extrusions.begin(), grouped_extrusions.end(), [](const GroupedPerimeterExtrusions &grouped_extrusions) {
        return !grouped_extrusions.external_perimeter_extrusion->is_contour();
    });

    std::vector<size_t> grouped_extrusions_order;
    std::vector<bool>   already_selected(grouped_extrusions.size(), false);
    while (grouped_extrusions_order.size() < grouped_extrusions.size()) {
        double nearest_distance_sqr           = std::numeric_limits<double>::max();
        size_t nearest_grouped_extrusions_idx = 0;
        bool   is_nearest_closed              = false;

        // First we order all holes and then we start ordering contours.
        const size_t grouped_extrusions_sorted_indices_end = (grouped_extrusions_order.size() < holes_cnt) ? holes_cnt : grouped_extrusions_sorted_indices.size();
        for (size_t grouped_extrusions_sorted_idx = 0; grouped_extrusions_sorted_idx < grouped_extrusions_sorted_indices_end; ++grouped_extrusions_sorted_idx) {
            const size_t grouped_extrusion_idx = grouped_extrusions_sorted_indices[grouped_extrusions_sorted_idx];
            if (already_selected[grouped_extrusion_idx])
                continue;

            const ExtrusionLine &external_perimeter_extrusion_line = grouped_extrusions[grouped_extrusion_idx].external_perimeter_extrusion->extrusion;
            const Point         &extrusion_start_position          = external_perimeter_extrusion_line.junctions.front().p;
            const double         distance_sqr                      = (current_position - extrusion_start_position).cast<double>().squaredNorm();
            if (distance_sqr < nearest_distance_sqr) {
                if (external_perimeter_extrusion_line.is_closed || (!external_perimeter_extrusion_line.is_closed && nearest_distance_sqr == std::numeric_limits<double>::max()) || (!external_perimeter_extrusion_line.is_closed && !is_nearest_closed)) {
                    nearest_grouped_extrusions_idx = grouped_extrusion_idx;
                    nearest_distance_sqr           = distance_sqr;
                    is_nearest_closed              = external_perimeter_extrusion_line.is_closed;
                }
            }
        }

        grouped_extrusions_order.emplace_back(nearest_grouped_extrusions_idx);
        already_selected[nearest_grouped_extrusions_idx]             = true;

        const GroupedPerimeterExtrusions &nearest_grouped_extrusions = grouped_extrusions[nearest_grouped_extrusions_idx];
        const ExtrusionLine              &last_extrusion_line        = nearest_grouped_extrusions.extrusions.back()->extrusion;
        current_position                                             = get_end_position(last_extrusion_line);
    }

    return grouped_extrusions_order;
}

static std::vector<const PerimeterExtrusion*> extract_ordered_perimeter_extrusions(
    const PerimeterExtrusions& sorted_perimeter_extrusions,
    const bool external_perimeters_first
)
{
    // Extrusions are ordered inside each group.
    std::vector<GroupedPerimeterExtrusions> grouped_extrusions;

    std::stack<const PerimeterExtrusion *> stack;
    std::vector<bool>                      visited(sorted_perimeter_extrusions.size(), false);
    for (const PerimeterExtrusion &perimeter_extrusion : sorted_perimeter_extrusions) {
        if (!perimeter_extrusion.is_external_perimeter())
            continue;

        stack.push(&perimeter_extrusion);
        visited.assign(sorted_perimeter_extrusions.size(), false);

        grouped_extrusions.emplace_back(&perimeter_extrusion);
        while (!stack.empty()) {
            const PerimeterExtrusion *current_extrusion     = stack.top();
            const size_t              current_extrusion_idx = current_extrusion - sorted_perimeter_extrusions.data();

            stack.pop();
            visited[current_extrusion_idx] = true;

            if (current_extrusion->nearest_external_perimeter == &perimeter_extrusion) {
                grouped_extrusions.back().extrusions.emplace_back(current_extrusion);
            }

            std::vector<const PerimeterExtrusion *> available_candidates;
            for (const PerimeterExtrusion *adjacent_extrusion : current_extrusion->adjacent_perimeter_extrusions) {
                const size_t adjacent_extrusion_idx = adjacent_extrusion - sorted_perimeter_extrusions.data();
                if (!visited[adjacent_extrusion_idx] && !adjacent_extrusion->is_external_perimeter() && adjacent_extrusion->nearest_external_perimeter == &perimeter_extrusion) {
                    available_candidates.emplace_back(adjacent_extrusion);
                }
            }

            if (available_candidates.size() == 1) {
                stack.push(available_candidates.front());
            } else if (available_candidates.size() > 1) {
                // When there is more than one available candidate, then order candidates to minimize distances between
                // candidates and also to minimize the distance from the current_position.
                std::vector<const PerimeterExtrusion *> adjacent_extrusions = ordered_perimeter_extrusions_to_minimize_distances(Point::Zero(), available_candidates);
                for (auto extrusion_it = adjacent_extrusions.rbegin(); extrusion_it != adjacent_extrusions.rend(); ++extrusion_it) {
                    stack.push(*extrusion_it);
                }
            }
        }

        if (!external_perimeters_first)
            std::reverse(grouped_extrusions.back().extrusions.begin(), grouped_extrusions.back().extrusions.end());
    }

    const std::vector<size_t> grouped_extrusion_order = order_of_grouped_perimeter_extrusions_to_minimize_distances(grouped_extrusions, Point::Zero());

    std::vector<const PerimeterExtrusion*> ordered_extrusions;
    for (size_t order_idx : grouped_extrusion_order) {
        for (const PerimeterExtrusion *perimeter_extrusion : grouped_extrusions[order_idx].extrusions)
            ordered_extrusions.emplace_back(perimeter_extrusion);
    }

    return ordered_extrusions;
}

// Whether a junction lies on or beside the segment from a to b, so that their beads touch: within half the sum of
// their widths, plus the deviation that the simplification of the toolpaths allows.
static bool junction_touches_segment(
    const ExtrusionJunction& junction,
    const ExtrusionJunction& a,
    const ExtrusionJunction& b
)
{
    const double reach =
        0.5 * double(junction.w + std::max(a.w, b.w)) + double(meshfix_maximum_deviation);
    return Algorithms::Line::distance_to_squared(Line{a.p, b.p}, junction.p) <= reach * reach;
}

// An open extrusion shorter than this, in mm, waits for every closed extrusion that it touches, whatever bead it is.
static constexpr double short_open_extrusion_length = 1.;

// The extrusions that an open extrusion touches, and those that each of its ends touches, as indices into the order.
struct OpenExtrusionTouches
{
    std::vector<size_t> touched;
    std::vector<size_t> touched_by_front;
    std::vector<size_t> touched_by_back;
};

// For every open extrusion, the other extrusions whose beads touch it: a junction of one lies beside a segment of the
// other. The segments of all extrusions are put into an AABB tree, and each segment of an open extrusion is tested only
// against the segments that the tree finds near it, so the cost grows with the number of segments of the open
// extrusions and of the segments beside them, not with their product.
static std::vector<OpenExtrusionTouches>
touches_of_open_extrusions(const std::vector<const PerimeterExtrusion*>& extrusions)
{
    namespace AABBTreeIndirect = Algorithms::AABBTreeIndirect;
    using AABBTree             = AABBTreeIndirect::Tree<2, coord_t>;

    std::vector<OpenExtrusionTouches> touches(extrusions.size());
    if (std::none_of(
            extrusions.begin(),
            extrusions.end(),
            [](const PerimeterExtrusion* e) { return !e->is_closed(); }
        ))
        return touches;

    coord_t max_width = 0;
    for (const PerimeterExtrusion* extrusion : extrusions)
        for (const ExtrusionJunction& junction : extrusion->extrusion)
            max_width = std::max(max_width, junction.w);
    // No junction touches a segment farther than this.
    const coord_t max_reach = max_width + meshfix_maximum_deviation;

    // Segment i of an extrusion runs from junction i - 1 to junction i; an extrusion of one junction has one segment
    // from it to itself.
    struct Segment
    {
        size_t extrusion_idx;
        size_t junction_idx;
    };

    std::vector<Segment> segments;
    std::vector<AABBTreeIndirect::BoundingBoxWrapper> bboxes;
    for (size_t extrusion_idx = 0; extrusion_idx < extrusions.size(); ++extrusion_idx) {
        const std::vector<ExtrusionJunction>& junctions =
            extrusions[extrusion_idx]->extrusion.junctions;
        for (size_t junction_idx = std::min<size_t>(1, junctions.size() - 1);
             junction_idx < junctions.size();
             ++junction_idx)
        {
            const Point& a = junctions[junction_idx == 0 ? 0 : junction_idx - 1].p;
            const Point& b = junctions[junction_idx].p;
            bboxes.emplace_back(segments.size(), BoundingBox(a.cwiseMin(b), a.cwiseMax(b), true));
            segments.push_back({extrusion_idx, junction_idx});
        }
    }
    AABBTree tree;
    tree.build_modify_input(bboxes);

    const auto segment_ends = [&extrusions](const Segment& segment)
        -> std::pair<const ExtrusionJunction&, const ExtrusionJunction&>
    {
        const std::vector<ExtrusionJunction>& junctions =
            extrusions[segment.extrusion_idx]->extrusion.junctions;
        return {
            junctions[segment.junction_idx == 0 ? 0 : segment.junction_idx - 1],
            junctions[segment.junction_idx]
        };
    };

    for (size_t open_idx = 0; open_idx < extrusions.size(); ++open_idx) {
        const PerimeterExtrusion& open = *extrusions[open_idx];
        if (open.is_closed())
            continue;

        const std::vector<ExtrusionJunction>& open_junctions = open.extrusion.junctions;
        OpenExtrusionTouches& open_touches                   = touches[open_idx];
        const size_t last_junction_idx                       = open_junctions.size() - 1;
        // Each segment of the open extrusion is tested against the segments of the other extrusions near it only:
        // whichever way two beads touch, a junction of one lies within max_reach of a segment of the other, and so
        // inside the box of that segment grown by max_reach.
        for (size_t open_segment_idx = std::min<size_t>(1, last_junction_idx);
             open_segment_idx <= last_junction_idx;
             ++open_segment_idx)
        {
            const ExtrusionJunction& c =
                open_junctions[open_segment_idx == 0 ? 0 : open_segment_idx - 1];
            const ExtrusionJunction& d   = open_junctions[open_segment_idx];
            const BoundingBox query_bbox = Algorithms::BoundingBox::
                inflated(BoundingBox(c.p.cwiseMin(d.p), c.p.cwiseMax(d.p), true), max_reach);
            AABBTreeIndirect::traverse(
                tree,
                AABBTreeIndirect::
                    intersecting(AABBTree::BoundingBox(query_bbox.min, query_bbox.max)),
                [&](const AABBTree::Node& node)
                {
                    const Segment& segment = segments[node.idx];
                    if (segment.extrusion_idx == open_idx)
                        return true;

                    const auto [a, b]    = segment_ends(segment);
                    const bool c_touches = junction_touches_segment(c, a, b);
                    const bool d_touches = junction_touches_segment(d, a, b);
                    if (c_touches && open_segment_idx <= 1)
                        open_touches.touched_by_front.emplace_back(segment.extrusion_idx);
                    if (d_touches && open_segment_idx == last_junction_idx)
                        open_touches.touched_by_back.emplace_back(segment.extrusion_idx);
                    if (c_touches
                        || d_touches
                        || junction_touches_segment(a, c, d)
                        || junction_touches_segment(b, c, d))
                        open_touches.touched.emplace_back(segment.extrusion_idx);
                    return true;
                }
            );
        }

        for (std::vector<size_t>* indices :
             {&open_touches.touched, &open_touches.touched_by_front, &open_touches.touched_by_back})
        {
            std::sort(indices->begin(), indices->end());
            indices->erase(std::unique(indices->begin(), indices->end()), indices->end());
        }
    }
    return touches;
}

// Reorders the extrusions so that each is printed after the extrusions it rests on, and otherwise keeps their order:
// of the extrusions whose predecessors are all printed, the one that came first is printed next.
//
// With the inner perimeters first, a closed extrusion goes after every closed extrusion adjacent to it that lies deeper
// inside the wall, whichever external perimeter that one is grouped with. Otherwise the external perimeter of a hole
// whose inner perimeter is shared with the contour, as in a ring three beads wide or between two holes whose inner
// perimeters merge, was printed first, before the inner perimeter beside it (#161, #159). With the external perimeters
// first, the closed extrusions keep their order.
//
// An open extrusion goes after the closed extrusions it touches, as gap fill does. Printed before them, an open
// external perimeter hangs in the air at both ends (#158), and a short open line of any bead is a lone dot that the
// walls are then laid against and over, which leaves a blob (#177). A line shorter than short_open_extrusion_length
// waits for every closed extrusion it touches. A longer one waits only for the touched closed extrusions that the
// chosen direction prints before its own bead: of its own bead or deeper with the inner perimeters first, of its own
// bead or nearer to the outside with the external perimeters first. An open extrusion that touches nothing keeps its
// place. An open extrusion held at one end only by an extrusion printed before it starts on that end; the others keep
// their direction.
//
// The extrusions that no group reaches, such as an open line of an inner bead that no closed extrusion encloses, are
// not in the grouped order and so not printed, as before.
//
// The constraints only go from a deeper closed extrusion to a shallower one, or from a closed extrusion to an open
// one, so there is always an order that meets them all.
static PerimeterExtrusions order_extrusions_after_those_they_rest_on(
    const PerimeterExtrusions& sorted_perimeter_extrusions,
    const std::vector<const PerimeterExtrusion*>& extrusions,
    const bool external_perimeters_first
)
{
    // The position of each extrusion of sorted_perimeter_extrusions in the order, or none.
    constexpr size_t none = std::numeric_limits<size_t>::max();
    std::vector<size_t> position(sorted_perimeter_extrusions.size(), none);
    for (size_t idx = 0; idx < extrusions.size(); ++idx)
        position[extrusions[idx] - sorted_perimeter_extrusions.data()] = idx;

    const std::vector<OpenExtrusionTouches> touches = touches_of_open_extrusions(extrusions);

    // successors[i]: the extrusions that wait for the i-th one; predecessors_left[i]: how many the i-th one waits for.
    std::vector<std::vector<size_t>> successors(extrusions.size());
    std::vector<size_t> predecessors_left(extrusions.size(), 0);
    for (size_t idx = 0; idx < extrusions.size(); ++idx) {
        const PerimeterExtrusion& extrusion = *extrusions[idx];
        if (extrusion.is_closed()) {
            if (external_perimeters_first)
                continue;
            for (const PerimeterExtrusion* adjacent : extrusion.adjacent_perimeter_extrusions)
                if (const size_t adjacent_idx =
                        position[adjacent - sorted_perimeter_extrusions.data()];
                    adjacent_idx != none
                    && adjacent->is_closed()
                    && adjacent->depth > extrusion.depth)
                {
                    successors[adjacent_idx].emplace_back(idx);
                    ++predecessors_left[idx];
                }
        } else {
            // A short line waits for every closed extrusion it touches. A longer one waits only for those printed
            // before its own bead in the chosen direction: of its own bead or deeper with the inner perimeters first,
            // of its own bead or nearer to the outside with the external perimeters first.
            const bool is_short =
                extrusion.extrusion.getLength() < scaled<int64_t>(short_open_extrusion_length);
            const size_t inset = extrusion.extrusion.inset_idx;
            for (const size_t touched_idx : touches[idx].touched)
                if (const PerimeterExtrusion& touched = *extrusions[touched_idx];
                    touched.is_closed()
                    && (is_short
                        || (external_perimeters_first ?
                                touched.extrusion.inset_idx <= inset :
                                touched.extrusion.inset_idx >= inset)))
                {
                    successors[touched_idx].emplace_back(idx);
                    ++predecessors_left[idx];
                }
        }
    }

    std::priority_queue<size_t, std::vector<size_t>, std::greater<>> ready;
    for (size_t idx = 0; idx < extrusions.size(); ++idx)
        if (predecessors_left[idx] == 0)
            ready.push(idx);

    PerimeterExtrusions ordered_extrusions;
    ordered_extrusions.reserve(extrusions.size());
    std::vector<bool> printed(extrusions.size(), false);
    while (!ready.empty()) {
        const size_t idx = ready.top();
        ready.pop();

        ordered_extrusions.emplace_back(*extrusions[idx]);
        ExtrusionLine& extrusion = ordered_extrusions.back().extrusion;
        if (!extrusion.is_closed) {
            const auto any_printed = [&printed](const std::vector<size_t>& indices)
            {
                return std::any_of(
                    indices.begin(),
                    indices.end(),
                    [&printed](const size_t i) { return printed[i]; }
                );
            };
            // Only a line held at one end is turned; the others keep their direction.
            const bool reverse = !any_printed(touches[idx].touched_by_front)
                && any_printed(touches[idx].touched_by_back);
            if (reverse)
                std::reverse(extrusion.junctions.begin(), extrusion.junctions.end());
        }
        printed[idx] = true;

        for (const size_t successor_idx : successors[idx])
            if (--predecessors_left[successor_idx] == 0)
                ready.push(successor_idx);
    }

    assert(ordered_extrusions.size() == extrusions.size());
    return ordered_extrusions;
}

// FIXME: From the point of better patch planning, it should be better to do ordering when we have generated all extrusions (for now, when G-Code is exported).
// FIXME: It would be better to extract the adjacency graph of extrusions from the SkeletalTrapezoidation graph.
PerimeterExtrusions ordered_perimeter_extrusions(const Perimeters &perimeters, const bool external_perimeters_first) {
    PerimeterExtrusions sorted_perimeter_extrusions = get_sorted_perimeter_extrusions_by_area(perimeters);
    construct_perimeter_extrusions_adjacency_graph(sorted_perimeter_extrusions);
    assign_nearest_external_perimeter(sorted_perimeter_extrusions);
    const std::vector<const PerimeterExtrusion*> grouped_order =
        extract_ordered_perimeter_extrusions(
            sorted_perimeter_extrusions,
            external_perimeters_first
        );
    return order_extrusions_after_those_they_rest_on(
        sorted_perimeter_extrusions,
        grouped_order,
        external_perimeters_first
    );
}

} // namespace Slic3r::Arachne::PerimeterOrder
