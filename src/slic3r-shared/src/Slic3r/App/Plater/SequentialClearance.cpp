#include "Slic3r/App/Plater/SequentialClearance.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>

#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Plater {

bool is_sequential_printer(const Domain::ConfigContainer& config_container)
{
    // Read from the selected preset without building the whole configuration, as this is asked
    // on every frame.
    const auto* print_settings =
        std::get_if<Domain::PrintSettings>(&config_container.selected_preset().print.values);
    return config_container.print_technology() == Domain::PrinterTechnology::FFF
        && print_settings != nullptr
        && print_settings->items.opt("complete_objects").get<bool>();
}

std::vector<std::pair<const Domain::ModelInstance*, std::size_t>>
sequential_print_numbers(const Domain::Project& project)
{
    std::vector<std::pair<const Domain::ModelInstance*, std::size_t>> numbers;
    for (const auto& config_container : project.config_containers()) {
        if (!is_sequential_printer(*config_container)) {
            continue;
        }
        for (const auto& bed : config_container->bed_instances()) {
            const std::vector<const Domain::ModelInstance*> order =
                sequential_print_order(project.model(), *bed);
            if (order.size() < 2) {
                continue;
            }
            for (std::size_t i = 0; i < order.size(); ++i) {
                numbers.emplace_back(order[i], i + 1);
            }
        }
    }
    return numbers;
}

void SequentialPrintNumbers::
    collect_input(const Domain::Project& project, std::vector<Input>& input) const
{
    input.clear();
    for (const Domain::ModelObject* object : project.model().objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            input.emplace_back(instance, instance->is_printable() ? 1 : 0);
        }
    }
    for (const auto& config_container : project.config_containers()) {
        const bool sequential = is_sequential_printer(*config_container);
        input.emplace_back(config_container.get(), sequential ? 1 : 0);
        if (!sequential) {
            continue;
        }
        for (const auto& bed : config_container->bed_instances()) {
            input.emplace_back(bed.get(), bed->model_instances.size());
            for (const Domain::ModelInstance* instance : bed->model_instances) {
                input.emplace_back(instance, 0);
            }
        }
    }
}

const SequentialPrintNumbers::Numbers&
SequentialPrintNumbers::numbers(const Domain::Project& project)
{
    collect_input(project, m_new_input);
    if (!m_computed || m_new_input != m_input) {
        std::swap(m_input, m_new_input);
        m_numbers  = sequential_print_numbers(project);
        m_computed = true;
        ++m_computations;
    }
    return m_numbers;
}

namespace {

bool is_moving(const Domain::ModelInstance& instance, const Domain::ElementRefs& moving)
{
    const std::size_t object_id = instance.get_object()->id().id;
    return std::ranges::any_of(
        moving,
        [&](const Domain::ElementRef& ref)
        {
            return !ref.is_wipe_tower()
                && ref.object_id == object_id
                && (!ref.has_instance() || ref.instance_id == instance.id().id);
        }
    );
}

// A moved instance that the print sees: its Printable flag is set. It may be dragged partly off
// its bed, so it is not tested with ModelInstance::is_printable().
bool is_moving_printable(const Domain::ModelInstance& instance, const Domain::ElementRefs& moving)
{
    return instance.printable && is_moving(instance, moving);
}

bool is_on(const Domain::BedInstance& bed, const Domain::ModelInstance* instance)
{
    return std::ranges::find(bed.model_instances, instance) != bed.model_instances.end()
        || std::ranges::find(bed.colliding_instances, instance) != bed.colliding_instances.end();
}

bool has_moving(const Domain::BedInstance& bed, const Domain::ElementRefs& moving)
{
    const auto moves = [&](const Domain::ModelInstance* instance)
    { return is_moving_printable(*instance, moving); };
    return std::ranges::any_of(bed.model_instances, moves)
        || std::ranges::any_of(bed.colliding_instances, moves);
}

} // namespace

