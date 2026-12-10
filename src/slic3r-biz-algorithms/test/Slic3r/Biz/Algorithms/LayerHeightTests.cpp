#include "Slic3r/Biz/Algorithms/LayerHeight.hpp"

#include "Slic3r/Domain/LayerHeightProfile.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>

using Catch::Approx;
using Slic3r::Biz::Algorithms::LayerHeight::override_layer_height_profile_by_ranges;
using Slic3r::Domain::LayerConfigRanges;
using Slic3r::Domain::VolumeSettings;
using Slic3r::Domain::ZHeightPair;
using Slic3r::Domain::ZHeightPairs;

namespace {

// Layer height of the profile at z, linearly interpolated as when the layers are generated.
double height_at(const ZHeightPairs& profile, const double z)
{
    const auto it = std::upper_bound(
        profile.begin(),
        profile.end(),
        z,
        [](const double z, const ZHeightPair& pair) { return z < pair.z; }
    );
    if (it == profile.begin())
        return it->layer_height;
    if (it == profile.end())
        return profile.back().layer_height;
    const ZHeightPair& prev = *std::prev(it);
    return std::lerp(prev.layer_height, it->layer_height, (z - prev.z) / (it->z - prev.z));
}

VolumeSettings with_layer_height(const std::optional<double> layer_height)
{
    VolumeSettings settings;
    if (layer_height)
        settings.overrides.set("layer_height", *layer_height);
    return settings;
}

// A variable layer height profile of 0.1 mm from 0 to 20 mm.
const ZHeightPairs variable_profile{{0., 0.1}, {7., 0.1}, {20., 0.1}};

} // namespace

TEST_CASE(
    "Height ranges without a layer height keep the variable layer height profile",
    "[algorithms][layer-height]"
)
{
    const LayerConfigRanges ranges{{{5., 10.}, with_layer_height(std::nullopt)}};
    CHECK(
        override_layer_height_profile_by_ranges(variable_profile, ranges, 0.9) == variable_profile
    );
}

TEST_CASE(
    "A height range with a layer height overrides the variable layer height profile",
    "[algorithms][layer-height]"
)
{
    const LayerConfigRanges ranges{{{5., 10.}, with_layer_height(0.3)}};
    const ZHeightPairs profile =
        override_layer_height_profile_by_ranges(variable_profile, ranges, 0.9);

    // Unchanged away from the range.
    CHECK(height_at(profile, 0.) == Approx(0.1));
    CHECK(height_at(profile, 4.1) == Approx(0.1));
    CHECK(height_at(profile, 10.9) == Approx(0.1));
    CHECK(height_at(profile, 20.) == Approx(0.1));
    // The range height inside the range.
    CHECK(height_at(profile, 5.) == Approx(0.3));
    CHECK(height_at(profile, 7.) == Approx(0.3));
    CHECK(height_at(profile, 10.) == Approx(0.3));
    // Linear transitions of 0.9 mm on both sides.
    CHECK(height_at(profile, 4.55) == Approx(0.2));
    CHECK(height_at(profile, 10.45) == Approx(0.2));
    CHECK(profile.back().z == Approx(20.));
}

TEST_CASE(
    "Height ranges closer than two transitions are joined linearly",
    "[algorithms][layer-height]"
)
{
    const LayerConfigRanges
        ranges{{{5., 6.}, with_layer_height(0.3)}, {{7., 8.}, with_layer_height(0.05)}};
    const ZHeightPairs profile =
        override_layer_height_profile_by_ranges(variable_profile, ranges, 0.9);
    CHECK(height_at(profile, 6.) == Approx(0.3));
    CHECK(height_at(profile, 6.5) == Approx(0.175));
    CHECK(height_at(profile, 7.) == Approx(0.05));
    CHECK(height_at(profile, 8.45) == Approx(0.075));
}

TEST_CASE("A height range above the object is clipped to the object", "[algorithms][layer-height]")
{
    const LayerConfigRanges ranges{{{18., 30.}, with_layer_height(0.2)}};
    const ZHeightPairs profile =
        override_layer_height_profile_by_ranges(variable_profile, ranges, 0.9);
    CHECK(profile.back().z == Approx(20.));
    CHECK(height_at(profile, 19.) == Approx(0.2));
    CHECK(height_at(profile, 17.1) == Approx(0.1));
}

TEST_CASE(
    "Touching height ranges step from one layer height to the other",
    "[algorithms][layer-height]"
)
{
    // The upper range is shorter than a transition, it still gets its own layer height.
    const LayerConfigRanges
        ranges{{{5., 8.}, with_layer_height(0.3)}, {{8., 8.5}, with_layer_height(0.05)}};
    const ZHeightPairs profile =
        override_layer_height_profile_by_ranges(variable_profile, ranges, 0.9);
    CHECK(height_at(profile, 7.9) == Approx(0.3));
    CHECK(height_at(profile, 7.999) == Approx(0.3));
    CHECK(height_at(profile, 8.001) == Approx(0.05));
    CHECK(height_at(profile, 8.25) == Approx(0.05));
    CHECK(height_at(profile, 8.5) == Approx(0.05));
    CHECK(height_at(profile, 8.95) == Approx(0.075));
}

