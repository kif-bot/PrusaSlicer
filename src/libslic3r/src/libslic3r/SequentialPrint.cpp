#include "SequentialPrint.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

#include <boost/algorithm/string/replace.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/regex.hpp>

#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Polyline.hpp"
#include "libslic3r/BuildVolume.hpp"
#include "libslic3r/ConfigViews.hpp"
#include "libslic3r/Utils.hpp"

namespace Slic3r {

using namespace Slic3r::Biz;

namespace {

enum class ShapeType
{
    Box,
    Convex
};

struct ExtruderSlice
{
    coord_t height;
    ShapeType shape_type;
    std::vector<Polygon> polygons;
};

// "x1,y1; x2,y2; ..." in millimetres.
Polygon parse_polygon(std::string text)
{
    boost::replace_all(text, ";", " ");
    boost::replace_all(text, ",", " ");
    std::stringstream stream(text);
    Polygon polygon;
    while (stream) {
        double x = 0.;
        double y = 0.;
        stream >> x >> y;
        if (stream) {
            polygon.points.emplace_back(scaled(Vec2d(x, y)));
        }
    }
    return polygon;
}

bool
printer_model_matches(const boost::property_tree::ptree& printer, const std::string& printer_model)
{
    if (const auto models = printer.get_child_optional("printer_models")) {
        for (const auto& model : *models) {
            if (model.second.data() == printer_model) {
                return true;
            }
        }
    }
    return false;
}

bool
printer_notes_match(const boost::property_tree::ptree& printer, const std::string& printer_notes)
{
    const auto regex = printer.get_optional<std::string>("printer_notes_regex");
    return regex.has_value() && boost::regex_match(printer_notes, boost::regex(*regex));
}

// The entry of the gantry data for the printer: the printer model decides, the printer notes
// only when no entry lists the model.
const boost::property_tree::ptree* find_printer_entry(
    const boost::property_tree::ptree& printers,
    const std::string& printer_model,
    const std::string& printer_notes
)
{
    if (!printer_model.empty()) {
        for (const auto& printer : printers) {
            if (printer_model_matches(printer.second, printer_model)) {
                return &printer.second;
            }
        }
    }
    if (!printer_notes.empty()) {
        for (const auto& printer : printers) {
            if (printer_notes_match(printer.second, printer_notes)) {
                return &printer.second;
            }
        }
    }
    return nullptr;
}

// The slices of the first entry of the gantry data matching the printer, nothing without a match
// or when the data cannot be read.
std::vector<ExtruderSlice>
read_extruder_slices(const std::string& printer_model, const std::string& printer_notes)
{
    if (printer_model.empty() && printer_notes.empty()) {
        return {};
    }
    try {
        const std::string path = resources_dir() + "/data/printer_gantries/geometries.json";
        boost::nowide::ifstream in(path);
        if (!in) {
            SPDLOG_ERROR("The printer gantry geometries were not found: {}", path);
            return {};
        }
        boost::property_tree::ptree tree;
        boost::property_tree::read_json(in, tree);
        const boost::property_tree::ptree* printer =
            find_printer_entry(tree.get_child("printers"), printer_model, printer_notes);
        if (printer != nullptr) {
            std::vector<ExtruderSlice> slices;
            for (const auto& slice_node : printer->get_child("slices")) {
                ExtruderSlice slice;
                slice.height     = scaled(slice_node.second.get<double>("height"));
                slice.shape_type = slice_node.second.get<std::string>("type") == "box" ?
                    ShapeType::Box :
                    ShapeType::Convex;
                for (const auto& polygon_node : slice_node.second.get_child("polygons")) {
                    Polygon polygon = parse_polygon(polygon_node.second.data());
                    if (!polygon.points.empty()) {
                        slice.polygons.emplace_back(std::move(polygon));
                    }
                }
                slices.emplace_back(std::move(slice));
            }
            return slices;
        }
    } catch (const std::exception& error) {
        // Malformed data or a malformed regular expression: use the generic model.
        SPDLOG_ERROR("Cannot read the printer gantry geometries: {}", error.what());
    }
    return {};
}

} // namespace

std::vector<Polygon> sequential_gantry_nozzle_polygons(
    const std::string& printer_model,
    const std::string& printer_notes
)
{
    const std::vector<ExtruderSlice> slices = read_extruder_slices(printer_model, printer_notes);
    const ExtruderSlice* nozzle             = nullptr;
    for (const ExtruderSlice& slice : slices) {
        if (slice.shape_type == ShapeType::Convex
            && (nozzle == nullptr || slice.height < nozzle->height))
        {
            nozzle = &slice;
        }
    }
    if (nozzle == nullptr) {
        return {};
    }
    // Several slices at the lowest height are all part of the extruder, as in printer_geometry().
    std::vector<Polygon> polygons;
    for (const ExtruderSlice& slice : slices) {
        if (slice.shape_type == ShapeType::Convex && slice.height == nozzle->height) {
            polygons.insert(polygons.end(), slice.polygons.begin(), slice.polygons.end());
        }
    }
    return polygons;
}

bool sequential_printer_has_gantry_model(
    const std::string& printer_model,
    const std::string& printer_notes
)
{
    // The condition of printer_geometry() for its generic model.
    return !read_extruder_slices(printer_model, printer_notes).empty();
}

Domain::coord_t sequential_generic_gantry_height(const double clearance_height)
{
    return scaled(std::max(0.1, clearance_height));
}

namespace {

Sequential::PrinterGeometry printer_geometry(
    const std::vector<Vec2d>& bed_shape,
    const std::string& printer_model,
    const std::string& printer_notes,
    const double clearance_radius,
    const double clearance_height
)
{
    BuildVolume build_volume(bed_shape, 10.);
    Polygon bed_polygon;
    if (build_volume.type() == BuildVolume::Type::Circle) {
        // Generate an inscribed octagon, around the center of the bed: the bed of a printer
        // whose origin is not in the center is a translated circle.
        const BoundingBoxf bed_box = build_volume.bounding_volume2d();
        const Vec2d center         = 0.5 * (bed_box.min + bed_box.max);
        const double r             = Algorithms::BoundingBox::sizes(bed_box).x() / 2.;
        for (double a = 2 * M_PI; a > 0.1; a -= M_PI / 4.) {
            bed_polygon.points.emplace_back(
                scaled(Vec2d(center + Vec2d(r * std::sin(a), r * std::cos(a))))
            );
        }
    } else {
        // Rectangle or custom shape: use the bounding box.
        bed_polygon = Algorithms::BoundingBox::to_polygon(build_volume.bounding_box());
    }

    std::vector<ExtruderSlice> slices = read_extruder_slices(printer_model, printer_notes);
    if (slices.empty()) {
        // Generic model (no gantry model, see sequential_printer_has_gantry_model()): the nozzle,
        // a box of the clearance radius above it, and a gantry spanning the whole bed in X at the
        // clearance height.
        const coord_t r = scaled(std::max(0.1, clearance_radius));
        const coord_t h = sequential_generic_gantry_height(clearance_height);
        const coord_t bed_x =
            scaled(Algorithms::BoundingBox::sizes(build_volume.bounding_volume2d()).x());
        slices.push_back(
            ExtruderSlice{
                0,
                ShapeType::Convex,
                {Polygon{
                    {-5000000, -5000000},
                    {5000000, -5000000},
                    {5000000, 5000000},
                    {-5000000, 5000000}
                }}
            }
        );
        slices.push_back(
            ExtruderSlice{1000000, ShapeType::Box, {Polygon{{-r, -r}, {r, -r}, {r, r}, {-r, r}}}}
        );
        slices.push_back(
            ExtruderSlice{
                h,
                ShapeType::Box,
                {Polygon{{-bed_x, -r}, {bed_x, -r}, {bed_x, r}, {-bed_x, r}}}
            }
        );
    }

    Sequential::PrinterGeometry out;
    out.plate = bed_polygon;
    for (const ExtruderSlice& slice : slices) {
        (slice.shape_type == ShapeType::Convex ? out.convex_heights : out.box_heights)
            .emplace(slice.height);
        // Several slices at one height are all kept (2.9.7 kept only the first one, e.g. it dropped
        // the second part of the CORE One extruder at 23 mm).
        std::vector<Polygon>& polygons = out.extruder_slices[slice.height];
        polygons.insert(polygons.end(), slice.polygons.begin(), slice.polygons.end());
    }
    return out;
}

// Whether a coordinate of a mesh in millimetres, scaled, fits coord_t. 10 um are kept for the
// rounding of the points that the hull interpolates on the edges in float (a few ULPs).
bool fits_scaled(const double value)
{
    const double limit =
        double(std::numeric_limits<coord_t>::max()) * Algorithms::Scaling::SCALING_FACTOR - 0.01;
    return std::abs(value) < limit;
}

// The offset of an instance in millimetres as a position of the check. An offset whose scaled value
// does not fit coord_t is out of the range of the check, reported for the instance.
coord_t scheduled_coordinate(const double offset, const int instance_id)
{
    const double value = offset / Algorithms::Scaling::SCALING_FACTOR;
    // Converted by truncation, as scaled(): any value strictly between these bounds fits.
    if (!(value > double(std::numeric_limits<coord_t>::min()) - 1.
          && value < double(std::numeric_limits<coord_t>::max()) + 1.))
    {
        throw Sequential::ObjectOutOfRangeException(instance_id);
    }
    return scaled(offset);
}

} // namespace

Sequential::PrinterGeometry sequential_printer_geometry(const PrintConfigView& config)
{
    return printer_geometry(
        config.get<std::vector<Vec2d>>("bed_shape"),
        config.get<std::string>("printer_model"),
        config.get<std::string>("printer_notes"),
        config.get<double>("extruder_clearance_radius"),
        config.get<double>("extruder_clearance_height")
    );
}

Sequential::PrinterGeometry sequential_printer_geometry(const Domain::ConfigPackFDM& config)
{
    const auto& items = config.printer.items;
    return printer_geometry(
        items.opt("bed_shape").get<std::vector<Vec2d>>(),
        items.opt("printer_model").get<std::string>(),
        items.opt("printer_notes").get<std::string>(),
        items.opt("extruder_clearance_radius").get<double>(),
        items.opt("extruder_clearance_height").get<double>()
    );
}

Domain::Polygon sequential_outline(Domain::Points points)
{
    Domain::Polygon hull = Algorithms::Geometry::convex_hull(points);
    if (!hull.points.empty()) {
        return hull;
    }
    std::ranges::sort(
        points,
        [](const Domain::Point& a, const Domain::Point& b)
        { return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y()); }
    );
    points.erase(std::unique(points.begin(), points.end()), points.end());
    return Domain::Polygon{std::move(points)};
}

