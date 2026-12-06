#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/DisplayStrings.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Slicing/IPostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <atomic>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace Slic3r;
using Biz::Slicing::StatusCode;
using Domain::SlicingId;
using Test::get_cubes_model;
using Test::StatusEvents;
using Test::wait_for_status;

namespace {

// One plan entry per enabled config entry, a plan error per invalid entry.
class FakeResolver : public Biz::Slicing::IPostProcessPlanResolver
{
public:
    Domain::PostProcessPlan resolve(
        const Domain::ConfigPackFDM& config,
        const Domain::Preset::HwPrinterConfig& hw_config
    ) const override
    {
        ++calls;
        hw_config_ids.push_back(hw_config.id);
        const Domain::PostProcessorChain chain{Domain::chain_post_processor_entries(
            config.print.items.opt("print_post_processors").get<std::vector<std::string>>(),
            config.printer.items.opt("printer_post_processors").get<std::vector<std::string>>()
        )};
        Domain::PostProcessPlan plan;
        for (const Domain::ChainedPostProcessorEntry& chained : chain.entries) {
            Domain::PostProcessPlanEntry entry;
            entry.source    = chained.ref;
            entry.plugin_id = chained.entry.plugin;
            entry.bundle_id = std::string{chained.entry.bundle_id()};
            entry.params    = chained.entry.params;
            plan.entries.push_back(std::move(entry));
        }
        for (const Domain::InvalidPostProcessorEntry& invalid : chain.invalid)
            plan.errors.push_back({invalid.ref, {}, invalid.message});
        return plan;
    }

    mutable std::atomic<int> calls{0};
    // Called on the main thread only.
    mutable std::vector<std::string> hw_config_ids;
};

// Adds a header line naming the post-processors.
class FakeHook : public GCode::IPostProcessHook
{
public:
    GCode::PostProcessOutput
    run(const Domain::PostProcessPlan& plan,
        const GCode::PostProcessInput& input,
        const std::function<bool()>&,
        const std::function<void(float, const std::string&)>&) const override
    {
        ++runs;
        GCode::PostProcessOutput output;
        output.body = input.body;
        std::string line{"; post-processed by"};
        for (const Domain::PostProcessPlanEntry& entry : plan.entries)
            line += " " + entry.plugin_id;
        output.header_prepend.push_back(line);
        return output;
    }

    mutable std::atomic<int> runs{0};
};

std::string entry(const std::string& plugin)
{
    Domain::PostProcessorEntry entry;
    entry.plugin  = plugin;
    entry.version = "1.0.0";
    return entry.serialize();
}

// Records the errors of the plate too.
struct ErrorListener : public Test::StatusListener
{
    void
    on_status_changed(const Biz::Slicing::StatusUpdate status_update, const SlicingId id) override
    {
        Test::StatusListener::on_status_changed(status_update, id);
        if (status_update.clear_errors)
            errors.clear();
        errors.insert(
            errors.end(),
            status_update.errors_to_append.begin(),
            status_update.errors_to_append.end()
        );
    }

    std::vector<Biz::Slicing::Error> errors;
};

struct PostProcessFixture
{
    PostProcessFixture(bool with_resolver = true)
    {
        if (with_resolver)
            resolver = std::make_shared<FakeResolver>();
        slicing = std::make_unique<
            Biz::Slicing::SlicingInteractor>(dispatcher, thumbnail_image_generator, hook, resolver);
        slicing->on_selected_project_changed(0);
        slicing->add_listener<Biz::Slicing::IStatusListener>(&status_listener);
        slicing->set_listener<Biz::Slicing::IFDMResultListener>(&cache);
    }

    ~PostProcessFixture()
    {
        dispatcher.close();
    }

    SlicingId slice(Test::ModelOnBed& bed, const StatusCode until = StatusCode::Finished)
    {
        using namespace std::chrono_literals;
        status_listener.status_events.clear();
        slicing->update_process(
            bed.model,
            bed.project_metadata,
            bed.preset_metadata,
            bed.config,
            bed.bed_instance
        );
        slicing->slice_all();
        REQUIRE(wait_for_status(
            dispatcher,
            status_listener,
            60s,
            [until](const StatusEvents& events)
            { return !events.empty() && events.back().status_code == until; }
        ));
        return status_listener.status_events.back().slicing_id;
    }