std::vector<SequentialClearanceBed>
sequential_clearance_beds(const Domain::Project& project, const Domain::ElementRefs& moving)
{
    std::vector<SequentialClearanceBed> beds;
    // The instances in the model order, and their places in it.
    std::vector<const Domain::ModelInstance*> in_model_order;
    std::map<const Domain::ModelInstance*, std::size_t> places;
    for (const Domain::ModelObject* object : project.model().objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            places.emplace(instance, places.size());
            in_model_order.push_back(instance);
        }
    }
    for (const auto& config_container : project.config_containers()) {
        if (!is_sequential_printer(*config_container)) {
            continue;
        }
        for (const auto& bed : config_container->bed_instances()) {
            if (!has_moving(*bed, moving)) {
                continue;
            }
            SequentialClearanceBed& result =
                beds.emplace_back(SequentialClearanceBed{config_container.get(), bed.get(), {}});
            // The places of the printable moving instances of the bed in the model order, also
            // of those that are not printed now, as one dragged partly off the bed.
            std::optional<std::size_t> first_moving;
            std::size_t last_moving = 0;
            for (const auto& [instance, place] : places) {
                if (is_moving_printable(*instance, moving) && is_on(*bed, instance)) {
                    first_moving = std::min(first_moving.value_or(place), place);
                    last_moving  = std::max(last_moving, place);
                }
            }
            // The place of the last other instance that the bed prints.
            std::optional<std::size_t> last_other;
            for (const Domain::ModelInstance* instance :
                 sequential_print_order(project.model(), *bed))
            {
                if (!is_moving(*instance, moving)) {
                    const std::size_t place = places.at(instance);
                    last_other              = std::max(last_other.value_or(place), place);
                    result.others.push_back(
                        SequentialClearanceOther{
                            .instance       = instance,
                            .printed_before = first_moving.has_value() && place < last_moving,
                            .printed_after  = first_moving.has_value() && place > *first_moving,
                        }
                    );
                }
            }
            if (last_other.has_value()) {
                for (const Domain::ModelInstance* instance : in_model_order) {
                    if (places.at(instance) < *last_other
                        && is_moving_printable(*instance, moving)
                        && is_on(*bed, instance))
                    {
                        result.trapping.push_back(instance);
                    }
                }
            }
        }
    }
    return beds;
}

SequentialClearanceShape sequential_clearance_shape_around(
    const SequentialClearanceShape& printer_shape,
    const SequentialClearanceOther& other
)
{
    if (!other.printed_before) {
        return reversed_sequential_clearance_shape(printer_shape);
    }
    SequentialClearanceShape shape = printer_shape;
    if (other.printed_after) {
        // The outline is the union of the zones of all polygons of the shape.
        std::ranges::copy(
            reversed_sequential_clearance_shape(printer_shape).nozzle_polygons,
            std::back_inserter(shape.nozzle_polygons)
        );
    }
    return shape;
}

bool SequentialClearanceCache::VolumeKey::operator==(const VolumeKey& other) const
{
    return id == other.id
        && mesh == other.mesh
        && matrix.matrix() == other.matrix.matrix()
        && type == other.type;
}

bool SequentialClearanceCache::Key::operator==(const Key& other) const
{
    return shape == other.shape
        && matrix_no_offset.matrix() == other.matrix_no_offset.matrix()
        && offset_z == other.offset_z
        && volumes == other.volumes;
}

SequentialClearanceCache::Key SequentialClearanceCache::
    make_key(const Domain::ModelInstance& instance, const SequentialClearanceShape& shape)
{
    Key key{shape, instance.get_matrix_no_offset(), instance.get_offset().z(), {}};
    for (const Domain::ModelVolume* volume : instance.get_object()->volumes) {
        // Only the model parts make the hull (ModelObject::raw_mesh()), but a change of the type
        // decides which ones they are.
        key.volumes.push_back(
            VolumeKey{volume->id().id, volume->mesh_ptr(), volume->get_matrix(), volume->type()}
        );
    }
    return key;
}

const SequentialClearanceCache::Outline& SequentialClearanceCache::
    outline(const Domain::ModelInstance& instance, const SequentialClearanceShape& shape)
{
    Key key = make_key(instance, shape);
    auto it = m_entries.find(instance.id().id);
    if (it != m_entries.end() && it->second.key == key) {
        return it->second.outline;
    }

    ++m_computations;
    Outline outline{
        sequential_clearance_outline(sequential_clearance_hull(instance), shape),
        m_computations
    };
    if (it == m_entries.end()) {
        it = m_entries.emplace(instance.id().id, Entry{std::move(key), std::move(outline)}).first;
    } else {
        it->second = Entry{std::move(key), std::move(outline)};
    }
    return it->second.outline;
}

