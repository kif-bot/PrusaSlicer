#include "SpeedRegions.hpp"

#include <cassert>
#include <map>
#include <string>

#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/Polyline.hpp"
#include "Slic3r/Exception.hpp"
#include "libslic3r/Algorithm/LineSegmentation/LineSegmentation.hpp"
#include "libslic3r/ConfigViews.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/Polyline.hpp"

namespace Slic3r {

bool
has_equal_speeds(const PrintRegionConfigView& config, const PrintRegionConfigView& other_config)
{
    const std::map<std::string, Domain::ConfigValue>& values       = config.values();
    const std::map<std::string, Domain::ConfigValue>& other_values = other_config.values();
    for (const std::string_view option : speed_type_options) {
        const std::string key{option};
        if (!(values.at(key) == other_values.at(key))) {
            return false;
        }
    }
    return true;
}

namespace {

struct Clips
{
    const SpeedRegionClips& regions;
    std::vector<ExPolygons> expolygons;
    BoundingBox bbox;

    explicit Clips(const SpeedRegionClips& regions) : regions(regions)
    {
        expolygons.reserve(regions.size());
        for (const SpeedRegionClip& clip : regions) {
            expolygons.emplace_back(clip.expolygons);
            if (const BoundingBox clip_bbox = get_extents(clip.expolygons); clip_bbox.defined) {
                bbox =
                    bbox.defined ? Biz::Algorithms::BoundingBox::merge(bbox, clip_bbox) : clip_bbox;
            }
        }
    }
};

ExtrusionPaths split_path_by_speed_regions(const ExtrusionPath& path, const Clips& clips)
{
    if (path.polyline.size() < 2 || !clips.bbox.overlap(get_extents(path.polyline))) {
        return {path};
    }

    using Algorithm::LineSegmentation::PolylineSegment;
    std::vector<PolylineSegment> segments{
        Algorithm::LineSegmentation::polyline_segmentation(path.polyline, clips.expolygons)
    };

    // Join parts shorter than the extrusion width and neighbours of the same region.
    const double minimal_part_length = scaled<double>(path.width());
    std::vector<PolylineSegment> merged;
    for (PolylineSegment& segment : segments) {
        if (!merged.empty()
            && (merged.back().clip_idx == segment.clip_idx
                || Biz::Algorithms::Polyline::length(segment.polyline.points)
                    < minimal_part_length))
        {
            Points& previous_points = merged.back().polyline.points;
            previous_points.insert(
                previous_points.end(),
                std::next(segment.polyline.points.begin()),
                segment.polyline.points.end()
            );
        } else {
            merged.push_back(std::move(segment));
        }
    }

    if (merged.size() > 1
        && Biz::Algorithms::Polyline::length(merged.front().polyline.points) < minimal_part_length)
    {
        Points& next_points = merged[1].polyline.points;
        next_points.insert(
            next_points.begin(),
            merged.front().polyline.points.begin(),
            std::prev(merged.front().polyline.points.end())
        );
        merged.erase(merged.begin());
    }

    if (merged.size() == 1 && merged.front().clip_idx == 0) {
        return {path};
    }

    ExtrusionPaths result;
    result.reserve(merged.size());
    for (PolylineSegment& segment : merged) {
        ExtrusionAttributes attributes = path.attributes();
        if (segment.clip_idx > 0) {
            attributes.speed_region = clips.regions[segment.clip_idx - 1].layer_region_id;
        }
        result.emplace_back(std::move(segment.polyline), attributes);
    }
    return result;
}

ExtrusionPaths split_paths_by_speed_regions(const ExtrusionPaths& paths, const Clips& clips)
{
    ExtrusionPaths result;
    for (const ExtrusionPath& path : paths) {
        append(result, split_path_by_speed_regions(path, clips));
    }
    return result;
}

void split_entities_by_speed_regions(
    ExtrusionEntityCollection& collection,
    size_t begin,
    size_t end,
    const Clips& clips
);

// Returns a new entity with the paths split by the clips.
ExtrusionEntity* split_entity_by_speed_regions(const ExtrusionEntity& entity, const Clips& clips)
{
    // Oriented types have to be tested before their reversible base types.
    if (const auto* collection = dynamic_cast<const ExtrusionEntityCollection*>(&entity)) {
        auto* result = new ExtrusionEntityCollection{*collection};
        split_entities_by_speed_regions(*result, 0, result->entities.size(), clips);
        return result;
    } else if (const auto* loop = dynamic_cast<const ExtrusionLoop*>(&entity)) {
        auto* result  = new ExtrusionLoop{*loop};
        result->paths = split_paths_by_speed_regions(loop->paths, clips);
        return result;
    } else if (const auto* oriented_multipath =
                   dynamic_cast<const ExtrusionMultiPathOriented*>(&entity))
    {
        return new ExtrusionMultiPathOriented{
            split_paths_by_speed_regions(oriented_multipath->paths, clips)
        };
    } else if (const auto* multipath = dynamic_cast<const ExtrusionMultiPath*>(&entity)) {
        return new ExtrusionMultiPath{split_paths_by_speed_regions(multipath->paths, clips)};
    } else if (const auto* oriented_path = dynamic_cast<const ExtrusionPathOriented*>(&entity)) {
        ExtrusionPaths parts{split_path_by_speed_regions(*oriented_path, clips)};
        if (parts.size() == 1) {
            return new ExtrusionPathOriented{
                std::move(parts.front().polyline),
                parts.front().attributes()
            };
        }
        return new ExtrusionMultiPathOriented{std::move(parts)};
    } else if (const auto* path = dynamic_cast<const ExtrusionPath*>(&entity)) {
        ExtrusionPaths parts{split_path_by_speed_regions(*path, clips)};
        if (parts.size() == 1) {
            return new ExtrusionPath{std::move(parts.front())};
        }
        return new ExtrusionMultiPath{std::move(parts)};
    }
    throw Slic3r::InvalidArgument("Unknown extrusion entity type");
}

void split_entities_by_speed_regions(
    ExtrusionEntityCollection& collection,
    const size_t begin,
    const size_t end,
    const Clips& clips
)
{
    for (size_t i = begin; i < end; ++i) {
        ExtrusionEntity*& entity = collection.entities[i];
        ExtrusionEntity* split   = split_entity_by_speed_regions(*entity, clips);
        delete entity;
        entity = split;
    }
}

void for_each_path_speed_region(
    const ExtrusionPaths& paths,
    const std::function<void(uint16_t)>& visitor
)
{
    for (const ExtrusionPath& path : paths) {
        if (path.attributes().speed_region) {
            visitor(*path.attributes().speed_region);
        }
    }
}

} // namespace

void split_extrusions_by_speed_regions(
    ExtrusionEntityCollection& collection,
    const size_t begin,
    const size_t end,
    const SpeedRegionClips& clips
)
{
    assert(begin <= end && end <= collection.entities.size());
    if (clips.empty()) {
        return;
    }

    split_entities_by_speed_regions(collection, begin, end, Clips{clips});
}

void
for_each_speed_region(const ExtrusionEntity& entity, const std::function<void(uint16_t)>& visitor)
{
    if (const auto* collection = dynamic_cast<const ExtrusionEntityCollection*>(&entity)) {
        for (const ExtrusionEntity* child : collection->entities) {
            for_each_speed_region(*child, visitor);
        }
    } else if (const auto* loop = dynamic_cast<const ExtrusionLoop*>(&entity)) {
        for_each_path_speed_region(loop->paths, visitor);
    } else if (const auto* multipath = dynamic_cast<const ExtrusionMultiPath*>(&entity)) {
        for_each_path_speed_region(multipath->paths, visitor);
    } else if (const auto* path = dynamic_cast<const ExtrusionPath*>(&entity)) {
        if (path->attributes().speed_region) {
            visitor(*path->attributes().speed_region);
        }
    }
}

} // namespace Slic3r