    App::Platform::StdMainThreadDispatcher dispatcher;
    Test::MockThumbnailImageGenerator thumbnail_image_generator;
    std::shared_ptr<FakeHook> hook{std::make_shared<FakeHook>()};
    std::shared_ptr<FakeResolver> resolver;
    ErrorListener status_listener;
    Biz::FDMResultCache cache;
    std::unique_ptr<Biz::Slicing::SlicingInteractor> slicing;
};

Domain::ConfigPackFDM& fdm(Test::ModelOnBed& bed)
{
    return std::get<Domain::ConfigPackFDM>(bed.config);
}

} // namespace

TEST_CASE(
    "The slicing runs the post-processors of the config",
    "[slicing][PostProcessHook][timeout]"
)
{
    PostProcessFixture fixture;
    auto bed = get_cubes_model(1, 5);
    fdm(bed)
        .print.items.opt("print_post_processors")
        .set(std::vector<std::string>{entry("org.test.first")});
    fdm(bed)
        .printer.items.opt("printer_post_processors")
        .set(std::vector<std::string>{entry("org.test.second")});

    const SlicingId id{fixture.slice(bed)};
    CHECK(fixture.hook->runs == 1);
    CHECK(fixture.resolver->calls >= 1);

    const auto result = fixture.cache.get_result(id);
    REQUIRE(result);
    CHECK(
        (*result->get().const_gcode())[0] == "; post-processed by org.test.first org.test.second\n"
    );
    const auto payload = fixture.cache.get_payload(id);
    REQUIRE(payload);
    REQUIRE(payload->get().before);
    CHECK((*payload->get().before->const_gcode())[0] != (*result->get().const_gcode())[0]);

    SECTION("a changed entry slices the G-code again")
    {
        fdm(bed)
            .print.items.opt("print_post_processors")
            .set(std::vector<std::string>{entry("org.test.other")});
        CHECK(fixture.slice(bed) == id);
        CHECK(fixture.hook->runs == 2);
        CHECK(
            (*fixture.cache.get_result(id)->get().const_gcode())[0]
            == "; post-processed by org.test.other org.test.second\n"
        );
    }
    SECTION("without entries the G-code is not post-processed")
    {
        fdm(bed).print.items.opt("print_post_processors").set(std::vector<std::string>{});
        fdm(bed).printer.items.opt("printer_post_processors").set(std::vector<std::string>{});
        CHECK(fixture.slice(bed) == id);
        CHECK(fixture.hook->runs == 1);
        REQUIRE(fixture.cache.get_payload(id));
        CHECK_FALSE(fixture.cache.get_payload(id)->get().before);
    }
}

TEST_CASE(
    "Without a resolver the post-processors are not run",
    "[slicing][PostProcessHook][timeout]"
)
{
    PostProcessFixture fixture{false};
    auto bed = get_cubes_model(1, 5);
    fdm(bed)
        .print.items.opt("print_post_processors")
        .set(std::vector<std::string>{entry("org.test.first")});

    const SlicingId id{fixture.slice(bed)};
    CHECK(fixture.hook->runs == 0);
    REQUIRE(fixture.cache.get_payload(id));
    CHECK_FALSE(fixture.cache.get_payload(id)->get().before);
}

TEST_CASE(
    "The resolver gets the hardware configuration of the plate",
    "[slicing][PostProcessHook][timeout]"
)
{
    PostProcessFixture fixture;
    auto bed                         = get_cubes_model(1, 5);
    bed.preset_metadata.hw_config.id = "hw-config-of-the-plate";
    fixture.slice(bed);
    REQUIRE_FALSE(fixture.resolver->hw_config_ids.empty());
    for (const std::string& id : fixture.resolver->hw_config_ids)
        CHECK(id == "hw-config-of-the-plate");
}

