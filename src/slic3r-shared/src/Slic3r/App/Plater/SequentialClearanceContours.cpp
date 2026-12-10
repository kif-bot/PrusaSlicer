#include "Slic3r/App/Plater/SequentialClearanceContours.hpp"

#include <set>
#include <variant>

#include <fmt/format.h>

#include "Slic3r/App/Plater/PlaterSceneLayer.hpp"
#include "Slic3r/App/Render/Device.hpp"
#include "Slic3r/App/Render/GeometryBuilder.hpp"
#include "Slic3r/App/Scene/MeshRenderNodeComponent.hpp"
#include "Slic3r/App/Scene/Node.hpp"
#include "Slic3r/App/Scene/NodeBuilder.hpp"
#include "Slic3r/App/Scene/Scene.hpp"
#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Biz/Algorithms/Tesselate.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Plater {

using Biz::Algorithms::Scaling::scaled;

namespace {

// Half of the width of the outline, and its height above the bed (against z-fighting).
constexpr double OUTLINE_HALF_WIDTH = 0.3;
constexpr float OUTLINE_Z           = 0.02f;
// The gantry zones lie below the outlines, their edges above their fill.
constexpr float ZONE_FILL_Z = 0.01f;
constexpr float ZONE_EDGE_Z = 0.015f;
// Pale: the zones of the slices of one instance overlap, and each adds its fill.
constexpr Domain::ColorRGBA ZONE_FILL_COLOR{1.0f, 0.6f, 0.2f, 0.12f};
constexpr Domain::ColorRGBA ZONE_EDGE_COLOR{1.0f, 0.6f, 0.2f, 0.5f};

// Adds the triangles of @p expolygons at the height @p z, in millimetres.
void add_triangles(
    const Domain::ExPolygons& expolygons,
    const float z,
    std::vector<Domain::Vec3f>& triangles
)
{
    for (const Domain::ExPolygon& expolygon : expolygons) {
        for (const Domain::Vec3d& v :
             Biz::Algorithms::Tesselate::triangulate_expolygon_3d(expolygon, z))
        {
            triangles.emplace_back(v.cast<float>());
        }
    }
}

// Makes the triangles visible from both sides.
void add_back_faces(std::vector<Domain::Vec3f>& triangles)
{
    const std::size_t front_count = triangles.size();
    triangles.reserve(2 * front_count);
    for (std::size_t i = 0; i + 2 < front_count; i += 3) {
        triangles.push_back(triangles[i]);
        triangles.push_back(triangles[i + 2]);
        triangles.push_back(triangles[i + 1]);
    }
}

// The outline as a band of triangles, visible from both sides, in millimetres.
std::vector<Domain::Vec3f> outline_triangles(const Domain::Polygons& polygons, const float z)
{
    using namespace Biz::Algorithms::ClipperUtils;
    const float half_width = float(scaled(OUTLINE_HALF_WIDTH));
    std::vector<Domain::Vec3f> triangles;
    add_triangles(
        diff_ex(expand(polygons, half_width), shrink(polygons, half_width)),
        z,
        triangles
    );
    add_back_faces(triangles);
    return triangles;
}

// The fill of each zone within @p plate, visible from both sides, in millimetres. The zones
// overlap, so that the fill is the paler the fewer slices cover a place.
std::vector<Domain::Vec3f>
zone_fill_triangles(const std::vector<Domain::Polygons>& zones, const Domain::Polygon& plate)
{
    std::vector<Domain::Vec3f> triangles;
    for (const Domain::Polygons& zone : zones) {
        add_triangles(
            Biz::Algorithms::ClipperUtils::intersection_ex(zone, Domain::Polygons{plate}),
            ZONE_FILL_Z,
            triangles
        );
    }
    add_back_faces(triangles);
    return triangles;
}

// The edges of the zones within @p plate, as bands, visible from both sides, in millimetres.
std::vector<Domain::Vec3f>
zone_edge_triangles(const std::vector<Domain::Polygons>& zones, const Domain::Polygon& plate)
{
    using namespace Biz::Algorithms::ClipperUtils;
    const float half_width = float(scaled(OUTLINE_HALF_WIDTH));
    std::vector<Domain::Vec3f> triangles;
    for (const Domain::Polygons& zone : zones) {
        add_triangles(
            intersection_ex(
                diff_ex(expand(zone, half_width), shrink(zone, half_width)),
                Domain::Polygons{plate}
            ),
            ZONE_EDGE_Z,
            triangles
        );
    }
    add_back_faces(triangles);
    return triangles;
}

std::unique_ptr<Render::Geometry>
make_geometry(Render::Device& device, const std::vector<Domain::Vec3f>& triangles)
{
    return triangles.empty() ? nullptr : Render::geometry_from_triangles(device, triangles);
}

// The outline nodes are children of the scene root.
Scene::Node* find_outline_node(Scene::Scene& scene, const std::size_t instance_id)
{
    for (const auto& child : scene.root().children()) {
        const auto* tag = child->tag_of_type<SequentialClearanceNodeTag>();
        if (tag != nullptr && tag->instance_id == instance_id) {
            return child.get();
        }
    }
    return nullptr;
}

Scene::Node* find_zone_node(Scene::Scene& scene, const std::size_t instance_id, const bool edge)
{
    for (const auto& child : scene.root().children()) {
        const auto* tag = child->tag_of_type<SequentialGantryZoneNodeTag>();
        if (tag != nullptr && tag->instance_id == instance_id && tag->edge == edge) {
            return child.get();
        }
    }
    return nullptr;
}

// The outline follows the instance in XY, on the bed.
Scene::Transform outline_transform(const Domain::ModelInstance& instance)
{
    Scene::Transform transform = Scene::Transform::Identity();
    transform.translate(Domain::Vec3d{instance.get_offset().x(), instance.get_offset().y(), 0.});
    return transform;
}

} // namespace

