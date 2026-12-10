#pragma once

#include <cstddef>
#include <map>
#include <set>
#include <memory>
#include <unordered_map>
#include <vector>

#include "Slic3r/App/Plater/SequentialClearance.hpp"
#include "Slic3r/Domain/ElementRef.hpp"

namespace Slic3r::Domain {
class Project;
} // namespace Slic3r::Domain

namespace Slic3r::App::Scene {
class Node;
class Scene;
} // namespace Slic3r::App::Scene

namespace Slic3r::App::Render {
class Device;
class Geometry;
} // namespace Slic3r::App::Render

namespace Slic3r::App::Plater {

/**
 * @brief Tag of the scene nodes of the sequential clearance outlines.
 */
struct SequentialClearanceNodeTag
{
    std::size_t instance_id{0};
};

/**
 * @brief Tag of the scene nodes of the edges of the gantry zones of an instance.
 */
struct SequentialGantryZoneNodeTag
{
    std::size_t instance_id{0};
};

/**
 * @brief Tag of the scene node of the fill of the gantry zones of a bed.
 */
struct SequentialGantryFillNodeTag
{
    std::size_t bed_id{0};
};

/**
 * @brief The extruder clearance outlines of sequential printing, shown around the other
 * instances of a bed while instances on it are moved (2.7 showed them while dragging). Each
 * outline is where the moving instances may not be, for their place in the print order (see
 * sequential_clearance_shape_around()).
 *
 * With a gantry model, the zones of its higher slices (sequential_gantry_zones()) are shown as
 * well, where an instance printed after a tall one may not be: around each other instance printed
 * before a moving one, and around each moving instance printed before another one (where it traps
 * the instances printed after it), see sequential_gantry_zone_owners(). An instance gets the zone
 * of a slice only when it reaches the slice. Each zone has an edge; the zones of a bed share one
 * pale fill, clipped by the plate.
 *
 * The outlines are cached per instance (SequentialClearanceCache), so a move computes the
 * outline of an instance only once, and a later move only when the instance or the printer
 * changed. The clearance shape of a printer is read once per move.
 */
class SequentialClearanceContours
{
public:
    SequentialClearanceContours();
    ~SequentialClearanceContours();
    SequentialClearanceContours(SequentialClearanceContours&&) noexcept;
    SequentialClearanceContours& operator=(SequentialClearanceContours&&) noexcept;

    /**
     * @brief Shows the outlines around the other instances of the beds of the instances
     * @p moving (see sequential_clearance_beds()). Call it on each step of a move.
     */
    void update_scene(
        Render::Device& device,
        const Domain::Project& project,
        Scene::Scene& scene,
        const Domain::ElementRefs& moving
    );

    /**
     * @brief Removes the outlines from the scene, the move has ended.
     */
    void clear_scene(Scene::Scene& scene);

    /**
     * @brief Removes the outlines from the scene and forgets the move and the clearance shapes:
     * the project was left or its printer changed, possibly in the middle of a move. A move that
     * goes on reads the printer again.
     */
    void reset(Scene::Scene& scene);

    /**
     * @brief Drops the outlines and the geometries of the instances that @p project does not have
     * any more.
     */
    void prune(const Domain::Project& project, Scene::Scene& scene);

    bool is_shown() const
    {
        return m_nodes_shown;
    }

private:
    struct ShownOutline
    {
        std::size_t revision{0};
        std::unique_ptr<Render::Geometry> geometry;
    };

    struct ShownZones
    {
        std::size_t revision{0};
        // The XY offset of the instance on its bed: the geometry is clipped by the plate.
        Domain::Point offset_on_bed{0, 0};
        std::unique_ptr<Render::Geometry> edge;
    };

    // What the fill of a bed was built from: the instances, their zones and offsets on the bed.
    struct FillInput
    {
        std::size_t instance_id{0};
        std::size_t revision{0};
        Domain::Point offset_on_bed{0, 0};

        bool operator==(const FillInput& other) const = default;
    };

    struct ShownFill
    {
        // Whether the geometry was built from the input; it is null for an empty fill.
        bool built{false};
        std::vector<FillInput> input;
        std::unique_ptr<Render::Geometry> geometry;
    };

    const SequentialClearanceShape& printer_shape(const Domain::ConfigContainer& printer);

    // Shows the gantry zones of the bed @p bed: the edges around each instance with zones, and
    // their fill. False when no instance has zones.
    bool show_gantry_zones(
        Render::Device& device,
        Scene::Scene& scene,
        const SequentialClearanceBed& bed,
        const SequentialClearanceShape& shape,
        std::set<std::size_t>& wanted_edges
    );

    SequentialClearanceCache m_cache;
    // The clearance shape of each printer, read at the start of a move.
    std::map<std::size_t, SequentialClearanceShape> m_shapes;
    bool m_moving{false};
    // The geometries of the outlines by instance id, kept between moves. Their nodes are found by
    // their tag, so that a node removed with the rest of the scene is never used.
    std::unordered_map<std::size_t, ShownOutline> m_shown;
    // The geometries of the edges of the gantry zones by instance id, kept between moves as the
    // outlines.
    std::unordered_map<std::size_t, ShownZones> m_shown_zones;
    // The geometries of the fills of the gantry zones by bed id, for the current move.
    std::unordered_map<std::size_t, ShownFill> m_shown_fills;
    bool m_nodes_shown{false};
};

} // namespace Slic3r::App::Plater
