#pragma once

#include <cstddef>
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Slic3r/Domain/ElementRef.hpp"
#include "Slic3r/Domain/ExPolygon.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Polygon.hpp"
#include "Slic3r/Domain/Types.hpp"
#include "libslic3r/SequentialClearance.hpp"

namespace Slic3r::Domain {
class ConfigContainer;
class ModelInstance;
class Project;
class TriangleMesh;
struct BedInstance;
} // namespace Slic3r::Domain

namespace Slic3r::App::Plater {

/**
 * @brief Whether the printer prints sequentially: an FFF printer with `complete_objects`.
 */
bool is_sequential_printer(const Domain::ConfigContainer& config_container);

/**
 * @brief The print order number of each instance on the beds of the sequential printers of
 * @p project, starting at 1 on each bed, in the order of the G-code (see sequential_print_order()).
 *
 * As in 2.9.7, a bed shows the numbers only when it prints more than one instance.
 */
std::vector<std::pair<const Domain::ModelInstance*, std::size_t>>
sequential_print_numbers(const Domain::Project& project);

/**
 * @brief sequential_print_numbers() computed again only when what they depend on changed, so that
 * drawing them on every frame does not order the instances of each bed again.
 *
 * The domain has no revision of the model, so the inputs are compared on each call in one pass
 * without allocation: the instances of the model in order with their printable state, and the
 * sequential mode and the instances of each bed of each printer.
 */
class SequentialPrintNumbers
{
public:
    using Numbers = std::vector<std::pair<const Domain::ModelInstance*, std::size_t>>;

    const Numbers& numbers(const Domain::Project& project);

    /**
     * @brief How many times the numbers were computed so far.
     */
    std::size_t computations() const
    {
        return m_computations;
    }

private:
    using Input = std::pair<const void*, std::size_t>;

    void collect_input(const Domain::Project& project, std::vector<Input>& input) const;

    std::vector<Input> m_input;
    std::vector<Input> m_new_input;
    bool m_computed{false};
    Numbers m_numbers;
    std::size_t m_computations{0};
};

/**
 * @brief An instance that does not move, printed on a bed with instances being moved.
 */
struct SequentialClearanceOther
{
    const Domain::ModelInstance* instance{nullptr};
    /**
     * @brief Printed before one of the moving instances of the bed.
     */
    bool printed_before{false};
    /**
     * @brief Printed after one of the moving instances of the bed.
     */
    bool printed_after{false};

    bool operator==(const SequentialClearanceOther& other) const = default;
};

/**
 * @brief A bed of a sequential printer with an instance being moved, and the instances printed on
 * it that do not move, in the print order.
 */
struct SequentialClearanceBed
{
    const Domain::ConfigContainer* printer{nullptr};
    const Domain::BedInstance* bed{nullptr};
    std::vector<SequentialClearanceOther> others;
    /**
     * @brief The moving instances of the bed printed before one of the others, in the model
     * order: the gantry zones of such an instance are where it traps the instances printed after
     * it.
     */
    std::vector<const Domain::ModelInstance*> trapping;
};

/**
 * @brief The clearance shape to draw around @p other, so that its outline is where the moving
 * instances may not be (see sequential_clearance_outline()).
 *
 * A moving instance printed after @p other must stay out of the zone of @p printer_shape around
 * it, one printed before it out of the zone of the reversed shape. When the moving instances are
 * printed both before and after @p other, the shape holds both.
 */
SequentialClearanceShape sequential_clearance_shape_around(
    const SequentialClearanceShape& printer_shape,
    const SequentialClearanceOther& other
);

/**
 * @brief The beds of the sequential printers of @p project on which one of the instances @p moving
 * is placed (also partly), with the other instances that the beds print.
 *
 * Only the moved instances with the Printable flag count, for the beds and for the print order:
 * an unprintable instance does not collide in the print. A printable instance dragged partly off
 * its bed still counts.
 *
 * @param moving Instances being moved; a reference without an instance means all instances of
 * its object.
 */
std::vector<SequentialClearanceBed>
sequential_clearance_beds(const Domain::Project& project, const Domain::ElementRefs& moving);

/**
 * @brief The zones of the higher slices of the gantry model around @p instance
 * (sequential_gantry_zone()), one for each of `shape.higher_slices`: where an instance printed
 * after it may not be. The zone of a slice is empty when @p instance does not reach the slice.
 * Relative to the XY offset of the instance. The hulls of all slices come from one pass over the
 * mesh (sequential_clearance_hulls()).
 */
std::vector<Domain::Polygons> sequential_gantry_zones(
    const Domain::ModelInstance& instance,
    const SequentialClearanceShape& shape
);

/**
 * @brief The instances of @p bed whose gantry zones are shown during the move: the others printed
 * before a moving instance, where it may not be, then the moving instances printed before another
 * one (SequentialClearanceBed::trapping), where they would trap it.
 */
std::vector<const Domain::ModelInstance*>
sequential_gantry_zone_owners(const SequentialClearanceBed& bed);

/**
 * @brief The XY offset of @p instance on @p bed (scaled): the gantry zones of the instance are
 * relative to it, the plate is relative to the bed.
 */
Domain::Point
sequential_offset_on_bed(const Domain::BedInstance& bed, const Domain::ModelInstance& instance);

/**
 * @brief The gantry zones of an instance at its offset on a bed.
 */
struct SequentialPlacedZones
{
    const std::vector<Domain::Polygons>* zones{nullptr};
    Domain::Point offset_on_bed{0, 0};
};

/**
 * @brief The fill of the gantry zones of a bed: the union of all slices of @p placed within
 * @p plate, in the coordinates of the bed. One area, so that zones of several slices and
 * instances do not darken each other.
 */
Domain::ExPolygons sequential_gantry_zones_fill(
    const std::vector<SequentialPlacedZones>& placed,
    const Domain::Polygon& plate
);

/**
 * @brief The edges of the zone of each slice of @p placed, as bands of the width
 * 2 * @p half_width (scaled), within @p plate, relative to the instance.
 */
Domain::ExPolygons sequential_gantry_zone_edges(
    const SequentialPlacedZones& placed,
    const Domain::Polygon& plate,
    float half_width
);

/**
 * @brief The clearance outlines and the gantry zones of instances, each computed again only when
 * its instance or the printer changes.
 *
 * An outline is relative to the XY offset of its instance (see sequential_clearance_hull()), so
 * moving an instance in XY keeps it. It is computed again when the clearance shape, the
 * transformation of the instance other than its XY offset, or the model parts of its object
 * (meshes, transformations, types) changed since it was computed. The same holds for the gantry
 * zones.
 */
class SequentialClearanceCache
{
public:
    struct Outline
    {
        Domain::Polygons polygons;
        /**
         * @brief Changes whenever the polygons are computed again; unique among all outlines.
         */
        std::size_t revision{0};
    };

