#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Slicing/PostProcessFixture.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/GCodeFlavor.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"

#include <boost/filesystem/path.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

// The sample post-processors shipped in resources/lua/com.prusa3d.slicer.postprocessors (spec
// E06, 14.1), run by the production resolver and runner in the slicing of a plate of cubes. The
// tests of the runner check their exact output on small bodies; these check that they work on the
// G-code of the slicer.

using namespace Slic3r;
using namespace Slic3r::Test;

namespace {

namespace fs = boost::filesystem;

const std::string SAMPLES{"com.prusa3d.slicer.postprocessors"};

struct Samples
{
    Samples()
    {
        registry.scan_bundle((fs::path{TEST_RESOURCES_DIR} / "lua" / SAMPLES).string(), true);
        resolver->update(registry);
    }

    App::Lua::PluginRegistry registry;
    std::shared_ptr<App::Lua::PostProcessPlanResolver> resolver{
        std::make_shared<App::Lua::PostProcessPlanResolver>()
    };
    std::shared_ptr<App::Lua::GCodePostProcessorRunner> runner{
        std::make_shared<App::Lua::GCodePostProcessorRunner>()
    };
};

std::string sample(const std::string& id, const Domain::PostProcessorParams& params = {})
{
    Domain::PostProcessorEntry entry;
    entry.plugin  = SAMPLES + "." + id;
    entry.version = "1.0.0";
    entry.params  = params;
    return entry.serialize();
}

size_t count_lines_starting(const Biz::libpgcode::LineView& gcode, const std::string& prefix)
{
    size_t count{0};
    for (size_t i = 0; i < gcode.size(); ++i) {
        if (gcode[i].starts_with(prefix)) {
            ++count;
        }
    }
    return count;
}

/**
 * @brief A plate of cubes sliced with one sample post-processor.
 */
struct SampleSlicing
{
    SampleSlicing(
        const std::string& entry,
        const std::function<void(Domain::ConfigPackFDM&)>& configure = {},
        const int cubes                                              = 1
    ) :
        fixture{samples.runner, samples.resolver},
        bed{get_cubes_model(cubes, 5)}
    {
        if (configure) {
            configure(fdm(bed));
        }
        fdm(bed).print.items.opt("print_post_processors").set(std::vector<std::string>{entry});
        id = fixture.slice(bed);
        CHECK(fixture.status_listener.errors.empty());
        result = fixture.cache.get_result(id);
        REQUIRE(result);
        const auto payload = fixture.cache.get_payload(id);
        REQUIRE(payload);
        REQUIRE(payload->get().before);
        before = payload->get().before->const_gcode();
    }

    const Biz::libpgcode::LineView& gcode() const
    {
        return *result->get().const_gcode();
    }

    Samples samples;
    PostProcessFixture fixture;
    ModelOnBed bed;
    SlicingId id;
    decltype(fixture.cache.get_result(SlicingId{})) result;
    std::shared_ptr<const Biz::libpgcode::LineView> before;
};

void set_flavor(Domain::ConfigPackFDM& config, const Domain::GCodeFlavor flavor)
{
    config.printer.items.opt("gcode_flavor").set(flavor);
}

} // namespace

TEST_CASE(
    "The sample pause at height pauses a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    const SampleSlicing slicing{sample("pause_at_height", {{"height", 2.}})};
    CHECK(count_lines_starting(slicing.gcode(), ";PAUSE_PRINT\n") == 1);
    CHECK(count_lines_starting(slicing.gcode(), "M117 Paused at ") == 1);
    // Analysed like a pause of the slicer.
    const auto& custom_gcodes{slicing.result->get().custom_gcode_per_print_z};
    REQUIRE(custom_gcodes.size() == 1);
    CHECK(custom_gcodes[0].type == Domain::CustomGCode::Type::PausePrint);
    CHECK(custom_gcodes[0].print_z > 2.);
}

