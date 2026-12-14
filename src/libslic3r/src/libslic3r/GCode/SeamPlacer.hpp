/// Vojtěch Bubník @bubnikv
#ifndef libslic3r_SeamPlacer_hpp_
#define libslic3r_SeamPlacer_hpp_

#include <limits>
#include <optional>
#include <vector>
#include <memory>
#include <atomic>

#include "libslic3r/GCode/SeamAligned.hpp"
#include "libslic3r/GCode/SeamScarf.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/GCode/SeamPerimeters.hpp"
#include "libslic3r/GCode/SeamChoice.hpp"
#include "libslic3r/GCode/ModelVisibility.hpp"

namespace Slic3r::Seams {

using ObjectSeams =
    std::unordered_map<const PrintObject *, std::vector<std::vector<SeamPerimeterChoice>>>;
using ObjectLayerPerimeters = std::unordered_map<const PrintObject *, Perimeters::LayerPerimeters>;

struct Params
{
    double max_nearest_detour;
    double rear_tolerance;
    double rear_y_offset;
    Aligned::Params aligned;
    double max_distance{};
    unsigned random_seed{};
    double convex_visibility_modifier{};
    double concave_visibility_modifier{};
    Perimeters::PerimeterParams perimeter;
    Slic3r::ModelInfo::Visibility::Params visibility;
    bool staggered_inner_seams{};
};

std::ostream& operator<<(std::ostream& os, const Params& params);

/**
 * @brief Seam picker of nearest placement: the corner nearest to the prefered position.
 */
struct NearestCorner {
    Vec2d prefered_position;

    std::optional<SeamChoice> operator()(
        const Perimeters::Perimeter &perimeter,
        const Perimeters::PointType point_type,
        const Perimeters::PointClassification point_classification
    ) const {
        using Perimeters::PointClassification;
        using Perimeters::PointType;

        // An overhanging corner, or one next to an overhang, ranks below a common point that does
        // not overhang: leave it to the nearest point.
        if (point_type == PointType::common
            && point_classification == PointClassification::overhang)
        {
            for (std::size_t i{0}; i < perimeter.positions.size(); ++i) {
                if (perimeter.point_types[i] == PointType::common
                    && perimeter.point_classifications[i] != PointClassification::overhang)
                {
                    return std::nullopt;
                }
            }
        }

        std::optional<SeamChoice> corner_candidate;
        double min_distance{std::numeric_limits<double>::infinity()};
        for (std::size_t i{0}; i < perimeter.positions.size(); ++i) {
            if (perimeter.point_types[i] == point_type &&
                perimeter.point_classifications[i] == point_classification &&
                perimeter.angle_types[i] != Perimeters::AngleType::smooth) {
                const Vec2d &point{perimeter.positions[i]};
                const double distance{(prefered_position - point).norm()};
                if (!corner_candidate || distance < min_distance) {
                    corner_candidate = {i, i, point};
                    min_distance = distance;
                }
            }
        }
        return corner_candidate;
    }
};

class Placer
{
public:
    static Params get_params(const Domain::ConfigView &config);

    void init(
        SpanOfConstPtrs<PrintObject> objects,
        const Params &params,
        const std::function<void(void)> &throw_if_canceled
    );

    boost::variant<Point, Scarf::Scarf> place_seam(
        const Layer *layer, const PrintRegion *region, const ExtrusionLoop &loop, const bool flipped, const Point &last_pos
    ) const;

private:
    Params params;
    ObjectSeams seams_per_object;
    ObjectLayerPerimeters perimeters_per_layer;
};

} // namespace Slic3r::Seams

#endif // libslic3r_SeamPlacer_hpp_
