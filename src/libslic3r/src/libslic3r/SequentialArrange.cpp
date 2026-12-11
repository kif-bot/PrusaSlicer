#include "libslic3r/SequentialArrange.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>

#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Log.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/SequentialPrint.hpp"

namespace Slic3r {

namespace {

struct CanceledException
{};

// The printable instances grouped by object, in the order of the object; the objects sorted by
// the id of their first instance.
std::vector<const Domain::ModelInstance*>
group_by_object(const std::vector<const Domain::ModelInstance*>& instances)
{
    const std::set<const Domain::ModelInstance*> requested(instances.begin(), instances.end());
    std::map<std::size_t, std::vector<const Domain::ModelInstance*>> groups;
    std::set<const Domain::ModelObject*> visited;
    for (const Domain::ModelInstance* instance : instances) {
        const Domain::ModelObject* object = instance->get_object();
        if (!visited.insert(object).second) {
            continue;
        }
        std::vector<const Domain::ModelInstance*> group;
        for (const Domain::ModelInstance* object_instance : object->instances) {
            if (object_instance->printable && requested.contains(object_instance)) {
                group.push_back(object_instance);
            }
        }
        if (!group.empty()) {
            groups.emplace(group.front()->id().id, std::move(group));
        }
    }

    std::vector<const Domain::ModelInstance*> result;
    for (const auto& [id, group] : groups) {
        result.insert(result.end(), group.begin(), group.end());
    }
    return result;
}

// Whether @p value, a coordinate rounded in double, fits coord_t.
bool fits_coord(const double value)
{
    return value >= double(std::numeric_limits<coord_t>::min())
        && value <= double(std::numeric_limits<coord_t>::max());
}

// @p polygon rotated about its origin by @p angle, computed as MultiPoint::rotate() does, or nothing
// when a rotated vertex leaves coord_t: a polygon far from the origin of its mesh.
std::optional<Polygon> rotated_polygon(const Polygon& polygon, const double angle)
{
    const double c{std::cos(angle)};
    const double s{std::sin(angle)};
    Polygon rotated;
    rotated.points.reserve(polygon.points.size());
    for (const Point& point : polygon.points) {
        const double x{std::round(c * double(point.x()) - s * double(point.y()))};
        const double y{std::round(c * double(point.y()) + s * double(point.x()))};
        if (!fits_coord(x) || !fits_coord(y)) {
            return std::nullopt;
        }
        rotated.points.emplace_back(coord_t(x), coord_t(y));
    }
    return rotated;
}

// The outline @p polygon grown by @p delta, as offset_sequential_outline() grows it, or nothing when
// the grown outline leaves coord_t. Clipper takes coordinates within
// Sequential::SEQ_CLIPPER_MAX_COORDINATE: an outline beyond it, far from the origin of its mesh, is
// grown moved to about the origin and moved back.
std::optional<Polygon> grown_outline(const Polygon& polygon, const float delta)
{
    const BoundingBox box{get_extents(polygon)};
    // The miter limit bounds how far the offset moves a vertex.
    const int64_t reach{
        int64_t(std::ceil(Biz::Algorithms::ClipperUtils::DefaultMiterLimit * delta)) + 1
    };
    const auto max_coordinate{
        [](const BoundingBox& b)
        {
            return std::max(
                {-int64_t{b.min.x()}, -int64_t{b.min.y()}, int64_t{b.max.x()}, int64_t{b.max.y()}}
            );
        }
    };
    if (max_coordinate(box) + reach <= Sequential::SEQ_CLIPPER_MAX_COORDINATE) {
        const Polygons grown{offset_sequential_outline(polygon, delta)};
        return grown.empty() ? polygon : grown.front();
    }
    const Point center{
        coord_t((int64_t{box.min.x()} + box.max.x()) / 2),
        coord_t((int64_t{box.min.y()} + box.max.y()) / 2)
    };
    Polygon moved{polygon};
    moved.translate(-center);
    if (max_coordinate(get_extents(moved)) + reach > Sequential::SEQ_CLIPPER_MAX_COORDINATE) {
        return std::nullopt;
    }
    const Polygons grown{offset_sequential_outline(moved, delta)};
    if (grown.empty()) {
        return polygon;
    }
    Polygon out;
    for (const Point& point : grown.front().points) {
        const int64_t x{int64_t{point.x()} + center.x()};
        const int64_t y{int64_t{point.y()} + center.y()};
        if (!fits_coord(double(x)) || !fits_coord(double(y))) {
            return std::nullopt;
        }
        out.points.emplace_back(coord_t(x), coord_t(y));
    }
    return out;
}

// Whether every position at which the solver can place @p object on @p plate (its polygons within
// the box of the plate), as an offset of the origin of its mesh, fits coord_t.
bool carries_back(const Sequential::ObjectToPrint& object, const BoundingBox& plate)
{
    bool empty{true};
    int64_t min_x{}, min_y{}, max_x{}, max_y{};
    for (const auto& [height, polygon] : object.pgns_at_height) {
        for (const Point& point : polygon.points) {
            min_x = empty ? point.x() : std::min(min_x, int64_t{point.x()});
            min_y = empty ? point.y() : std::min(min_y, int64_t{point.y()});
            max_x = empty ? point.x() : std::max(max_x, int64_t{point.x()});
            max_y = empty ? point.y() : std::max(max_y, int64_t{point.y()});
            empty = false;
        }
    }
    return std::ranges::all_of(
        std::initializer_list<int64_t>{
            plate.min.x() - min_x,
            plate.max.x() - max_x,
            plate.min.y() - min_y,
            plate.max.y() - max_y
        },
        [](const int64_t position) { return fits_coord(double(position)); }
    );
}

// Rotations around Z, other than none, at which the bounding box of the footprint of @p object fits
// into @p plate, the roomiest first. A rotation that takes the footprint out of coord_t does not
// fit.
std::vector<double>
fitting_rotations(const Sequential::ObjectToPrint& object, const BoundingBox& plate)
{
    if (object.pgns_at_height.empty() || object.pgns_at_height.front().second.empty()) {
        return {};
    }
    const Polygon& footprint{object.pgns_at_height.front().second};

    // Each edge of the convex hull along X (the minimal bounding box is among these), and a sweep
    // by one degree for the diagonal fits.
    std::vector<double> angles;
    for (std::size_t i{}; i < footprint.points.size(); ++i) {
        const Point edge{footprint.points[(i + 1) % footprint.points.size()] - footprint.points[i]};
        const double angle{-std::atan2(double(edge.y()), double(edge.x()))};
        angles.push_back(angle);
        angles.push_back(angle + M_PI / 2.);
    }
    for (int degrees{1}; degrees < 180; ++degrees) {
        angles.push_back(degrees * M_PI / 180.);
    }

    const double plate_x{unscaled(plate.max.x() - plate.min.x())};
    const double plate_y{unscaled(plate.max.y() - plate.min.y())};
    std::vector<std::pair<double, double>> fitting;
    for (double angle : angles) {
        angle = std::fmod(angle + 2. * M_PI, M_PI);
        if (std::abs(angle) < 1e-6 || std::abs(angle - M_PI) < 1e-6) {
            continue;
        }
        const std::optional<Polygon> rotated{rotated_polygon(footprint, angle)};
        if (!rotated.has_value()) {
            continue;
        }
        const BoundingBox box{get_extents(*rotated)};
        const double room{std::min(
            plate_x - unscaled(box.max.x() - box.min.x()),
            plate_y - unscaled(box.max.y() - box.min.y())
        )};
        if (room >= 0.) {
            fitting.emplace_back(room, angle);
        }
    }
    std::ranges::sort(fitting, std::greater{});
    std::vector<double> out;
    for (const auto& [room, angle] : fitting) {
        if (std::ranges::none_of(out, [&](const double a) { return std::abs(a - angle) < 1e-3; })) {
            out.push_back(angle);
        }
    }
    return out;
}

} // namespace

std::vector<Sequential::ObjectToPrint> sequential_arrange_input(
    const std::vector<const Domain::ModelInstance*>& instances,
    const Sequential::PrinterGeometry& printer_geometry
)
{
    return sequential_objects_to_print(group_by_object(instances), printer_geometry);
}

SequentialArrangeResult sequential_arrange(
    const std::vector<Sequential::ObjectToPrint>& objects,
    const Sequential::PrinterGeometry& printer_geometry,
    const SequentialArrangeOptions& options,
    const std::function<void(int)>& progress,
    const std::function<bool()>& canceled
)
{
    SequentialArrangeResult result;
    if (objects.empty()) {
        return result;
    }
    if (canceled()) {
        result.status = SequentialArrangeStatus::Canceled;
        return result;
    }

    Sequential::PrinterGeometry geometry{printer_geometry};
    if (options.bed_margin > 0.) {
        const Polygons plate = offset(geometry.plate, -float(scaled(options.bed_margin)));
        if (plate.empty()) {
            result.status = SequentialArrangeStatus::ObjectTooLarge;
            return result;
        }
        geometry.plate = plate.front();
    }

    // The objects as placed: rotated, without the spacing.
    std::vector<Sequential::ObjectToPrint> placed{objects};
    std::vector<double> rotations(objects.size(), 0.);
    // The polygons of @p object rotated by @p rotation and grown by @p delta; an object out of
    // coord_t that way is out of the range of the solver.
    const auto rotate_and_grow{
        [](Sequential::ObjectToPrint& object, const double rotation, const float delta)
        {
            for (auto& [height, polygon] : object.pgns_at_height) {
                std::optional<Polygon> changed{
                    rotation == 0. ?
                        std::optional<Polygon>{polygon} :
                        rotated_polygon(polygon, rotation)
                };
                if (changed.has_value() && delta > 0.f && !changed->empty()) {
                    changed = grown_outline(*changed, delta);
                }
                if (!changed.has_value()) {
                    throw Sequential::ObjectOutOfRangeException(object.id);
                }
                polygon = std::move(*changed);
            }
        }
    };
    const auto solver_object{
        [&](const std::size_t index, const double rotation)
        {
            Sequential::ObjectToPrint object{placed[index]};
            rotate_and_grow(
                object,
                rotation,
                options.spacing > 0. ? float(scaled(options.spacing / 2.)) : 0.f
            );
            return object;
        }
    };
    const auto solver_objects{
        [&]()
        {
            std::vector<Sequential::ObjectToPrint> out;
            for (std::size_t i{}; i < placed.size(); ++i) {
                out.push_back(solver_object(i, 0.));
            }
            return out;
        }
    };

    std::vector<Sequential::ScheduledPlate> plates;
    try {
        const Sequential::SolverConfiguration solver_configuration(geometry);
        const auto schedule{
            [&](const std::vector<Sequential::ObjectToPrint>& input)
            {
                return Sequential::schedule_ObjectsForSequentialPrint(
                    solver_configuration,
                    geometry,
                    input,
                    [&](const int percent)
                    {
                        progress(std::clamp(percent, 0, 100));
                        if (canceled()) {
                            // The solver has no other way to stop.
                            throw CanceledException{};
                        }
                    }
                );
            }
        };
        if (options.allow_rotations) {
            // Rotate the objects that cannot share a plate with others as they are to a rotation
            // at which they can, so that the solver can place them with the others (which it may
            // or may not do). Failing that, such an object goes alone on a plate, rotated only if
            // it does not fit alone as it is. The instances of an object have the same footprint
            // unless rotated differently: the search is done once per distinct footprint.
            const auto check_canceled{
                [&]()
                {
                    if (canceled()) {
                        throw CanceledException{};
                    }
                }
            };
            // Fitting also means that wherever the solver places the object on the plate, its
            // position fits coord_t: an object far from the origin of its mesh may fit only at
            // another rotation.
            const auto fits_shared{
                [&](const std::size_t index, const double rotation)
                {
                    check_canceled();
                    try {
                        const Sequential::ObjectToPrint object{solver_object(index, rotation)};
                        return carries_back(object, get_extents(geometry.plate))
                            && Sequential::
                                check_ObjectFitsSharedPlate(solver_configuration, geometry, object);
                    } catch (const Sequential::ObjectOutOfRangeException&) {
                        return false;
                    }
                }
            };
            const auto fits_alone{
                [&](const std::size_t index, const double rotation)
                {
                    check_canceled();
                    try {
                        Sequential::ObjectToPrint object{solver_object(index, rotation)};
                        object.glued_to_next = false;
                        Sequential::schedule_ObjectsForSequentialPrint(
                            solver_configuration,
                            geometry,
                            {object},
                            [](int) {}
                        );
                    } catch (const Sequential::ObjectTooLargeException&) {
                        return false;
                    }
                    return true;
                }
            };
            // The rotation found for each footprint searched so far.
            std::vector<std::pair<decltype(placed[0].pgns_at_height), double>> searched;
            for (std::size_t i{}; i < placed.size(); ++i) {
                check_canceled();
                const auto known{std::ranges::find_if(
                    searched,
                    [&](const auto& entry) { return entry.first == placed[i].pgns_at_height; }
                )};
                double chosen{0.};
                if (known != searched.end()) {
                    chosen = known->second;
                } else {
                    if (!fits_shared(i, 0.)) {
                        const std::vector<double> candidates{
                            fitting_rotations(placed[i], get_extents(geometry.plate))
                        };
                        auto rotation{std::ranges::find_if(
                            candidates,
                            [&](const double r) { return fits_shared(i, r); }
                        )};
                        if (rotation == candidates.end() && !fits_alone(i, 0.)) {
                            rotation = std::ranges::find_if(
                                candidates,
                                [&](const double r) { return fits_alone(i, r); }
                            );
                        }
                        // Else as it is: alone on a plate, or too large for the arrange below.
                        if (rotation != candidates.end()) {
                            chosen = *rotation;
                        }
                    }
                    searched.emplace_back(placed[i].pgns_at_height, chosen);
                }
                if (chosen != 0.) {
                    rotations[i] = chosen;
                    rotate_and_grow(placed[i], chosen, 0.f);
                }
            }
        }
        plates = schedule(solver_objects());
    } catch (const CanceledException&) {
        result.status = SequentialArrangeStatus::Canceled;
        return result;
    } catch (const Sequential::ObjectOutOfRangeException& error) {
        result.status                   = SequentialArrangeStatus::ObjectOutOfRange;
        result.error                    = error.what();
        result.out_of_range_instance_id = std::size_t(error.object_id);
        return result;
    } catch (const Sequential::ObjectTooLargeException& error) {
        result.status = SequentialArrangeStatus::ObjectTooLarge;
        result.error  = error.what();
        return result;
    } catch (const std::exception& error) {
        SPDLOG_ERROR("The sequential arrange failed: {}", error.what());
        result.status = SequentialArrangeStatus::Failed;
        result.error  = error.what();
        return result;
    }

    std::map<int, std::size_t> index_of_id;
    for (std::size_t i{}; i < placed.size(); ++i) {
        index_of_id.emplace(placed[i].id, i);
    }

    // The solver sees a custom bed as its bounding rectangle.
    Polygons bed;
    if (!options.bed_contour.empty()) {
        Polygon contour;
        for (const Domain::Vec2d& point : options.bed_contour) {
            contour.points.emplace_back(scaled(point));
        }
        bed = options.bed_margin > 0. ?
            offset(contour, -float(scaled(options.bed_margin))) :
            Polygons{contour};
    }

    for (const Sequential::ScheduledPlate& plate : plates) {
        for (const Sequential::ScheduledObject& object : plate.scheduled_objects) {
            const std::size_t index{index_of_id.at(object.id)};
            if (!options.bed_contour.empty() && !placed[index].pgns_at_height.empty()) {
                Polygon footprint{placed[index].pgns_at_height.front().second};
                footprint.translate(Point{object.x, object.y});
                if (std::abs(Biz::Algorithms::Polygon::area(diff(Polygons{footprint}, bed)))
                    > sqr(double(scaled(0.1))))
                {
                    result        = SequentialArrangeResult{};
                    result.status = SequentialArrangeStatus::OutsideBed;
                    return result;
                }
            }
            result.placements.push_back(
                SequentialArrangePlacement{
                    std::size_t(object.id),
                    result.bed_count,
                    Domain::Vec2d{
                        Biz::Algorithms::Scaling::unscaled(object.x),
                        Biz::Algorithms::Scaling::unscaled(object.y)
                    },
                    rotations[index]
                }
            );
        }
        ++result.bed_count;
    }
    return result;
}

} // namespace Slic3r
