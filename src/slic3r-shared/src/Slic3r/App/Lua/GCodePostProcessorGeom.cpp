#include "GCodePostProcessorModules.hpp"
#include "LuaArguments.hpp"

#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "libslic3r/Geometry/ArcFit.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace Slic3r::App::Lua {

namespace {

using Biz::Lua::LuaEngine;
using Biz::Lua::LuaException;
namespace ClipperUtils = Biz::Algorithms::ClipperUtils;

// The farthest a miter of geom.offset() may reach from the origin in mm, in the range of the
// 32-bit scaled coordinates of Clipper with a margin.
constexpr double GEOM_OFFSET_REACH{2 * GEOM_MAX_COORDINATE};

// The largest absolute coordinate of the polygons in mm.
double max_abs_coordinate(const Domain::Polygons& polygons)
{
    double result{0.};
    for (const Domain::Polygon& polygon : polygons) {
        for (const Domain::Point& point : polygon.points) {
            result = std::max({result, std::abs(double(point.x())), std::abs(double(point.y()))});
        }
    }
    return result * Domain::SCALING_FACTOR;
}

// Points read or written between two polls of cancellation and deadline.
constexpr size_t POLL_POINTS{4096};
// Points of the input of one call of the arc fitting; longer inputs are fitted in pieces, so
// the run can be stopped between them.
constexpr size_t ARC_FIT_CHUNK{4096};

/**
 * @brief Reads and writes the points of one call, polling the run and counting the points.
 */
class Points
{
public:
    explicit Points(LuaEngine& engine) : m_engine(engine) {}

    sol::state_view lua() const
    {
        return sol::state_view{m_engine.state().lua_state()};
    }

    // Counts one point read or written.
    void count()
    {
        if (++m_count > GEOM_MAX_POINTS) {
            throw LuaException{
                fmt::format("geom: more than {} points in one call", GEOM_MAX_POINTS)
            };
        }
        if (m_count % POLL_POINTS == 0) {
            m_engine.throw_if_aborted();
        }
    }

    static double coordinate(const sol::object& value, const char* name)
    {
        const double v{number_arg(value, fmt::format("The coordinate {}", name))};
        if (!std::isfinite(v) || std::abs(v) > GEOM_MAX_COORDINATE) {
            throw LuaException{fmt::format(
                "The coordinate {} must be a number from -{} to {}",
                name,
                GEOM_MAX_COORDINATE,
                GEOM_MAX_COORDINATE
            )};
        }
        return v;
    }

    // A point {x = .., y = ..} in mm; tables of the plugin are read with raw access.
    std::pair<double, double> read_mm(const sol::object& object)
    {
        count();
        const sol::table point{table_arg(object, "A point")};
        return {
            coordinate(point.raw_get<sol::object>("x"), "x"),
            coordinate(point.raw_get<sol::object>("y"), "y"),
        };
    }

    Domain::Point read(const sol::object& object)
    {
        const auto [x, y] = read_mm(object);
        return {to_scaled(x), to_scaled(y)};
    }

    Domain::Points read_points(const sol::object& object, const char* what)
    {
        const sol::table table{table_arg(object, what)};
        const size_t size{raw_length(table)};
        Domain::Points points;
        points.reserve(std::min(size, GEOM_MAX_POINTS));
        for (size_t i = 1; i <= size; ++i) {
            points.push_back(read(table.raw_get<sol::object>(i)));
        }
        return points;
    }

    Domain::Polygons read_polygons(const sol::object& object, const char* what)
    {
        const sol::table table{table_arg(object, what)};
        const size_t size{raw_length(table)};
        Domain::Polygons polygons;
        for (size_t i = 1; i <= size; ++i) {
            Domain::Points points{read_points(table.raw_get<sol::object>(i), "A polygon")};
            if (points.size() < 3) {
                throw LuaException{fmt::format("Polygon {} has fewer than 3 points", i)};
            }
            polygons.emplace_back(std::move(points));
        }
        return polygons;
    }

    sol::table point_mm(const double x, const double y)
    {
        count();
        sol::table point{lua().create_table(0, 2)};
        point.raw_set("x", x);
        point.raw_set("y", y);
        return point;
    }

    sol::table point(const Domain::Point& p)
    {
        return point_mm(to_mm(p.x()), to_mm(p.y()));
    }

    sol::table points(const Domain::Points& points)
    {
        sol::table table{lua().create_table(int(std::min<size_t>(points.size(), 1 << 20)), 0)};
        for (size_t i = 0; i < points.size(); ++i) {
            table.raw_set(i + 1, point(points[i]));
        }
        return table;
    }

    sol::table polygons(const Domain::Polygons& polygons)
    {
        sol::table table{lua().create_table(int(std::min<size_t>(polygons.size(), 1 << 20)), 0)};
        for (size_t i = 0; i < polygons.size(); ++i) {
            table.raw_set(i + 1, points(polygons[i].points));
        }
        return table;
    }

    static Domain::Point::Scalar to_scaled(const double mm)
    {
        return static_cast<Domain::Point::Scalar>(std::llround(mm / Domain::SCALING_FACTOR));
    }

