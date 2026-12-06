#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/Slicing/IPostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

using namespace Slic3r;
using Biz::Slicing::StatusCode;
using Domain::SlicingId;
using Test::get_cubes_model;
using Test::StatusEvents;
using Test::wait_for_status;

namespace {

// One plan entry per enabled config entry.
class FakeResolver : public Biz::Slicing::IPostProcessPlanResolver
{
public:
    Domain::PostProcessPlan resolve(const Domain::ConfigPackFDM& config) const override
    {
        ++calls;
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
        return plan;
    }

    mutable std::atomic<int> calls{0};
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

    SlicingId slice(Test::ModelOnBed& bed)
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
            [](const StatusEvents& events)
            { return !events.empty() && events.back().status_code == StatusCode::Finished; }
        ));
        return status_listener.status_events.back().slicing_id;
    }

    App::Platform::StdMainThreadDispatcher dispatcher;
    Test::MockThumbnailImageGenerator thumbnail_image_generator;
    std::shared_ptr<FakeHook> hook{std::make_shared<FakeHook>()};
    std::shared_ptr<FakeResolver> resolver;
    Test::StatusListener status_listener;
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
