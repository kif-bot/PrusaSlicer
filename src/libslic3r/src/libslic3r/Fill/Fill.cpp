#include <oneapi/tbb/scalable_allocator.h>
#include <boost/container/vector.hpp>
#include <memory>
#include <optional>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <utility>
#include <vector>
#include <cassert>
#include <cinttypes>
#include <cstdlib>

#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Domain/BoundingBox.hpp"

#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/Surface.hpp"
// for Arachne based infills
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/Fill/FillBase.hpp"
#include "libslic3r/Fill/FillRectilinear.hpp"
#include "libslic3r/Fill/FillLightning.hpp"
#include "libslic3r/Fill/FillEnsuring.hpp"
#include "libslic3r/Fill/SolidOverBridges.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/ExPolygon.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/ExtrusionRole.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/LayerRegion.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Polyline.hpp"
#include "libslic3r/libslic3r.h"
#include "libslic3r/ShortestPath.hpp"
#include "libslic3r/SpeedRegions.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "libslic3r/HwConfigUtils.hpp"

using namespace Slic3r::Biz;

namespace Slic3r {
namespace BB = Biz::Algorithms::BoundingBox;

namespace FillAdaptive {
struct Octree;
}  // namespace FillAdaptive
namespace FillLightning {
class Generator;
}  // namespace FillLightning

//static constexpr const float NarrowInfillAreaThresholdMM = 3.f;

struct SurfaceFillParams
{
	// Zero based extruder ID.
    unsigned int 	extruder = 0;
	// Infill pattern, adjusted for the density etc.
    Domain::InfillPattern  	pattern = Domain::InfillPattern(0);

    // FillBase
    // in unscaled coordinates
    double    	spacing = 0.;
    // infill / perimeter overlap, in unscaled coordinates
//    double    	overlap = 0.;
    // Angle as provided by the region config, in radians.
    float       	angle = 0.f;
    // Is bridging used for this fill? Bridging parameters may be used even if this->flow.bridge() is not set.
    bool 			bridge;
    // Non-negative for a bridge.
    float 			bridge_angle = 0.f;
    // Non-negative for a solid infill laid across a bridge of the layer below: the angle to fill it with.
    float 			solid_angle = -1.f;

    // FillParams
    float       	density = 0.f;
    // Don't adjust spacing to fill the space evenly.
//    bool        	dont_adjust = false;
    // Length of the infill anchor along the perimeter line.
    // 1000mm is roughly the maximum length line that fits into a 32bit coord_t.
    float 			anchor_length     = 1000.f;
    float 			anchor_length_max = 1000.f;

    // width, height of extrusion, nozzle diameter, is bridge
    // For the output, for fill generator.
    Flow 			flow;

	// For the output
	ExtrusionRole	extrusion_role{ ExtrusionRole::None };

	// Various print settings?

	// Index of this entry in a linear vector.
    size_t 			idx = 0;


	bool operator<(const SurfaceFillParams &rhs) const {
#define RETURN_COMPARE_NON_EQUAL(KEY) if (this->KEY < rhs.KEY) return true; if (this->KEY > rhs.KEY) return false;
#define RETURN_COMPARE_NON_EQUAL_TYPED(TYPE, KEY) if (TYPE(this->KEY) < TYPE(rhs.KEY)) return true; if (TYPE(this->KEY) > TYPE(rhs.KEY)) return false;

		// Sort first by decreasing bridging angle, so that the bridges are processed with priority when trimming one layer by the other.
		if (this->bridge_angle > rhs.bridge_angle) return true; 
		if (this->bridge_angle < rhs.bridge_angle) return false;

		RETURN_COMPARE_NON_EQUAL(extruder);
		RETURN_COMPARE_NON_EQUAL_TYPED(unsigned, pattern);
		RETURN_COMPARE_NON_EQUAL(spacing);
//		RETURN_COMPARE_NON_EQUAL(overlap);
		RETURN_COMPARE_NON_EQUAL(angle);
		RETURN_COMPARE_NON_EQUAL(solid_angle);
		RETURN_COMPARE_NON_EQUAL(density);
//		RETURN_COMPARE_NON_EQUAL_TYPED(unsigned, dont_adjust);
		RETURN_COMPARE_NON_EQUAL(anchor_length);
		RETURN_COMPARE_NON_EQUAL(anchor_length_max);
		RETURN_COMPARE_NON_EQUAL(flow.width());
		RETURN_COMPARE_NON_EQUAL(flow.height());
		RETURN_COMPARE_NON_EQUAL(flow.nozzle_diameter());
		RETURN_COMPARE_NON_EQUAL_TYPED(unsigned, bridge);
		return this->extrusion_role.lower(rhs.extrusion_role);
	}

	bool operator==(const SurfaceFillParams &rhs) const {
		return  this->extruder 			== rhs.extruder 		&&
				this->pattern 			== rhs.pattern 			&&
				this->spacing 			== rhs.spacing 			&&
//				this->overlap 			== rhs.overlap 			&&
				this->angle   			== rhs.angle   			&&
				this->solid_angle		== rhs.solid_angle		&&
				this->bridge   			== rhs.bridge   		&&
//				this->bridge_angle 		== rhs.bridge_angle		&&
				this->density   		== rhs.density   		&&
//				this->dont_adjust   	== rhs.dont_adjust 		&&
				this->anchor_length  	== rhs.anchor_length    &&
				this->anchor_length_max == rhs.anchor_length_max &&
				this->flow 				== rhs.flow 			&&
				this->extrusion_role	== rhs.extrusion_role;
	}
};

struct SurfaceFill {
	SurfaceFill(const SurfaceFillParams& params) : region_id(size_t(-1)), surface(stCount, ExPolygon()), params(params) {}

