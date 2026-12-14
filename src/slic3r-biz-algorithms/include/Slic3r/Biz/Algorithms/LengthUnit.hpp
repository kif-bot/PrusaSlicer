#pragma once

#include "Slic3r/Domain/BoundingBox.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

namespace Slic3r::Biz::Algorithms::LengthUnit {

/// Unit in which a mesh file without units (STL, OBJ) is likely written.
enum class Unit
{
    Millimeter,
    Inch,
    Meter,
};

// The guess looks at the largest extent of the bounding box in the units of the file, the
// volume does not tell a thin or small part from a scaled one (#246).
//
// Below MAX_EXTENT_METERS a part read as millimeters or inches would be too small to print
// (under 2.54 mm in inches), read as meters it is a part of up to 10 cm.
static constexpr double MAX_EXTENT_METERS = 0.1;
// Below MAX_EXTENT_INCHES a part read as millimeters would be under 2 mm, read as inches it is
// a part of up to 50.8 mm. A 2 mm part (#246) stays in millimeters.
static constexpr double MAX_EXTENT_INCHES = 2.0;

/**
 * @return The likely unit of a mesh whose bounding box has the largest extent, in the units of
 *         the file. Millimeters when the mesh looks big enough.
 */
Unit guess(double largest_extent);

/**
 * @return The likely unit of the mesh, see guess(double).
 */
Unit guess(const Domain::BoundingBox3d& bounding_box);

/**
 * @return The likely unit of the mesh, see guess(double).
 */
Unit guess(const Domain::TriangleMesh& mesh);

/**
 * @return Millimeters in one unit: 1, 25.4 or 1000.
 */
double millimeters_per_unit(Unit unit);

} // namespace Slic3r::Biz::Algorithms::LengthUnit