    struct Zones
    {
        /**
         * @brief The zone of each higher slice of the shape (see sequential_gantry_zones()).
         */
        std::vector<Domain::Polygons> slices;
        /**
         * @brief Changes whenever the zones are computed again; unique among all outlines and
         * zones, except that copies of the same zones (see gantry_zones()) share it.
         */
        std::size_t revision{0};

        bool empty() const;
    };

    const Outline&
    outline(const Domain::ModelInstance& instance, const SequentialClearanceShape& shape);

    /**
     * @brief The gantry zones of @p instance for the clearance shape of its printer @p shape.
     *
     * An instance with the same key as another one (another instance of the same object with the
     * same transformation other than the XY offset) gets a copy of its zones, not computed again.
     */
    const Zones&
    gantry_zones(const Domain::ModelInstance& instance, const SequentialClearanceShape& shape);

    /**
     * @brief Drops the outlines and the zones of the instances not in @p instance_ids.
     */
    void retain(const std::set<std::size_t>& instance_ids);

    /**
     * @brief How many instances have an outline.
     */
    std::size_t size() const
    {
        return m_entries.size();
    }

    /**
     * @brief How many instances have gantry zones.
     */
    std::size_t zones_size() const
    {
        return m_zone_entries.size();
    }

    /**
     * @brief How many outlines and gantry zones were computed so far (copied zones do not count).
     */
    std::size_t computations() const
    {
        return m_computations;
    }

private:
    struct VolumeKey
    {
        std::size_t id{0};
        // Holding the mesh keeps its address from being reused by another mesh.
        std::shared_ptr<const Domain::TriangleMesh> mesh;
        Domain::Transform3d matrix;
        Domain::ModelVolumeType type{Domain::ModelVolumeType::INVALID};

        bool operator==(const VolumeKey& other) const;
    };

    struct Key
    {
        SequentialClearanceShape shape;
        Domain::Transform3d matrix_no_offset;
        double offset_z{0.};
        std::vector<VolumeKey> volumes;

        bool operator==(const Key& other) const;
    };

    struct Entry
    {
        Key key;
        Outline outline;
    };

    struct ZoneEntry
    {
        Key key;
        Zones zones;
    };

    static Key
    make_key(const Domain::ModelInstance& instance, const SequentialClearanceShape& shape);

    std::unordered_map<std::size_t, Entry> m_entries;
    std::unordered_map<std::size_t, ZoneEntry> m_zone_entries;
    std::size_t m_computations{0};
};

} // namespace Slic3r::App::Plater
