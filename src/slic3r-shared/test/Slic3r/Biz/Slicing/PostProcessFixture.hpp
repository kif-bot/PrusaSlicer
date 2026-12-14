#pragma once

// The slicing of a plate with G-code post-processors, for the tests of the pipeline: a fake
// resolver and hook, and a fixture which slices a model with a given hook and resolver.

#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/Slicing/IPostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Slic3r::Test {

using Biz::Slicing::StatusCode;
using Domain::SlicingId;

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
        slicing->slice_all();
        REQUIRE(wait_for_status(
            dispatcher,
            status_listener,
            timeout,
            [until](const StatusEvents& events)
            { return !events.empty() && events.back().status_code == until; }
        ));
        return status_listener.status_events.back().slicing_id;
    }

    // How long slice() and slice_all() wait for the slicing.
    std::chrono::seconds timeout{60};
    App::Platform::StdMainThreadDispatcher dispatcher;
    Test::MockThumbnailImageGenerator thumbnail_image_generator;
    std::shared_ptr<FakeHook> hook{std::make_shared<FakeHook>()};
    std::shared_ptr<FakeResolver> resolver;
    ErrorListener status_listener;
    Biz::FDMResultCache cache;
    std::unique_ptr<Biz::Slicing::SlicingInteractor> slicing;
};

inline Domain::ConfigPackFDM& fdm(Test::ModelOnBed& bed)
{
    return std::get<Domain::ConfigPackFDM>(bed.config);
}

} // namespace Slic3r::Test