Domain::Polygon sequential_outline_above(
    const indexed_triangle_set& its,
    const Domain::Transform3f& transform,
    const float z
)
{
    Domain::Polygon hull = Algorithms::TriangleMesh::its_convex_hull_2d_above(its, transform, z);
    if (!hull.points.empty()) {
        return hull;
    }
    // Every point above z is a vertex at or above z, or on an edge to one: without such a vertex,
    // the usual case of a slice above the object, there are no points.
    if (std::ranges::none_of(
            its.vertices,
            [&](const Domain::Vec3f& vertex) { return (transform * vertex).z() >= z; }
        ))
    {
        return hull;
    }
    Domain::Points points;
    Algorithms::TriangleMesh::its_collect_mesh_projection_points_above(its, transform, z, points);
    return sequential_outline(std::move(points));
}

Domain::Polygons offset_sequential_outline(
    const Domain::Polygon& outline,
    const float delta,
    const ClipperLib::JoinType join_type,
    const double limit
)
{
    if (outline.points.empty() || !(delta > 0.f)) {
        return {};
    }
    if (outline.points.size() >= 3) {
        return Algorithms::ClipperUtils::offset(outline, delta, join_type, limit);
    }
    return Algorithms::ClipperUtils::offset(
        Domain::Polyline(outline.points),
        delta,
        join_type,
        limit,
        join_type == ClipperLib::jtRound ? ClipperLib::etOpenRound : ClipperLib::etOpenSquare
    );
}

