#pragma once

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MergeObjectVolumes.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace Slic3r::Tests::RoundTrip {

namespace TM = Biz::Algorithms::TriangleMesh;

inline Domain::Transform3d offset(const Domain::Vec3d& offset)
{
    Domain::Transform3d trafo = Domain::Transform3d::Identity();
    trafo.translate(offset);
    return trafo;
}

/// An object made of one model part, placed as an import places it: centered, instance at (100, 100, 10).
inline Domain::ModelObject&
add_imported_object(Domain::Model& model, Domain::TriangleMesh mesh, const std::string& name)
{
    Domain::ModelObject& object = *model.add_object();
    Biz::Algorithms::ModelObject::
        add_volume(&object, std::move(mesh), Domain::ModelVolumeType::MODEL_PART)
            ->name = name;
    Biz::Algorithms::ModelObject::center_around_origin(object);
    object.add_instance()->set_offset(Domain::Vec3d(100., 100., 10.));
    return object;
}

inline void add_negative_volume(
    Domain::ModelObject& object,
    const indexed_triangle_set& its,
    const Domain::Transform3d& trafo,
    const std::string& name
)
{
    Domain::ModelVolume& volume = *Biz::Algorithms::ModelObject::add_volume(
        &object,
        TM::construct(its),
        Domain::ModelVolumeType::NEGATIVE_VOLUME
    );
    volume.name = name;
    volume.set_transformation(trafo);
}

/// Export the merged object in bed coordinates (float, as the STL export does) and import it as a new object.
inline Domain::ModelObject&
export_and_import(Domain::Model& model, const Domain::ModelObject& object, const std::string& name)
{
    std::optional<Domain::TriangleMesh> merged =
        Biz::CGAL::Algorithms::merge_object_volumes(object);
    REQUIRE(merged.has_value());
    merged->transform(object.instances.front()->get_matrix(), true);
    return add_imported_object(model, TM::construct(merged->its), name);
}

/// The measured chain A of #251: a 30 x 20 x 10 mm cube, a negative cylinder, export and import,
/// a negative box, export and import, a negative cylinder, export and import.
/// The third import has folds from the float rounding of the export.
inline Domain::ModelObject& chain_a_third_import(Domain::Model& model)
{
    Domain::ModelObject& cube = add_imported_object(model, TM::make_cube(30., 20., 10.), "cube");
    add_negative_volume(
        cube,
        TM::its_make_cylinder(3., 12.),
        offset({-8., 0., -6.}),
        "negative cylinder 1"
    );
    Domain::ModelObject& import1 = export_and_import(model, cube, "import1");
    add_negative_volume(
        import1,
        TM::its_make_cube(5., 5., 12.),
        offset({2., -2.5, -6.}),
        "negative box"
    );
    Domain::ModelObject& import2 = export_and_import(model, import1, "import2");
    add_negative_volume(
        import2,
        TM::its_make_cylinder(2., 12.),
        offset({10., 5., -6.}),
        "negative cylinder 2"
    );
    return export_and_import(model, import2, "import3");
}

/// The mesh of the first volume of the object in object coordinates, as the merge sees it.
inline indexed_triangle_set part_in_object_coordinates(const Domain::ModelObject& object)
{
    indexed_triangle_set its = object.volumes.front()->mesh().its;
    its_transform(its, object.volumes.front()->get_matrix().cast<float>(), true);
    return its;
}

} // namespace Slic3r::Tests::RoundTrip