    static double to_mm(const double scaled)
    {
        return scaled * Domain::SCALING_FACTOR;
    }

private:
    LuaEngine& m_engine;
    size_t m_count{0};
};

// A positive length in mm up to the coordinate range (a tolerance or a step).
double length_arg(const sol::object& value, const char* what)
{
    const double v{number_arg(value, what)};
    if (!std::isfinite(v) || v <= 0. || v > GEOM_MAX_COORDINATE) {
        throw LuaException{fmt::format(
            "{} must be a number greater than 0 and at most {}",
            what,
            GEOM_MAX_COORDINATE
        )};
    }
    return v;
}

sol::object
arc_fit(LuaEngine& engine, const sol::object& points_object, const sol::object& tolerance_object)
{
    Points io{engine};
    const Domain::Points points{io.read_points(points_object, "The points")};
    const double tolerance{length_arg(tolerance_object, "The tolerance")};
    sol::table segments{io.lua().create_table()};
    lua_Integer count{0};
    // The pieces share their end points.
    for (size_t begin = 0; begin + 1 < points.size(); begin += ARC_FIT_CHUNK - 1) {
        engine.throw_if_aborted();
        const size_t end{std::min(points.size(), begin + ARC_FIT_CHUNK)};
        const Domain::Points chunk(points.begin() + begin, points.begin() + end);
        Domain::Point from{chunk.front()};
        for (const Geometry::ArcFitSegment& fitted :
             Geometry::fit_arcs(chunk, tolerance / Domain::SCALING_FACTOR))
        {
            sol::table segment{io.lua().create_table(0, 6)};
            segment.raw_set("from", io.point(from));
            segment.raw_set("to", io.point(fitted.end));
            if (fitted.radius > 0.) {
                segment.raw_set("type", "arc");
                segment.raw_set(
                    "center",
                    io.point_mm(Points::to_mm(fitted.center.x()), Points::to_mm(fitted.center.y()))
                );
                segment.raw_set("radius", Points::to_mm(fitted.radius));
                segment.raw_set("ccw", fitted.ccw);
            } else {
                segment.raw_set("type", "line");
            }
            segments.raw_set(++count, segment);
            from = fitted.end;
        }
    }
    return segments;
}

// Points at every `step` along a polyline, its first and last points included. The positions are
// computed on the scaled points with operations the compilers cannot fuse (no multiply-add), so
// the result is the same on every platform.
sol::object
resample(LuaEngine& engine, const sol::object& polyline_object, const sol::object& step_object)
{
    Points io{engine};
    const Domain::Points points{io.read_points(polyline_object, "The polyline")};
    const double step{length_arg(step_object, "The step") / Domain::SCALING_FACTOR};
    sol::table result{io.lua().create_table()};
    if (points.empty()) {
        return result;
    }
    lua_Integer count{0};
    result.raw_set(++count, io.point(points.front()));
    // The distance along the polyline from the last point written.
    double travelled{0.};
    for (size_t i = 1; i < points.size(); ++i) {
        const Domain::Point& from{points[i - 1]};
        const int64_t dx{int64_t(points[i].x()) - from.x()};
        const int64_t dy{int64_t(points[i].y()) - from.y()};
        const double length{std::sqrt(double(dx * dx + dy * dy))};
        // The distance along this segment of the next point.
        double at{step - travelled};
        while (at < length) {
            result.raw_set(
                ++count,
                io.point(
                    Domain::Point{
                        from.x() + Domain::Point::Scalar(std::llround(double(dx) * at / length)),
                        from.y() + Domain::Point::Scalar(std::llround(double(dy) * at / length)),
                    }
                )
            );
            at += step;
        }
        travelled = length - (at - step);
    }
    if (points.size() > 1 && travelled > 0.) {
        result.raw_set(++count, io.point(points.back()));
    }
    return result;
}

sol::object bbox(LuaEngine& engine, const sol::object& points_object)
{
    Points io{engine};
    const sol::table points{table_arg(points_object, "The points")};
    const size_t size{raw_length(points)};
    if (size == 0) {
        return sol::make_object(io.lua(), sol::lua_nil);
    }
    double min_x{std::numeric_limits<double>::max()};
    double min_y{min_x};
    double max_x{std::numeric_limits<double>::lowest()};
    double max_y{max_x};
    for (size_t i = 1; i <= size; ++i) {
        const auto [x, y] = io.read_mm(points.raw_get<sol::object>(i));
        min_x             = std::min(min_x, x);
        min_y             = std::min(min_y, y);
        max_x             = std::max(max_x, x);
        max_y             = std::max(max_y, y);
    }
    sol::table box{io.lua().create_table(0, 2)};
    box.raw_set("min", io.point_mm(min_x, min_y));
    box.raw_set("max", io.point_mm(max_x, max_y));
    return box;
}

template <typename Function>
void set_function(LuaEngine& engine, sol::table& module, const char* name, Function&& function)
{
    module.raw_set(
        name,
        engine.guard(
            sol::make_object(
                sol::state_view{engine.state().lua_state()},
                sol::as_function(std::forward<Function>(function))
            )
        )
    );
}

} // namespace

