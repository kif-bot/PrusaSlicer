#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "Slic3r/Domain/TriangleMesh.hpp"

namespace Slic3r::Domain {
class ModelObject;
} // namespace Slic3r::Domain

namespace Slic3r::Biz::CGAL::Algorithms {

/**
 * @brief Merge the object volumes into a single mesh in object coordinates, with model
 *        parts united and negative volumes subtracted.
 *
 * A part whose mesh self-intersects is first repaired with MeshBoolean::cgal::repair_rounding_folds().
 *
 * @param rejected_volume_indices When not null, receives the indices in model_object.volumes of the volumes
 *                                whose meshes could not be used (empty, open, self-intersecting after the
 *                                repair, or not bounding a volume), each once, in the order of the volumes.
 * @return std::nullopt when the booleans could not be performed on the input meshes.
 */
std::optional<Domain::TriangleMesh> merge_object_volumes(
    const Domain::ModelObject& model_object,
    std::vector<size_t>* rejected_volume_indices = nullptr
);

} // namespace Slic3r::Biz::CGAL::Algorithms
