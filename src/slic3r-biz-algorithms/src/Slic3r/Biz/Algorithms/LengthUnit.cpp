#include "Slic3r/Biz/Algorithms/LengthUnit.hpp"

namespace Slic3r::Biz::Algorithms::LengthUnit {

Unit guess(double largest_extent)
{
    if (!(largest_extent > 0.))
        return Unit::Millimeter; // nothing to guess from (empty mesh or NaN)
    if (largest_extent < MAX_EXTENT_METERS)
        return Unit::Meter;
    if (largest_extent < MAX_EXTENT_INCHES)
        return Unit::Inch;
    return Unit::Millimeter;
}

Unit guess(const Domain::BoundingBox3d& bounding_box)
{
    // Not BoundingBox::defined, which is false for a flat part.
    return guess((bounding_box.max - bounding_box.min).maxCoeff());
}

Unit guess(const Domain::TriangleMesh& mesh)
{
    return guess(mesh.bounding_box());
}

double millimeters_per_unit(Unit unit)
{
    switch (unit) {
    case Unit::Inch:
        return 25.4;
    case Unit::Meter:
        return 1000.;
    case Unit::Millimeter:
        break;
    }
    return 1.;
}

} // namespace Slic3r::Biz::Algorithms::LengthUnit