void register_geom_module(LuaEngine& engine)
{
    sol::state_view lua{engine.state().lua_state()};
    sol::table module{lua.create_table()};
    set_function(
        engine,
        module,
        "arc_fit",
        [&engine](const sol::object& points, const sol::object& tolerance)
        { return arc_fit(engine, points, tolerance); }
    );
    set_function(
        engine,
        module,
        "resample",
        [&engine](const sol::object& polyline, const sol::object& step)
        { return resample(engine, polyline, step); }
    );
    set_function(
        engine,
        module,
        "bbox",
        [&engine](const sol::object& points) { return bbox(engine, points); }
    );
    set_function(
        engine,
        module,
        "convex_hull",
        [&engine](const sol::object& points_object)
        {
            Points io{engine};
            Domain::Points points{io.read_points(points_object, "The points")};
            return io.points(Biz::Algorithms::Geometry::convex_hull(std::move(points)).points);
        }
    );
    set_function(
        engine,
        module,
        "offset",
        [&engine](const sol::object& polygons_object, const sol::object& delta_object)
        {
            Points io{engine};
            const Domain::Polygons polygons{io.read_polygons(polygons_object, "The polygons")};
            const double delta{number_arg(delta_object, "The offset")};
            if (!std::isfinite(delta) || std::abs(delta) > GEOM_MAX_COORDINATE) {
                throw LuaException{fmt::format(
                    "The offset must be a number from -{} to {}",
                    GEOM_MAX_COORDINATE,
                    GEOM_MAX_COORDINATE
                )};
            }
            engine.throw_if_aborted();
            // The input has the non-zero fill rule: its area is resolved first, so neither the
            // orientation of the rings nor how they split the area changes the result.
            const Domain::ExPolygons area{ClipperUtils::union_ex(polygons)};
            engine.throw_if_aborted();
            if (delta == 0.) {
                return io.polygons(Biz::Algorithms::ExPolygon::to_polygons(area));
            }
            // A miter reaches at most the miter limit times the offset from its corner: refused
            // when that could leave the range of the scaled coordinates. A positive offset grows
            // the outer contours, a negative one the holes. Shrinking an area without holes is not
            // checked: Clipper puts miters on the reflex corners of a shrinking contour, which can
            // reach beyond it (with offsets above about 380 mm next to the coordinate limit), but
            // they are cut away and no wrong result of it is known.
            const bool has_holes{std::ranges::any_of(
                area,
                [](const Domain::ExPolygon& expolygon) { return !expolygon.holes.empty(); }
            )};
            const double growth{delta > 0. || has_holes ? std::abs(delta) : 0.};
            const double reach{
                max_abs_coordinate(polygons) + growth * ClipperUtils::DefaultMiterLimit
            };
            if (reach > GEOM_OFFSET_REACH) {
                throw LuaException{fmt::format(
                    "geom.offset(): the result could leave the coordinate range of {} mm",
                    GEOM_MAX_COORDINATE
                )};
            }
            const Domain::Polygons result{
                ClipperUtils::offset(area, float(delta / Domain::SCALING_FACTOR))
            };
            if (max_abs_coordinate(result) > GEOM_MAX_COORDINATE) {
                throw LuaException{fmt::format(
                    "geom.offset(): the result leaves the coordinate range of {} mm",
                    GEOM_MAX_COORDINATE
                )};
            }
            return io.polygons(result);
        }
    );
    set_function(
        engine,
        module,
        "union",
        [&engine](const sol::object& subject_object, const sol::object& other_object)
        {
            Points io{engine};
            Domain::Polygons subject{io.read_polygons(subject_object, "The polygons")};
            if (!is_nil(other_object)) {
                Domain::Polygons other{io.read_polygons(other_object, "The polygons")};
                subject.insert(subject.end(), other.begin(), other.end());
            }
            engine.throw_if_aborted();
            return io.polygons(ClipperUtils::union_(subject));
        }
    );
    set_function(
        engine,
        module,
        "intersection",
        [&engine](const sol::object& subject_object, const sol::object& clip_object)
        {
            Points io{engine};
            const Domain::Polygons subject{io.read_polygons(subject_object, "The subject")};
            const Domain::Polygons clip{io.read_polygons(clip_object, "The clip polygons")};
            engine.throw_if_aborted();
            return io.polygons(ClipperUtils::intersection(subject, clip));
        }
    );
    set_function(
        engine,
        module,
        "diff",
        [&engine](const sol::object& subject_object, const sol::object& clip_object)
        {
            Points io{engine};
            const Domain::Polygons subject{io.read_polygons(subject_object, "The subject")};
            const Domain::Polygons clip{io.read_polygons(clip_object, "The clip polygons")};
            engine.throw_if_aborted();
            return io.polygons(ClipperUtils::diff(subject, clip));
        }
    );
    engine.globals().raw_set("geom", module);
}

} // namespace Slic3r::App::Lua
