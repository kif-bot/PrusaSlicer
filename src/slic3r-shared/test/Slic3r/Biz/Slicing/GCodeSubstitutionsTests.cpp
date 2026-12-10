#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <utility>

#include "Slic3r/Biz/Slicing/TestUtils.hpp"

using namespace Slic3r;
using Biz::Slicing::StatusCode;
using Domain::SlicingId;
using Test::get_cubes_model;
using Test::SlicingFixture;
using Test::wait_for_status;

namespace {

struct ErrorCapturingListener : public Biz::Slicing::IStatusListener
{
    void on_status_changed(
        const Biz::Slicing::StatusUpdate status_update,
        const Domain::SlicingId /*id*/
    ) override
    {
        for (const auto& error : status_update.errors_to_append) {
            errors.push_back(error);
        }
    }

    std::vector<Biz::Slicing::Error> errors;
};

} // namespace

// A malformed gcode_substitutions value, e.g. from a project, a preset or the command line, is
// reported as an error of the slicing instead of terminating the application.
TEST_CASE_METHOD(
    SlicingFixture,
    "Malformed G-code substitutions: slicing reports InvalidGCodeSubstitutions error",
    "[slicing][gcode_substitutions][timeout]"
)
{
    using namespace std::chrono_literals;

    // The value, and whether its number of values is wrong (or else its regular expression).
    const auto [value, invalid_count] = GENERATE(
        std::pair<std::vector<std::string>, bool>{{""}, true},
        std::pair<std::vector<std::string>, bool>{{"a"}, true},
        std::pair<std::vector<std::string>, bool>{{"a", "b", "", "", "c"}, true},
        std::pair<std::vector<std::string>, bool>{{"(", "", "r", ""}, false}
    );
    INFO(value.size());

    ErrorCapturingListener error_listener;
    slicing.add_listener<Biz::Slicing::IStatusListener>(&error_listener);

    auto model_on_bed = get_cubes_model(1, 5);
    std::get<Domain::ConfigPackFDM>(model_on_bed.config)
        .print.items.opt("gcode_substitutions")
        .set(value);

    const SlicingId id{0, model_on_bed.bed_instance.id().id};
    slicing.update_process(
        model_on_bed.model,
        model_on_bed.project_metadata,
        model_on_bed.preset_metadata,
        model_on_bed.config,
        model_on_bed.bed_instance
    );
    slicing.slice_bed(id);

    REQUIRE(wait_for_status(
        dispatcher,
        status_listener,
        30s,
        [](const auto& events)
        {
            return !events.empty()
                && (events.back().status_code == StatusCode::InvalidData
                    || events.back().status_code == StatusCode::Finished);
        }
    ));

    REQUIRE(status_listener.status_events.back().status_code == StatusCode::InvalidData);
    REQUIRE(error_listener.errors.size() == 1);
    const Biz::Slicing::Error& error = error_listener.errors.front();
    CHECK(error.code == Biz::Slicing::ErrorCode::InvalidGCodeSubstitutions);
    CHECK(error.item_keys == std::vector<std::string>{"gcode_substitutions"});
    const auto* payload =
        std::get_if<Biz::Slicing::InvalidGCodeSubstitutionsPayload>(&error.payload);
    REQUIRE(payload != nullptr);
    if (invalid_count) {
        CHECK(payload->value_count == value.size());
        CHECK_FALSE(payload->substitution_index.has_value());
    } else {
        CHECK_FALSE(payload->value_count.has_value());
        CHECK(payload->substitution_index == 0u);
        CHECK_FALSE(payload->message.empty());
    }
}