std::vector<Sequential::ObjectToPrint> sequential_objects_to_print(
    const Domain::Model& model,
    const Sequential::PrinterGeometry& printer_geometry
)
{
    std::vector<const Domain::ModelInstance*> instances;
    for (const Domain::ModelObject* model_object : model.objects) {
        instances.insert(
            instances.end(),
            model_object->instances.begin(),
            model_object->instances.end()
        );
    }
    return sequential_objects_to_print(instances, printer_geometry);
}

std::vector<Sequential::ObjectToPrint> sequential_objects_to_print(
    const std::vector<const Domain::ModelInstance*>& instances,
    const Sequential::PrinterGeometry& printer_geometry
)
{
    std::vector<Sequential::ObjectToPrint> objects;
    const Domain::ModelObject* previous_object = nullptr;
    Domain::TriangleMesh raw_mesh;
    for (const Domain::ModelInstance* instance : instances) {
        if (!instance->printable) {
            continue;
        }
        const Domain::ModelObject* model_object = instance->get_object();
        if (model_object != previous_object) {
            // The last instance of an object is not glued to the next object.
            if (!objects.empty()) {
                objects.back().glued_to_next = false;
            }
            raw_mesh        = model_object->raw_mesh();
            previous_object = model_object;
        }
        const int instance_id = int(instance->id().id);
        const double height =
            Algorithms::BoundingBox::sizes(
                Algorithms::ModelObject::instance_bounding_box(*model_object, *instance, true)
            )
                .z();
        if (!fits_scaled(height)) {
            throw Sequential::ObjectOutOfRangeException(instance_id);
        }
        Sequential::ObjectToPrint& object =
            objects.emplace_back(Sequential::ObjectToPrint{instance_id, true, scaled(height), {}});
        // The hull is computed in the instance coordinates without the offset, the bed is at
        // -offset.z() there. A slice above the highest vertex has no outline: no pass over the
        // mesh for it. Its points are scaled to coord_t: a vertex out of that range, relative to
        // the origin of the mesh, would wrap, so the instance is out of the range of the check.
        // The points on the edges are between the vertices.
        const Domain::Transform3f transform = instance->get_matrix_no_offset().cast<float>();
        float top                           = -std::numeric_limits<float>::infinity();
        for (const Domain::Vec3f& vertex : raw_mesh.its.vertices) {
            const Domain::Vec3f point = transform * vertex;
            if (!fits_scaled(point.x()) || !fits_scaled(point.y())) {
                throw Sequential::ObjectOutOfRangeException(instance_id);
            }
            top = std::max(top, point.z());
        }
        // The solver looks the hulls up by the heights of the extruder slices, so the keys
        // must be kept exactly (scaling an unscaled height back may not give the same value).
        for (const auto& [slice_height, polygons] : printer_geometry.extruder_slices) {
            const float z = float(unscaled(slice_height) - instance->get_offset().z());
            // A tip or an edge of the object exactly at the height keeps its points.
            object.pgns_at_height.emplace_back(
                slice_height,
                z > top ? Domain::Polygon{} : sequential_outline_above(raw_mesh.its, transform, z)
            );
        }
    }
    if (!objects.empty()) {
        objects.back().glued_to_next = false;
    }
    return objects;
}