TEST_CASE(
    "A height range without a layer height trims the height range above it",
    "[algorithms][layer-height]"
)
{
    // As when the ranges are turned into a profile without a variable layer height, the range at
    // 7-12 mm only applies from 10 mm, where the range at 5-10 mm ends.
    const LayerConfigRanges
        ranges{{{5., 10.}, with_layer_height(std::nullopt)}, {{7., 12.}, with_layer_height(0.3)}};
    const ZHeightPairs profile =
        override_layer_height_profile_by_ranges(variable_profile, ranges, 0.9);
    CHECK(height_at(profile, 8.) == Approx(0.1));
    CHECK(height_at(profile, 9.1) == Approx(0.1));
    CHECK(height_at(profile, 9.55) == Approx(0.2));
    CHECK(height_at(profile, 10.) == Approx(0.3));
    CHECK(height_at(profile, 12.) == Approx(0.3));
}

TEST_CASE(
    "Steps of the variable layer height profile away from the ranges are kept",
    "[algorithms][layer-height]"
)
{
    // A profile painted from a range at 5-10 mm steps at 5 and 10 mm. The range is then moved to
    // 6-10 mm: below 5 mm the profile stays at 0.2 mm, and it steps to 0.3 mm at 5 mm.
    const ZHeightPairs painted{{0., 0.2}, {5., 0.2}, {5., 0.3}, {10., 0.3}, {10., 0.2}, {20., 0.2}};
    const LayerConfigRanges ranges{{{6., 10.}, with_layer_height(0.3)}};
    const ZHeightPairs profile = override_layer_height_profile_by_ranges(painted, ranges, 0.9);
    CHECK(height_at(profile, 0.) == Approx(0.2));
    CHECK(height_at(profile, 2.5) == Approx(0.2));
    CHECK(height_at(profile, 4.99) == Approx(0.2));
    CHECK(height_at(profile, 5.01) == Approx(0.3));
    CHECK(height_at(profile, 8.) == Approx(0.3));
    CHECK(height_at(profile, 10.45) == Approx(0.25));
    CHECK(height_at(profile, 15.) == Approx(0.2));

    // A step far from the only range is kept as it is.
    const ZHeightPairs stepped{{0., 0.1}, {3., 0.1}, {3., 0.2}, {20., 0.2}};
    const LayerConfigRanges far_range{{{10., 12.}, with_layer_height(0.3)}};
    const ZHeightPairs far = override_layer_height_profile_by_ranges(stepped, far_range, 0.9);
    CHECK(height_at(far, 2.99) == Approx(0.1));
    CHECK(height_at(far, 3.01) == Approx(0.2));
    CHECK(height_at(far, 6.) == Approx(0.2));
    CHECK(height_at(far, 11.) == Approx(0.3));
    CHECK(height_at(far, 15.) == Approx(0.2));
    for (const ZHeightPair& pair : stepped)
        CHECK(
            std::count_if(
                far.begin(),
                far.end(),
                [&pair](const ZHeightPair& p)
                { return p.z == Approx(pair.z) && p.layer_height == Approx(pair.layer_height); }
            )
            == 1
        );
}

TEST_CASE(
    "A step of the variable layer height profile at the end of a transition stays a step",
    "[algorithms][layer-height]"
)
{
    // The profile steps right where the transitions of the range at 5-10 mm end. Each transition
    // is one linear ramp to the profile on the far side of its step, and the steps are kept.
    const ZHeightPairs painted{
        {0., 0.2},
        {4.1, 0.2},
        {4.1, 0.1},
        {4.55, 0.1},
        {10.45, 0.1},
        {10.9, 0.1},
        {10.9, 0.2},
        {20., 0.2}
    };
    const LayerConfigRanges ranges{{{5., 10.}, with_layer_height(0.3)}};
    const ZHeightPairs profile = override_layer_height_profile_by_ranges(painted, ranges, 0.9);
    CHECK(height_at(profile, 4.09) == Approx(0.2));
    CHECK(height_at(profile, 4.55) == Approx(0.2));
    CHECK(height_at(profile, 4.775) == Approx(0.25));
    CHECK(height_at(profile, 7.) == Approx(0.3));
    CHECK(height_at(profile, 10.45) == Approx(0.2));
    CHECK(height_at(profile, 10.675) == Approx(0.15));
    CHECK(height_at(profile, 10.91) == Approx(0.2));
    // Inside the transitions the profile has one height per z, so it does not zig-zag.
    for (std::size_t i = 1; i < profile.size(); ++i)
        if ((profile[i].z > 4.1 + 1e-6 && profile[i].z < 5. - 1e-6)
            || (profile[i].z > 10. + 1e-6 && profile[i].z < 10.9 - 1e-6))
            CHECK(profile[i].z > profile[i - 1].z + 1e-6);
}
