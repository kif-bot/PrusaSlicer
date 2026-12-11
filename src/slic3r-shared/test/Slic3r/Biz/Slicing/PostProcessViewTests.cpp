#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Slicing/PostProcessView.hpp"

using namespace Slic3r::Biz::Slicing;
using Slic3r::Biz::libpgcode::ProcessorResult;

namespace {

FDMResultPayload payload(const bool post_processed)
{
    FDMResultPayload payload;
    payload.result.color_change_gcode = "after";
    if (post_processed) {
        payload.before.emplace();
        payload.before->color_change_gcode = "before";
    }
    return payload;
}

} // namespace

TEST_CASE(
    "The preview offers the G-code before post-processing only for a post-processed plate",
    "[PostProcess]"
)
{
    CHECK_FALSE(has_post_process_view(payload(false)));
    CHECK(has_post_process_view(payload(true)));
}

TEST_CASE("The preview shows the selected result of a post-processed plate", "[PostProcess]")
{
    const FDMResultPayload post_processed{payload(true)};
    CHECK(preview_result(post_processed, PostProcessView::After).color_change_gcode == "after");
    CHECK(preview_result(post_processed, PostProcessView::Before).color_change_gcode == "before");
}

TEST_CASE("The preview shows the final result of a plate without post-processing", "[PostProcess]")
{
    // Before is remembered for the session, also when the next plate is not post-processed.
    const FDMResultPayload plain{payload(false)};
    CHECK(&preview_result(plain, PostProcessView::Before) == &plain.result);
    CHECK(&preview_result(plain, PostProcessView::After) == &plain.result);
}