SequentialClearanceContours::SequentialClearanceContours()  = default;
SequentialClearanceContours::~SequentialClearanceContours() = default;
SequentialClearanceContours::SequentialClearanceContours(SequentialClearanceContours&&) noexcept =
    default;
SequentialClearanceContours&
SequentialClearanceContours::operator=(SequentialClearanceContours&&) noexcept = default;

const SequentialClearanceShape&
SequentialClearanceContours::printer_shape(const Domain::ConfigContainer& printer)
{
    auto it = m_shapes.find(printer.id().id);
    if (it == m_shapes.end()) {
        const Domain::ConfigPack config = printer.build_print_config();
        const auto* fdm                 = std::get_if<Domain::ConfigPackFDM>(&config);
        it =
            m_shapes
                .emplace(
                    printer.id().id,
                    fdm != nullptr ? sequential_clearance_shape(*fdm) : SequentialClearanceShape{}
                )
                .first;
    }
    return it->second;
}

void SequentialClearanceContours::update_scene(
    Render::Device& device,
    const Domain::Project& project,
    Scene::Scene& scene,
    const Domain::ElementRefs& moving
)
{
    if (!m_moving) {
        // A new move: the printer may have changed since the last one. The outlines of deleted
        // instances are dropped on deletion (prune()), and here once more for any other removal.
        m_moving = true;
        m_shapes.clear();
        prune(project, scene);
    }

    std::set<std::size_t> wanted;
    std::set<std::size_t> wanted_zones;
    for (const SequentialClearanceBed& bed : sequential_clearance_beds(project, moving)) {
        const SequentialClearanceShape& shape = printer_shape(*bed.printer);
        for (const SequentialClearanceOther& other : bed.others) {
            const Domain::ModelInstance* instance = other.instance;
            const std::size_t instance_id         = instance->id().id;
            wanted.insert(instance_id);

            const SequentialClearanceCache::Outline& outline =
                m_cache.outline(*instance, sequential_clearance_shape_around(shape, other));
            ShownOutline& shown = m_shown[instance_id];
            Scene::Node* node   = find_outline_node(scene, instance_id);
            if (node != nullptr && shown.revision == outline.revision) {
                node->set_local_transform(outline_transform(*instance));
                continue;
            }

            if (node != nullptr) {
                scene.remove_child(node);
            }
            if (shown.revision != outline.revision || shown.geometry == nullptr) {
                const std::vector<Domain::Vec3f> triangles =
                    outline_triangles(outline.polygons, OUTLINE_Z);
                shown.geometry.reset();
                if (!triangles.empty()) {
                    shown.geometry = Render::geometry_from_triangles(device, triangles);
                }
                shown.revision = outline.revision;
            }
            if (shown.geometry == nullptr) {
                continue;
            }

            const Render::Material material =
                Render::Material{}
                    .set_shader(device.context().shader_manager().shader("flat"))
                    .set_uniform("uniform_color", Domain::ColorRGBA::WHITE());
            Scene::NodeBuilder builder{scene};
            builder.set_debug_name(fmt::format("sequential_clearance_{}", instance_id))
                .set_tag(SequentialClearanceNodeTag{instance_id})
                .transform([&](auto& t) { t = outline_transform(*instance); })
                .set_mesh(
                    shown.geometry.get(),
                    material,
                    Scene::RenderLayerId(PlaterSceneLayer::ObjectAccessoriesRegular)
                )
                .set_shadows({false, false});
            scene.add_child(builder.build().release());
        }

        // The gantry zones of the tall instances printed before a moving one: around the others
        // printed before it, and around the moving ones printed before another one.
        if (shape.higher_slices.empty()) {
            continue;
        }
        for (const SequentialClearanceOther& other : bed.others) {
            if (other.printed_before
                && show_gantry_zones(device, scene, *bed.bed, *other.instance, shape))
            {
                wanted_zones.insert(other.instance->id().id);
            }
        }
        for (const Domain::ModelInstance* instance : bed.trapping) {
            if (show_gantry_zones(device, scene, *bed.bed, *instance, shape)) {
                wanted_zones.insert(instance->id().id);
            }
        }
    }

    // Instances that left the beds of the move, or that started to move.
    scene.remove_children(
        [&](const Scene::Node* node)
        {
            const auto* tag = node->tag_of_type<SequentialClearanceNodeTag>();
            return tag != nullptr && !wanted.contains(tag->instance_id);
        }
    );
    // Instances that are not tall any more, or whose place in the order changed.
    scene.remove_children(
        [&](const Scene::Node* node)
        {
            const auto* tag = node->tag_of_type<SequentialGantryZoneNodeTag>();
            return tag != nullptr && !wanted_zones.contains(tag->instance_id);
        }
    );
    m_nodes_shown = !wanted.empty() || !wanted_zones.empty();
}