namespace {

const std::string valid_inherited_entry{
    R"({"plugin":"org.test.good","version":"1.0.0","enabled":true,"params":{}})"
};
const std::string invalid_inherited_entry{
    R"({"plugin":"org.test.bad","version":"1.2.","enabled":true,"params":{}})"
};

// The test vendor profiles, the parent of the print presets with post-processor entries.
Biz::Preset::IO::PresetLoader load_profiles_with_entries()
{
    namespace fs = boost::filesystem;
    const std::string parent{"kind: print\nid: '*common*'\nvalues:\n"};
    Biz::Preset::IO::PresetLoader loader;
    size_t replaced{0};
    const fs::path dir{Tests::get_datadir() / "presets/prusa-research-fff/PrusaResearch"};
    for (const fs::directory_entry& file_entry : fs::directory_iterator{dir}) {
        const fs::path& path{file_entry.path()};
        if (path.extension() != ".yaml" || path.filename() == "vendor.yaml")
            continue;
        boost::nowide::ifstream file{path.string()};
        REQUIRE(bool(file));
        std::stringstream content;
        content << file.rdbuf();
        std::string yaml{content.str()};
        if (const size_t pos{yaml.find(parent)}; pos != std::string::npos) {
            yaml.insert(
                pos + parent.size(),
                "  print_post_processors:\n  - '"
                    + valid_inherited_entry
                    + "'\n  - '"
                    + invalid_inherited_entry
                    + "'\n"
            );
            ++replaced;
        }
        loader.load_from_string(yaml);
    }
    REQUIRE(replaced == 1);
    return loader;
}

} // namespace

TEST_CASE(
    "An invalid inherited entry fails the plate at the entry",
    "[slicing][PostProcessHook][timeout]"
)
{
    using namespace Domain::Preset;

    // The print presets inherit the entries of their parent, also the invalid one.
    const Biz::Preset::IO::PresetLoader loader{load_profiles_with_entries()};
    VendorInfo vendor_info;
    Biz::Preset::PresetEvaluator evaluator(loader.presets(), vendor_info);
    const HwPrinterConfig hw_config{
        .technology = Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 1,
        .features   = {},
        .tools =
            {{.features = {
                  std::make_pair("nozzle_diameter", FeatureValue{0.4}),
                  std::make_pair("nozzle_high_flow", FeatureValue{false}),
              }}}
    };
    const auto printer_presets = evaluator.evaluate(hw_config);
    REQUIRE_FALSE(printer_presets.empty());
    std::vector<std::string> inherited;
    size_t prints{0};
    for (const auto& printer_preset : printer_presets)
        for (const auto& print_preset : printer_preset.prints) {
            const auto& values{std::get<Domain::PrintSettings>(print_preset.preset.values)};
            const auto entries{
                values.find("print_post_processors").item->value().get<std::vector<std::string>>()
            };
            CHECK(
                entries == std::vector<std::string>{valid_inherited_entry, invalid_inherited_entry}
            );
            inherited = entries;
            ++prints;
        }
    REQUIRE(prints > 0);

    // A plate sliced before the entries fail it.
    PostProcessFixture fixture;
    auto bed = get_cubes_model(1, 5);
    const SlicingId id{fixture.slice(bed)};
    REQUIRE(fixture.cache.get_result(id));

    fdm(bed).print.items.opt("print_post_processors").set(inherited);
    CHECK(fixture.slice(bed, StatusCode::InvalidData) == id);
    CHECK(fixture.hook->runs == 0);
    CHECK_FALSE(fixture.cache.get_result(id));
    REQUIRE(fixture.status_listener.errors.size() == 1);
    const Biz::Slicing::Error& error{fixture.status_listener.errors.front()};
    CHECK(error.code == Biz::Slicing::ErrorCode::PostProcessor);
    CHECK(error.item_keys == std::vector<std::string>{"print_post_processors"});
    const auto* payload = std::get_if<Biz::Slicing::PostProcessorErrorPayload>(&error.payload);
    REQUIRE(payload != nullptr);
    CHECK(payload->entry == Domain::PostProcessorEntryRef{Domain::PostProcessorList::Print, 1});
    CHECK_FALSE(payload->message.empty());

    // The message shows the position of the entry.
    const Domain::Project project;
    CHECK(
        boost::algorithm::
            contains(App::to_display_string(error, project), "entry 2 of print_post_processors")
    );
    Biz::Slicing::Warning warning{
        .code      = Biz::Slicing::WarningCode::PostProcessor,
        .item_keys = {"printer_post_processors"},
        .payload   = Biz::Slicing::PostProcessorWarningPayload{
              .plugin_id = "org.test.good",
              .entry     = Domain::PostProcessorEntryRef{Domain::PostProcessorList::Printer, 0},
              .message   = "Old version.",
        },
    };
    CHECK(
        boost::algorithm::contains(
            App::to_display_string(warning, project),
            "(entry 1 of printer_post_processors)"
        )
    );
}
