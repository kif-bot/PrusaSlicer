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
// Pale: one fill for all zones of a bed.
constexpr Domain::ColorRGBA ZONE_FILL_COLOR{1.0f, 0.6f, 0.2f, 0.15f};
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

// The triangles of @p expolygons at the height @p z, visible from both sides.
std::vector<Domain::Vec3f> both_sides(const Domain::ExPolygons& expolygons, const float z)
{
    std::vector<Domain::Vec3f> triangles;
    add_triangles(expolygons, z, triangles);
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

template <typename Tag, typename Matches>
Scene::Node* find_node(Scene::Scene& scene, const Matches& matches)
{
    for (const auto& child : scene.root().children()) {
        const auto* tag = child->tag_of_type<Tag>();
        if (tag != nullptr && matches(*tag)) {
            return child.get();
        }
    }
    return nullptr;
}

void add_zone_node(
    Render::Device& device,
    Scene::Scene& scene,
    const std::string& name,
    const auto& tag,
    Render::Geometry* geometry,
    const Domain::ColorRGBA& color,
    const Scene::Transform& transform
)
{
    const Render::Material material =
        Render::Material{}
            .set_shader(device.context().shader_manager().shader("flat"))
            .set_uniform("uniform_color", color)
            .set_transparent(true);
    Scene::NodeBuilder builder{scene};
    builder.set_debug_name(name)
        .set_tag(tag)
        .transform([&](auto& t) { t = transform; })
        .set_mesh(
            geometry,
            material,
            Scene::RenderLayerId(PlaterSceneLayer::ObjectAccessoriesRegular)
        )
        .set_shadows({false, false});
    scene.add_child(builder.build().release());
}

// A translation in XY, on the bed.
Scene::Transform xy_transform(const Domain::Vec3d& offset)
{
    Scene::Transform transform = Scene::Transform::Identity();
    transform.translate(Domain::Vec3d{offset.x(), offset.y(), 0.});
    return transform;
}

// The outline follows the instance in XY, on the bed.
Scene::Transform outline_transform(const Domain::ModelInstance& instance)
{
    return xy_transform(instance.get_offset());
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
    std::set<std::size_t> wanted_fills;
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

        if (!shape.higher_slices.empty()
            && show_gantry_zones(device, scene, bed, shape, wanted_zones))
        {
            wanted_fills.insert(bed.bed->id().id);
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
    // Instances that do not reach a slice any more, or whose place in the order changed, and
    // beds without zones.
    scene.remove_children(
        [&](const Scene::Node* node)
        {
            if (const auto* tag = node->tag_of_type<SequentialGantryZoneNodeTag>()) {
                return !wanted_zones.contains(tag->instance_id);
            }
            const auto* tag = node->tag_of_type<SequentialGantryFillNodeTag>();
            return tag != nullptr && !wanted_fills.contains(tag->bed_id);
        }
    );
    std::erase_if(
        m_shown_fills,
        [&](const auto& shown) { return !wanted_fills.contains(shown.first); }
    );
    m_nodes_shown = !wanted.empty() || !wanted_zones.empty();
}

bool SequentialClearanceContours::show_gantry_zones(
    Render::Device& device,
    Scene::Scene& scene,
    const SequentialClearanceBed& bed,
    const SequentialClearanceShape& shape,
    std::set<std::size_t>& wanted_edges
)
{
    const float half_width = float(scaled(OUTLINE_HALF_WIDTH));
    std::vector<SequentialPlacedZones> placed;
    std::vector<FillInput> fill_input;
    for (const Domain::ModelInstance* instance : sequential_gantry_zone_owners(bed)) {
        const SequentialClearanceCache::Zones& zones = m_cache.gantry_zones(*instance, shape);
        if (zones.empty()) {
            continue;
        }
        const std::size_t instance_id = instance->id().id;
        const SequentialPlacedZones
            zones_on_bed{&zones.slices, sequential_offset_on_bed(*bed.bed, *instance)};
        placed.push_back(zones_on_bed);
        fill_input.push_back(FillInput{instance_id, zones.revision, zones_on_bed.offset_on_bed});
        wanted_edges.insert(instance_id);

        // The edges are relative to the instance and clipped by the plate: they are built again
        // when the zones or the place of the instance on its bed change, so at each step for a
        // moving instance, and kept otherwise, also between moves.
        ShownZones& shown  = m_shown_zones[instance_id];
        const auto matches = [&](const SequentialGantryZoneNodeTag& tag)
        { return tag.instance_id == instance_id; };
        Scene::Node* node = find_node<SequentialGantryZoneNodeTag>(scene, matches);
        if (shown.revision != zones.revision || shown.offset_on_bed != zones_on_bed.offset_on_bed) {
            // The node first, as it draws the geometry.
            if (node != nullptr) {
                scene.remove_child(node);
                node = nullptr;
            }
            shown.edge = make_geometry(
                device,
                both_sides(
                    sequential_gantry_zone_edges(zones_on_bed, shape.plate, half_width),
                    ZONE_EDGE_Z
                )
            );
            shown.revision      = zones.revision;
            shown.offset_on_bed = zones_on_bed.offset_on_bed;
        }
        if (node != nullptr) {
            node->set_local_transform(outline_transform(*instance));
        } else if (shown.edge != nullptr) {
            add_zone_node(
                device,
                scene,
                fmt::format("sequential_gantry_zone_{}", instance_id),
                SequentialGantryZoneNodeTag{instance_id},
                shown.edge.get(),
                ZONE_EDGE_COLOR,
                outline_transform(*instance)
            );
        }
    }
    if (placed.empty()) {
        return false;
    }

    // One fill for the bed, in its coordinates, built again when an instance, its zones or its
    // place on the bed change.
    const std::size_t bed_id = bed.bed->id().id;
    ShownFill& shown         = m_shown_fills[bed_id];
    const auto matches       = [&](const SequentialGantryFillNodeTag& tag)
    { return tag.bed_id == bed_id; };
    Scene::Node* node = find_node<SequentialGantryFillNodeTag>(scene, matches);
    if (!shown.built || shown.input != fill_input) {
        if (node != nullptr) {
            scene.remove_child(node);
            node = nullptr;
        }
        shown.geometry = make_geometry(
            device,
            both_sides(sequential_gantry_zones_fill(placed, shape.plate), ZONE_FILL_Z)
        );
        shown.input = std::move(fill_input);
        shown.built = true;
    }
    if (node == nullptr && shown.geometry != nullptr) {
        add_zone_node(
            device,
            scene,
            fmt::format("sequential_gantry_fill_{}", bed_id),
            SequentialGantryFillNodeTag{bed_id},
            shown.geometry.get(),
            ZONE_FILL_COLOR,
            xy_transform(bed.bed->transformation.get_offset())
        );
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
    // The fills of the beds are built again on the next step of a move: they may hold the zones
    // of a deleted instance.
    scene.remove_children(
        [](const Scene::Node* node)
        { return node->tag_of_type<SequentialGantryFillNodeTag>() != nullptr; }
    );
    m_shown_fills.clear();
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
    // The geometries of the outlines and of the edges are kept for the next move, the fills
    // (after their nodes) are not.
    scene.remove_children(
        [](const Scene::Node* node)
        {
            return node->tag_of_type<SequentialClearanceNodeTag>() != nullptr
                || node->tag_of_type<SequentialGantryZoneNodeTag>() != nullptr
                || node->tag_of_type<SequentialGantryFillNodeTag>() != nullptr;
        }
    );
    m_shown_fills.clear();
    m_nodes_shown = false;
}

} // namespace Slic3r::App::Plater