std::vector<Domain::Polygons> sequential_gantry_zones(
    const Domain::ModelInstance& instance,
    const SequentialClearanceShape& shape
)
{
    std::vector<Domain::coord_t> heights;
    for (const SequentialGantrySlice& slice : shape.higher_slices) {
        heights.push_back(slice.height);
    }
    const std::vector<Domain::Polygon> hulls = sequential_clearance_hulls(instance, heights);
    std::vector<Domain::Polygons> zones;
    zones.reserve(shape.higher_slices.size());
    for (std::size_t i = 0; i < shape.higher_slices.size(); ++i) {
        zones.push_back(sequential_gantry_zone(hulls[i], shape.higher_slices[i], shape.plate));
    }
    return zones;
}

std::vector<const Domain::ModelInstance*>
sequential_gantry_zone_owners(const SequentialClearanceBed& bed)
{
    std::vector<const Domain::ModelInstance*> owners;
    for (const SequentialClearanceOther& other : bed.others) {
        if (other.printed_before) {
            owners.push_back(other.instance);
        }
    }
    owners.insert(owners.end(), bed.trapping.begin(), bed.trapping.end());
    return owners;
}

Domain::Point
sequential_offset_on_bed(const Domain::BedInstance& bed, const Domain::ModelInstance& instance)
{
    using Biz::Algorithms::Scaling::scaled;
    const Domain::Vec3d offset = instance.get_offset() - bed.transformation.get_offset();
    return Domain::Point{scaled(offset.x()), scaled(offset.y())};
}

Domain::ExPolygons sequential_gantry_zones_fill(
    const std::vector<SequentialPlacedZones>& placed,
    const Domain::Polygon& plate
)
{
    Domain::Polygons polygons;
    for (const SequentialPlacedZones& zones : placed) {
        for (const Domain::Polygons& zone : *zones.zones) {
            for (Domain::Polygon polygon : zone) {
                for (Domain::Point& point : polygon.points) {
                    point += zones.offset_on_bed;
                }
                polygons.push_back(std::move(polygon));
            }
        }
    }
    return Biz::Algorithms::ClipperUtils::
        intersection_ex(Biz::Algorithms::ClipperUtils::union_(polygons), Domain::Polygons{plate});
}

Domain::ExPolygons sequential_gantry_zone_edges(
    const SequentialPlacedZones& placed,
    const Domain::Polygon& plate,
    const float half_width
)
{
    using namespace Biz::Algorithms::ClipperUtils;
    // The plate relative to the instance.
    Domain::Polygon clip = plate;
    for (Domain::Point& point : clip.points) {
        point -= placed.offset_on_bed;
    }
    Domain::ExPolygons edges;
    for (const Domain::Polygons& zone : *placed.zones) {
        Domain::ExPolygons edge = intersection_ex(
            diff_ex(expand(zone, half_width), shrink(zone, half_width)),
            Domain::Polygons{clip}
        );
        edges.insert(edges.end(), edge.begin(), edge.end());
    }
    return edges;
}

bool SequentialClearanceCache::Zones::empty() const
{
    return std::ranges::all_of(slices, [](const Domain::Polygons& zone) { return zone.empty(); });
}

const SequentialClearanceCache::Zones& SequentialClearanceCache::
    gantry_zones(const Domain::ModelInstance& instance, const SequentialClearanceShape& shape)
{
    Key key = make_key(instance, shape);
    auto it = m_zone_entries.find(instance.id().id);
    if (it != m_zone_entries.end() && it->second.key == key) {
        return it->second.zones;
    }

    // Another instance of the same object placed in the same way has the same zones.
    const auto same = std::ranges::find_if(
        m_zone_entries,
        [&](const auto& entry)
        { return entry.first != instance.id().id && entry.second.key == key; }
    );
    Zones zones;
    if (same != m_zone_entries.end()) {
        zones = same->second.zones;
    } else {
        ++m_computations;
        zones = Zones{sequential_gantry_zones(instance, shape), m_computations};
    }
    if (it == m_zone_entries.end()) {
        it = m_zone_entries.emplace(instance.id().id, ZoneEntry{std::move(key), std::move(zones)})
                 .first;
    } else {
        it->second = ZoneEntry{std::move(key), std::move(zones)};
    }
    return it->second.zones;
}

void SequentialClearanceCache::retain(const std::set<std::size_t>& instance_ids)
{
    const auto dropped = [&](const auto& entry) { return !instance_ids.contains(entry.first); };
    std::erase_if(m_entries, dropped);
    std::erase_if(m_zone_entries, dropped);
}

} // namespace Slic3r::App::Plater
