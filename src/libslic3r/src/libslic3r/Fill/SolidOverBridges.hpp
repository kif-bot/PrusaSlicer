#ifndef slic3r_SolidOverBridges_hpp_
#define slic3r_SolidOverBridges_hpp_

#include <cstddef>
#include <utility>
#include <vector>

#include "libslic3r/Polygon.hpp"
#include "libslic3r/Surface.hpp"
#include "libslic3r/SurfaceCollection.hpp"

namespace Slic3r {

// Splits the internal solid surfaces of a layer by the bridges of the layer below (pairs of a bridge angle and its
// polygons), so that the first solid layer above a bridge is laid across it. The parts laid across a bridge get the
// angle to fill them with as their bridge_angle. fill_angle (radians) and layer_idx give the direction the solid
// infill of the layer takes otherwise, spacing is the scaled spacing of the solid infill.
std::vector<Surface> split_solid_over_bridges(
    const SurfaceCollection& fill_surfaces,
    const std::vector<std::pair<float, Polygons>>& lower_bridges,
    float spacing,
    double fill_angle,
    size_t layer_idx
);

} // namespace Slic3r

#endif // slic3r_SolidOverBridges_hpp_
