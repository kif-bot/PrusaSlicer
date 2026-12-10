#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/DisplayStrings.hpp"
#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/App/Lua/PostProcessorEntryActions.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/App/ResultExport/ExportActions.hpp"
#include "Slic3r/App/Scene/IGizmo.hpp"
#include "Slic3r/App/Scene/IGizmoController.hpp"
#include "Slic3r/App/Undo/Store.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/ResultExport/IGCodeExportHook.hpp"
#include "Slic3r/Biz/ResultExport/IResultExportFailedListener.hpp"
#include "Slic3r/Biz/ResultExport/IResultExportWarningsListener.hpp"
#include "Slic3r/Biz/ResultExport/ResultExportInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Slicing/IPostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <fmt/ranges.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <optional>
#include <thread>
#include <memory>
#include <mutex>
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
        {
            const std::lock_guard lock{mutex};
            plate_indices.push_back(plan.plate_index);
        }
        GCode::PostProcessOutput output;
        output.body = input.body;
        std::string line{"; post-processed by"};
        for (const Domain::PostProcessPlanEntry& entry : plan.entries)
            line += " " + entry.plugin_id;
        output.header_prepend.push_back(line);
        return output;
    }

    mutable std::atomic<int> runs{0};
    mutable std::mutex mutex;
    // The plate positions of the plans run.
    mutable std::vector<size_t> plate_indices;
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
        init(hook, resolver);
    }

    // With the given hook and resolver.
    PostProcessFixture(
        std::shared_ptr<const GCode::IPostProcessHook> other_hook,
        std::shared_ptr<const Biz::Slicing::IPostProcessPlanResolver> other_resolver
    )
    {
        init(std::move(other_hook), std::move(other_resolver));
    }

    void init(
        std::shared_ptr<const GCode::IPostProcessHook> slicing_hook,
        std::shared_ptr<const Biz::Slicing::IPostProcessPlanResolver> slicing_resolver
    )
    {
        slicing = std::make_unique<Biz::Slicing::SlicingInteractor>(
            dispatcher,
            thumbnail_image_generator,
            std::move(slicing_hook),
            std::move(slicing_resolver)
        );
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
        status_listener.status_events.clear();
        slicing->update_process(
            bed.model,
            bed.project_metadata,
            bed.preset_metadata,
            bed.config,
            bed.bed_instance
        );
        return slice_all(until);
    }

    SlicingId slice_all(const StatusCode until = StatusCode::Finished)
    {
        using namespace std::chrono_literals;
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

// A post-processor of the test bundles (test/data/post-processors).
const std::string valid_inherited_entry{
    R"({"plugin":"org.test.postprocessors.identity","version":"1.0.0","enabled":true,"params":{}})"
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

namespace {

namespace fs = boost::filesystem;

// The post-processors of the test bundles, resolved and run by the production classes.
struct LuaPlugins
{
    LuaPlugins()
    {
        registry.scan((fs::path{TEST_DATA_DIR} / "post-processors").string(), false);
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

std::string lua_entry(const std::string& plugin, const Domain::PostProcessorParams& params = {})
{
    Domain::PostProcessorEntry entry;
    entry.plugin  = "org.test.postprocessors." + plugin;
    entry.version = "1.0.0";
    entry.params  = params;
    return entry.serialize();
}

size_t count_lines_starting(const Biz::libpgcode::LineView& gcode, const std::string& prefix)
{
    size_t count{0};
    for (size_t i = 0; i < gcode.size(); ++i)
        if (gcode[i].starts_with(prefix))
            ++count;
    return count;
}

} // namespace

TEST_CASE(
    "The Lua post-processors of the config run in the slicing",
    "[slicing][PostProcessor][timeout]"
)
{
    LuaPlugins plugins;
    PostProcessFixture fixture{plugins.runner, plugins.resolver};
    auto bed = get_cubes_model(1, 5);
    fdm(bed)
        .print.items.opt("print_post_processors")
        .set(std::vector<std::string>{lua_entry("edit", {{"marker", std::string{"LUA"}}})});
    fdm(bed)
        .printer.items.opt("printer_post_processors")
        .set(std::vector<std::string>{lua_entry("pause", {{"layer", 3}})});

    const SlicingId id{fixture.slice(bed)};
    CHECK(fixture.status_listener.errors.empty());
    const auto result = fixture.cache.get_result(id);
    REQUIRE(result);
    const Biz::libpgcode::LineView& gcode{*result->get().const_gcode()};
    const auto payload = fixture.cache.get_payload(id);
    REQUIRE(payload);
    REQUIRE(payload->get().before);
    const Biz::libpgcode::LineView& before{*payload->get().before->const_gcode()};

    // A marker after each layer change, the header lines of the post-processor.
    const size_t layers{count_lines_starting(before, ";LAYER_CHANGE")};
    CHECK(layers > 3);
    CHECK(count_lines_starting(gcode, "; LUA ") == layers);
    CHECK(gcode[0] == "; prepended by org.test.postprocessors.edit\n");
    CHECK(count_lines_starting(gcode, "; appended by org.test.postprocessors.edit") == 1);

    // The pause of the post-processor is analysed like a pause of the slicer.
    const auto& custom_gcodes{result->get().custom_gcode_per_print_z};
    REQUIRE(custom_gcodes.size() == 1);
    CHECK(custom_gcodes[0].type == Domain::CustomGCode::Type::PausePrint);
    CHECK(custom_gcodes[0].print_z > 0.);
    CHECK(count_lines_starting(gcode, "M117 Insert magnets") == 1);
    CHECK(count_lines_starting(before, ";PAUSE_PRINT") == 0);
}

TEST_CASE(
    "A failing Lua post-processor fails the plate at its entry",
    "[slicing][PostProcessor][timeout]"
)
{
    LuaPlugins plugins;
    PostProcessFixture fixture{plugins.runner, plugins.resolver};
    auto bed = get_cubes_model(1, 5);
    fdm(bed)
        .printer.items.opt("printer_post_processors")
        .set(std::vector<std::string>{lua_entry("identity"), lua_entry("failing")});

    const SlicingId id{fixture.slice(bed, StatusCode::InvalidData)};
    CHECK_FALSE(fixture.cache.get_result(id));
    REQUIRE(fixture.status_listener.errors.size() == 1);
    const Biz::Slicing::Error& error{fixture.status_listener.errors.front()};
    CHECK(error.code == Biz::Slicing::ErrorCode::PostProcessor);
    CHECK(error.item_keys == std::vector<std::string>{"printer_post_processors"});
    const auto* payload = std::get_if<Biz::Slicing::PostProcessorErrorPayload>(&error.payload);
    REQUIRE(payload != nullptr);
    CHECK(payload->plugin_id == "org.test.postprocessors.failing");
    CHECK(payload->entry == Domain::PostProcessorEntryRef{Domain::PostProcessorList::Printer, 1});
    CHECK(payload->location == "failing.lua:13");
    CHECK(payload->message == "The input is not supported.");
    CHECK(payload->kind == Domain::PostProcessorIssueKind::Other);
    const std::string message{App::to_display_string(error, Domain::Project{})};
    CHECK(boost::algorithm::contains(message, "failing.lua:13"));
    CHECK(boost::algorithm::contains(message, "entry 2 of printer_post_processors"));
}

TEST_CASE(
    "Inherited and invalid preset entries are resolved for the plate",
    "[slicing][PostProcessor][timeout]"
)
{
    using namespace Domain::Preset;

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
    REQUIRE_FALSE(printer_presets.front().prints.empty());
    const auto& values{
        std::get<Domain::PrintSettings>(printer_presets.front().prints.front().preset.values)
    };
    const auto inherited{
        values.find("print_post_processors").item->value().get<std::vector<std::string>>()
    };
    REQUIRE(inherited.size() == 2);

    LuaPlugins plugins;
    PostProcessFixture fixture{plugins.runner, plugins.resolver};
    auto bed                      = get_cubes_model(1, 5);
    bed.preset_metadata.hw_config = hw_config;

    SECTION("the invalid entry fails the plate at its index")
    {
        fdm(bed).print.items.opt("print_post_processors").set(inherited);
        const SlicingId id{fixture.slice(bed, StatusCode::InvalidData)};
        CHECK_FALSE(fixture.cache.get_result(id));
        REQUIRE(fixture.status_listener.errors.size() == 1);
        const Biz::Slicing::Error& error{fixture.status_listener.errors.front()};
        const auto* payload = std::get_if<Biz::Slicing::PostProcessorErrorPayload>(&error.payload);
        REQUIRE(payload != nullptr);
        CHECK(payload->entry == Domain::PostProcessorEntryRef{Domain::PostProcessorList::Print, 1});
        CHECK(boost::algorithm::contains(payload->message, "Invalid entry"));
        CHECK(payload->kind == Domain::PostProcessorIssueKind::InvalidEntry);
        CHECK(
            boost::algorithm::contains(
                App::to_display_string(error, Domain::Project{}),
                "entry 2 of print_post_processors"
            )
        );
    }
    SECTION("without the invalid entry the inherited one runs")
    {
        fdm(bed)
            .print.items.opt("print_post_processors")
            .set(std::vector<std::string>{inherited.front()});
        const SlicingId id{fixture.slice(bed)};
        CHECK(fixture.status_listener.errors.empty());
        const auto payload = fixture.cache.get_payload(id);
        REQUIRE(payload);
        REQUIRE(payload->get().before);
        REQUIRE(payload->get().post_processors.size() == 1);
        CHECK(payload->get().post_processors[0].plugin_id == "org.test.postprocessors.identity");
    }
}

TEST_CASE(
    "A plate is resolved again when the post-processors change",
    "[slicing][PostProcessor][timeout]"
)
{
    // A copy of the test bundles which the test changes.
    const fs::path dir{fs::temp_directory_path() / fs::unique_path("post-processors-%%%%-%%%%")};
    fs::create_directories(dir);
    const fs::path source{fs::path{TEST_DATA_DIR} / "post-processors"};
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator{source}) {
        const fs::path target{dir / entry.path().lexically_relative(source)};
        if (fs::is_directory(entry.path()))
            fs::create_directories(target);
        else
            fs::copy_file(entry.path(), target);
    }
    const fs::path removed{dir / "org.test.postprocessors" / "random.lua"};
    const fs::path kept{dir / "random.lua.kept"};
    fs::rename(removed, kept);

    App::Lua::PluginRegistry registry;
    const auto resolver = std::make_shared<App::Lua::PostProcessPlanResolver>();
    const auto rescan   = [&]
    {
        registry.clear();
        registry.scan(dir.string(), false);
        resolver->update(registry);
    };
    rescan();

    const auto hook = std::make_shared<FakeHook>();
    PostProcessFixture fixture{hook, resolver};
    auto bed = get_cubes_model(1, 5);
    fdm(bed)
        .print.items.opt("print_post_processors")
        .set(std::vector<std::string>{lua_entry("random")});
    const SlicingId id{fixture.slice(bed, StatusCode::InvalidData)};
    CHECK(hook->runs == 0);
    REQUIRE(fixture.status_listener.errors.size() == 1);

    const auto refresh = [&]
    {
        fixture.status_listener.status_events.clear();
        fixture.slicing->refresh_post_process_plan(
            0,
            bed.model,
            bed.project_metadata,
            bed.preset_metadata,
            bed.config,
            bed.bed_instance
        );
    };

    // Installing the post-processor slices the plate again.
    fs::rename(kept, removed);
    rescan();
    refresh();
    CHECK(fixture.slice_all() == id);
    CHECK(hook->runs == 1);
    CHECK(fixture.status_listener.errors.empty());
    REQUIRE(fixture.cache.get_result(id));

    // An unchanged plan keeps the result.
    rescan();
    refresh();
    CHECK(fixture.cache.get_result(id));
    CHECK(hook->runs == 1);

    // Changing the bundle changes the plan: the plate is post-processed again.
    {
        boost::nowide::ofstream
            file{(dir / "org.test.postprocessors" / "lib" / "util.lua").string(), std::ios::app};
        file << "-- changed\n";
    }
    rescan();
    refresh();
    CHECK(fixture.slice_all() == id);
    CHECK(hook->runs == 2);

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE(
    "The plans of the plates of every open project are resolved again",
    "[slicing][PostProcessor][timeout]"
)
{
    using namespace std::chrono_literals;
    const fs::path dir{fs::temp_directory_path() / fs::unique_path("post-processors-%%%%-%%%%")};
    fs::create_directories(dir);
    const fs::path source{fs::path{TEST_DATA_DIR} / "post-processors"};
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator{source}) {
        const fs::path target{dir / entry.path().lexically_relative(source)};
        if (fs::is_directory(entry.path()))
            fs::create_directories(target);
        else
            fs::copy_file(entry.path(), target);
    }
    App::Lua::PluginRegistry registry;
    const auto resolver = std::make_shared<App::Lua::PostProcessPlanResolver>();
    const auto rescan   = [&]
    {
        registry.clear();
        registry.scan(dir.string(), false);
        resolver->update(registry);
    };
    rescan();

    const auto hook = std::make_shared<FakeHook>();
    PostProcessFixture fixture{hook, resolver};
    auto first  = get_cubes_model(1, 5);
    auto second = get_cubes_model(1, 5);
    for (Test::ModelOnBed* bed : {&first, &second}) {
        fdm(*bed)
            .print.items.opt("print_post_processors")
            .set(std::vector<std::string>{lua_entry("random")});
    }
    // A plate of each project, the second project is selected at the end.
    fixture.slicing->on_selected_project_changed(0);
    const SlicingId first_id{fixture.slice(first)};
    fixture.slicing->on_selected_project_changed(1);
    const SlicingId second_id{fixture.slice(second)};
    REQUIRE(first_id != second_id);
    CHECK(hook->runs == 2);
    REQUIRE(fixture.cache.get_result(first_id));

    // The post-processor is uninstalled. The plugins listener refreshes every open project, as
    // ProjectInteractor::on_post_process_plans_changed() does.
    fs::remove(dir / "org.test.postprocessors" / "random.lua");
    rescan();
    fixture.status_listener.status_events.clear();
    fixture.slicing->refresh_post_process_plan(
        0,
        first.model,
        first.project_metadata,
        first.preset_metadata,
        first.config,
        first.bed_instance
    );
    fixture.slicing->refresh_post_process_plan(
        1,
        second.model,
        second.project_metadata,
        second.preset_metadata,
        second.config,
        second.bed_instance
    );
    fixture.slicing->slice_all();
    REQUIRE(wait_for_status(
        fixture.dispatcher,
        fixture.status_listener,
        60s,
        [&](const StatusEvents& events)
        {
            const auto invalid = [&events](const SlicingId id)
            {
                return std::ranges::any_of(
                    events,
                    [id](const Test::StatusEvent& event)
                    {
                        return event.slicing_id == id
                            && event.status_code == StatusCode::InvalidData;
                    }
                );
            };
            return invalid(first_id) && invalid(second_id);
        }
    ));
    // Both plates report the plugin which is not installed, also the one of the project which is
    // not selected: it cannot export its old result.
    CHECK(hook->runs == 2);

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE(
    "A renumbered plate with post-processors is post-processed again",
    "[slicing][PostProcessor][timeout]"
)
{
    PostProcessFixture fixture;
    auto bed = get_cubes_model(1, 5);
    bed.bed_instance.set_index(2);
    fdm(bed)
        .print.items.opt("print_post_processors")
        .set(std::vector<std::string>{entry("org.test.a")});
    const SlicingId id{fixture.slice(bed)};
    CHECK(fixture.hook->runs == 1);

    // The bed before it is deleted: the plate is now the first one, nothing else changed.
    bed.bed_instance.set_index(1);
    CHECK(fixture.slice(bed) == id);
    CHECK(fixture.hook->runs == 2);
    const std::lock_guard lock{fixture.hook->mutex};
    CHECK(fixture.hook->plate_indices == std::vector<size_t>{2, 1});
}

namespace {

// Undo and redo without the gizmos of the plater.
class NoGizmos : public App::Scene::IGizmoController
{
public:
    void deactivate_current_tool() override {}

    void activate_tool(App::Scene::ToolType) override {}

    App::Scene::ToolType current_tool_type() const override
    {
        return App::Scene::ToolType::None;
    }

    App::Undo::ToolsState tools_state() const override
    {
        return {};
    }

    void set_tools_state(const App::Undo::ToolsState&) override {}

    App::Scene::NodePickResults repick() const override
    {
        return {};
    }
};

// Open projects of a project interactor with an undo store, sliced with the given hook and
// resolver.
struct ProjectFixture
{
    ProjectFixture(
        std::shared_ptr<const GCode::IPostProcessHook> hook,
        std::shared_ptr<const Biz::Slicing::IPostProcessPlanResolver> resolver
    )
    {
        set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor.slicing_interactor()
            .set_post_processing(std::move(hook), std::move(resolver));
        project_interactor.slicing_interactor().add_listener<Biz::Slicing::IStatusListener>(
            &status_listener
        );
        auto store = std::make_unique<App::Undo::Store>(project_interactor);
        undo       = store.get();
        undo->set_gizmo_controller(&gizmos);
        project_interactor.set_undo_provider(std::move(store));
    }

    // A new project with the print post-processors and a cube on its first bed.
    Domain::SelectionId new_project(const std::vector<std::string>& print_post_processors)
    {
        const Domain::SelectionId id{project_interactor.new_project()};
        Domain::ConfigContainer& cc{*workbench.project(id).config_containers().front()};
        Domain::Preset::SelectedPreset& preset{cc.mutable_selected_preset()};
        REQUIRE(std::holds_alternative<Domain::PrintSettings>(preset.print.values));
        std::get<Domain::PrintSettings>(preset.print.values)
            .items.opt("print_post_processors")
            .set(print_post_processors);
        // The tool of the test printer has overrides, which a single-tool print refuses.
        for (auto& tool : preset.tools) {
            REQUIRE(std::holds_alternative<Domain::ToolPrintSettings>(tool.values));
            std::get<Domain::ToolPrintSettings>(tool.values).overrides =
                Domain::ToolPrintSettings{}.overrides;
        }

        Biz::Scene::SceneInteractor& scene{project_interactor.scene_interactor()};
        scene.new_object_from_mesh(
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::make_cube(20., 20., 20.)}
        );
        const auto& bed{*workbench.project(id).bed_container().beds().front()};
        Domain::Transform3d xform{Domain::Transform3d::Identity()};
        xform.translate(Domain::Vec3d{bed.center().x() - 10., bed.center().y() - 10., 0.});
        scene.transform_selection(xform.matrix());
        return id;
    }

    // Slices everything until the plate has the status.
    void slice(const SlicingId id, const StatusCode until = StatusCode::Finished)
    {
        using namespace std::chrono_literals;
        status_listener.status_events.clear();
        project_interactor.slicing_interactor().slice_all();
        const bool reached{wait_for_status(
            dispatcher,
            status_listener,
            60s,
            [&](const StatusEvents& events)
            {
                return std::ranges::any_of(
                    events,
                    [&](const Test::StatusEvent& event)
                    { return event.slicing_id == id && event.status_code == until; }
                );
            }
        )};
        if (!reached) {
            for (const Test::StatusEvent& event : status_listener.status_events)
                UNSCOPED_INFO(
                    fmt::format(
                        "{} {} {}",
                        event.slicing_id.project_id,
                        event.slicing_id.bed_instance_id,
                        int(event.status_code)
                    )
                );
            UNSCOPED_INFO(fmt::format("expected {} {}", id.project_id, id.bed_instance_id));
            for (const Biz::Slicing::Error& error : status_listener.errors)
                UNSCOPED_INFO(
                    fmt::format("error {} {}", int(error.code), fmt::join(error.item_keys, ","))
                );
        }
        REQUIRE(reached);
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    Test::MockThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    ErrorListener status_listener;
    NoGizmos gizmos;
    App::Undo::Store* undo{nullptr};
    // Closes the dispatcher first.
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
};

} // namespace

TEST_CASE(
    "The undo and redo of a bed deletion post-process the renumbered plates again",
    "[slicing][PostProcessor][timeout]"
)
{
    const auto hook = std::make_shared<FakeHook>();
    ProjectFixture fixture{hook, std::make_shared<FakeResolver>()};
    const Domain::SelectionId project_id{fixture.new_project({entry("org.test.a")})};
    Biz::Scene::SceneInteractor& scene{fixture.project_interactor.scene_interactor()};
    Domain::ConfigContainer& cc{*fixture.workbench.project(project_id).config_containers().front()};

    // The cube is moved to a second bed: plate 2.
    const size_t first_bed{cc.bed_instances().front()->id().id};
    scene.add_bed_instance(cc.id().id);
    REQUIRE(cc.bed_instances().size() == 2);
    const size_t second_bed{cc.bed_instances()[1]->id().id};
    const Domain::Vec3d pitch{
        cc.bed_instances()[1]->transformation.get_offset()
        - cc.bed_instances()[0]->transformation.get_offset()
    };
    Domain::Transform3d xform{Domain::Transform3d::Identity()};
    xform.translate(Domain::Vec3d{pitch.x(), 0., 0.});
    scene.transform_selection(xform.matrix());
    REQUIRE(cc.bed_instances()[1]->model_instances.size() == 1);
    fixture.undo->take_snapshot(Biz::UndoSnapshotType::AddObject);

    const SlicingId id{project_id, second_bed};
    const auto last_plate_index = [&hook]
    {
        const std::lock_guard lock{hook->mutex};
        return hook->plate_indices.empty() ? size_t{0} : hook->plate_indices.back();
    };
    fixture.slice(id);
    CHECK(last_plate_index() == 2);

    // The first bed is deleted, as the Delete bed command does: the cube is on plate 1.
    scene.remove_bed_instance({cc.id().id, first_bed});
    fixture.undo->take_snapshot(Biz::UndoSnapshotType::DeleteBed);
    REQUIRE(cc.bed_instances().size() == 1);
    REQUIRE(cc.bed_instances().front()->index() == 1);
    fixture.slice(id);
    CHECK(last_plate_index() == 1);
    const int runs_before_undo{hook->runs.load()};

    // Undo: the first bed is back, the cube is on plate 2 again.
    fixture.project_interactor.undo_provider().select_snapshot(Biz::UndoSnapshotSelection::Prev{});
    REQUIRE(cc.bed_instances().size() == 2);
    REQUIRE(cc.bed_instances()[1]->id().id == second_bed);
    REQUIRE(cc.bed_instances()[1]->index() == 2);
    fixture.slice(id);
    CHECK(hook->runs > runs_before_undo);
    CHECK(last_plate_index() == 2);
    const int runs_before_redo{hook->runs.load()};

    // Redo: plate 1 again.
    fixture.project_interactor.undo_provider().select_snapshot(Biz::UndoSnapshotSelection::Next{});
    REQUIRE(cc.bed_instances().size() == 1);
    REQUIRE(cc.bed_instances().front()->index() == 1);
    fixture.slice(id);
    CHECK(hook->runs > runs_before_redo);
    CHECK(last_plate_index() == 1);
}

TEST_CASE(
    "Disable this entry disables the entry of the plate in its settings",
    "[slicing][PostProcessor]"
)
{
    ProjectFixture fixture{std::make_shared<FakeHook>(), std::make_shared<FakeResolver>()};
    Biz::ProjectInteractor& projects{fixture.project_interactor};
    // Two entries of the same post-processor with other parameters.
    Domain::PostProcessorEntry other_b;
    other_b.plugin  = "org.test.b";
    other_b.version = "1.0.0";
    other_b.params.insert_or_assign("factor", 2);
    const std::string b_entry{entry("org.test.b")};
    const Domain::SelectionId a{
        fixture.new_project({entry("org.test.a"), b_entry, other_b.serialize()})
    };
    const SlicingId a_plate{projects.selected_bed_slicing_id()};
    const auto print_list = [&]
    {
        return fixture.workbench.project(a)
            .config_containers()
            .front()
            ->selected_preset()
            .print.config_box()
            .items.opt("print_post_processors")
            .get<std::vector<std::string>>();
    };
    const auto enabled = [&](const size_t index)
    { return Domain::PostProcessorEntry::parse(print_list().at(index)).value().enabled; };

    // Another project is selected when the user clicks the button of the notification.
    const Domain::SelectionId b{fixture.new_project({})};
    REQUIRE(projects.selected_project_id() == b);

    SECTION("The entry is disabled in the settings of its plate, which are selected")
    {
        const Domain::PostProcessorEntryRef second{Domain::PostProcessorList::Print, 1};
        REQUIRE(App::Lua::disable_post_processor_entry(projects, a_plate, second, b_entry));
        CHECK(projects.selected_project_id() == a);
        CHECK(enabled(0));
        CHECK_FALSE(enabled(1));
        CHECK(enabled(2));
    }
    SECTION("An entry changed since the error is kept")
    {
        const Domain::PostProcessorEntryRef first{Domain::PostProcessorList::Print, 0};
        CHECK_FALSE(App::Lua::disable_post_processor_entry(projects, a_plate, first, b_entry));
        // Another entry of the same post-processor took the place of the entry.
        const Domain::PostProcessorEntryRef third{Domain::PostProcessorList::Print, 2};
        CHECK_FALSE(App::Lua::disable_post_processor_entry(projects, a_plate, third, b_entry));
        const Domain::PostProcessorEntryRef gone{Domain::PostProcessorList::Print, 3};
        CHECK_FALSE(App::Lua::disable_post_processor_entry(projects, a_plate, gone, b_entry));
        CHECK(enabled(0));
        CHECK(enabled(1));
        CHECK(enabled(2));
    }
    SECTION("Nothing changes for a plate which no longer exists")
    {
        const SlicingId closed{a_plate.project_id + 100, a_plate.bed_instance_id};
        const Domain::PostProcessorEntryRef first{Domain::PostProcessorList::Print, 0};
        CHECK_FALSE(
            App::Lua::disable_post_processor_entry(projects, closed, first, entry("org.test.a"))
        );
        CHECK(projects.selected_project_id() == b);
        CHECK(enabled(0));
    }
}

TEST_CASE(
    "A plugin removed while another project is selected invalidates the export of every project",
    "[slicing][PostProcessor][timeout]"
)
{
    using namespace std::chrono_literals;
    const fs::path dir{fs::temp_directory_path() / fs::unique_path("post-processors-%%%%-%%%%")};
    const fs::path source{fs::path{TEST_DATA_DIR} / "post-processors"};
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator{source}) {
        const fs::path target{dir / entry.path().lexically_relative(source)};
        if (fs::is_directory(entry.path()))
            fs::create_directories(target);
        else {
            fs::create_directories(target.parent_path());
            fs::copy_file(entry.path(), target);
        }
    }
    App::Lua::PluginRegistry registry;
    const auto resolver = std::make_shared<App::Lua::PostProcessPlanResolver>();
    const auto rescan   = [&]
    {
        registry.clear();
        registry.scan(dir.string(), false);
        resolver->update(registry);
    };
    rescan();

    const auto hook = std::make_shared<FakeHook>();
    {
        ProjectFixture fixture{hook, resolver};
        Biz::ProjectInteractor& projects{fixture.project_interactor};

        // Project A is sliced with the plugin and can be exported.
        const Domain::SelectionId a{fixture.new_project({lua_entry("random")})};
        const SlicingId a_plate{projects.selected_bed_slicing_id()};
        REQUIRE(a_plate.project_id == a);
        fixture.slice(a_plate);
        CHECK(hook->runs == 1);
        CHECK(App::ExportActions::can_export(projects));

        // Project B is opened and selected; the plugin is uninstalled meanwhile.
        const Domain::SelectionId b{fixture.new_project({})};
        REQUIRE(projects.selected_project_id() == b);
        fs::remove(dir / "org.test.postprocessors" / "random.lua");
        rescan();
        projects.on_post_process_plans_changed();
        fixture.slice(a_plate, StatusCode::InvalidData);

        // Back in project A, its old result cannot be exported.
        projects.select_project(a);
        REQUIRE(projects.selected_bed_slicing_id() == a_plate);
        CHECK_FALSE(App::ExportActions::can_export(projects));
        CHECK(hook->runs == 1);
    }

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

namespace {

// Records the inputs of the on_export entry points and answers with a fixed decision.
class RecordingExportHook : public Biz::ResultExport::IGCodeExportHook
{
public:
    Biz::ResultExport::GCodeExportHookResult run_on_export(
        const Biz::ResultExport::GCodeExportHookInput& input,
        const std::function<bool()>&
    ) const override
    {
        {
            const std::lock_guard lock{mutex};
            inputs.push_back(input);
        }
        while (hold) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Biz::ResultExport::GCodeExportHookResult result;
        result.output_name = rename.empty() ? input.output_name : rename;
        result.error       = error;
        result.warnings.push_back("org.test.a: a warning");
        result.canceled = cancel;
        finished        = true;
        return result;
    }

    std::vector<Biz::ResultExport::GCodeExportHookInput> recorded() const
    {
        const std::lock_guard lock{mutex};
        return inputs;
    }

    // Set before the export.
    std::string rename;
    std::optional<std::string> error;
    bool cancel{false};
    // While set, the entry points do not finish.
    std::atomic<bool> hold{false};
    // Set when the entry points return their result.
    mutable std::atomic<bool> finished{false};

private:
    mutable std::mutex mutex;
    mutable std::vector<Biz::ResultExport::GCodeExportHookInput> inputs;
};

// Answers every question to replace a file with `answer`.
struct AnsweringDialogs final : Biz::IMessageDialogProvider
{
    void show_yesno_dialog(
        const std::string&,
        const std::string&,
        const YesNoCallback& callback
    ) override
    {
        ++questions;
        callback(answer);
    }

    void show_rich_yesno_dialog(
        const std::string&,
        const std::string&,
        const std::string&,
        const YesNoCallback& callback,
        const CheckBoxCheckedCallback&
    ) override
    {
        ++questions;
        callback(answer);
    }

    void show_yesnocancel_dialog(
        const std::string&,
        const std::string&,
        const Button&,
        const Button&,
        const Button&
    ) override
    {
        ++questions;
    }

    void show_info_dialog(const std::string&, const std::string&, bool) override {}

    void show_warning_dialog(const std::string&, const std::string&) override {}

    void show_error_dialog(const std::string&, const std::string&) override {}

    std::optional<Biz::StepLoadDialogResult>
    show_load_step_dialog(const std::string&, double, double, bool) override
    {
        return std::nullopt;
    }

    bool answer{false};
    int questions{0};
};

struct FailureListener final : Biz::ResultExport::IResultExportFailedListener
{
    void on_result_export_failed(const std::string& message) override
    {
        messages.push_back(message);
    }

    std::vector<std::string> messages;
};

struct WarningsListener final : Biz::ResultExport::IResultExportWarningsListener
{
    void on_result_export_warnings(const std::vector<std::string>& warnings) override
    {
        reports.push_back(warnings);
    }

    std::vector<std::vector<std::string>> reports;
};

std::string read_text(const fs::path& path)
{
    boost::nowide::ifstream file{path.string(), std::ios::binary};
    std::stringstream content;
    content << file.rdbuf();
    return content.str();
}

} // namespace

TEST_CASE(
    "An export runs the on_export entry points before it writes the file",
    "[slicing][PostProcessor][export][timeout]"
)
{
    using namespace std::chrono_literals;
    // They outlive the project interactor, which keeps pointers to them.
    AnsweringDialogs dialogs;
    FailureListener failures;
    WarningsListener warnings;
    const fs::path dir{fs::temp_directory_path() / fs::unique_path("on-export-%%%%-%%%%")};
    fs::create_directories(dir);
    {
        const auto hook = std::make_shared<FakeHook>();
        ProjectFixture fixture{hook, std::make_shared<FakeResolver>()};
        Biz::ProjectInteractor& projects{fixture.project_interactor};
        fixture.new_project({entry("org.test.a")});
        const SlicingId plate{projects.selected_bed_slicing_id()};
        fixture.slice(plate);

        const auto export_hook = std::make_shared<RecordingExportHook>();
        projects.set_gcode_export_hook(export_hook);
        projects.set_dialog_provider(&dialogs);
        projects.result_export_interactor()
            .add_listener<Biz::ResultExport::IResultExportFailedListener>(&failures);
        projects.result_export_interactor()
            .add_listener<Biz::ResultExport::IResultExportWarningsListener>(&warnings);
        const std::vector<std::vector<std::string>> reported{{"org.test.a: a warning"}};

        // Runs the main thread until the condition holds.
        const auto wait_until = [&fixture](const std::function<bool()>& done)
        {
            const auto start{std::chrono::steady_clock::now()};
            while (!done()) {
                if (std::chrono::steady_clock::now() - start > 60s) {
                    return false;
                }
                fixture.dispatcher.dispatch_enqueued();
                std::this_thread::sleep_for(1ms);
            }
            return true;
        };
        // Runs the main thread for a while: what was not written by then is not written at all.
        const auto settle = [&fixture]
        {
            const auto start{std::chrono::steady_clock::now()};
            while (std::chrono::steady_clock::now() - start < 1s) {
                fixture.dispatcher.dispatch_enqueued();
                std::this_thread::sleep_for(1ms);
            }
        };
        const fs::path target{dir / "plate.gcode"};
        const fs::path renamed{dir / "renamed.gcode"};
        const std::string post_processed{"; post-processed by org.test.a"};

        SECTION("the entry points get the export and the file is written")
        {
            projects.do_result_export(plate, target);
            REQUIRE(wait_until([&] { return fs::exists(target); }));
            const std::vector<Biz::ResultExport::GCodeExportHookInput> inputs{
                export_hook->recorded()
            };
            REQUIRE(inputs.size() == 1);
            CHECK(inputs[0].target == "file");
            CHECK(inputs[0].output_name == "plate.gcode");
            CHECK(inputs[0].output_extension == ".gcode");
            CHECK_FALSE(inputs[0].binary);
            CHECK_FALSE(inputs[0].timestamp.empty());
            CHECK(inputs[0].context != nullptr);
            REQUIRE(inputs[0].gcode != nullptr);
            CHECK((*inputs[0].gcode)[0] == post_processed + "\n");
            CHECK(read_text(target).starts_with(post_processed));
            CHECK(failures.messages.empty());
            // The warnings of the entry points are shown (spec E06, D26).
            CHECK(warnings.reports == reported);
        }
        SECTION("a renamed output is written under the new name")
        {
            export_hook->rename = "renamed.gcode";
            projects.do_result_export(plate, target);
            REQUIRE(wait_until([&] { return fs::exists(renamed); }));
            CHECK(read_text(renamed).starts_with(post_processed));
            settle();
            CHECK_FALSE(fs::exists(target));
            CHECK(dialogs.questions == 0);
        }
        SECTION("a rename to an existing file asks first")
        {
            {
                boost::nowide::ofstream file{renamed.string(), std::ios::binary};
                file << "old";
            }
            export_hook->rename = "renamed.gcode";
            SECTION("declined: nothing is written, nothing fails")
            {
                dialogs.answer = false;
                projects.do_result_export(plate, target);
                REQUIRE(wait_until([&] { return dialogs.questions == 1; }));
                settle();
                CHECK(read_text(renamed) == "old");
                CHECK_FALSE(fs::exists(target));
                CHECK(failures.messages.empty());
                // Nothing is exported, so nothing is shown (D26).
                CHECK(warnings.reports.empty());
            }
            SECTION("accepted: the file is replaced")
            {
                dialogs.answer = true;
                projects.do_result_export(plate, target);
                REQUIRE(wait_until([&] { return read_text(renamed) != "old"; }));
                CHECK(dialogs.questions == 1);
                CHECK(read_text(renamed).starts_with(post_processed));
                CHECK(warnings.reports == reported);
            }
        }
        SECTION("an error of an entry point aborts the export")
        {
            export_hook->error = "org.test.a: stopped";
            projects.do_result_export(plate, target);
            REQUIRE(wait_until([&] { return !failures.messages.empty(); }));
            CHECK(failures.messages == std::vector<std::string>{"org.test.a: stopped"});
            CHECK(warnings.reports == reported);
            settle();
            CHECK_FALSE(fs::exists(target));
        }
        SECTION("a cancelled export ends silently")
        {
            export_hook->cancel = true;
            projects.do_result_export(plate, target);
            REQUIRE(wait_until([&] { return !export_hook->recorded().empty(); }));
            settle();
            CHECK_FALSE(fs::exists(target));
            CHECK(failures.messages.empty());
            CHECK(warnings.reports.empty());
        }
        SECTION("a cancel after the entry points finished, before their result is applied")
        {
            // The job of the first export of the interactor.
            const std::string job{
                fmt::format("{}0", Biz::ResultExport::GCODE_EXPORT_HOOK_JOB_PREFIX)
            };
            export_hook->hold = true;
            projects.do_result_export(plate, target);
            REQUIRE(wait_until([&] { return !export_hook->recorded().empty(); }));
            // The entry points succeed, the main thread does not run until the cancel.
            export_hook->hold = false;
            const auto start{std::chrono::steady_clock::now()};
            while (!export_hook->finished && std::chrono::steady_clock::now() - start < 60s) {
                std::this_thread::sleep_for(1ms);
            }
            REQUIRE(export_hook->finished);
            std::this_thread::sleep_for(100ms);
            CHECK(projects.is_gcode_export_pending(job));
            CHECK(projects.cancel_gcode_export(job));
            // Its progress is not shown any more, even before the job ends.
            CHECK_FALSE(projects.is_gcode_export_pending(job));
            settle();
            CHECK_FALSE(fs::exists(target));
            CHECK(failures.messages.empty());
            CHECK(warnings.reports.empty());
            // Nothing is left to cancel.
            CHECK_FALSE(projects.cancel_gcode_export(job));
        }
        SECTION("an export which has started cannot be cancelled")
        {
            projects.do_result_export(plate, target);
            REQUIRE(wait_until([&] { return fs::exists(target); }));
            CHECK_FALSE(projects.is_gcode_export_pending(
                fmt::format("{}0", Biz::ResultExport::GCODE_EXPORT_HOOK_JOB_PREFIX)
            ));
            CHECK_FALSE(projects.cancel_gcode_export(
                fmt::format("{}0", Biz::ResultExport::GCODE_EXPORT_HOOK_JOB_PREFIX)
            ));
        }
        projects.result_export_interactor()
            .remove_listener<Biz::ResultExport::IResultExportFailedListener>(&failures);
        projects.result_export_interactor()
            .remove_listener<Biz::ResultExport::IResultExportWarningsListener>(&warnings);
        projects.set_dialog_provider(nullptr);
    }
    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}