TEST_CASE(
    "The sample change at Z changes the temperature of a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    const SampleSlicing slicing{sample(
        "change_at_z",
        {{"start_height", 1.}, {"step_height", 1.}, {"temperature", 230}, {"temperature_step", -5}}
    )};
    CHECK(count_lines_starting(slicing.gcode(), "M104 S230") >= 1);
    CHECK(count_lines_starting(slicing.gcode(), "M104 S225") >= 1);
}

TEST_CASE(
    "The sample search and replace edits a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    const SampleSlicing slicing{sample(
        "search_replace",
        {{"search", std::string{"^M107$"}},
         {"replace", std::string{"M107 ; fan off"}},
         {"pattern", true}}
    )};
    const size_t fans_off{count_lines_starting(*slicing.before, "M107")};
    CHECK(fans_off > 0);
    CHECK(count_lines_starting(slicing.gcode(), "M107 ; fan off") == fans_off);
}

TEST_CASE(
    "The sample fan and acceleration per feature works on a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    const SampleSlicing slicing{
        sample(
            "feature_fan_acceleration",
            {{"role", std::string{"External perimeter"}}, {"fan", 30}, {"acceleration", 700}}
        ),
        [](Domain::ConfigPackFDM& config)
        { set_flavor(config, Domain::GCodeFlavor::gcfMarlinFirmware); }
    };
    const size_t entered{count_lines_starting(slicing.gcode(), "M106 S77")};
    CHECK(entered > 1);
    CHECK(count_lines_starting(slicing.gcode(), "M204 P700") == entered);
}

TEST_CASE(
    "The sample progress on LCD shows each layer of a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    const SampleSlicing slicing{sample("progress_lcd")};
    const size_t layers{count_lines_starting(*slicing.before, ";LAYER_CHANGE")};
    CHECK(layers > 3);
    CHECK(count_lines_starting(slicing.gcode(), "M117 ") == layers);
    CHECK(count_lines_starting(slicing.gcode(), "M117 0% L1/") == 1);
}

TEST_CASE(
    "The sample label objects labels the cubes of a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    const SampleSlicing slicing{
        sample("label_objects"),
        [](Domain::ConfigPackFDM& config)
        {
            set_flavor(config, Domain::GCodeFlavor::gcfKlipper);
            config.print.items.opt("gcode_label_objects").set(Domain::LabelObjectsStyle::Disabled);
        },
        2
    };
    CHECK(count_lines_starting(slicing.gcode(), "EXCLUDE_OBJECT_DEFINE NAME=") == 2);
    const size_t starts{count_lines_starting(slicing.gcode(), "EXCLUDE_OBJECT_START NAME=")};
    CHECK(starts >= 2 * count_lines_starting(*slicing.before, ";LAYER_CHANGE"));
    CHECK(count_lines_starting(slicing.gcode(), "EXCLUDE_OBJECT_END NAME=") == starts);
}

TEST_CASE(
    "The sample brick layers raises the inner perimeters of a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    const SampleSlicing slicing{
        sample("brick_layers"),
        [](Domain::ConfigPackFDM& config)
        { config.printer.items.opt("use_relative_e_distances").set(true); }
    };
    // A move up and back down around the inner perimeters of each layer but the first and the
    // last.
    const size_t z_moves_before{count_lines_starting(*slicing.before, "G1 Z")};
    CHECK(count_lines_starting(slicing.gcode(), "G1 Z") > z_moves_before);
}

TEST_CASE(
    "The sample arc fitting runs on a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    // The cubes have no curves: the G-code keeps its moves.
    const SampleSlicing slicing{sample("arc_fitting")};
    CHECK(slicing.gcode().size() > 0);
}

TEST_CASE(
    "The sample vendor thumbnail and rename with counter keep a sliced plate",
    "[slicing][PostProcessor][samples][timeout]"
)
{
    // The thumbnails of the tests are empty: no block is added.
    const SampleSlicing thumbnail{sample("vendor_thumbnail")};
    CHECK(count_lines_starting(thumbnail.gcode(), "; vendor_thumbnail begin") == 0);
    // Rename with counter works in on_export, its process() keeps the G-code.
    const SampleSlicing rename{sample("rename_counter")};
    CHECK(rename.gcode().size() > 0);
}