bool SequentialClearanceContours::show_gantry_zones(
    Render::Device& device,
    Scene::Scene& scene,
    const Domain::BedInstance& bed,
    const Domain::ModelInstance& instance,
    const SequentialClearanceShape& shape
)
{
    const SequentialClearanceCache::Zones& zones = m_cache.gantry_zones(instance, shape);
    if (zones.empty()) {
        return false;
    }

    const std::size_t instance_id = instance.id().id;
    ShownZones& shown             = m_shown_zones[instance_id];
    // The zones are relative to the instance; the plate is on the bed. Only the parts on the
    // plate are drawn, as the box slices reach far beyond it. The geometries of an instance that
    // does not move are built once per move, those of a moving one at each step.
    const Domain::Vec3d offset = instance.get_offset() - bed.transformation.get_offset();
    const Domain::Point bed_offset{scaled(offset.x()), scaled(offset.y())};
    if (shown.revision != zones.revision || shown.bed_offset != bed_offset) {
        // The nodes first, as they draw the geometries.
        for (const bool edge : {false, true}) {
            if (Scene::Node* node = find_zone_node(scene, instance_id, edge)) {
                scene.remove_child(node);
            }
        }
        Domain::Polygon plate = shape.plate;
        for (Domain::Point& point : plate.points) {
            point -= bed_offset;
        }
        shown.fill       = make_geometry(device, zone_fill_triangles(zones.slices, plate));
        shown.edge       = make_geometry(device, zone_edge_triangles(zones.slices, plate));
        shown.revision   = zones.revision;
        shown.bed_offset = bed_offset;
    }

    for (const bool edge : {false, true}) {
        if (Scene::Node* node = find_zone_node(scene, instance_id, edge)) {
            node->set_local_transform(outline_transform(instance));
            continue;
        }
        Render::Geometry* geometry = edge ? shown.edge.get() : shown.fill.get();
        if (geometry == nullptr) {
            continue;
        }
        const Render::Material material =
            Render::Material{}
                .set_shader(device.context().shader_manager().shader("flat"))
                .set_uniform("uniform_color", edge ? ZONE_EDGE_COLOR : ZONE_FILL_COLOR)
                .set_transparent(true);
        Scene::NodeBuilder builder{scene};
        builder
            .set_debug_name(
                fmt::format("sequential_gantry_zone_{}_{}", instance_id, edge ? "edge" : "fill")
            )
            .set_tag(SequentialGantryZoneNodeTag{instance_id, edge})
            .transform([&](auto& t) { t = outline_transform(instance); })
            .set_mesh(
                geometry,
                material,
                Scene::RenderLayerId(PlaterSceneLayer::ObjectAccessoriesRegular)
            )
            .set_shadows({false, false});
        scene.add_child(builder.build().release());
    }
    return true;
}

void SequentialClearanceContours::reset(Scene::Scene& scene)
{
    clear_scene(scene);
    m_shapes.clear();
}

void SequentialClearanceContours::prune(const Domain::Project& project, Scene::Scene& scene)
{
    std::set<std::size_t> instance_ids;
    for (const Domain::ModelObject* object : project.model().objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            instance_ids.insert(instance->id().id);
        }
    }
    // The nodes first, as they draw the geometries.
    scene.remove_children(
        [&](const Scene::Node* node)
        {
            if (const auto* tag = node->tag_of_type<SequentialClearanceNodeTag>()) {
                return !instance_ids.contains(tag->instance_id);
            }
            const auto* tag = node->tag_of_type<SequentialGantryZoneNodeTag>();
            return tag != nullptr && !instance_ids.contains(tag->instance_id);
        }
    );
    m_cache.retain(instance_ids);
    const auto dropped = [&](const auto& shown) { return !instance_ids.contains(shown.first); };
    std::erase_if(m_shown, dropped);
    std::erase_if(m_shown_zones, dropped);
}

void SequentialClearanceContours::clear_scene(Scene::Scene& scene)
{
    m_moving = false;
    if (!m_nodes_shown) {
        return;
    }
    // The geometries are kept for the next move.
    scene.remove_children(
        [](const Scene::Node* node)
        {
            return node->tag_of_type<SequentialClearanceNodeTag>() != nullptr
                || node->tag_of_type<SequentialGantryZoneNodeTag>() != nullptr;
        }
    );
    m_nodes_shown = false;
}

} // namespace Slic3r::App::Plater
