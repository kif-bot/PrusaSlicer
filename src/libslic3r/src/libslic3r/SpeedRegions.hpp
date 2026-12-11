#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

#include "libslic3r/ExPolygon.hpp"

namespace Slic3r {
class ExtrusionEntity;
class ExtrusionEntityCollection;
class PrintRegionConfigView;

// Options that change only the speed of walls and fills, not their geometry: the options of the "Speed" category that
// a modifier may override (see ConfigDefsFDM.cpp), except the ironing speed. Ironing is generated per layer region and
// printed with the speed of its own region, it never shares a path with the walls and fills. Layer regions that differ
// only in these options share their walls and fills. Each part of such an extrusion is printed with the speeds of the
// layer region it lies in, see split_extrusions_by_speed_regions().
//
// gap_fill_speed = 0 also disables the gap fill. Whether gap fill is generated is compared as a geometry option.
inline constexpr std::array<std::string_view, 14> speed_type_options{
    "perimeter_speed",
    "external_perimeter_speed",
    "small_perimeter_speed",
    "gap_fill_speed",
    "bridge_speed",
    "enable_dynamic_overhang_speeds",
    "overhang_speed_0",
    "overhang_speed_1",
    "overhang_speed_2",
    "overhang_speed_3",
    "infill_speed",
    "solid_infill_speed",
    "top_solid_infill_speed",
    "over_bridge_speed",
};

// Are all speed-type options of the two configs equal?
bool
has_equal_speeds(const PrintRegionConfigView& config, const PrintRegionConfigView& other_config);

// Area of a layer region whose speeds differ from the speeds of the layer region storing the split extrusions.
struct SpeedRegionClip
{
    // Index of the layer region in its layer.
    uint16_t layer_region_id;
    ExPolygons expolygons;
};

using SpeedRegionClips = std::vector<SpeedRegionClip>;

// Splits the extrusions entities[begin, end) of the collection at the borders of the clips and sets
// ExtrusionAttributes::speed_region of the parts lying in a clip. Parts outside of all clips keep their attributes.
// The geometry is not changed. Parts shorter than the extrusion width are joined to their neighbour. The parts of a
// single path are kept together in an ExtrusionMultiPath, the top level structure of the collection is preserved.
void split_extrusions_by_speed_regions(
    ExtrusionEntityCollection& collection,
    size_t begin,
    size_t end,
    const SpeedRegionClips& clips
);

// Visits the speed regions set on the paths of the extrusion entity.
void
for_each_speed_region(const ExtrusionEntity& entity, const std::function<void(uint16_t)>& visitor);

} // namespace Slic3r