	size_t 				region_id;
	Surface 			surface;
	ExPolygons       	expolygons;
	SurfaceFillParams	params;
    // Other regions whose surfaces are filled together with the surfaces of region_id.
    std::vector<size_t> merged_region_ids;
};

static inline bool fill_type_monotonic(Domain::InfillPattern pattern)
{
	return pattern == Domain::InfillPattern::ipMonotonic || pattern == Domain::InfillPattern::ipMonotonicLines;
}

// The bridges of the layer below, grouped by their angle.
static std::vector<std::pair<float, Polygons>> lower_layer_bridges(const Layer& layer)
{
    std::vector<std::pair<float, Polygons>> bridges;
    if (layer.lower_layer == nullptr)
        return bridges;
    for (const LayerRegion* layerm : layer.lower_layer->regions())
        for (const Surface& surface : layerm->fill_surfaces())
            if (surface.is_bridge() && surface.bridge_angle >= 0) {
                auto it = std::find_if(
                    bridges.begin(),
                    bridges.end(),
                    [&surface](const auto& b)
                    { return std::abs(b.first - float(surface.bridge_angle)) < EPSILON; }
                );
                if (it == bridges.end())
                    it = bridges.insert(bridges.end(), {float(surface.bridge_angle), Polygons()});
                append(it->second, Algorithms::ExPolygon::to_polygons(surface.expolygon));
            }
    return bridges;
}

// Whether the filler of internal solid infill (make_fill_polylines() in FillEnsuring.cpp) keeps lines of the given
// direction over the area `over` when it fills the expolygon. It cuts the expolygon, opened by two spacings and inset
// by half a spacing, with lines a spacing apart, the first one at the edge of its bounding box across the lines. It
// keeps the pieces longer than a spacing, and drops runs of those shorter than 4 mm (MAX_LINE_LENGTH_TO_FILTER),
// filling what is left along its length. Here at least half of the length of the lines over `over`, as they would be
// in the inset area without the opening, has to be in pieces at least 4 mm long.
static bool lays_long_lines(
    const ExPolygon& expolygon,
    const double direction,
    const coord_t spacing,
    Polygons over
)
{
    Polygons area = Algorithms::ExPolygon::to_polygons(expolygon);
    Algorithms::Polygon::rotate(area, -direction);
    Algorithms::Polygon::rotate(over, -direction);
    const BoundingBox bbox = get_extents(area);
    Polylines lines;
    for (coord_t y = bbox.max.y(); y > bbox.min.y(); y -= spacing)
        lines.emplace_back(Point{bbox.min.x() - 1, y}, Point{bbox.max.x() + 1, y});
    const Polygons inner = shrink(
        intersection(area, opening(area, float(2 * spacing), float(3 * spacing))),
        float(0.5 * spacing)
    );
    Polylines long_lines;
    for (Polyline& piece : intersection_pl(lines, inner))
        if (piece.length() >= scaled<double>(4.))
            long_lines.push_back(std::move(piece));
    double total = 0., in_long_lines = 0.;
    for (const Polyline& line :
         intersection_pl(lines, intersection(shrink(area, float(0.5 * spacing)), over)))
        total += line.length();
    for (const Polyline& line : intersection_pl(long_lines, over))
        in_long_lines += line.length();
    return total > 0. && in_long_lines >= 0.5 * total;
}

// The base angle of the solid infill of a region in degrees: solid_fill_angle, or fill_angle when it is not set.
static double solid_fill_angle(const PrintRegionConfigView& config)
{
    const std::optional<int> angle = config.get<std::optional<int>>("solid_fill_angle");
    return angle ? double(*angle) : config.get<double>("fill_angle");
}

// The first solid layer above a bridge is laid across it, so that its lines rest on many bridge lines instead of
// running along them and dropping into the gaps between them. Where the direction of the solid infill of this layer
// (the solid infill angle, turned by 90 degrees on every other layer) crosses a bridge of the layer below at less than 60
// degrees, the internal solid surfaces are split by that bridge, grown by three extrusion spacings so that narrow
// strips between the bridge and the edge of the surface go with it, but not onto the other bridges, which the layer
// may already cross. Each part resting on such a bridge gets the angle across the bridge as its bridge_angle (which
// the filler takes as its angle).
// The filler of internal solid infill lays lines only in areas wider than four spacings, and fills narrower ones
// along their length (FillEnsuring.cpp). So parts narrower than that stay with the rest of the surface, and so do
// parts where the lines across the bridge would be shorter than 4 mm, which the filler drops too
// (MAX_LINE_LENGTH_TO_FILTER). The rest of the surface keeps the layer's direction. Where a piece of it would be
// too narrow for lines, it is widened into the parts around it. A piece resting on a bridge, which the layer crosses,
// is widened until its lines are long enough to be kept, or the filler would lay it along the bridge. Where such a
// piece is still too small, the parts next to it are given up, and the area is filled as without the split.
std::vector<Surface> split_solid_over_bridges(
    const SurfaceCollection& fill_surfaces,
    const std::vector<std::pair<float, Polygons>>& lower_bridges,
    const float spacing,
    const double fill_angle,
    const size_t layer_idx
)
{
    // Whether the filler of internal solid infill lays lines in the area, see FillEnsuring.cpp.
    const auto fillable = [spacing](const ExPolygon& expolygon)
    { return !shrink_ex(Algorithms::ExPolygon::to_polygons(expolygon), 2.f * spacing).empty(); };
    // Whether it lays lines of the given direction there that are long enough to be kept, over all of it or over the
    // given part of it.
    const auto lays_lines =
        [spacing](
            const ExPolygon& expolygon,
            const double direction,
            const Polygons* over = nullptr
        )
    {
        return lays_long_lines(
            expolygon,
            direction,
            coord_t(spacing),
            over ? *over : Algorithms::ExPolygon::to_polygons(expolygon)
        );
    };
    std::vector<Surface> out;
    out.reserve(fill_surfaces.size());
    for (const Surface& surface : fill_surfaces) {
        if (surface.surface_type != stInternalSolid || lower_bridges.empty()) {
            out.push_back(surface);
            continue;
        }
        // The angle of the solid infill of this layer, see Fill::_infill_direction().
        const double angle_of_layer = fill_angle
            + (((layer_idx / std::max(1, int(surface.thickness_layers))) & 1) ? 0.5 * M_PI : 0.);
        const Polygons surface_polygons = Algorithms::ExPolygon::to_polygons(surface.expolygon);
        // The part of the surface resting on each bridge.
        std::vector<Polygons> footprints;
        footprints.reserve(lower_bridges.size());
        for (const auto& [angle, polygons] : lower_bridges)
            footprints.push_back(intersection(surface_polygons, polygons));
        // The parts laid across a bridge, with their angles.
        std::vector<std::pair<ExPolygon, double>> parts;
        Polygons over_bridges;
        for (size_t bridge_idx = 0; bridge_idx < lower_bridges.size(); ++bridge_idx) {
            const auto& [angle, polygons] = lower_bridges[bridge_idx];
            const double difference = std::fmod(std::abs(angle_of_layer - angle), M_PI);
            if (std::min(difference, M_PI - difference) >= M_PI / 3. - EPSILON)
                continue;
            const double across = std::fmod(angle + 0.5 * M_PI, M_PI);
            Polygons other_footprints;
            for (size_t other_idx = 0; other_idx < footprints.size(); ++other_idx)
                if (other_idx != bridge_idx)
                    append(other_footprints, footprints[other_idx]);
            const Polygons zone = diff(
                intersection(surface_polygons, expand(polygons, 3.f * spacing)),
                other_footprints
            );
            for (ExPolygon& part :
                 over_bridges.empty() ? union_ex(zone) : diff_ex(zone, over_bridges))
                if (lays_lines(part, across)) {
                    append(over_bridges, Algorithms::ExPolygon::to_polygons(part));
                    parts.emplace_back(std::move(part), across);
                }
        }
        if (parts.empty()) {
            out.push_back(surface);
            continue;
        }
        // The bridges under the rest of the surface.
        Polygons under_rest;
        for (const Polygons& footprint : footprints)
            append(under_rest, footprint);
        under_rest           = diff(under_rest, over_bridges);
        // The part of a piece of the rest resting on a bridge.
        const auto on_bridge = [&under_rest](const ExPolygon& rest)
        { return intersection(Algorithms::ExPolygon::to_polygons(rest), under_rest); };
        Polygons widened;
        for (const ExPolygon& rest : diff_ex(surface_polygons, over_bridges)) {
            const Polygons rest_polygons = Algorithms::ExPolygon::to_polygons(rest);
            if (const Polygons resting = on_bridge(rest); !resting.empty()) {
                if (!lays_lines(rest, angle_of_layer, &resting))
                    append(widened, expand(rest_polygons, scaled<float>(4.) + 3.f * spacing));
            } else if (!fillable(rest))
                append(widened, expand(rest_polygons, 2.5f * spacing));
        }
        std::vector<std::pair<ExPolygon, double>> trimmed;
        for (auto& [part, across] : parts)
            for (ExPolygon& piece :
                 widened.empty() ? ExPolygons{std::move(part)} : diff_ex(part, widened))
                if (lays_lines(piece, across))
                    trimmed.emplace_back(std::move(piece), across);
        // A piece of the rest on a bridge still too small for lines takes back the parts next to it, which are then
        // filled at the layer's direction as without the split.
        ExPolygons rests;
        // Each pass gives up at least one part, so it ends after as many passes as there are parts.
        while (!trimmed.empty()) {
            over_bridges.clear();
            for (const auto& [part, across] : trimmed)
                append(over_bridges, Algorithms::ExPolygon::to_polygons(part));
            rests = diff_ex(surface_polygons, over_bridges);
            Polygons too_small;
            for (const ExPolygon& rest : rests)
                if (const Polygons resting = on_bridge(rest);
                    !resting.empty() && !lays_lines(rest, angle_of_layer, &resting))
                    append(too_small, expand(Algorithms::ExPolygon::to_polygons(rest), spacing));
            if (too_small.empty())
                break;
            const size_t count = trimmed.size();
            std::erase_if(
                trimmed,
                [&too_small](const auto& part)
                {
                    return !intersection(Algorithms::ExPolygon::to_polygons(part.first), too_small)
                                .empty();
                }
            );
            if (trimmed.size() == count)
                trimmed.clear();
        }
        if (trimmed.empty()) {
            out.push_back(surface);
            continue;
        }
        for (auto& [part, across] : trimmed) {
            out.emplace_back(surface, std::move(part));
            out.back().bridge_angle = across;
        }
        for (ExPolygon& rest : rests)
            out.emplace_back(surface, std::move(rest));
    }
    return out;
}

std::vector<SurfaceFill> group_fills(const Layer &layer)
{
	std::vector<SurfaceFill> surface_fills;

	// Fill in a map of a region & surface to SurfaceFillParams.
	std::set<SurfaceFillParams> 						set_surface_params;
	std::vector<std::vector<const SurfaceFillParams*>> 	region_to_surface_params(layer.regions().size(), std::vector<const SurfaceFillParams*>());
    SurfaceFillParams									params;
    bool 												has_internal_voids = false;
    // The surfaces to fill per region, the internal solid surfaces split by the bridges of the layer below.
    std::vector<std::vector<Surface>>					region_surfaces(layer.regions().size());
    const std::vector<std::pair<float, Polygons>>		lower_bridges = lower_layer_bridges(layer);
	for (size_t region_id = 0; region_id < layer.regions().size(); ++ region_id) {
		const LayerRegion  &layerm = *layer.regions()[region_id];
        region_surfaces[region_id] = split_solid_over_bridges(
            layerm.fill_surfaces(),
            lower_bridges,
            layerm.flow(frSolidInfill).scaled_spacing(),
            deg2rad(solid_fill_angle(layerm.region().config())),
            layer.id() - layer.object()->get_layer(0)->id()
        );
		region_to_surface_params[region_id].assign(region_surfaces[region_id].size(), nullptr);
	    for (const Surface &surface : region_surfaces[region_id])
	        if (surface.surface_type == stInternalVoid)
	        	has_internal_voids = true;
	        else {
		        const PrintRegion &region = layerm.region();
		        const PrintRegionConfigView &region_config = region.config();
		        FlowRole extrusion_role = surface.is_top() ? frTopSolidInfill : (surface.is_solid() ? frSolidInfill : frInfill);
		        bool     is_bridge 	    = layer.id() > 0 && surface.is_bridge();
		        params.extruder 	 = layerm.region().extruder(extrusion_role);
		        params.pattern 		 = layerm.region().extruder_config_value<Domain::InfillPattern>("fill_pattern", extrusion_role);
		        params.density       = float(region.extruder_config_value<Domain::Percentage>("fill_density", FlowRole::frInfill).value);

		        if (surface.is_solid()) {
		            params.density = 100.f;
					//FIXME for non-thick bridges, shall we allow a bottom surface pattern?
		            params.pattern = (surface.is_external() && ! is_bridge) ? 
						(surface.is_top() ? region_config.get<Domain::InfillPattern>("top_fill_pattern") : region_config.get<Domain::InfillPattern>("bottom_fill_pattern")) :
		                fill_type_monotonic(region_config.get<Domain::InfillPattern>("top_fill_pattern")) ? Domain::InfillPattern::ipMonotonic : Domain::InfillPattern::ipRectilinear;
		        } else if (params.density <= 0)
		            continue;

		        if (is_bridge) {
		            params.extrusion_role = ExtrusionRole::BridgeInfill;
                } else {
                    if (surface.is_solid()) {
                        if (surface.is_top()) {
                            params.extrusion_role = ExtrusionRole::TopSolidInfill;
                        } else {
                            params.extrusion_role = ExtrusionRole::SolidInfill;
                        }
                    } else {
                        params.extrusion_role = ExtrusionRole::InternalInfill;
                    }
                }
		        // An internal solid surface resting on a bridge has the angle to fill it with in its bridge_angle.
		        params.bridge_angle = surface.surface_type == stInternalSolid ? -1.f : float(surface.bridge_angle);
		        params.angle 		= float(deg2rad(
		            surface.is_solid() ? solid_fill_angle(region_config) : region_config.get<double>("fill_angle")));
		        params.solid_angle 	= surface.surface_type == stInternalSolid ? float(surface.bridge_angle) : -1.f;

		        // Calculate the actual flow we'll be using for this infill.
		        params.bridge = is_bridge || Fill::use_bridge_flow(params.pattern);
				params.flow   = params.bridge ?
					// Always enable thick bridges for internal bridges.
					layerm.bridging_flow(extrusion_role, surface.is_bridge() && ! surface.is_external()) :
					layerm.flow(extrusion_role, (surface.thickness == -1) ? layer.height : surface.thickness);

				// Calculate flow spacing for infill pattern generation.
		        if (surface.is_solid() || is_bridge) {
		            params.spacing = params.flow.spacing();
		            // Don't limit anchor length for solid or bridging infill.
		            params.anchor_length = 1000.f;
					params.anchor_length_max = 1000.f;
		        } else {
					// Internal infill. Calculating infill line spacing independent of the current layer height and 1st layer status,
					// so that internall infill will be aligned over all layers of the current region.
		            params.spacing = layerm.region().flow(*layer.object(), frInfill, layer.object()->config().get<double>("layer_height"), false).spacing();
		            // Anchor a sparse infill to inner perimeters with the following anchor length:
			        params.anchor_length = float(layerm.region().extruder_config_value<Domain::FloatOrPercentage>("infill_anchor", FlowRole::frInfill).get_abs_value(params.spacing));
					params.anchor_length_max = float(layerm.region().extruder_config_value<Domain::FloatOrPercentage>("infill_anchor_max", FlowRole::frInfill).get_abs_value(params.spacing));
					params.anchor_length = std::min(params.anchor_length, params.anchor_length_max);
				}

		        auto it_params = set_surface_params.find(params);
		        if (it_params == set_surface_params.end())
		        	it_params = set_surface_params.insert(it_params, params);
		        region_to_surface_params[region_id][&surface - &region_surfaces[region_id].front()] = &(*it_params);
		    }
	}

	surface_fills.reserve(set_surface_params.size());
	for (const SurfaceFillParams &params : set_surface_params) {
		const_cast<SurfaceFillParams&>(params).idx = surface_fills.size();
		surface_fills.emplace_back(params);
	}

	for (size_t region_id = 0; region_id < layer.regions().size(); ++ region_id) {
	    for (const Surface &surface : region_surfaces[region_id])
	        if (surface.surface_type != stInternalVoid) {
			const SurfaceFillParams *params = region_to_surface_params[region_id][&surface - &region_surfaces[region_id].front()];
				if (params != nullptr) {
	        		SurfaceFill &fill = surface_fills[params->idx];
                    if (fill.region_id == size_t(-1)) {
	        			fill.region_id = region_id;
	        			fill.surface = surface;
	        			fill.expolygons.emplace_back(std::move(fill.surface.expolygon));
	        		} else {
	        			fill.expolygons.emplace_back(surface.expolygon);
	        			if (region_id != fill.region_id && std::ranges::find(fill.merged_region_ids, region_id) == fill.merged_region_ids.end())
	        				fill.merged_region_ids.push_back(region_id);
	        		}
				}
	        }
	}

	{
		Polygons all_polygons;
		for (SurfaceFill &fill : surface_fills)
			if (! fill.expolygons.empty()) {
				if (fill.expolygons.size() > 1 || ! all_polygons.empty()) {
					Polygons polys = Algorithms::ExPolygon::to_polygons(std::move(fill.expolygons));
		            // Make a union of polygons, use a safety offset, subtract the preceding polygons.
				    // Bridges are processed first (see SurfaceFill::operator<())
		            fill.expolygons = all_polygons.empty() ? union_safety_offset_ex(polys) : diff_ex(polys, all_polygons, ApplySafetyOffset::Yes);
					append(all_polygons, std::move(polys));
				} else if (&fill != &surface_fills.back())
					append(all_polygons, Algorithms::ExPolygon::to_polygons(fill.expolygons));
	        }
	}

    // we need to detect any narrow surfaces that might collapse
    // when adding spacing below
    // such narrow surfaces are often generated in sloping walls
    // by bridge_over_infill() and combine_infill() as a result of the
    // subtraction of the combinable area from the layer infill area,
    // which leaves small areas near the perimeters
    // we are going to grow such regions by overlapping them with the void (if any)
    // TODO: detect and investigate whether there could be narrow regions without
    // any void neighbors
    if (has_internal_voids) {
    	// Internal voids are generated only if "infill_only_where_needed" or "infill_every_layers" are active.
        coord_t  distance_between_surfaces = 0;
        Polygons surfaces_polygons;
        Polygons voids;
		int      region_internal_infill = -1;
		int		 region_solid_infill = -1;
		int		 region_some_infill = -1;
    	for (SurfaceFill &surface_fill : surface_fills)
			if (! surface_fill.expolygons.empty()) {
    			distance_between_surfaces = std::max(distance_between_surfaces, surface_fill.params.flow.scaled_spacing());
				append((surface_fill.surface.surface_type == stInternalVoid) ? voids : surfaces_polygons, Algorithms::ExPolygon::to_polygons(surface_fill.expolygons));
				if (surface_fill.surface.surface_type == stInternalSolid)
					region_internal_infill = (int)surface_fill.region_id;
				if (surface_fill.surface.is_solid())
					region_solid_infill = (int)surface_fill.region_id;
				if (surface_fill.surface.surface_type != stInternalVoid)
					region_some_infill = (int)surface_fill.region_id;
			}
    	if (! voids.empty() && ! surfaces_polygons.empty()) {
    		// First clip voids by the printing polygons, as the voids were ignored by the loop above during mutual clipping.
    		voids = diff(voids, surfaces_polygons);
	        // Corners of infill regions, which would not be filled with an extrusion path with a radius of distance_between_surfaces/2
	        Polygons collapsed = diff(
	            surfaces_polygons,
				opening(surfaces_polygons, float(distance_between_surfaces /2), float(distance_between_surfaces / 2 + ClipperSafetyOffset)));
	        //FIXME why the voids are added to collapsed here? First it is expensive, second the result may lead to some unwanted regions being
	        // added if two offsetted void regions merge.
	        // polygons_append(voids, collapsed);
	        ExPolygons extensions = intersection_ex(expand(collapsed, float(distance_between_surfaces)), voids, ApplySafetyOffset::Yes);
	        // Now find an internal infill SurfaceFill to add these extrusions to.
	        SurfaceFill *internal_solid_fill = nullptr;
			unsigned int region_id = 0;
			if (region_internal_infill != -1)
				region_id = region_internal_infill;
			else if (region_solid_infill != -1)
				region_id = region_solid_infill;
			else if (region_some_infill != -1)
				region_id = region_some_infill;
			const LayerRegion& layerm = *layer.regions()[region_id];
	        for (SurfaceFill &surface_fill : surface_fills)
	        	if (surface_fill.surface.surface_type == stInternalSolid && std::abs(layer.height - surface_fill.params.flow.height()) < EPSILON) {
	        		internal_solid_fill = &surface_fill;
	        		break;
	        	}
	        if (internal_solid_fill == nullptr) {
	        	// Produce another solid fill.
		        params.extruder 	 = layerm.region().extruder(frSolidInfill);
	            params.pattern 		 = fill_type_monotonic(layerm.region().config().get<Domain::InfillPattern>("top_fill_pattern")) ? Domain::InfillPattern::ipMonotonic : Domain::InfillPattern::ipRectilinear;
	            params.density 		 = 100.f;
		        params.extrusion_role = ExtrusionRole::InternalInfill;
		        params.angle 		= float(deg2rad(solid_fill_angle(layerm.region().config())));
		        params.solid_angle 	= -1.f;
		        // calculate the actual flow we'll be using for this infill
				params.flow = layerm.flow(frSolidInfill);
		        params.spacing = params.flow.spacing();	        
				surface_fills.emplace_back(params);
				surface_fills.back().surface.surface_type = stInternalSolid;
				surface_fills.back().surface.thickness = layer.height;
				surface_fills.back().expolygons = std::move(extensions);
	        } else {
	        	append(extensions, std::move(internal_solid_fill->expolygons));
	        	internal_solid_fill->expolygons = union_ex(extensions);
	        }
		}
    }

    // Use Domain::InfillPattern::ipEnsuring pattern for all internal Solids.
    {
        for (SurfaceFill& fill : surface_fills) {
            if (fill.surface.surface_type == stInternalSolid) {
                fill.params.pattern = Domain::InfillPattern::ipEnsuring;
            }
        }
    }

    return surface_fills;
}

#ifdef SLIC3R_DEBUG_SLICE_PROCESSING
void export_group_fills_to_svg(const char *path, const std::vector<SurfaceFill> &fills)
{
    BoundingBox bbox;
    for (const auto &fill : fills)
        for (const auto &expoly : fill.expolygons)
            bbox.merge(get_extents(expoly));
    Point legend_size = export_surface_type_legend_to_svg_box_size();
    Point legend_pos(bbox.min(0), bbox.max(1));
    bbox.merge(Point(std::max(bbox.min(0) + legend_size(0), bbox.max(0)), bbox.max(1) + legend_size(1)));

    Biz::Algorithms::SVG::SVG svg(path, bbox);
    const float transparency = 0.5f;
    for (const auto &fill : fills)
        for (const auto &expoly : fill.expolygons)
            svg.draw(expoly, surface_type_to_color_name(fill.surface.surface_type), transparency);
    export_surface_type_legend_to_svg(svg, legend_pos);
    svg.Close(); 
}
#endif

// Areas of the regions merged into the fill whose speeds differ from the speeds of the region storing the fill.
static SpeedRegionClips speed_region_clips(const Layer& layer, const SurfaceFill& surface_fill)
{
    SpeedRegionClips clips;
    const PrintRegionConfigView& config =
        layer.get_region(int(surface_fill.region_id))->region().config();
    for (const size_t region_id : surface_fill.merged_region_ids) {
        const LayerRegion& layerm = *layer.get_region(int(region_id));
        if (!has_equal_speeds(config, layerm.region().config())) {
            clips.push_back({uint16_t(region_id), to_expolygons(layerm.slices().surfaces)});
        }
    }
    return clips;
}

static void insert_fills_into_islands(Layer &layer, uint32_t fill_region_id, uint32_t fill_begin, uint32_t fill_end)
{
	if (fill_begin < fill_end) {
    	// Sort the extrusion range into its LayerIsland.
	    // Traverse the slices in an increasing order of bounding box size, so that the islands inside another islands are tested first,
	    // so we can just test a point inside ExPolygon::contour and we may skip testing the holes.
	    auto point_inside_surface = [&layer](const size_t lslice_idx, const Point &point) {
	        const BoundingBox &bbox = layer.lslices_ex[lslice_idx].bbox;
	        return point.x() >= bbox.min.x() && point.x() < bbox.max.x() &&
	               point.y() >= bbox.min.y() && point.y() < bbox.max.y() &&
                   Algorithms::Polygon::contains(layer.lslices[lslice_idx].contour, point);
	    };
	    Point point = layer.get_region(fill_region_id)->fills().entities[fill_begin]->first_point();
	    int lslice_idx = int(layer.lslices_ex.size()) - 1;
	    for (; lslice_idx >= 0; -- lslice_idx)
	        if (point_inside_surface(lslice_idx, point))
	        	break;
	    assert(lslice_idx >= 0);
	    if (lslice_idx >= 0) {
	    	LayerSlice &lslice = layer.lslices_ex[lslice_idx];
	    	// Find an island.
	    	LayerIsland *island = nullptr;
	    	if (lslice.islands.size() == 1) {
	    		// Cool, just save the extrusions in there.
	    		island = &lslice.islands.front();
	    	} else {
	    		// The infill was created for one of the infills.
	    		// In case of ironing, the infill may not fall into any of the infill expolygons either.
	    		// In case of some numerical error, the infill may not fall into any of the infill expolygons either.
	    		// 1) Try an exact test, it should be cheaper than a closest region test.
	    		for (LayerIsland &li : lslice.islands) {
	    			const BoundingBoxes &bboxes     = li.fill_expolygons_composite() ?
	    				layer.get_region(li.perimeters.region())->fill_expolygons_composite_bboxes() :
	    				layer.get_region(li.fill_region_id)->fill_expolygons_bboxes();
	    			const ExPolygons 	&expolygons = li.fill_expolygons_composite() ? 
	    				layer.get_region(li.perimeters.region())->fill_expolygons_composite() :
	    				layer.get_region(li.fill_region_id)->fill_expolygons();
	    			for (uint32_t fill_expolygon_id : li.fill_expolygons)
	    				if (bboxes[fill_expolygon_id].contains(point) && Algorithms::ExPolygon::contains(expolygons[fill_expolygon_id], point)) {
	    					island = &li;
	    					goto found;
	    				}
	    		}
	    		// 2) Find closest fill_expolygon, branch and bound by distance to bounding box.
				{
					struct Island {
						uint32_t island_idx;
						uint32_t expolygon_idx;
						double   distance2;
					};
	    			std::vector<Island> islands_sorted;
	    			for (uint32_t island_idx = 0; island_idx < uint32_t(lslice.islands.size()); ++ island_idx) {
	    				const LayerIsland   &li     = lslice.islands[island_idx];
	    				const BoundingBoxes &bboxes = li.fill_expolygons_composite() ?
	    					layer.get_region(li.perimeters.region())->fill_expolygons_composite_bboxes() :
	    					layer.get_region(li.fill_region_id)->fill_expolygons_bboxes();
	    				for (uint32_t fill_expolygon_id : li.fill_expolygons)
							islands_sorted.push_back({ island_idx, fill_expolygon_id, BB::distance_squared(bboxes[fill_expolygon_id], point) });
	    			}
	    			std::sort(islands_sorted.begin(), islands_sorted.end(), [](auto &l, auto &r){ return l.distance2 < r.distance2; });
	    			auto dist_min2 = std::numeric_limits<double>::max();
	    			for (uint32_t sorted_bbox_idx = 0; sorted_bbox_idx < uint32_t(islands_sorted.size()); ++ sorted_bbox_idx) {
	    				const Island &isl = islands_sorted[sorted_bbox_idx];
	    				if (isl.distance2 > dist_min2)
							// Branch & bound condition.
	    					break;
	    				LayerIsland		  &li         = lslice.islands[isl.island_idx];
	    				const ExPolygons  &expolygons = li.fill_expolygons_composite() ?
	    					layer.get_region(li.perimeters.region())->fill_expolygons_composite() :
	    					layer.get_region(li.fill_region_id)->fill_expolygons();
	    				double d2 = (Slic3r::point_projection(expolygons[isl.expolygon_idx], point) - point).cast<double>().squaredNorm();
	    				if (d2 < dist_min2) {
	    					dist_min2 = d2;
	    					island = &li;
	    				}
	    			}
				}
	    	found:;
	    	}
	    	assert(island);
	    	if (island)
	    		island->add_fill_range(LayerExtrusionRange{ fill_region_id, { fill_begin, fill_end }});
	    }
    }
}

void Layer::clear_fills()
{
    for (LayerRegion* layerm : m_regions) {
        layerm->m_fills.clear();
        layerm->m_fills_without_speed_limits.clear();
    }

    for (LayerSlice &lslice : lslices_ex)
		for (LayerIsland &island : lslice.islands)
			island.fills.clear();
}

namespace {
// The area of the layer below that holds a bridge end, grown by a tolerance.
class BridgeAnchorArea
{
public:
    BridgeAnchorArea(const ExPolygons& lower_slices, const float tolerance) :
        m_expolygons(expand_ex(Algorithms::ExPolygon::to_polygons(lower_slices), tolerance))
    {
        m_bboxes.reserve(m_expolygons.size());
        for (const ExPolygon& expolygon : m_expolygons)
            m_bboxes.emplace_back(Algorithms::ExPolygon::get_extents(expolygon));
    }

