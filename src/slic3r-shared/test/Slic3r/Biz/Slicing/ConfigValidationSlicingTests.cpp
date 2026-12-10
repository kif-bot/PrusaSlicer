#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/Percentage.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace Slic3r::Biz::Slicing {
namespace {

/**
 * @brief A print whose update or slicing fails, as an engine error that is not a slicing error.
 */
class ThrowingPrint : public IPrint
{
public:
    enum class Step
    {
        Update,
        Slice
    };

    explicit ThrowingPrint(const Step step) : m_step{step} {}

    UpdateResult update(
        Domain::Model&,
        const Domain::ConfigPack&,
        const Domain::BedInstance&,
        const Domain::Preset::SelectedPresetMetadata&,
        const MetadataSerializeFn&,
        const Domain::PostProcessPlan&
    ) override
    {
        if (m_step == Step::Update) {
            throw std::runtime_error{"The update failed."};
        }
        return UpdateResult{.status = ApplyStatus::Changed{}};
    }

    void slice(Domain::SlicingId, IThumbnailImageGenerator&, std::optional<SliceUntilStep>) override
    {
        if (m_step == Step::Slice) {
            throw std::runtime_error{"The slicing failed."};
        }
    }

    bool empty() const override
    {
        return false;
    }

private:
    Step m_step;
};

/** @brief Records the status updates of a background process. */
class StatusRecorder : public IProcessCallbacks
{
public:
    void on_fdm_result(FDMResult&&, Domain::SlicingId) override {}

    void on_sla_result(const Domain::SlicingId&, SLAResult&&) override {}

    void on_sla_object(const Domain::SlicingId&, Sla::Object&&) override {}

    void on_status(const StatusUpdate status, Domain::SlicingId) override
    {
        if (status.code) {
            m_status = *status.code;
        }
        if (status.clear_errors) {
            errors.clear();
        }
        errors.insert(errors.end(), status.errors_to_append.begin(), status.errors_to_append.end());
        if (status.code == StatusCode::InvalidData) {
            invalid_data_errors = errors;
        }
    }

    void on_wipe_tower_geometry(OptWipeTowerGeometry&&, Domain::SlicingId) override {}

    void on_generated_support_points(GeneratedSupportPointsSnapshot&&, Domain::SlicingId) override
    {}

    StatusCode get_status(const Domain::SlicingId) const override
    {
        return m_status;
    }

    std::vector<Error> errors;
    // The errors when the status last became invalid data.
    std::optional<std::vector<Error>> invalid_data_errors;

private:
    StatusCode m_status{StatusCode::Empty};
};

} // namespace
} // namespace Slic3r::Biz::Slicing

using namespace Slic3r;
using namespace Slic3r::Test;
using Biz::Slicing::ErrorCode;
using Biz::Slicing::StatusCode;

TEST_CASE(
    "A failure of the print update is published as invalid data",
    "[ConfigValidation][slicing]"
)
{
    ModelOnBed bed{get_cubes_model(1, 1)};
    Biz::Slicing::StatusRecorder recorder;
    std::unique_ptr<Biz::Slicing::BackgroundProcess> process;
    REQUIRE_NOTHROW(
        process = std::make_unique<Biz::Slicing::BackgroundProcess>(
            std::make_unique<
                Biz::Slicing::ThrowingPrint>(Biz::Slicing::ThrowingPrint::Step::Update),
            recorder,
            bed.model,
            bed.project_metadata,
            bed.preset_metadata,
            bed.config,
            bed.bed_instance,
            Domain::SlicingId{}
        )
    );
    CHECK(recorder.get_status({}) == StatusCode::InvalidData);
    REQUIRE(recorder.errors.size() == 1);
    CHECK(recorder.errors.front().code == ErrorCode::FatalError);
}

TEST_CASE(
    "A failure of the slicing thread that is not a slicing error is published as a slicing error",
    "[ConfigValidation][slicing]"
)
{
    // Without the report, the exception would leave the slicing thread and end the application.
    ModelOnBed bed{get_cubes_model(1, 1)};
    Biz::Slicing::StatusRecorder recorder;
    auto process{std::make_unique<Biz::Slicing::BackgroundProcess>(
        std::make_unique<Biz::Slicing::ThrowingPrint>(Biz::Slicing::ThrowingPrint::Step::Slice),
        recorder,
        bed.model,
        bed.project_metadata,
        bed.preset_metadata,
        bed.config,
        bed.bed_instance,
        Domain::SlicingId{}
    )};
    REQUIRE(recorder.get_status({}) == StatusCode::Modified);

    MockThumbnailImageGenerator thumbnail_generator;
    process->slice(thumbnail_generator, std::nullopt);
    process.reset(); // Joins the slicing thread.

    REQUIRE(recorder.invalid_data_errors.has_value());
    REQUIRE(recorder.invalid_data_errors->size() == 1);
    CHECK(recorder.invalid_data_errors->front().code == ErrorCode::FatalError);
}

TEST_CASE_METHOD(
    SlicingFixture,
    "An invalid support width with organic supports is invalid data",
    "[ConfigValidation][slicing][slicing-interactor][timeout]"
)
{
    using namespace std::chrono_literals;

    ModelOnBed bed{get_cubes_model(1, 1)};
    Domain::ConfigPackFDM& config{std::get<Domain::ConfigPackFDM>(bed.config)};
    config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
    config.print.items.opt("support_material_style").set(Domain::SupportMaterialStyle::smsOrganic);
    SECTION("out of the range of the width")
    {
        config.print.items.opt("support_material_extrusion_width")
            .set(Domain::FloatOrPercentage{-0.5});
    }
    SECTION("in the range, but giving no flow")
    {
        config.print.items.opt("support_material_extrusion_width")
            .set(Domain::FloatOrPercentage{0.01});
    }

    REQUIRE_NOTHROW(slicing.update_process(
        bed.model,
        bed.project_metadata,
        bed.preset_metadata,
        bed.config,
        bed.bed_instance
    ));
    slicing.slice_all();

    CHECK(wait_for_status(
        dispatcher,
        status_listener,
        30s,
        [](const StatusEvents& events)
        { return !events.empty() && events.back().status_code == StatusCode::InvalidData; }
    ));
}