std::string sequential_object_name(const Domain::Model& model, const int instance_id)
{
    for (const Domain::ModelObject* model_object : model.objects) {
        for (const Domain::ModelInstance* instance : model_object->instances) {
            if (int(instance->id().id) == instance_id) {
                return model_object->name;
            }
        }
    }
    return {};
}

std::optional<std::pair<std::string, std::string>>
check_sequential_conflict(const Domain::Model& model, const PrintConfigView& config)
{
    return check_sequential_conflict(model, sequential_printer_geometry(config));
}

std::optional<std::pair<std::string, std::string>> check_sequential_conflict(
    const Domain::Model& model,
    const Sequential::PrinterGeometry& printer_geometry
)
{
    const std::vector<Sequential::ObjectToPrint> objects =
        sequential_objects_to_print(model, printer_geometry);
    if (objects.size() < 2) {
        return std::nullopt;
    }

    // The schedule is the print order, the positions are the current ones.
    Sequential::ScheduledPlate plate;
    for (const Domain::ModelObject* model_object : model.objects) {
        for (const Domain::ModelInstance* instance : model_object->instances) {
            if (instance->printable) {
                const int instance_id = int(instance->id().id);
                plate.scheduled_objects.emplace_back(
                    instance_id,
                    scheduled_coordinate(instance->get_offset().x(), instance_id),
                    scheduled_coordinate(instance->get_offset().y(), instance_id)
                );
            }
        }
    }

    const Sequential::SolverConfiguration solver_configuration(printer_geometry);
    const std::optional<std::pair<int, int>> conflict =
        Sequential::check_ScheduledObjectsForSequentialConflict(
            solver_configuration,
            printer_geometry,
            objects,
            std::vector<Sequential::ScheduledPlate>(1, plate)
        );
    if (!conflict.has_value()) {
        return std::nullopt;
    }

    return std::pair{
        sequential_object_name(model, conflict->first),
        sequential_object_name(model, conflict->second)
    };
}

} // namespace Slic3r
