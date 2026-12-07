#include <catch2/catch_test_macros.hpp>

#include <future>
#include <memory>

#include "libslic3r/SLAPrint.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Bed.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/TestUtils/HwConfigUtils.hpp"

using namespace Slic3r;

namespace {

class NoThumbnails : public Biz::Slicing::IThumbnailImageGenerator
{
    std::future<Biz::Slicing::ThumbnailImageResults>
    enqueue_thumbnail_requests(const Biz::Slicing::ThumbnailImageRequests&) override
    {
        std::promise<Biz::Slicing::ThumbnailImageResults> promise;
        promise.set_value(Biz::Slicing::ThumbnailImageResults{});
        return promise.get_future();
    }

    void handle_enqueued_requests() override {}
};

/**
 * @brief Slices one object on an SLA printer with the given print configuration through all
 * steps of the SLA pipeline.
 */
struct SLAPipeline
{
    Domain::ConfigPackSLA config{};
    SLAPrint print{[](Biz::Slicing::SLAResult&&) {}, [](const Biz::Slicing::Sla::Object&) {}};
    Domain::Model model;
    Domain::Bed model_bed;
    Domain::BedInstance bed_instance{model_bed};

    explicit SLAPipeline(const indexed_triangle_set& its)
    {
        Domain::ModelObject* object = model.add_object();
        object->name                = "object.stl";
        Biz::Algorithms::ModelObject::
            add_volume(object, Biz::Algorithms::TriangleMesh::construct(indexed_triangle_set{its}));
        object->add_instance();
        for (Domain::ModelInstance* instance : object->instances) {
            bed_instance.model_instances.push_back(instance);
        }
    }

    void slice()
    {
        const Domain::Preset::HwPrinterConfig hw_config =
            Test::create_dummy_hw_config(1, 0, Domain::PrinterTechnology::SLA);
        const Domain::Preset::SelectedPresetMetadata preset_metadata{
            .hw_config = hw_config,
            .tools     = std::vector<Domain::Preset::EvaluatedPresetMetadata>{hw_config.tool_count},
            .materials = std::vector<
                Domain::Preset::EvaluatedPresetMetadata>{hw_config.material_slot_count()}
        };
        const auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        print.update(
            model,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            Domain::PostProcessPlan{}
        );

        NoThumbnails thumbnails;
        print.slice(Domain::SlicingId{0, 0}, thumbnails, std::nullopt);
    }
};

/**
 * @brief A closed 20 mm cube standing on the bed with vertices that no face references, as found
 * in meshes imported from other applications.
 */
indexed_triangle_set cube_with_unreferenced_vertices()
{
    indexed_triangle_set its = Biz::Algorithms::TriangleMesh::its_make_cube(20., 20., 20.);
    its.vertices.emplace_back(its.vertices.front());
    its.vertices.emplace_back(Domain::Vec3f{10.f, 10.f, 10.f});
    return its;
}

} // namespace

TEST_CASE("Hollowing an object with unreferenced vertices", "[SLAPrint][Hollowing]")
{
    SLAPipeline pipeline{cube_with_unreferenced_vertices()};
    pipeline.config.sla_print_settings.items.opt("hollowing_enable").set<bool>(true);
    pipeline.config.sla_print_settings.items.opt("hollowing_min_thickness").set<double>(3.);

    // Crashed in the preview of the hollowed object before the unreferenced vertices were
    // dropped from the CGAL meshes.
    pipeline.slice();

    REQUIRE(pipeline.print.objects().size() == 1);
    const SLAPrintObject& object = *pipeline.print.objects().front();
    REQUIRE(object.is_step_done(slaposHollowing));
    REQUIRE(object.is_step_done(slaposSliceSupports));
    const std::shared_ptr<const Domain::TriangleMesh> printed = object.get_mesh_to_print();
    REQUIRE(printed);
    // The 20 mm cube (8000 mm3) minus its interior: about 14 mm cube (2744 mm3) inside the 3 mm
    // walls, with corners rounded by the closing distance.
    const float volume = Domain::its_volume(printed->its);
    CHECK(volume > 5000.f);
    CHECK(volume < 6000.f);
}
