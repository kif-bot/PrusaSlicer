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
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Plater {

using Biz::Algorithms::Scaling::scaled;

namespace {

// Half of the width of the outline, and its height above the bed (against z-fighting).
constexpr double OUTLINE_HALF_WIDTH = 0.3;
constexpr float OUTLINE_Z           = 0.02f;

// The outline as a band of triangles, visible from both sides, in millimetres.
std::vector<Domain::Vec3f> outline_triangles(const Domain::Polygons& polygons)
{
    using namespace Biz::Algorithms::ClipperUtils;
    const float half_width = float(scaled(OUTLINE_HALF_WIDTH));
    std::vector<Domain::Vec3f> triangles;
    for (const Domain::ExPolygon& band :
         diff_ex(expand(polygons, half_width), shrink(polygons, half_width)))
    {
        for (const Domain::Vec3d& v :
             Biz::Algorithms::Tesselate::triangulate_expolygon_3d(band, OUTLINE_Z))
        {
            triangles.emplace_back(v.cast<float>());
        }
    }
    const std::size_t front_count = triangles.size();
    triangles.reserve(2 * front_count);
    for (std::size_t i = 0; i + 2 < front_count; i += 3) {
        triangles.push_back(triangles[i]);
        triangles.push_back(triangles[i + 2]);
        triangles.push_back(triangles[i + 1]);
    }
    return triangles;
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
                const std::vector<Domain::Vec3f> triangles = outline_triangles(outline.polygons);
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
    }

    // Instances that left the beds of the move, or that started to move.
    scene.remove_children(
        [&](const Scene::Node* node)
        {
            const auto* tag = node->tag_of_type<SequentialClearanceNodeTag>();
            return tag != nullptr && !wanted.contains(tag->instance_id);
        }
    );
    m_nodes_shown = !wanted.empty();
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
            const auto* tag = node->tag_of_type<SequentialClearanceNodeTag>();
            return tag != nullptr && !instance_ids.contains(tag->instance_id);
        }
    );
    m_cache.retain(instance_ids);
    std::erase_if(m_shown, [&](const auto& shown) { return !instance_ids.contains(shown.first); });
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
        { return node->tag_of_type<SequentialClearanceNodeTag>() != nullptr; }
    );
    m_nodes_shown = false;
}

} // namespace Slic3r::App::Plater