    bool holds(const Point& point) const
    {
        for (size_t idx = 0; idx < m_expolygons.size(); ++idx)
            if (m_bboxes[idx].contains(point)
                && Algorithms::ExPolygon::contains(m_expolygons[idx], point))
                return true;
        return false;
    }

private:
    ExPolygons m_expolygons;
    BoundingBoxes m_bboxes;
};

// The first bead of a bridge has nothing to stick to where it starts over air.
// Start a bridge on its held end when only the other end floats.
// A no_sort (monotonic) fill is reversed as a whole, which keeps it monotonic.
// Otherwise single polylines are reversed; the returned flags mark the polylines
// whose direction has to be kept by the chaining. An empty result keeps all reversible.
std::vector<bool> start_bridge_on_held_end(
    Polylines& polylines,
    const bool no_sort,
    const BridgeAnchorArea& anchor_area
)
{
    auto starts_on_air = [&anchor_area](const Polyline& first, const Polyline& last)
    { return !anchor_area.holds(first.first_point()) && anchor_area.holds(last.last_point()); };

    std::vector<bool> keep_direction;
    if (polylines.empty() || polylines.front().empty() || polylines.back().empty())
        return keep_direction;

    if (no_sort) {
        if (starts_on_air(polylines.front(), polylines.back())) {
            std::reverse(polylines.begin(), polylines.end());
            for (Polyline& polyline : polylines)
                polyline.reverse();
        }
        return keep_direction;
    }

    for (Polyline& polyline : polylines) {
        const bool reverse = polyline.is_valid() && starts_on_air(polyline, polyline);
        if (reverse) {
            if (keep_direction.empty())
                keep_direction.assign(polylines.size(), false);
            polyline.reverse();
            keep_direction[&polyline - polylines.data()] = true;
        }
    }
    return keep_direction;
}
} // namespace

void Layer::make_fills(
    const FillAdaptive::Octrees& adaptive_fill_octrees,
    FillLightning::Generator* lightning_generator
)
{
	this->clear_fills();

    std::vector<SurfaceFill>      surface_fills       = group_fills(*this);
    const Domain::BoundingBox2crd bbox                = this->object()->bounding_box();
    const auto                    resolution          = this->object()->print()->config().get<double>("gcode_resolution");
    const auto                    perimeter_generator = this->object()->config().get<Domain::PerimeterGeneratorType>("perimeter_generator");

#ifdef SLIC3R_DEBUG_SLICE_PROCESSING
	{
		static int iRun = 0;
		export_group_fills_to_svg(debug_out_path("Layer-fill_surfaces-10_fill-final-%d.svg", iRun ++).c_str(), surface_fills);
	}
#endif /* SLIC3R_DEBUG_SLICE_PROCESSING */

	size_t first_object_layer_id = this->object()->get_layer(0)->id();
    // Built on the first bridge of this layer.
    std::optional<BridgeAnchorArea> bridge_anchor_area;
    for (SurfaceFill &surface_fill : surface_fills) {
        LayerRegion &layerm = *m_regions[surface_fill.region_id];

        // Create the filler object.
        std::unique_ptr<Fill> f = std::unique_ptr<Fill>(Fill::new_from_type(surface_fill.params.pattern));
        f->set_bounding_box(bbox);
		// Layer ID is used for orienting the infill in alternating directions.
		// Layer::id() returns layer ID including raft layers, subtract them to make the infill direction independent
		// from raft.
        f->layer_id = this->id() - first_object_layer_id;
        f->z 		= this->print_z;
        f->angle 	= surface_fill.params.angle;
        f->adapt_fill_octree = adaptive_fill_octrees.for_region(surface_fill.region_id);
        f->region_config = layerm.region().config();

        if (surface_fill.params.pattern == Domain::InfillPattern::ipLightning)
            dynamic_cast<FillLightning::Filler*>(f.get())->generator = lightning_generator;

        if (surface_fill.params.pattern == Domain::InfillPattern::ipEnsuring) {
            auto *fill_ensuring = dynamic_cast<FillEnsuring *>(f.get());
            assert(fill_ensuring != nullptr);
            fill_ensuring->print_region_config = m_regions[surface_fill.region_id]->region().config();
        }

        // calculate flow spacing for infill pattern generation
        bool using_internal_flow = ! surface_fill.surface.is_solid() && ! surface_fill.params.bridge;
        double link_max_length = 0.;
        if (! surface_fill.params.bridge) {
#if 0
            link_max_length = layerm.region()->config().get_abs_value(surface.is_external() ? "external_fill_link_max_length" : "fill_link_max_length", flow.spacing());
//            printf("flow spacing: %f,  is_external: %d, link_max_length: %lf\n", flow.spacing(), int(surface.is_external()), link_max_length);
#else
            if (surface_fill.params.density > 80.) // 80%
                link_max_length = 3. * f->spacing;
#endif
        }

        // Maximum length of the perimeter segment linking two infill lines.
        f->link_max_length = (coord_t)scale_(link_max_length);
        // Used by the concentric infill pattern to clip the loops to create extrusion paths.
        f->loop_clipping = coord_t(scale_(surface_fill.params.flow.nozzle_diameter()) * LOOP_CLIPPING_LENGTH_OVER_NOZZLE_DIAMETER);

        // apply half spacing using this flow's own spacing and generate infill
        FillParams params;
        params.density                    = float(0.01 * surface_fill.params.density);
        params.dont_adjust                = false; //  surface_fill.params.dont_adjust;
        params.anchor_length              = surface_fill.params.anchor_length;
        params.anchor_length_max          = surface_fill.params.anchor_length_max;
        params.resolution                 = resolution;
        params.use_arachne                = (perimeter_generator == Domain::PerimeterGeneratorType::Arachne && surface_fill.params.pattern == Domain::InfillPattern::ipConcentric) || surface_fill.params.pattern == Domain::InfillPattern::ipEnsuring;
        params.layer_height               = layerm.layer()->height;
        params.prefer_clockwise_movements = this->object()->print()->config().get<bool>("prefer_clockwise_movements");
        FlowRole flow_role{
            surface_fill.surface.is_top() ?
                frTopSolidInfill :
                (surface_fill.surface.is_solid() ? frSolidInfill : frInfill)};
        ASSERT(layerm.region().extruder(flow_role) > 0);
        params.extruder_id = layerm.region().extruder(flow_role) - 1;

        for (ExPolygon &expoly : surface_fill.expolygons) {
			// Spacing is modified by the filler to indicate adjustments. Reset it for each expolygon.
			f->spacing = surface_fill.params.spacing;
			surface_fill.surface.expolygon = std::move(expoly);
            Polylines      polylines;
            ThickPolylines thick_polylines;
			try {
                if (params.use_arachne)
                    thick_polylines = f->fill_surface_arachne(&surface_fill.surface, params);
                else
				    polylines = f->fill_surface(&surface_fill.surface, params);
			} catch (InfillFailedException &) {
			}
            if (!polylines.empty() || !thick_polylines.empty()) {
                // calculate actual flow from spacing (which might have been adjusted by the infill
		        // pattern generator)
		        double flow_mm3_per_mm = surface_fill.params.flow.mm3_per_mm();
		        double flow_width      = surface_fill.params.flow.width();
		        if (using_internal_flow) {
		            // if we used the internal flow we're not doing a solid infill
		            // so we can safely ignore the slight variation that might have
		            // been applied to f->spacing
		        } else {
		            Flow new_flow   = surface_fill.params.flow.with_spacing(float(f->spacing));
		        	flow_mm3_per_mm = new_flow.mm3_per_mm();
		        	flow_width      = new_flow.width();
		        }
                // Save into layer.
                ExtrusionEntityCollection *eec        = new ExtrusionEntityCollection();
                auto                       fill_begin = uint32_t(layerm.fills().size());
                // Only concentric fills are not sorted.
                eec->no_sort = f->no_sort();
                if (params.use_arachne) {
                    for (const ThickPolyline &thick_polyline : thick_polylines) {
                        Flow new_flow = surface_fill.params.flow.with_spacing(float(f->spacing));

                        ExtrusionMultiPath multi_path = PerimeterGenerator::thick_polyline_to_multi_path(thick_polyline, surface_fill.params.extrusion_role, new_flow, scaled<float>(0.05), float(SCALED_EPSILON));
                        // Append paths to collection.
                        if (!multi_path.empty()) {
                            if (multi_path.paths.front().first_point() == multi_path.paths.back().last_point())
                                eec->entities.emplace_back(new ExtrusionLoop(std::move(multi_path.paths)));
                            else
                                eec->entities.emplace_back(new ExtrusionMultiPath(std::move(multi_path)));
                        }
                    }

                    if (!eec->empty())
                        layerm.m_fills.entities.push_back(eec);
                    else
                        delete eec;

                    thick_polylines.clear();
                } else {
                    const ExtrusionAttributes attributes{
                        surface_fill.params.extrusion_role,
                        ExtrusionFlow{
                            flow_mm3_per_mm,
                            float(flow_width),
                            surface_fill.params.flow.height()
                        },
                        f->is_self_crossing()
                    };
                    std::vector<bool> keep_direction;
                    if (surface_fill.params.extrusion_role == ExtrusionRole::BridgeInfill
                        && this->lower_layer != nullptr
                        && !params.prefer_clockwise_movements)
                    {
                        if (!bridge_anchor_area)
                            bridge_anchor_area.emplace(
                                this->lower_layer->lslices,
                                float(scale_(0.5 * flow_width))
                            );
                        keep_direction =
                            start_bridge_on_held_end(polylines, eec->no_sort, *bridge_anchor_area);
                    }
                    if (keep_direction.empty()) {
                        // When prefer_clockwise_movements is true, we have to ensure that extrusion paths will not be reversed during path planning.
                        extrusion_entities_append_paths(
                            eec->entities,
                            std::move(polylines),
                            attributes,
                            !params.prefer_clockwise_movements
                        );
                    } else {
                        eec->entities.reserve(eec->entities.size() + polylines.size());
                        for (size_t idx = 0; idx < polylines.size(); ++idx)
                            if (polylines[idx].is_valid())
                                eec->entities.emplace_back(
                                    keep_direction[idx] ?
                                        new ExtrusionPathOriented(
                                            std::move(polylines[idx]),
                                            attributes
                                        ) :
                                        new ExtrusionPath(std::move(polylines[idx]), attributes)
                                );
                        polylines.clear();
                    }
                    layerm.m_fills.entities.push_back(eec);
                }
                // Print the parts of the fill lying in a merged region with other speeds with the speeds of that region.
                split_extrusions_by_speed_regions(
                    layerm.m_fills,
                    fill_begin,
                    layerm.fills().size(),
                    speed_region_clips(*this, surface_fill)
                );
                insert_fills_into_islands(*this, uint32_t(surface_fill.region_id), fill_begin, uint32_t(layerm.fills().size()));
		    }
		}
    }

	for (LayerSlice &lslice : this->lslices_ex)
		for (LayerIsland &island : lslice.islands) {
			if (! island.thin_fills.empty()) {
				// Copy thin fills into fills packed as a collection.
				// Fills are always stored as collections, the rest of the pipeline (wipe into infill, G-code generator) relies on it.
				LayerRegion				  &layerm	  = *this->get_region(island.perimeters.region());
				ExtrusionEntityCollection &collection = *(new ExtrusionEntityCollection());
				layerm.m_fills.entities.push_back(&collection);
				collection.entities.reserve(island.thin_fills.size());
				for (uint32_t fill_id : island.thin_fills)
					collection.entities.push_back(layerm.thin_fills().entities[fill_id]->clone());
	    		island.add_fill_range({ island.perimeters.region(), { uint32_t(layerm.m_fills.entities.size() - 1), uint32_t(layerm.m_fills.entities.size()) } });
			}
			// Sort the fills by region ID.
			std::sort(island.fills.begin(), island.fills.end(), [](auto &l, auto &r){ return l.region() < r.region() || (l.region() == r.region() && *l.begin() < *r.begin()); });
			// Compress continuous fill ranges of the same region.
			{
				size_t k = 0;
				for (size_t i = 0; i < island.fills.size();) {
					uint32_t region_id = island.fills[i].region();
					uint32_t begin     = *island.fills[i].begin();
					uint32_t end       = *island.fills[i].end();
					size_t   j         = i + 1;
					for (; j < island.fills.size() && island.fills[j].region() == region_id && *island.fills[j].begin() == end; ++ j)
						end = *island.fills[j].end();
					island.fills[k ++] = { region_id, { begin, end } };
					i = j;
				}
				island.fills.erase(island.fills.begin() + k, island.fills.end());
			}
		}

#ifndef NDEBUG
	for (LayerRegion *layerm : m_regions)
	    for (const ExtrusionEntity *e : layerm->fills())
    	    assert(dynamic_cast<const ExtrusionEntityCollection*>(e) != nullptr);
#endif
}

Polylines Layer::generate_sparse_infill_polylines_for_anchoring(
    const FillAdaptive::Octrees& adaptive_fill_octrees,
    FillLightning::Generator* lightning_generator
) const
{
    std::vector<SurfaceFill>      surface_fills = group_fills(*this);
    const Domain::BoundingBox2crd bbox          = this->object()->bounding_box();
    const auto                    resolution    = this->object()->print()->config().get<double>("gcode_resolution");

    Polylines sparse_infill_polylines{};

    for (SurfaceFill &surface_fill : surface_fills) {
		if (surface_fill.surface.surface_type != stInternal) {
			continue;
		}

        switch (surface_fill.params.pattern) {
        case Domain::InfillPattern::ipCount: continue; break;
        case Domain::InfillPattern::ipSupportBase: continue; break;
        case Domain::InfillPattern::ipEnsuring: continue; break;
        case Domain::InfillPattern::ipLightning:
		case Domain::InfillPattern::ipAdaptiveCubic:
        case Domain::InfillPattern::ipSupportCubic:
        case Domain::InfillPattern::ipRectilinear:
        case Domain::InfillPattern::ipMonotonic:
        case Domain::InfillPattern::ipMonotonicLines:
        case Domain::InfillPattern::ipAlignedRectilinear:
        case Domain::InfillPattern::ipGrid:
        case Domain::InfillPattern::ipTriangles:
        case Domain::InfillPattern::ipStars:
        case Domain::InfillPattern::ipCubic:
        case Domain::InfillPattern::ipLine:
        case Domain::InfillPattern::ipConcentric:
        case Domain::InfillPattern::ipHoneycomb:
        case Domain::InfillPattern::ip3DHoneycomb:
        case Domain::InfillPattern::ipGyroid:
        case Domain::InfillPattern::ipHilbertCurve:
        case Domain::InfillPattern::ipArchimedeanChords:
        case Domain::InfillPattern::ipOctagramSpiral:
        case Domain::InfillPattern::ipZigZag: break;
        }


        LayerRegion &layerm = *m_regions[surface_fill.region_id];

        // Create the filler object.
        std::unique_ptr<Fill> f = std::unique_ptr<Fill>(Fill::new_from_type(surface_fill.params.pattern));
        f->set_bounding_box(bbox);
        f->layer_id = this->id() - this->object()->get_layer(0)->id(); // We need to subtract raft layers.
        f->z        = this->print_z;
        f->angle    = surface_fill.params.angle;
        f->adapt_fill_octree = adaptive_fill_octrees.for_region(surface_fill.region_id);
        f->region_config = layerm.region().config();

        if (surface_fill.params.pattern == Domain::InfillPattern::ipLightning)
            dynamic_cast<FillLightning::Filler *>(f.get())->generator = lightning_generator;

        // calculate flow spacing for infill pattern generation
        double link_max_length = 0.;
        if (!surface_fill.params.bridge) {
#if 0
            link_max_length = layerm.region()->config().get_abs_value(surface.is_external() ? "external_fill_link_max_length" : "fill_link_max_length", flow.spacing());
//            printf("flow spacing: %f,  is_external: %d, link_max_length: %lf\n", flow.spacing(), int(surface.is_external()), link_max_length);
#else
            if (surface_fill.params.density > 80.) // 80%
                link_max_length = 3. * f->spacing;
#endif
        }

        // Maximum length of the perimeter segment linking two infill lines.
        f->link_max_length = (coord_t) scale_(link_max_length);
        // Used by the concentric infill pattern to clip the loops to create extrusion paths.
        f->loop_clipping = coord_t(scale_(surface_fill.params.flow.nozzle_diameter()) * LOOP_CLIPPING_LENGTH_OVER_NOZZLE_DIAMETER);

        // apply half spacing using this flow's own spacing and generate infill
        FillParams params;
        params.density           = float(0.01 * surface_fill.params.density);
        params.dont_adjust       = false; //  surface_fill.params.dont_adjust;
        params.anchor_length     = surface_fill.params.anchor_length;
        params.anchor_length_max = surface_fill.params.anchor_length_max;
        params.resolution        = resolution;
        params.use_arachne       = false;
        params.layer_height      = layerm.layer()->height;
        ASSERT(layerm.region().extruder(frInfill) > 0);
        params.extruder_id       = layerm.region().extruder(frInfill) - 1;

        for (ExPolygon &expoly : surface_fill.expolygons) {
            // Spacing is modified by the filler to indicate adjustments. Reset it for each expolygon.
            f->spacing                     = surface_fill.params.spacing;
            surface_fill.surface.expolygon = std::move(expoly);
            try {
                Polylines polylines = f->fill_surface(&surface_fill.surface, params);
                sparse_infill_polylines.insert(sparse_infill_polylines.end(), polylines.begin(), polylines.end());
            } catch (InfillFailedException &) {}
        }
    }

    return sparse_infill_polylines;
}

// Create ironing extrusions over top surfaces.
void Layer::make_ironing()
{
	// LayerRegion::slices contains surfaces marked with SurfaceType.
	// Here we want to collect top surfaces extruded with the same extruder.
	// A surface will be ironed with the same extruder to not contaminate the print with another material leaking from the nozzle.

	// First classify regions based on the extruder used.
	struct IroningParams {
		int 		extruder 	= -1;
		bool 		just_infill = false;
		// Spacing of the ironing lines, also to calculate the extrusion flow from.
		double 		line_spacing;
		// Height of the extrusion, to calculate the extrusion flow from.
		double 		height;
		double 		speed;
		double 		angle;

		bool operator<(const IroningParams &rhs) const {
			if (this->extruder < rhs.extruder)
				return true;
			if (this->extruder > rhs.extruder)
				return false;
			if (int(this->just_infill) < int(rhs.just_infill))
				return true;
			if (int(this->just_infill) > int(rhs.just_infill))
				return false;
			if (this->line_spacing < rhs.line_spacing)
				return true;
			if (this->line_spacing > rhs.line_spacing)
				return false;
			if (this->height < rhs.height)
				return true;
			if (this->height > rhs.height)
				return false;
			if (this->speed < rhs.speed)
				return true;
			if (this->speed > rhs.speed)
				return false;
			if (this->angle < rhs.angle)
				return true;
			if (this->angle > rhs.angle)
				return false;
			return false;
		}

		bool operator==(const IroningParams &rhs) const {
			return this->extruder == rhs.extruder && this->just_infill == rhs.just_infill &&
				   this->line_spacing == rhs.line_spacing && this->height == rhs.height && this->speed == rhs.speed &&
				   this->angle == rhs.angle;
		}

		LayerRegion *layerm;
		uint32_t     region_id;

		// IdeaMaker: ironing
		// ironing flowrate (5% percent)
		// ironing speed (10 mm/sec)

		// Kisslicer: 
		// iron off, Sweep, Group
		// ironing speed: 15 mm/sec

		// Cura:
		// Pattern (zig-zag / concentric)
		// line spacing (0.1mm)
		// flow: from normal layer height. 10%
		// speed: 20 mm/sec
	};

	std::vector<IroningParams> by_extruder;
    double default_layer_height = this->object()->config().get<double>("layer_height");

	for (uint32_t region_id = 0; region_id < uint32_t(this->regions().size()); ++region_id)
		if (LayerRegion *layerm = this->get_region(region_id); ! layerm->slices().empty()) {
			IroningParams ironing_params;
			const PrintRegion &region = layerm->region();
			const PrintRegionConfigView &config = layerm->region().config();
			if (config.get<bool>("ironing") && 
				(config.get<Domain::IroningType>("ironing_type") == Domain::IroningType::AllSolid ||
				 	(region.extruder_config_value<int>("top_solid_layers", FlowRole::frTopSolidInfill) > 0 && 
						(config.get<Domain::IroningType>("ironing_type") == Domain::IroningType::TopSurfaces ||
					 	(config.get<Domain::IroningType>("ironing_type") == Domain::IroningType::TopmostOnly && layerm->layer()->upper_layer == nullptr))))) {
				if (config.get<int>("perimeter_extruder") == config.get<int>("solid_infill_extruder") || region.extruder_config_value<int>("perimeters", FlowRole::frPerimeter) == 0) {
					// Iron the whole face.
					ironing_params.extruder = config.get<int>("solid_infill_extruder");
				} else {
					// Iron just the infill.
					ironing_params.extruder = config.get<int>("solid_infill_extruder");
				}
			}
			if (ironing_params.extruder != -1) {
				//TODO just_infill is currently not used.
				ironing_params.just_infill 	= false;
				ironing_params.line_spacing = config.get<double>("ironing_spacing");
				ironing_params.height 		= config.get<Domain::Percentage>("ironing_flowrate").get_abs_value(default_layer_height);
				ironing_params.speed 		= config.get<double>("ironing_speed");
				ironing_params.angle 		= config.get<double>("fill_angle") * M_PI / 180.;
				ironing_params.layerm 		= layerm;
				ironing_params.region_id    = region_id;
				by_extruder.emplace_back(ironing_params);
			}
		}
	std::sort(by_extruder.begin(), by_extruder.end());

    FillRectilinear 	fill;
    FillParams 			fill_params;
	fill.set_bounding_box(this->object()->bounding_box());
	// Layer ID is used for orienting the infill in alternating directions.
	// Layer::id() returns layer ID including raft layers, subtract them to make the infill direction independent
	// from raft.
	//FIXME ironing does not take fill angle into account. Shall it? Does it matter?
	fill.layer_id 			 = this->id() - this->object()->get_layer(0)->id();
    fill.z 					 = this->print_z;
    fill.overlap 			 = 0;
    fill_params.density 	 = 1.;
    fill_params.monotonic    = true;

	for (size_t i = 0; i < by_extruder.size();) {
		// Find span of regions equivalent to the ironing operation.
		IroningParams &ironing_params = by_extruder[i];
		size_t j = i;
		for (++ j; j < by_extruder.size() && ironing_params == by_extruder[j]; ++ j) ;

		// Create the ironing extrusions for regions <i, j)
		ExPolygons ironing_areas;
		double nozzle_dmr = Biz::Slicing::get_nozzle_diameter(this->object()->config().hw_config(), ironing_params.extruder - 1);
		if (ironing_params.just_infill) {
			//TODO just_infill is currently not used.
			// Just infill.
		} else {
			// Infill and perimeter.
			// Merge top surfaces with the same ironing parameters.
			Polygons polys;
			Polygons infills;
			for (size_t k = i; k < j; ++ k) {
				const IroningParams		 &ironing_params  = by_extruder[k];
				const PrintRegion &region   = ironing_params.layerm->region();
				const PrintRegionConfigView  &region_config   = region.config();
				bool					  iron_everything = region_config.get<Domain::IroningType>("ironing_type") == Domain::IroningType::AllSolid;
				bool					  iron_completely = iron_everything;
				if (iron_everything) {
					// Check whether there is any non-solid hole in the regions.
					bool internal_infill_solid = region.extruder_config_value<Domain::Percentage>("fill_density", FlowRole::frInfill) > Domain::Percentage{95.};
					for (const Surface &surface : ironing_params.layerm->fill_surfaces())
						if ((! internal_infill_solid && surface.surface_type == stInternal) || surface.surface_type == stInternalBridge || surface.surface_type == stInternalVoid) {
							// Some fill region is not quite solid. Don't iron over the whole surface.
							iron_completely = false;
							break;
						}
				}
				if (iron_completely) {
					// Iron everything. This is likely only good for solid transparent objects.
					for (const Surface &surface : ironing_params.layerm->slices())
                        Algorithms::Polygon::append(polys, surface.expolygon);
				} else {
					for (const Surface &surface : ironing_params.layerm->slices())
						if (surface.surface_type == stTop || (iron_everything && surface.surface_type == stBottom))
							// stBottomBridge is not being ironed on purpose, as it would likely destroy the bridges.
                            Algorithms::Polygon::append(polys, surface.expolygon);
				}
				if (iron_everything && ! iron_completely) {
					// Add solid fill surfaces. This may not be ideal, as one will not iron perimeters touching these
					// solid fill surfaces, but it is likely better than nothing.
					for (const Surface &surface : ironing_params.layerm->fill_surfaces())
						if (surface.surface_type == stInternalSolid)
                            Algorithms::Polygon::append(infills, surface.expolygon);
				}
			}

			if (! infills.empty() || j > i + 1) {
				// Ironing over more than a single region or over solid internal infill.
				if (! infills.empty())
					// For Domain::IroningType::AllSolid only:
					// Add solid infill areas for layers, that contain some non-ironable infil (sparse infill, bridge infill).
					append(polys, std::move(infills));
				polys = union_safety_offset(polys);
			}
			// Trim the top surfaces with half the nozzle diameter.
			ironing_areas = intersection_ex(polys, offset(this->lslices, - float(scale_(0.5 * nozzle_dmr))));
		}

        // Create the filler object.
        fill.spacing = ironing_params.line_spacing;
        fill.angle = float(ironing_params.angle + 0.25 * M_PI);
        fill.link_max_length = (coord_t)scale_(3. * fill.spacing);
		double extrusion_height = ironing_params.height * fill.spacing / nozzle_dmr;
		float  extrusion_width  = Flow::rounded_rectangle_extrusion_width_from_spacing(float(nozzle_dmr), float(extrusion_height));
		double flow_mm3_per_mm = nozzle_dmr * extrusion_height;
        Surface surface_fill(stTop, ExPolygon());
        for (ExPolygon &expoly : ironing_areas) {
			surface_fill.expolygon = std::move(expoly);
			Polylines polylines;
			try {
                assert(!fill_params.use_arachne);
				polylines = fill.fill_surface(&surface_fill, fill_params);
			} catch (InfillFailedException &) {
			}
	        if (! polylines.empty()) {
		        // Save into layer.
				auto fill_begin = uint32_t(ironing_params.layerm->fills().size());
				ExtrusionEntityCollection *eec = nullptr;
		        ironing_params.layerm->m_fills.entities.push_back(eec = new ExtrusionEntityCollection());
		        // Don't sort the ironing infill lines as they are monotonicly ordered.
				eec->no_sort = true;
		        extrusion_entities_append_paths(
		            eec->entities, std::move(polylines),
					ExtrusionAttributes{ ExtrusionRole::Ironing,
						ExtrusionFlow{ flow_mm3_per_mm, extrusion_width, float(extrusion_height) }
					});
				insert_fills_into_islands(*this, ironing_params.region_id, fill_begin, uint32_t(ironing_params.layerm->fills().size()));
		    }
		}

		// Regions up to j were processed.
		i = j;
	}
}

} // namespace Slic3r
