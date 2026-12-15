#include "libslic3r/SequentialClearance.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <numeric>

#include <oneapi/tbb/blocked_range.h>
#include <oneapi/tbb/concurrent_vector.h>
#include <oneapi/tbb/parallel_for.h>
#include <oneapi/tbb/partitioner.h>

#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "libseqarrange/seq_interface.hpp"
#include "libslic3r/SequentialArrange.hpp"
#include "libslic3r/SequentialPrint.hpp"

namespace Slic3r {

using namespace Slic3r::Biz;
using Biz::Algorithms::Scaling::scaled;
using Biz::Algorithms::Scaling::unscaled;

namespace {

// Which higher slices of the gantry model the plater draws: all of them, the convex parts of the
// extruder as well as the boxes of the gantry and the ceiling. `return slice.box;` would draw the
// boxes only.
bool draws_gantry_slice(const SequentialGantrySlice& /* slice */)
{
    return true;
}

} // namespace

std::vector<const Domain::ModelInstance*>
sequential_print_order(const Domain::Model& model, const Domain::BedInstance& bed)
{
    // The same instances as the slicing input of the bed (with_limited_instances()).
    std::vector<const Domain::ModelInstance*> order;
    for (const Domain::ModelObject* model_object : model.objects) {
        for (const Domain::ModelInstance* instance : model_object->instances) {
            if (instance->is_printable()
                && std::ranges::find(bed.model_instances, instance) != bed.model_instances.end())
            {
                order.push_back(instance);
            }
        }
    }
    return order;
}

SequentialClearanceShape sequential_clearance_shape(const Domain::ConfigPackFDM& config)
{
    const auto& items = config.printer.items;
    SequentialClearanceShape shape{
        .nozzle_polygons = sequential_gantry_nozzle_polygons(
            items.opt("printer_model").get<std::string>(),
            items.opt("printer_notes").get<std::string>()
        ),
        .radius = items.opt("extruder_clearance_radius").get<double>(),
    };
    const Sequential::PrinterGeometry geometry = sequential_printer_geometry(config);
    shape.plate                                = geometry.plate;
    if (!sequential_printer_has_gantry_model(
            items.opt("printer_model").get<std::string>(),
            items.opt("printer_notes").get<std::string>()
        ))
    {
        // The generic model of the check: the nozzle and the box of the clearance radius at 1 mm
        // make the nozzle-level outline, its gantry box over the whole bed at the clearance height
        // is the higher slice.
        const Domain::coord_t height =
            sequential_generic_gantry_height(items.opt("extruder_clearance_height").get<double>());
        for (const auto& [slice_height, polygons] : geometry.extruder_slices) {
            if (geometry.convex_heights.contains(slice_height)) {
                // The nozzle, the only convex slice.
                shape.nozzle_polygons
                    .insert(shape.nozzle_polygons.end(), polygons.begin(), polygons.end());
            } else if (slice_height != height) {
                // The box of the clearance radius. A box at the clearance height is the higher
                // slice: at a clearance height of 1 mm the check sweeps both boxes there as one.
                shape.nozzle_boxes.push_back(
                    SequentialGantrySlice{.height = slice_height, .box = true, .polygons = polygons}
                );
            }
        }
        const auto slice = geometry.extruder_slices.find(height);
        // The generic model always has the box at this height.
        assert(slice != geometry.extruder_slices.end());
        if (slice != geometry.extruder_slices.end()) {
            shape.higher_slices.push_back(
                SequentialGantrySlice{
                    .height   = height,
                    .box      = !geometry.convex_heights.contains(height),
                    .polygons = slice->second,
                }
            );
        }
    } else {
        // The slices of the check above its nozzle level, the lowest convex height. A height with
        // a convex slice is convex for the check, also when it has a box slice too.
        const auto nozzle_height = geometry.convex_heights.begin();
        for (const auto& [height, polygons] : geometry.extruder_slices) {
            if (nozzle_height != geometry.convex_heights.end() && height == *nozzle_height) {
                continue;
            }
            SequentialGantrySlice slice{
                .height   = height,
                .box      = !geometry.convex_heights.contains(height),
                .polygons = polygons,
            };
            if (draws_gantry_slice(slice)) {
                shape.higher_slices.push_back(std::move(slice));
            }
        }
    }
    return shape;
}

SequentialClearanceShape reversed_sequential_clearance_shape(const SequentialClearanceShape& shape)
{
    SequentialClearanceShape reversed = shape;
    for (SequentialGantrySlice& box : reversed.nozzle_boxes) {
        std::ranges::move(box.polygons, std::back_inserter(reversed.nozzle_polygons));
    }
    reversed.nozzle_boxes.clear();
    for (Domain::Polygon& polygon : reversed.nozzle_polygons) {
        // A turn by 180 degrees keeps the orientation of the polygon.
        for (Domain::Point& point : polygon.points) {
            point = -point;
        }
    }
    return reversed;
}

Domain::Polygon
sequential_clearance_hull(const Domain::ModelInstance& instance, const Domain::coord_t height)
{
    // As sequential_objects_to_print() builds the hull at the height of a slice: in the instance
    // coordinates without the offset, where the bed is at -offset.z().
    return sequential_outline_above(
        instance.get_object()->raw_mesh().its,
        instance.get_matrix_no_offset().cast<float>(),
        float(unscaled(height) - instance.get_offset().z())
    );
}

std::vector<Domain::Polygon> sequential_clearance_hulls(
    const Domain::ModelInstance& instance,
    const std::vector<Domain::coord_t>& heights,
    const std::size_t range_size
)
{
    if (!std::ranges::is_sorted(heights)) {
        // The bands need ascending planes: compute in that order, return in the given one.
        std::vector<std::size_t> order(heights.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::ranges::stable_sort(order, {}, [&](const std::size_t i) { return heights[i]; });
        std::vector<Domain::coord_t> sorted;
        for (const std::size_t i : order) {
            sorted.push_back(heights[i]);
        }
        std::vector<Domain::Polygon> sorted_hulls =
            sequential_clearance_hulls(instance, sorted, range_size);
        std::vector<Domain::Polygon> hulls(heights.size());
        for (std::size_t k = 0; k < order.size(); ++k) {
            hulls[order[k]] = std::move(sorted_hulls[k]);
        }
        return hulls;
    }

    const std::size_t count = heights.size();
    if (count == 0) {
        return {};
    }
    // As sequential_clearance_hull() and its_convex_hull_2d_above(): the same transformation and
    // the same planes, in floats.
    const Domain::TriangleMesh mesh     = instance.get_object()->raw_mesh();
    const auto& its                     = mesh.its;
    const Domain::Transform3f transform = instance.get_matrix_no_offset().cast<float>();
    std::vector<float> planes(count);
    for (std::size_t k = 0; k < count; ++k) {
        planes[k] = float(unscaled(heights[k]) - instance.get_offset().z());
    }

    // For each range of triangles: the hull of the vertices of each band (at or above the plane k
    // and below the plane k + 1), and the hull of the crossings of the edges with each plane.
    struct Hulls
    {
        std::vector<Domain::Points> bands;
        std::vector<Domain::Points> crossings;
    };

    tbb::concurrent_vector<Hulls> parts;
    const auto collect = [&](const tbb::blocked_range<std::size_t>& range)
    {
        std::vector<Domain::Points> bands(count);
        std::vector<Domain::Points> crossings(count);
        for (std::size_t i = range.begin(); i < range.end(); ++i) {
            const auto& triangle          = its.indices[i];
            const Domain::Vec3f points[3] = {
                transform * its.vertices[triangle[0]],
                transform * its.vertices[triangle[1]],
                transform * its.vertices[triangle[2]]
            };
            int previous = 2;
            for (int edge = 0; edge < 3; ++edge) {
                const Domain::Vec3f& p1 = points[previous];
                const Domain::Vec3f& p2 = points[edge];
                std::size_t band        = 0;
                for (std::size_t k = 0; k < count; ++k) {
                    const float z = planes[k];
                    if ((p1.z() < z && p2.z() > z) || (p2.z() < z && p1.z() > z)) {
                        const float t = (z - p1.z()) / (p2.z() - p1.z());
                        crossings[k].emplace_back(
                            scaled<Domain::coord_t>(p1.x() + (p2.x() - p1.x()) * t),
                            scaled<Domain::coord_t>(p1.y() + (p2.y() - p1.y()) * t)
                        );
                    }
                    if (p2.z() >= z) {
                        band = k + 1;
                    }
                }
                if (band > 0) {
                    bands[band - 1].emplace_back(
                        scaled<Domain::coord_t>(p2.x()),
                        scaled<Domain::coord_t>(p2.y())
                    );
                }
                previous = edge;
            }
        }
        Hulls hulls;
        for (std::size_t k = 0; k < count; ++k) {
            // The points the hull of all points can be made of: those of the hull of each, or
            // the points themselves when they have no hull (sequential_outline()).
            hulls.bands.push_back(sequential_outline(std::move(bands[k])).points);
            hulls.crossings.push_back(sequential_outline(std::move(crossings[k])).points);
        }
        parts.push_back(std::move(hulls));
    };
    if (range_size == 0) {
        tbb::parallel_for(tbb::blocked_range<std::size_t>(0, its.indices.size()), collect);
    } else {
        tbb::parallel_for(
            tbb::blocked_range<std::size_t>(0, its.indices.size(), range_size),
            collect,
            tbb::simple_partitioner{}
        );
    }

    // From the highest plane down: the vertices at or above a plane are those of its band and of
    // the bands above it, whose extreme points are already known.
    std::vector<Domain::Polygon> hulls(count);
    Domain::Points vertices;
    for (std::size_t k = count; k-- > 0;) {
        for (const Hulls& part : parts) {
            vertices.insert(vertices.end(), part.bands[k].begin(), part.bands[k].end());
        }
        vertices              = sequential_outline(std::move(vertices)).points;
        Domain::Points points = vertices;
        for (const Hulls& part : parts) {
            points.insert(points.end(), part.crossings[k].begin(), part.crossings[k].end());
        }
        hulls[k] = sequential_outline(std::move(points));
    }
    return hulls;
}

Domain::Polygons
sequential_clearance_outline(const Domain::Polygon& hull, const SequentialClearanceShape& shape)
{
    if (hull.points.empty()) {
        return {};
    }

    if (shape.nozzle_polygons.empty()) {
        if (shape.radius <= 0.) {
            return Domain::Polygons{hull};
        }
        // Round corners as the clearance of 2.7, with an arc tolerance of 0.1 mm.
        return offset_sequential_outline(
            hull,
            float(scaled(shape.radius)),
            ClipperLib::jtRound,
            scaled(0.1)
        );
    }

    // The zone of the collision check, from the same preprocessing of the hull.
    Sequential::PrinterGeometry printer_geometry;
    printer_geometry.plate           = shape.plate;
    printer_geometry.convex_heights  = {0};
    printer_geometry.extruder_slices = {{0, shape.nozzle_polygons}};
    try {
        const Sequential::SolverConfiguration solver_configuration(printer_geometry);
        const std::vector<Domain::Polygon> zone =
            Sequential::calc_NozzleUnreachableZone(solver_configuration, printer_geometry, hull);
        return Algorithms::ClipperUtils::union_(Domain::Polygons(zone.begin(), zone.end()));
    } catch (const Sequential::ObjectTooLargeException&) {
        // The check rejects the object anyway; show the zone of its hull.
    }

    // The sums go to the 32-bit Clipper, whose coordinates and their differences must fit 32 bits;
    // an object whose raw hull with the nozzle slice leaves that range gets no outline, as the check
    // rejects it.
    const auto max_coordinate = [](const Domain::Polygon& polygon)
    {
        std::int64_t max = 0;
        for (const Domain::Point& point : polygon.points) {
            max = std::max(
                {max, std::abs(std::int64_t{point.x()}), std::abs(std::int64_t{point.y()})}
            );
        }
        return max;
    };
    for (const Domain::Polygon& nozzle : shape.nozzle_polygons) {
        if (max_coordinate(hull) + max_coordinate(nozzle) > Sequential::SEQ_CLIPPER_MAX_COORDINATE)
        {
            return {};
        }
    }

    // Both polygons are convex, so their Minkowski sum is the convex hull of the sums of their
    // points.
    Domain::Polygons sums;
    for (const Domain::Polygon& nozzle : shape.nozzle_polygons) {
        Domain::Points points;
        points.reserve(hull.points.size() * nozzle.points.size());
        for (const Domain::Point& hull_point : hull.points) {
            for (const Domain::Point& nozzle_point : nozzle.points) {
                points.emplace_back(hull_point + nozzle_point);
            }
        }
        sums.emplace_back(Algorithms::Geometry::convex_hull(std::move(points)));
    }
    return Algorithms::ClipperUtils::union_(sums);
}

Domain::Polygons sequential_clearance_outline(
    const Domain::ModelInstance& instance,
    const SequentialClearanceShape& shape
)
{
    if (shape.nozzle_boxes.empty()) {
        return sequential_clearance_outline(sequential_clearance_hull(instance), shape);
    }
    // The hull at the nozzle level, then above each box, from one pass over the mesh.
    std::vector<Domain::coord_t> heights{0};
    for (const SequentialGantrySlice& box : shape.nozzle_boxes) {
        heights.push_back(box.height);
    }
    const std::vector<Domain::Polygon> hulls = sequential_clearance_hulls(instance, heights);
    Domain::Polygons outline                 = sequential_clearance_outline(hulls.front(), shape);
    if (outline.empty()) {
        return {};
    }
    for (std::size_t i = 0; i < shape.nozzle_boxes.size(); ++i) {
        const Domain::Polygon& hull = hulls[i + 1];
        Domain::Polygons zone = sequential_gantry_zone(hull, shape.nozzle_boxes[i], shape.plate);
        if (zone.empty() && !hull.points.empty()) {
            // The check rejects the object; as for the nozzle, show the zone of its hull: its
            // bounding rectangle swept by the box, within the range of the coordinates.
            zone = sequential_clearance_outline(
                Algorithms::BoundingBox::to_polygon(Algorithms::Polygon::get_extents(hull)),
                SequentialClearanceShape{
                    .nozzle_polygons = shape.nozzle_boxes[i].polygons,
                    .plate           = shape.plate,
                }
            );
            if (zone.empty()) {
                return {};
            }
        }
        std::ranges::move(zone, std::back_inserter(outline));
    }
    return Algorithms::ClipperUtils::union_(outline);
}

Domain::Polygons sequential_gantry_zone(
    const Domain::Polygon& hull,
    const SequentialGantrySlice& slice,
    const Domain::Polygon& plate
)
{
    if (hull.points.empty() || slice.polygons.empty()) {
        return {};
    }

    // The check prepares the hull of each slice in the same way, whatever its height, so the slice
    // is given to calc_NozzleUnreachableZone() as the only one, at the height of the nozzle, with
    // its type.
    Sequential::PrinterGeometry printer_geometry;
    printer_geometry.plate = plate;
    (slice.box ? printer_geometry.box_heights : printer_geometry.convex_heights).insert(0);
    printer_geometry.extruder_slices = {{0, slice.polygons}};
    try {
        const Sequential::SolverConfiguration solver_configuration(printer_geometry);
        const std::vector<Domain::Polygon> zone =
            Sequential::calc_NozzleUnreachableZone(solver_configuration, printer_geometry, hull);
        return Algorithms::ClipperUtils::union_(Domain::Polygons(zone.begin(), zone.end()));
    } catch (const Sequential::ObjectTooLargeException&) {
        // The check rejects the object; the nozzle-level outline shows the zone of its hull.
    }
    return {};
}

} // namespace Slic3r
