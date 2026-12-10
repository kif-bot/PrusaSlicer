#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Sections.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Domain/PostProcessPlan.hpp"
#include "libslic3r/CanceledException.hpp"
#include "libslic3r/GCode/PostProcessChain.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"
#include "libslic3r/IThumbnailImageGenerator.hpp"
#include "libslic3r/Print.hpp"
#include "test_data.hpp"

#include <LibBGCode/convert/convert.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/replace.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace Slic3r;
using Biz::libpgcode::LineView;
using Biz::Slicing::FDMResultPayload;
using Domain::PostProcessorEntryRef;
using Domain::PostProcessorIssueKind;
using Domain::PostProcessorList;
using Domain::PostProcessPlan;
using Domain::PostProcessPlanEntry;
using GCode::PostProcessInput;
using GCode::PostProcessOutput;
using Test::TestConfig;
using Test::TestMesh;

namespace {

PostProcessPlanEntry plan_entry(
    const std::string& plugin_id,
    const PostProcessorList list  = PostProcessorList::Print,
    const size_t index            = 0,
    Domain::Sizes thumbnail_sizes = {}
)
{
    PostProcessPlanEntry entry;
    entry.source          = PostProcessorEntryRef{list, index};
    entry.plugin_id       = plugin_id;
    entry.bundle_id       = plugin_id.substr(0, plugin_id.rfind('.'));
    entry.bundle_version  = "1.0.0";
    entry.content_hash    = "hash of " + plugin_id;
    entry.title           = "Title of " + plugin_id;
    entry.params          = {{"value", 1}};
    entry.thumbnail_sizes = std::move(thumbnail_sizes);
    return entry;
}

PostProcessPlan plan(std::vector<PostProcessPlanEntry> entries)
{
    PostProcessPlan result;
    result.entries = std::move(entries);
    return result;
}

using RunFunction = std::function<PostProcessOutput(
    const PostProcessPlan&,
    const PostProcessInput&,
    const std::function<bool()>&
)>;

// The input of a run of the fake hook, copied.
struct RecordedRun
{
    std::vector<std::string> plugin_ids;
    std::string body;
    bool body_has_contexts{false};
    size_t layer_times{0};
    float time{0.f};
    std::vector<std::pair<Domain::Size, bool>> thumbnails;
    std::string plate_name;
    std::time_t slicing_time{0};
};

// A post-processing hook running a function instead of plugins.
class FakeHook : public GCode::IPostProcessHook
{
public:
    explicit FakeHook(RunFunction run_function) : m_run(std::move(run_function)) {}

    PostProcessOutput
    run(const PostProcessPlan& plan,
        const PostProcessInput& input,
        const std::function<bool()>& is_canceled,
        const std::function<void(float, const std::string&)>& progress) const override
    {
        RecordedRun run;
        for (const PostProcessPlanEntry& entry : plan.entries)
            run.plugin_ids.push_back(entry.plugin_id);
        run.body              = input.body.str();
        run.body_has_contexts = input.body.has_contexts();
        run.layer_times       = input.layer_times.size();
        run.time =
            std::visit([](const auto& stats) { return stats.normal_mode_time.time; }, input.stats);
        for (const GCode::PostProcessThumbnail& thumbnail : input.thumbnails)
            run.thumbnails.emplace_back(
                Domain::Size{thumbnail.image.width(), thumbnail.image.height()},
                thumbnail.in_gcode
            );
        run.plate_name   = input.plate_name;
        run.slicing_time = input.slicing_time;
        runs.push_back(std::move(run));
        progress(0.5f, plan.entries.front().title);
        return m_run(plan, input, is_canceled);
    }

    mutable std::vector<RecordedRun> runs;

private:
    RunFunction m_run;
};

PostProcessOutput
identity_run(const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
{
    PostProcessOutput output;
    output.body = input.body;
    return output;
}

// The body with the text replaced, without line contexts.
LineView replaced_body(const LineView& body, const std::string_view from, const std::string_view to)
{
    std::string text{body.str()};
    if (const size_t pos = text.find(from); pos != std::string::npos)
        text.replace(pos, from.size(), to);
    return LineView{std::move(text)};
}

std::string layer_change_line()
{
    return ";"
        + std::string{Biz::libpgcode::reserved_tag(Biz::libpgcode::Tags::Layer_Change)}
    + "\n";
}

size_t count_lines(const std::string& text, const std::string& line)
{
    size_t count{0};
    for (size_t pos = text.find(line); pos != std::string::npos; pos = text.find(line, pos + 1))
        if (pos == 0 || text[pos - 1] == '\n')
            ++count;
    return count;
}

// The G-code without the lines containing the export time or the random id of the config, which
// differ between two exports.
std::string normalized(const LineView& gcode)
{
    std::string out;
    for (const std::string_view line : gcode)
        if (!boost::algorithm::starts_with(line, "; generated by ")
            && !boost::algorithm::starts_with(line, ";     \"time\": ")
            && !boost::algorithm::contains(line, "\"config_id\": "))
            out += line;
    return out;
}

// The first line which differs, for the test output.
std::string first_difference(const std::string& a, const std::string& b)
{
    std::istringstream lines_a{a};
    std::istringstream lines_b{b};
    std::string line_a;
    std::string line_b;
    for (size_t i = 1;; ++i) {
        const bool more_a{bool(std::getline(lines_a, line_a))};
        const bool more_b{bool(std::getline(lines_b, line_b))};
        if (!more_a && !more_b)
            return {};
        if (more_a != more_b || line_a != line_b)
            return "line " + std::to_string(i) + ": \"" + line_a + "\" vs \"" + line_b + "\"";
    }
}

bool has_line_starting(const LineView& gcode, const std::string_view prefix)
{
    for (const std::string_view line : gcode)
        if (boost::algorithm::starts_with(line, prefix))
            return true;
    return false;
}

float estimated_time(const Biz::libpgcode::ProcessorResult& result)
{
    return std::visit(
        [](const auto& stats) { return stats.normal_mode_time.time; },
        result.print_statistics
    );
}

TestConfig plate_config(const int extruder_count = 1)
{
    TestConfig config{extruder_count == 1 ? TestConfig{} : TestConfig{extruder_count}};
    config.printer.items.opt("remaining_times").set(true);
    config.print.items.opt("layer_height").set(0.3);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.3});
    config.printer.items.opt("start_gcode").set(";START_MARK\nG28\nG1 Z5 F5000");
    config.printer.items.opt("end_gcode").set(";END_MARK\nM84");
    return config;
}

// Returns images of the requested sizes and records the requests.
class ThumbnailGenerator : public Biz::Slicing::IThumbnailImageGenerator
{
public:
    std::future<Biz::Slicing::ThumbnailImageResults>
    enqueue_thumbnail_requests(const Biz::Slicing::ThumbnailImageRequests& requests) override
    {
        this->requests.push_back(requests);
        Biz::Slicing::ThumbnailImageResults results;
        for (const Biz::Slicing::ThumbnailImageRequest& request : requests) {
            Biz::Slicing::ThumbnailImageResult result{request.type, {}, {}, {}};
            for (const Domain::Size& size : rendered_sizes(request.params.sizes))
                result.images.emplace_back(Domain::PixelFormat::RGBA8, size.width, size.height);
            results.push_back(std::move(result));
        }
        std::promise<Biz::Slicing::ThumbnailImageResults> promise;
        promise.set_value(std::move(results));
        return promise.get_future();
    }

    void handle_enqueued_requests() override {}

    std::vector<Biz::Slicing::ThumbnailImageRequests> requests;
    // The sizes of the returned images for the requested sizes, e.g. reordered or with omissions.
    std::function<Domain::Sizes(const Domain::Sizes&)> rendered_sizes{
        [](const Domain::Sizes& sizes) { return sizes; }
    };
};

// Cubes on a bed, sliced by a print with a post-processing hook.
class Plate
{
public:
    explicit Plate(
        std::shared_ptr<const GCode::IPostProcessHook> hook,
        TestConfig config                   = plate_config(),
        const std::vector<TestMesh>& meshes = {TestMesh::cube_20x20x20}
    ) :
        config(std::move(config)),
        print(
            [this](FDMResultPayload&& payload) { results.push_back(std::move(payload)); },
            [](Biz::Slicing::OptWipeTowerGeometry) {},
            [](Biz::Slicing::GeneratedSupportPointsSnapshot&&) {},
            std::move(hook)
        )
    {
        Print model_print;
        std::vector<Domain::TriangleMesh> triangle_meshes;
        for (const TestMesh mesh : meshes)
            triangle_meshes.push_back(Test::mesh(mesh));
        Test::init_print(std::move(triangle_meshes), model_print, model, this->config);
        for (const Domain::ModelObject* object : model.objects)
            for (Domain::ModelInstance* instance : object->instances)
                bed_instance.model_instances.push_back(instance);
        // The objects of a plate are processed in parallel, they report from several threads.
        print.append_warning_callback = [this](Biz::Slicing::Warning warning)
        {
            const std::lock_guard lock{callback_mutex};
            warnings.push_back(std::move(warning));
        };
        print.progress_callback = [this](Biz::Slicing::Progress progress)
        {
            const std::lock_guard lock{callback_mutex};
            if (on_progress)
                on_progress(progress);
            this->progress.push_back(std::move(progress));
        };
    }

    Biz::Slicing::UpdateResult update(const PostProcessPlan& post_process_plan)
    {
        const auto preset_metadata = Test::create_dummy_selected_preset_metadata(config.hw_config);
        const auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, config);
        Biz::Slicing::UpdateResult result{print.update(
            model,
            config,
            bed_instance,
            preset_metadata,
            Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, config),
            post_process_plan
        )};
        REQUIRE_FALSE(
            std::holds_alternative<Biz::Slicing::ApplyStatus::InvalidData>(result.status)
        );
        return result;
    }

    FDMResultPayload export_gcode(const PostProcessPlan& post_process_plan)
    {
        this->update(post_process_plan);
        print.validate();
        print.process();
        return print.process_gcode();
    }

    // Slices like the background process: thumbnails, pre-preview, export and the final checks.
    void slice(const PostProcessPlan& post_process_plan)
    {
        this->update(post_process_plan);
        print.validate();
        print.slice(Domain::SlicingId{}, thumbnail_generator, std::nullopt);
    }

    // All steps done except the given one.
    bool only_undone(const std::optional<FDMPrintStep> undone) const
    {
        for (size_t i = 0; i < size_t(psCount); ++i) {
            const auto step = FDMPrintStep(i);
            if (print.is_step_done(step) == (undone && *undone == step))
                return false;
        }
        for (size_t i = 0; i < size_t(posCount); ++i)
            if (!print.objects().front()->is_step_done(FDMPrintObjectStep(i)))
                return false;
        return true;
    }

    std::vector<Biz::Slicing::Warning> warnings_of(const Biz::Slicing::WarningCode code) const
    {
        std::vector<Biz::Slicing::Warning> out;
        for (const Biz::Slicing::Warning& warning : warnings)
            if (warning.code == code)
                out.push_back(warning);
        return out;
    }

    std::vector<Biz::Slicing::Warning> post_processor_warnings() const
    {
        return warnings_of(Biz::Slicing::WarningCode::PostProcessor);
    }

    TestConfig config;
    Domain::Model model;
    Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    std::vector<FDMResultPayload> results;
    std::vector<Biz::Slicing::Warning> warnings;
    std::vector<Biz::Slicing::Progress> progress;
    std::function<void(const Biz::Slicing::Progress&)> on_progress;
    std::mutex callback_mutex;
    ThumbnailGenerator thumbnail_generator;
    Print print;
};

const Biz::Slicing::PostProcessorErrorPayload&
error_payload(const Biz::Slicing::Exception& exception)
{
    REQUIRE(exception.error().code == Biz::Slicing::ErrorCode::PostProcessor);
    const auto* payload =
        std::get_if<Biz::Slicing::PostProcessorErrorPayload>(&exception.error().payload);
    REQUIRE(payload != nullptr);
    return *payload;
}

// Runs the export, expecting a slicing exception.
Biz::Slicing::Exception export_error(Plate& plate, const PostProcessPlan& post_process_plan)
{
    try {
        plate.export_gcode(post_process_plan);
    } catch (const Biz::Slicing::Exception& exception) {
        CHECK_FALSE(plate.print.is_step_done(psGCodeExport));
        return exception;
    }
    FAIL("The export did not fail.");
    throw std::logic_error{"unreachable"};
}

} // namespace

TEST_CASE("Without post-processors the export runs no hook", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(identity_run);
    Plate plate{hook};
    const FDMResultPayload payload = plate.export_gcode({});
    CHECK(hook->runs.empty());
    CHECK_FALSE(payload.before);
    CHECK(payload.post_processors.empty());

    // The same G-code as a print without a hook.
    Plate without_hook{nullptr};
    const FDMResultPayload reference = without_hook.export_gcode({});
    REQUIRE(payload.result.const_gcode());
    const std::string text{normalized(*payload.result.const_gcode())};
    const std::string reference_text{normalized(*reference.result.const_gcode())};
    INFO(first_difference(text, reference_text));
    CHECK(text == reference_text);
}

TEST_CASE("An identity post-processor keeps the G-code byte-identical", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(identity_run);
    Plate plate{hook};
    const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.identity")}));
    REQUIRE(hook->runs.size() == 1);
    REQUIRE(payload.before);
    CHECK(payload.result.const_gcode()->str() == payload.before->const_gcode()->str());
    CHECK(payload.result.const_gcode()->has_contexts());
    CHECK(payload.result.const_moves()->size() == payload.before->const_moves()->size());
    CHECK(estimated_time(payload.result) == estimated_time(*payload.before));

    // The "before" G-code is the G-code exported without post-processors.
    Plate without_hook{nullptr};
    const FDMResultPayload reference = without_hook.export_gcode({});
    const std::string text{normalized(*payload.before->const_gcode())};
    const std::string reference_text{normalized(*reference.result.const_gcode())};
    INFO(first_difference(text, reference_text));
    CHECK(text == reference_text);
}

TEST_CASE("The post-processors get the body, the sections around it are kept", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(
        [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
        {
            PostProcessOutput output;
            output.body           = input.body;
            output.header_prepend = {"; PREPEND 1", "; PREPEND 2\r\n; PREPEND 3"};
            output.header_append  = {"; APPEND 1"};
            return output;
        }
    );
    Plate plate{hook};
    const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.header")}));
    REQUIRE(hook->runs.size() == 1);
    const RecordedRun& run = hook->runs.front();

    // The body: start G-code to end G-code, with contexts and no M73, header or config lines.
    CHECK(run.body_has_contexts);
    CHECK(boost::algorithm::contains(run.body, ";START_MARK\n"));
    CHECK(boost::algorithm::contains(run.body, ";END_MARK\n"));
    CHECK_FALSE(boost::algorithm::contains(run.body, "M73"));
    CHECK_FALSE(boost::algorithm::contains(run.body, "; generated by "));
    CHECK_FALSE(boost::algorithm::contains(run.body, "_config = begin"));
    CHECK(run.layer_times > 10);
    CHECK(run.time > 0.f);

    REQUIRE(payload.before);
    const LineView& before = *payload.before->const_gcode();
    const LineView& after  = *payload.result.const_gcode();
    REQUIRE(after.size() == before.size() + 4);
    CHECK(after[0] == "; PREPEND 1\n");
    CHECK(after[1] == "; PREPEND 2\n");
    CHECK(after[2] == "; PREPEND 3\n");
    const size_t body_begin = Biz::libpgcode::find_sections(after).body_begin;
    REQUIRE(body_begin > 4);
    CHECK(after[body_begin - 1] == "; APPEND 1\n");
    CHECK(after[body_begin] == before[Biz::libpgcode::find_sections(before).body_begin]);

    // Without the header lines the G-code is the G-code before post-processing.
    std::string without_header;
    for (size_t i = 3; i < after.size(); ++i)
        if (i != body_begin - 1)
            without_header += after[i];
    CHECK(without_header == before.str());
}

TEST_CASE("The post-processed G-code is analysed again", "[PostProcessHook]")
{
    // A slow travel after the end G-code.
    auto hook = std::make_shared<FakeHook>(
        [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
        {
            PostProcessOutput output;
            output.body = replaced_body(input.body, ";END_MARK\n", ";END_MARK\nG1 X5 Y5 F120\n");
            output.run_info.push_back({.plugin_id = "org.test.slow", .title = "Slow"});
            return output;
        }
    );
    Plate plate{hook};
    const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.slow")}));
    REQUIRE(payload.before);

    // Before: the G-code of the slicer, after: the G-code of the post-processors.
    CHECK_FALSE(boost::algorithm::contains(payload.before->const_gcode()->str(), "G1 X5 Y5 F120"));
    CHECK(boost::algorithm::contains(payload.result.const_gcode()->str(), "G1 X5 Y5 F120"));
    CHECK(payload.result.const_moves()->size() > payload.before->const_moves()->size());
    CHECK(estimated_time(payload.result) > estimated_time(*payload.before) + 10.f);
    CHECK(estimated_time(*payload.before) == hook->runs.front().time);

    // The remaining times are computed from the post-processed G-code.
    CHECK(has_line_starting(*payload.result.const_gcode(), "M73"));
    std::string first_m73_before;
    std::string first_m73_after;
    for (const std::string_view line : *payload.before->const_gcode())
        if (boost::algorithm::starts_with(line, "M73") && first_m73_before.empty())
            first_m73_before = line;
    for (const std::string_view line : *payload.result.const_gcode())
        if (boost::algorithm::starts_with(line, "M73") && first_m73_after.empty())
            first_m73_after = line;
    CHECK(first_m73_before != first_m73_after);

    REQUIRE(payload.post_processors.size() == 1);
    CHECK(payload.post_processors.front().plugin_id == "org.test.slow");
    // The body without contexts: the final G-code has contexts around it.
    CHECK(payload.result.const_gcode()->has_contexts());
}

TEST_CASE("The post-processors run in the order of the plan", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(identity_run);
    Plate plate{hook};
    const PostProcessPlan chain{plan({
        plan_entry("org.test.b", PostProcessorList::Print, 0),
        plan_entry("org.test.a", PostProcessorList::Print, 1),
        plan_entry("org.test.c", PostProcessorList::Printer, 0),
    })};
    plate.export_gcode(chain);
    REQUIRE(hook->runs.size() == 1);
    CHECK(
        hook->runs.front().plugin_ids
        == std::vector<std::string>{"org.test.b", "org.test.a", "org.test.c"}
    );
    CHECK(plate.print.post_process_plan() == chain);
}

TEST_CASE("A plan which cannot run fails the export", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(identity_run);

    SECTION("an error of the plan")
    {
        Plate plate{hook};
        PostProcessPlan failing{plan({plan_entry("org.test.a")})};
        failing.errors.push_back(
            {PostProcessorEntryRef{PostProcessorList::Printer, 2},
             "org.test.missing",
             "Not installed.",
             PostProcessorIssueKind::NotInstalled,
             R"({"plugin":"org.test.missing","version":"1.0.0"})"}
        );
        const Biz::Slicing::Exception exception = export_error(plate, failing);
        const auto& payload                     = error_payload(exception);
        CHECK(payload.plugin_id == "org.test.missing");
        CHECK(payload.message == "Not installed.");
        CHECK(payload.entry == PostProcessorEntryRef{PostProcessorList::Printer, 2});
        // The notification of the error offers to install the post-processor.
        CHECK(payload.kind == PostProcessorIssueKind::NotInstalled);
        // *Disable this entry* changes the entry only while the list still has it.
        CHECK(payload.entry_value == R"({"plugin":"org.test.missing","version":"1.0.0"})");
        CHECK(exception.error().item_keys == std::vector<std::string>{"printer_post_processors"});
        CHECK(hook->runs.empty());
    }
    SECTION("no hook")
    {
        Plate plate{nullptr};
        const Biz::Slicing::Exception exception =
            export_error(plate, plan({plan_entry("org.test.a")}));
        CHECK_FALSE(error_payload(exception).message.empty());
    }
    SECTION("the warnings of a plan are reported")
    {
        Plate plate{hook};
        PostProcessPlan warned{plan({plan_entry("org.test.a")})};
        warned.warnings.push_back({std::nullopt, "org.test.a", "Old version."});
        plate.export_gcode(warned);
        const std::vector<Biz::Slicing::Warning> warnings = plate.post_processor_warnings();
        REQUIRE(warnings.size() == 1);
        const auto* payload =
            std::get_if<Biz::Slicing::PostProcessorWarningPayload>(&warnings.front().payload);
        REQUIRE(payload != nullptr);
        CHECK(payload->plugin_id == "org.test.a");
        CHECK(payload->message == "Old version.");
    }
}

TEST_CASE("A failing post-processor fails the export", "[PostProcessHook]")
{
    const PostProcessPlan chain{
        plan({plan_entry("org.test.a"), plan_entry("org.test.b", PostProcessorList::Printer, 3)})
    };

    SECTION("a slicing exception is kept")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput&, const std::function<bool()>&)
                -> PostProcessOutput
            {
                throw Biz::Slicing::Exception{Biz::Slicing::Error{
                    .code    = Biz::Slicing::ErrorCode::PostProcessor,
                    .payload = Biz::Slicing::PostProcessorErrorPayload{
                        .plugin_id = "org.test.a",
                        .message   = "Lua error.",
                        .location  = "main.lua:3",
                    },
                }};
            }
        )};
        const auto& payload = error_payload(export_error(plate, chain));
        CHECK(payload.plugin_id == "org.test.a");
        CHECK(payload.message == "Lua error.");
        CHECK(payload.location == "main.lua:3");
    }
    SECTION("another exception becomes an error")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput&, const std::function<bool()>&)
                -> PostProcessOutput { throw std::runtime_error{"Out of memory."}; }
        )};
        CHECK(error_payload(export_error(plate, chain)).message == "Out of memory.");
    }
    SECTION("an empty G-code")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput&, const std::function<bool()>&)
            { return PostProcessOutput(); }
        )};
        const Biz::Slicing::Exception exception = export_error(plate, chain);
        CHECK(error_payload(exception).plugin_id == "org.test.b");
        CHECK(
            error_payload(exception).entry == PostProcessorEntryRef{PostProcessorList::Printer, 3}
        );
        CHECK(exception.error().item_keys == std::vector<std::string>{"printer_post_processors"});
    }
    SECTION("a G-code without extrusions")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput&, const std::function<bool()>&)
            {
                PostProcessOutput output;
                output.body = LineView{std::string{"G28\nG1 X10 Y10 F3000\n"}};
                return output;
            }
        )};
        CHECK(error_payload(export_error(plate, chain)).plugin_id == "org.test.b");
    }
}

TEST_CASE("Canceling stops the post-processing", "[PostProcessHook]")
{
    SECTION("a cancel while the hook runs")
    {
        Biz::JThread::StopSource stop = std::make_unique<std::atomic<bool>>(false);
        bool canceled_seen{false};
        auto hook = std::make_shared<FakeHook>(
            [&](const PostProcessPlan& plan,
                const PostProcessInput& input,
                const std::function<bool()>& is_canceled)
            {
                stop->store(true);
                canceled_seen = is_canceled();
                return identity_run(plan, input, is_canceled);
            }
        );
        Plate plate{hook};
        plate.update(plan({plan_entry("org.test.a")}));
        plate.print.validate();
        plate.print.process();
        plate.print.stop_token = Biz::JThread::StopToken{stop};
        CHECK_THROWS_AS(plate.print.process_gcode(), Biz::Slicing::CanceledException);
        CHECK(canceled_seen);
        CHECK_FALSE(plate.print.is_step_done(psGCodeExport));
    }
    SECTION("a cancel thrown by the hook")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput&, const std::function<bool()>&)
                -> PostProcessOutput { throw Biz::Slicing::CanceledException{}; }
        )};
        CHECK_THROWS_AS(
            plate.export_gcode(plan({plan_entry("org.test.a")})),
            Biz::Slicing::CanceledException
        );
        CHECK_FALSE(plate.print.is_step_done(psGCodeExport));
    }
}

TEST_CASE("A post-processor changing the layers is reported", "[PostProcessHook]")
{
    const std::string layer_change{layer_change_line()};
    auto hook = std::make_shared<FakeHook>(
        [&](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
        {
            const size_t layers = count_lines(input.body.str(), layer_change);
            PostProcessOutput output;
            output.body = replaced_body(input.body, layer_change, "");
            output.run_info.push_back({.plugin_id = "org.test.a", .layer_changes = layers});
            output.run_info.push_back({.plugin_id = "org.test.b", .layer_changes = layers - 1});
            return output;
        }
    );
    Plate plate{hook};
    plate.export_gcode(
        plan({plan_entry("org.test.a"), plan_entry("org.test.b", PostProcessorList::Printer, 0)})
    );
    const std::vector<Biz::Slicing::Warning> warnings = plate.post_processor_warnings();
    REQUIRE(warnings.size() == 1);
    const auto* payload =
        std::get_if<Biz::Slicing::PostProcessorWarningPayload>(&warnings.front().payload);
    REQUIRE(payload != nullptr);
    CHECK(payload->plugin_id == "org.test.b");
    CHECK(payload->entry == PostProcessorEntryRef{PostProcessorList::Printer, 0});
    CHECK(warnings.front().item_keys == std::vector<std::string>{"printer_post_processors"});
}

TEST_CASE("A plan change invalidates only the G-code export", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(identity_run);
    Plate plate{hook};
    PostProcessPlan first{plan({plan_entry("org.test.a")})};
    first.entries.front().bundle_files = std::make_shared<const Domain::PostProcessBundleFiles>(
        Domain::PostProcessBundleFiles{{"main.lua", "return 1"}}
    );
    plate.export_gcode(first);
    REQUIRE(plate.only_undone(std::nullopt));

    SECTION("the same plan")
    {
        CHECK(
            std::holds_alternative<Biz::Slicing::ApplyStatus::Unchanged>(plate.update(first).status)
        );
        CHECK(plate.only_undone(std::nullopt));
    }
    SECTION("the same plan with other bundle files")
    {
        PostProcessPlan same{first};
        same.entries.front().bundle_files = std::make_shared<const Domain::PostProcessBundleFiles>(
            Domain::PostProcessBundleFiles{{"main.lua", "return 1"}}
        );
        CHECK(
            std::holds_alternative<Biz::Slicing::ApplyStatus::Unchanged>(plate.update(same).status)
        );
        CHECK(plate.only_undone(std::nullopt));
    }
    SECTION("other parameters")
    {
        PostProcessPlan other{first};
        other.entries.front().params["value"] = 2;
        CHECK(
            std::holds_alternative<Biz::Slicing::ApplyStatus::Changed>(plate.update(other).status)
        );
        CHECK(plate.only_undone(psGCodeExport));
        CHECK(plate.print.post_process_plan() == other);
    }
    SECTION("another bundle content")
    {
        PostProcessPlan other{first};
        other.entries.front().content_hash = "another hash";
        CHECK(
            std::holds_alternative<Biz::Slicing::ApplyStatus::Changed>(plate.update(other).status)
        );
        CHECK(plate.only_undone(psGCodeExport));
    }
    SECTION("no post-processors")
    {
        CHECK(std::holds_alternative<Biz::Slicing::ApplyStatus::Changed>(plate.update({}).status));
        CHECK(plate.only_undone(psGCodeExport));
    }
    SECTION("a config change of the post-processors")
    {
        // The entries in the config invalidate the export too, the plan comes from them.
        Domain::PostProcessorEntry entry;
        entry.plugin  = "org.test.a";
        entry.version = "1.0.0";
        plate.config.print.items.opt("print_post_processors")
            .set(std::vector<std::string>{entry.serialize()});
        CHECK(
            std::holds_alternative<Biz::Slicing::ApplyStatus::Changed>(plate.update(first).status)
        );
        CHECK(plate.only_undone(psGCodeExport));
    }
}

TEST_CASE(
    "The thumbnails are rendered once for the config and the post-processors",
    "[PostProcessHook]"
)
{
    auto hook         = std::make_shared<FakeHook>(identity_run);
    TestConfig config = plate_config();
    config.printer.items.opt("thumbnails").set(std::string{"16x16/PNG, 32x24/QOI"});
    Plate plate{hook, config};
    plate.update(plan({
        plan_entry("org.test.a", PostProcessorList::Print, 0, {{32, 24}, {64, 48}}),
        plan_entry("org.test.b", PostProcessorList::Print, 1, {{64, 48}, {8, 8}}),
    }));
    plate.print.validate();
    ThumbnailGenerator generator;
    plate.print.slice(Domain::SlicingId{}, generator, std::nullopt);

    REQUIRE(generator.requests.size() == 1);
    REQUIRE(generator.requests.front().size() == 1);
    CHECK(
        generator.requests.front().front().params.sizes
        == Domain::Sizes{{16, 16}, {32, 24}, {64, 48}, {8, 8}}
    );

    REQUIRE(hook->runs.size() == 1);
    const std::vector<std::pair<Domain::Size, bool>>
        expected{{{16, 16}, true}, {{32, 24}, true}, {{64, 48}, false}, {{8, 8}, false}};
    CHECK(hook->runs.front().thumbnails == expected);
    CHECK(hook->runs.front().slicing_time > 0);

    // Only the configured thumbnails are written to the G-code.
    REQUIRE_FALSE(plate.results.empty());
    const std::string gcode{plate.results.back().result.const_gcode()->str()};
    CHECK(boost::algorithm::contains(gcode, "; thumbnail begin 16x16 "));
    CHECK(boost::algorithm::contains(gcode, "; thumbnail_QOI begin 32x24 "));
    CHECK_FALSE(boost::algorithm::contains(gcode, "begin 64x48 "));
    CHECK_FALSE(boost::algorithm::contains(gcode, "begin 8x8 "));
}

TEST_CASE(
    "Without post-processors only the configured thumbnails are rendered",
    "[PostProcessHook]"
)
{
    TestConfig config = plate_config();
    config.printer.items.opt("thumbnails").set(std::string{"16x16/PNG"});
    Plate plate{nullptr, config};
    plate.update({});
    plate.print.validate();
    ThumbnailGenerator generator;
    plate.print.slice(Domain::SlicingId{}, generator, std::nullopt);
    REQUIRE(generator.requests.size() == 1);
    CHECK(generator.requests.front().front().params.sizes == Domain::Sizes{{16, 16}});
    REQUIRE_FALSE(plate.results.empty());
    CHECK_FALSE(plate.results.back().before);
}

TEST_CASE("The bed checks use the post-processed G-code", "[PostProcessHook]")
{
    // An extrusion outside of the bed.
    auto hook = std::make_shared<FakeHook>(
        [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
        {
            PostProcessOutput output;
            output.body = replaced_body(
                input.body,
                ";END_MARK\n",
                ";TYPE:External perimeter\n;WIDTH:0.45\n;HEIGHT:0.3\nG1 X-50 Y-50 F3000\nG92 E0\n"
                "G1 X-40 Y-50 E1 F1200\n;END_MARK\n"
            );
            return output;
        }
    );
    Plate plate{hook};
    plate.update(plan({plan_entry("org.test.a")}));
    plate.print.validate();
    ThumbnailGenerator generator;
    plate.print.slice(Domain::SlicingId{}, generator, std::nullopt);
    REQUIRE_FALSE(plate.results.empty());
    const FDMResultPayload& payload = plate.results.back();
    REQUIRE(payload.before);
    CHECK_FALSE(payload.result.contained_in_bed);
    CHECK(
        std::ranges::any_of(
            plate.warnings,
            [](const Biz::Slicing::Warning& warning)
            { return warning.code == Biz::Slicing::WarningCode::ToolpathOutsideBuildVolume; }
        )
    );
}

namespace {

// The values of the M73 P commands of the G-code.
std::vector<int> progress_values(const std::string& gcode)
{
    std::vector<int> values;
    std::istringstream lines{gcode};
    for (std::string line; std::getline(lines, line);)
        if (boost::algorithm::starts_with(line, "M73 P"))
            values.push_back(std::stoi(line.substr(5)));
    return values;
}

// The body without its last layer: the lines from the last layer change to the end G-code.
PostProcessOutput drop_last_layer(const PostProcessInput& input)
{
    std::string text{input.body.str()};
    const size_t last_layer{text.rfind(layer_change_line())};
    const size_t end{text.find(";END_MARK\n")};
    REQUIRE(last_layer != std::string::npos);
    REQUIRE(end != std::string::npos);
    REQUIRE(last_layer < end);
    text.erase(last_layer, end - last_layer);
    PostProcessOutput output;
    output.body = LineView{std::move(text)};
    return output;
}

const Domain::FullPrintStatistics& full_statistics(const Biz::libpgcode::ProcessorResult& result)
{
    const auto* statistics = std::get_if<Domain::FullPrintStatistics>(&result.print_statistics);
    REQUIRE(statistics != nullptr);
    return *statistics;
}

float sum(const std::vector<float>& values)
{
    float result{0.f};
    for (const float value : values)
        result += value;
    return result;
}

// The values of the lines starting with the prefix.
std::vector<std::string> values_of(const std::string& text, const std::string& prefix)
{
    std::vector<std::string> values;
    std::istringstream lines{text};
    for (std::string line; std::getline(lines, line);)
        if (boost::algorithm::starts_with(line, prefix))
            values.push_back(line.substr(prefix.size()));
    return values;
}

using File = std::unique_ptr<FILE, decltype(&std::fclose)>;

File temporary_file()
{
    File file{std::tmpfile(), &std::fclose};
    REQUIRE(file);
    return file;
}

// The G-code converted to a binary G-code like the export does and back to text.
// The result of converting the G-code to a binary G-code.
bgcode::core::EResult ascii_to_binary(const std::string& gcode, File& binary);

std::string binary_round_trip(const std::string& gcode)
{
    File binary{temporary_file()};
    const bgcode::core::EResult encoded{ascii_to_binary(gcode, binary)};
    INFO(bgcode::core::translate_result(encoded));
    REQUIRE(encoded == bgcode::core::EResult::Success);
    REQUIRE(std::fflush(binary.get()) == 0);
    std::rewind(binary.get());

    File decoded{temporary_file()};
    const bgcode::core::EResult result{
        bgcode::convert::from_binary_to_ascii(*binary, *decoded, true)
    };
    INFO(bgcode::core::translate_result(result));
    REQUIRE(result == bgcode::core::EResult::Success);
    REQUIRE(std::fflush(decoded.get()) == 0);
    std::rewind(decoded.get());
    std::string text;
    char buffer[65536];
    for (size_t read; (read = std::fread(buffer, 1, sizeof(buffer), decoded.get())) > 0;)
        text.append(buffer, read);
    return text;
}

bgcode::core::EResult ascii_to_binary(const std::string& gcode, File& binary)
{
    File ascii{temporary_file()};
    REQUIRE(std::fwrite(gcode.data(), 1, gcode.size(), ascii.get()) == gcode.size());
    REQUIRE(std::fflush(ascii.get()) == 0);
    std::rewind(ascii.get());

    const bgcode::binarize::BinarizerConfig config{
        {
            bgcode::core::ECompressionType::None,
            bgcode::core::ECompressionType::None,
            bgcode::core::ECompressionType::Deflate,
            bgcode::core::ECompressionType::Deflate,
            bgcode::core::ECompressionType::Heatshrink_12_4,
        },
        bgcode::core::EGCodeEncodingType::MeatPackComments,
        bgcode::core::EMetadataEncodingType::INI,
        bgcode::core::EChecksumType::CRC32
    };
    return bgcode::convert::from_ascii_to_binary(*ascii, *binary, config);
}

// The value of a G1 parameter of the line, if it has it.
std::optional<double> parameter(const std::string_view line, const char name)
{
    const std::string_view command{line.substr(0, line.find(';'))};
    for (size_t pos = command.find(' '); pos != std::string_view::npos;
         pos        = command.find(' ', pos + 1))
        if (pos + 1 < command.size() && command[pos + 1] == name)
            return std::stod(
                std::string{command.substr(pos + 2, command.find(' ', pos + 1) - pos - 2)}
            );
    return std::nullopt;
}

bool is_planar_extrusion(const std::string_view line)
{
    return boost::algorithm::starts_with(line, "G1 ")
        && parameter(line, 'X')
        && parameter(line, 'Y')
        && parameter(line, 'E');
}

// The body with the extrusions of one object on the layer at print_z `z` moved onto another
// object (the centre of all its extrusions). The edits keep the line contexts.
LineView moved_extrusions(const LineView& body, const float z, const int32_t from, const int32_t to)
{
    REQUIRE(body.has_contexts());
    const auto is_moved = [&body, z, from](const size_t i)
    {
        const Biz::libpgcode::LineContext& context{body.context(i)};
        return context.layer >= 0
            && context.object == from
            && std::abs(context.z - z) < 1e-3f
            && is_planar_extrusion(body[i]);
    };
    Vec2d sums[2]{Vec2d::Zero(), Vec2d::Zero()};
    size_t counts[2]{0, 0};
    for (size_t i = 0; i < body.size(); ++i) {
        const Biz::libpgcode::LineContext& context{body.context(i)};
        const int side{is_moved(i) ? 0 : context.object == to ? 1 : -1};
        if (side < 0 || context.layer < 0 || !is_planar_extrusion(body[i]))
            continue;
        sums[side] += Vec2d{*parameter(body[i], 'X'), *parameter(body[i], 'Y')};
        ++counts[side];
    }
    REQUIRE(counts[0] > 0);
    REQUIRE(counts[1] > 0);
    const Vec2d shift{sums[1] / double(counts[1]) - sums[0] / double(counts[0])};

    std::vector<Biz::libpgcode::EditingItem> edits;
    for (size_t i = 0; i < body.size(); ++i) {
        if (!is_moved(i))
            continue;
        const std::string line{body[i]};
        std::ostringstream moved;
        moved
            << "G1 X"
            << *parameter(line, 'X') + shift.x()
            << " Y"
            << *parameter(line, 'Y') + shift.y()
            << " E"
            << *parameter(line, 'E')
            << "\n";
        edits.push_back({Biz::libpgcode::EditingType::Replacement, i, {moved.str()}});
    }
    LineView moved_body{body};
    moved_body.apply_edits(edits);
    return moved_body;
}

bool has_warning(const Plate& plate, const Biz::Slicing::WarningCode code)
{
    return !plate.warnings_of(code).empty();
}

std::string warning_message(const Biz::Slicing::Warning& warning)
{
    const auto* payload = std::get_if<Biz::Slicing::PostProcessorWarningPayload>(&warning.payload);
    REQUIRE(payload != nullptr);
    return payload->message;
}

} // namespace

TEST_CASE(
    "The progress commands of the flavor follow the post-processed layers",
    "[PostProcessHook]"
)
{
    const Domain::GCodeFlavor flavor{
        GENERATE(Domain::GCodeFlavor::gcfSailfish, Domain::GCodeFlavor::gcfMakerWare)
    };
    TestConfig config = plate_config();
    config.printer.items.opt("gcode_flavor").set(flavor);
    // Only the progress commands of the flavor, without the remaining times.
    config.printer.items.opt("remaining_times").set(false);

    Plate without_hook{nullptr, config};
    const std::string reference{normalized(*without_hook.export_gcode({}).result.const_gcode())};
    const std::vector<int> reference_progress{progress_values(reference)};
    REQUIRE(reference_progress.size() > 10);
    REQUIRE(reference_progress.back() == 100);

    SECTION("an identity post-processor")
    {
        auto hook = std::make_shared<FakeHook>(identity_run);
        Plate plate{hook, config};
        const FDMResultPayload payload =
            plate.export_gcode(plan({plan_entry("org.test.identity")}));
        REQUIRE(hook->runs.size() == 1);
        // The post-processors get no progress commands of the slicer.
        CHECK_FALSE(boost::algorithm::contains(hook->runs.front().body, "M73"));

        const std::string text{normalized(*payload.result.const_gcode())};
        INFO(first_difference(text, reference));
        CHECK(text == reference);
        REQUIRE(payload.before);
        const std::string before{normalized(*payload.before->const_gcode())};
        INFO(first_difference(before, reference));
        CHECK(before == reference);
    }
    SECTION("a post-processor dropping the last layer")
    {
        auto hook = std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            { return drop_last_layer(input); }
        );
        Plate plate{hook, config};
        const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.drop")}));
        const std::string text{payload.result.const_gcode()->str()};
        CHECK_FALSE(
            boost::algorithm::contains(text, std::string{GCode::LAYER_PROGRESS_PLACEHOLDER})
        );
        CHECK_FALSE(boost::algorithm::contains(text, std::string{GCode::END_PROGRESS_PLACEHOLDER}));

        // One command per remaining layer and the final 100 %, increasing.
        const std::vector<int> values{progress_values(text)};
        CHECK(values.size() == reference_progress.size() - 1);
        CHECK(values.size() == payload.result.layer_changes + 1);
        CHECK(std::is_sorted(values.begin(), values.end()));
        REQUIRE_FALSE(values.empty());
        CHECK(values.back() == 100);
        CHECK(values[values.size() - 2] < 100);
    }
    SECTION("a post-processor removing the layer placeholders")
    {
        auto hook = std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                std::string text{input.body.str()};
                boost::algorithm::replace_all(
                    text,
                    ";" + std::string{GCode::LAYER_PROGRESS_PLACEHOLDER} + "\n",
                    ""
                );
                PostProcessOutput output;
                output.body = LineView{std::move(text)};
                return output;
            }
        );
        Plate plate{hook, config};
        const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.strip")}));
        // Only the end placeholder is left, it still gives 100 %.
        CHECK(progress_values(payload.result.const_gcode()->str()) == std::vector<int>{100});
    }
}

TEST_CASE("The statistics of the generator follow the post-processed G-code", "[PostProcessHook]")
{
    TestConfig config = plate_config(2);
    for (int i = 0; i < 2; ++i) {
        config.filament[i].items.opt("filament_density").set(1.25);
        config.filament[i].items.opt("filament_cost").set(20.);
    }
    // Wipe tower extrusions of the first tool and the second one, and back to the first tool.
    // They are long enough to exceed the retracted filament.
    auto hook = std::make_shared<FakeHook>(
        [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
        {
            PostProcessOutput output;
            output.body = replaced_body(
                input.body,
                ";END_MARK\n",
                ";TYPE:Wipe tower\n;WIDTH:0.5\n;HEIGHT:0.3\nG92 E0\nG1 X10 Y10 F3000\n"
                "G1 X30 Y10 E20 F1200\nT1\nG92 E0\nG1 X30 Y12 E10 F1200\nT0\n;END_MARK\n"
            );
            return output;
        }
    );
    Plate plate{hook, config};
    const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.tools")}));
    REQUIRE(payload.before);
    const Domain::FullPrintStatistics& before = full_statistics(*payload.before);
    const Domain::FullPrintStatistics& after  = full_statistics(payload.result);

    CHECK(after.total_toolchanges == before.total_toolchanges + 2);
    CHECK(
        std::find(after.printing_extruders.begin(), after.printing_extruders.end(), 1u)
        != after.printing_extruders.end()
    );
    CHECK(after.printing_filament_types.size() == after.printing_extruders.size());

    INFO(
        "wipe tower: "
        << after.total_used_filament_for_wipe_tower_mm
        << " mm, "
        << after.total_used_filament_for_wipe_tower_g
        << " g, "
        << after.total_wipe_tower_cost
        << " cost"
    );
    CHECK(before.total_used_filament_for_wipe_tower_mm == 0.f);
    CHECK(after.total_used_filament_for_wipe_tower_mm > 0.f);
    CHECK(after.total_used_filament_for_wipe_tower_cm3 > 0.f);
    CHECK(
        after.total_used_filament_for_wipe_tower_g
        == Catch::Approx(sum(after.used_filament_for_wipe_tower_per_extruder_g)).epsilon(1e-4)
    );
    CHECK(
        after.total_used_filament_for_wipe_tower_mm
        == Catch::Approx(sum(after.used_filament_for_wipe_tower_per_extruder_mm)).epsilon(1e-4)
    );

    // The footer of the G-code shows the final statistics.
    const std::string text{payload.result.const_gcode()->str()};
    CHECK(
        values_of(text, "; total toolchanges = ")
        == std::vector<std::string>{std::to_string(after.total_toolchanges)}
    );
}

TEST_CASE(
    "The wipe tower totals are 0 when a post-processor removes the wipe tower extrusions",
    "[PostProcessHook]"
)
{
    TestConfig config = plate_config(2);
    config.print.items.opt("wipe_tower").set(true);
    // The wipe tower requires relative extrusions with a reset at each layer.
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.printer.items.opt("layer_gcode").set(std::string{"G92 E0"});
    config.print.items.opt("support_material_extruder").set(0);
    config.print.items.opt("support_material_interface_extruder").set(0);
    for (int i = 0; i < 2; ++i) {
        config.filament[i].items.opt("filament_density").set(1.25);
        config.filament[i].items.opt("filament_cost").set(20.);
    }
    // The moves of the wipe tower do not extrude.
    auto hook = std::make_shared<FakeHook>(
        [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
        {
            std::ostringstream body;
            bool wipe_tower{false};
            for (const std::string_view line : input.body) {
                if (boost::algorithm::starts_with(line, ";TYPE:"))
                    wipe_tower = boost::algorithm::starts_with(line, ";TYPE:Wipe tower");
                if (wipe_tower && boost::algorithm::starts_with(line, "G1 ")) {
                    // Without the E parameter (relative extrusions).
                    body << std::regex_replace(std::string{line}, std::regex{" E[-0-9.]+"}, "");
                } else {
                    body << line;
                }
            }
            PostProcessOutput output;
            output.body = LineView{body.str()};
            return output;
        }
    );
    Plate plate{hook, config, {TestMesh::cube_20x20x20, TestMesh::cube_20x20x20}};
    for (size_t i = 0; i < plate.model.objects.size(); ++i)
        plate.model.objects[i]->volumes.front()->volume_settings.overrides.set(
            "extruder",
            int(i) + 1
        );
    const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.no-tower")}));
    REQUIRE(payload.before);
    const Domain::FullPrintStatistics& before = full_statistics(*payload.before);
    const Domain::FullPrintStatistics& after  = full_statistics(payload.result);
    REQUIRE(before.total_used_filament_for_wipe_tower_mm > 0.f);
    REQUIRE(sum(before.used_filament_for_wipe_tower_per_extruder_mm) > 0.f);
    CHECK(sum(after.used_filament_for_wipe_tower_per_extruder_mm) == 0.f);
    CHECK(after.total_used_filament_for_wipe_tower_mm == 0.f);
    CHECK(after.total_used_filament_for_wipe_tower_cm3 == 0.f);
    CHECK(after.total_used_filament_for_wipe_tower_g == 0.f);
    CHECK(after.total_wipe_tower_cost == 0.);
}

TEST_CASE("Metadata lines of the post-processors do not replace the slicer's", "[PostProcessHook]")
{
    SECTION("they become comments, a binary G-code keeps the statistics of the slicer")
    {
        auto hook = std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                PostProcessOutput output;
                output.header_prepend = {"; estimated printing time (normal mode) = 1m"};
                output.body           = replaced_body(
                    input.body,
                    ";END_MARK\n",
                    "; temperature = 999\n; thumbnail begin 16x16 4\n;END_MARK\n"
                );
                return output;
            }
        );
        Plate plate{hook};
        const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.meta")}));
        const std::string text{payload.result.const_gcode()->str()};
        CHECK(boost::algorithm::contains(text, ";; estimated printing time (normal mode) = 1m\n"));
        CHECK(boost::algorithm::contains(text, ";; temperature = 999\n"));
        CHECK(boost::algorithm::contains(text, ";; thumbnail begin 16x16 4\n"));

        const std::vector<Biz::Slicing::Warning> warnings = plate.post_processor_warnings();
        REQUIRE(warnings.size() == 1);
        CHECK(boost::algorithm::starts_with(warning_message(warnings.front()), "3 line(s)"));

        const std::vector<std::string> times{
            values_of(text, "; estimated printing time (normal mode) = ")
        };
        REQUIRE(times.size() == 1);
        const std::string decoded{binary_round_trip(text)};
        const std::vector<std::string> decoded_times{
            values_of(decoded, "; estimated printing time (normal mode) = ")
        };
        REQUIRE_FALSE(decoded_times.empty());
        for (const std::string& time : decoded_times)
            CHECK(time == times.front());
        for (const std::string& temperature : values_of(decoded, "; temperature = "))
            CHECK(temperature != "999");

        // The same lines left as they were would replace the values of the slicer.
        std::string unchecked{text};
        boost::algorithm::
            replace_all(unchecked, ";; estimated printing time", "; estimated printing time");
        boost::algorithm::replace_all(unchecked, ";; temperature = 999", "; temperature = 999");
        boost::algorithm::replace_all(unchecked, ";; thumbnail begin 16x16 4\n", "");
        const std::string unchecked_decoded{binary_round_trip(unchecked)};
        const std::vector<std::string> unchecked_times{
            values_of(unchecked_decoded, "; estimated printing time (normal mode) = ")
        };
        REQUIRE_FALSE(unchecked_times.empty());
        CHECK(unchecked_times.front() == "1m");
        const std::vector<std::string> unchecked_temperatures{
            values_of(unchecked_decoded, "; temperature = ")
        };
        REQUIRE_FALSE(unchecked_temperatures.empty());
        CHECK(unchecked_temperatures.front() == "999");
    }
    SECTION("the lines of the generated body are kept")
    {
        TestConfig config = plate_config();
        config.printer.items.opt("end_gcode").set(";END_MARK\n; temperature = 205\nM84");
        auto hook = std::make_shared<FakeHook>(identity_run);
        Plate plate{hook, config};
        const FDMResultPayload payload =
            plate.export_gcode(plan({plan_entry("org.test.identity")}));
        REQUIRE(payload.before);
        CHECK(payload.result.const_gcode()->str() == payload.before->const_gcode()->str());
        CHECK(plate.post_processor_warnings().empty());
    }
    SECTION("a lone carriage return ends a header line, like for the converter")
    {
        const std::string time_line{"; estimated printing time (normal mode) = 1m"};
        const std::string thumbnail_line{"; thumbnail begin 16x16 4"};
        auto hook = std::make_shared<FakeHook>(
            [&](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                PostProcessOutput output;
                output.header_prepend = {"; plugin report\r" + time_line};
                output.header_append =
                    {"; plugin footer\r" + time_line, "; plugin image\r" + thumbnail_line};
                output.body = input.body;
                return output;
            }
        );
        Plate plate{hook};
        const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.cr")}));
        const std::string text{payload.result.const_gcode()->str()};
        CHECK(text.find('\r') == std::string::npos);
        CHECK(boost::algorithm::contains(text, "; plugin report\n;" + time_line + "\n"));
        CHECK(boost::algorithm::contains(text, "; plugin footer\n;" + time_line + "\n"));
        CHECK(boost::algorithm::contains(text, "; plugin image\n;" + thumbnail_line + "\n"));

        const std::vector<std::string> times{
            values_of(text, "; estimated printing time (normal mode) = ")
        };
        REQUIRE(times.size() == 1);
        const std::string decoded{binary_round_trip(text)};
        const std::vector<std::string> decoded_times{
            values_of(decoded, "; estimated printing time (normal mode) = ")
        };
        REQUIRE_FALSE(decoded_times.empty());
        for (const std::string& time : decoded_times)
            CHECK(time == times.front());

        // The same lines left as they were would replace the time of the slicer, and the
        // thumbnail marker would make the conversion fail.
        std::string unchecked{text};
        boost::algorithm::replace_first(
            unchecked,
            "; plugin report\n;" + time_line + "\n",
            "; plugin report\r" + time_line + "\n"
        );
        const std::vector<std::string> unchecked_times{
            values_of(binary_round_trip(unchecked), "; estimated printing time (normal mode) = ")
        };
        REQUIRE_FALSE(unchecked_times.empty());
        CHECK(unchecked_times.front() == "1m");
        boost::algorithm::replace_first(
            unchecked,
            "; plugin image\n;" + thumbnail_line + "\n",
            "; plugin image\r" + thumbnail_line + "\n"
        );
        File binary{temporary_file()};
        CHECK(ascii_to_binary(unchecked, binary) != bgcode::core::EResult::Success);
    }
    SECTION("a lone carriage return in the generated body is kept")
    {
        TestConfig config = plate_config();
        config.printer.items.opt("end_gcode").set(";END_MARK\n; note\r; more\nM84");
        Plate plate{std::make_shared<FakeHook>(identity_run), config};
        const FDMResultPayload payload =
            plate.export_gcode(plan({plan_entry("org.test.identity")}));
        REQUIRE(payload.before);
        CHECK(boost::algorithm::contains(payload.result.const_gcode()->str(), "; note\r; more\n"));
        CHECK(payload.result.const_gcode()->str() == payload.before->const_gcode()->str());
    }

    const auto failing_hook = [](PostProcessOutput output)
    {
        return std::make_shared<FakeHook>(
            [output](
                const PostProcessPlan&,
                const PostProcessInput& input,
                const std::function<bool()>&
            )
            {
                PostProcessOutput result{output};
                if (result.body.empty())
                    result.body = input.body;
                return result;
            }
        );
    };
    SECTION("a producer line in the header is rejected")
    {
        PostProcessOutput output;
        output.header_append = {"; generated by PrusaSlicer 9.9.9"};
        Plate plate{failing_hook(output)};
        const auto& payload =
            error_payload(export_error(plate, plan({plan_entry("org.test.meta")})));
        CHECK(payload.plugin_id == "org.test.meta");
        CHECK(boost::algorithm::contains(payload.message, "generated by PrusaSlicer 9.9.9"));
    }
    SECTION("a \"prepared by\" line at the top is rejected")
    {
        PostProcessOutput output;
        output.header_prepend = {"; prepared by somebody else"};
        Plate plate{failing_hook(output)};
        export_error(plate, plan({plan_entry("org.test.meta")}));
    }
    SECTION("a producer line in the body is rejected")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                PostProcessOutput output;
                output.body = replaced_body(
                    input.body,
                    ";END_MARK\n",
                    "; generated by PrusaSlicer 9.9.9\n;END_MARK\n"
                );
                return output;
            }
        )};
        export_error(plate, plan({plan_entry("org.test.meta")}));
    }
    SECTION("a lone carriage return in the body is rejected")
    {
        for (const std::string& added :
             {std::string{"; note\r; estimated printing time (normal mode) = 1m\n"},
              std::string{"; note\r; thumbnail begin 16x16 4\n"},
              std::string{"; note\rG1 X1 Y1\n"}})
        {
            INFO(added);
            Plate plate{std::make_shared<FakeHook>(
                [added](
                    const PostProcessPlan&,
                    const PostProcessInput& input,
                    const std::function<bool()>&
                )
                {
                    PostProcessOutput output;
                    output.body = replaced_body(input.body, ";END_MARK\n", added + ";END_MARK\n");
                    return output;
                }
            )};
            const auto& payload =
                error_payload(export_error(plate, plan({plan_entry("org.test.cr")})));
            CHECK(payload.plugin_id == "org.test.cr");
            CHECK(boost::algorithm::contains(payload.message, "carriage return"));
        }
    }
}

TEST_CASE("A post-processed G-code which is not text fails the export", "[PostProcessHook]")
{
    SECTION("a null character in the body")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                PostProcessOutput output;
                output.body = replaced_body(
                    input.body,
                    ";END_MARK\n",
                    std::string_view{";END_MARK\nG1 X1\0 Y1\n", 20}
                );
                return output;
            }
        )};
        const auto& payload =
            error_payload(export_error(plate, plan({plan_entry("org.test.nul")})));
        CHECK(payload.plugin_id == "org.test.nul");
        CHECK(boost::algorithm::contains(payload.message, "null character"));
    }
    SECTION("a null character in a header line")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                PostProcessOutput output;
                output.body           = input.body;
                output.header_prepend = {std::string{"; A\0B", 5}};
                return output;
            }
        )};
        const auto& payload =
            error_payload(export_error(plate, plan({plan_entry("org.test.nul")})));
        CHECK(boost::algorithm::contains(payload.message, "null character"));
    }
}

TEST_CASE("Conflicts are checked on the post-processed paths", "[PostProcessHook]")
{
    const std::vector<TestMesh> cubes{TestMesh::cube_20x20x20, TestMesh::cube_20x20x20};
    SECTION("without post-processors")
    {
        Plate plate{nullptr, plate_config(), cubes};
        plate.slice({});
        CHECK_FALSE(has_warning(plate, Biz::Slicing::WarningCode::GCodeConflict));
    }
    SECTION("an identity post-processor")
    {
        Plate plate{std::make_shared<FakeHook>(identity_run), plate_config(), cubes};
        plate.slice(plan({plan_entry("org.test.identity")}));
        REQUIRE_FALSE(plate.results.empty());
        CHECK(plate.results.back().result.const_gcode()->has_contexts());
        CHECK_FALSE(has_warning(plate, Biz::Slicing::WarningCode::GCodeConflict));
    }
    SECTION("a post-processor moving the paths of an object onto the other one")
    {
        Plate plate{
            std::make_shared<FakeHook>(
                [](const PostProcessPlan&,
                   const PostProcessInput& input,
                   const std::function<bool()>&)
                {
                    PostProcessOutput output;
                    output.body = moved_extrusions(input.body, 3.3f, 0, 1);
                    return output;
                }
            ),
            plate_config(),
            cubes
        };
        plate.slice(plan({plan_entry("org.test.move")}));
        const std::vector<Biz::Slicing::Warning> conflicts =
            plate.warnings_of(Biz::Slicing::WarningCode::GCodeConflict);
        REQUIRE(conflicts.size() == 1);
        const auto* payload =
            std::get_if<Biz::Slicing::GCodeConflictWarningPayload>(&conflicts.front().payload);
        REQUIRE(payload != nullptr);
        // The 11th layer of 0.3 mm layers.
        CHECK(payload->height == Catch::Approx(3.3).epsilon(1e-3));
    }
    SECTION("objects with different layer heights")
    {
        // 0.3 mm layers and 0.25 mm layers, both with a first layer of 0.3 mm.
        const auto make_plate = [&cubes](std::function<LineView(const LineView&)> body)
        {
            auto plate = std::make_unique<Plate>(
                std::make_shared<FakeHook>(
                    [body](
                        const PostProcessPlan&,
                        const PostProcessInput& input,
                        const std::function<bool()>&
                    )
                    {
                        PostProcessOutput output;
                        output.body = body(input.body);
                        return output;
                    }
                ),
                plate_config(),
                cubes
            );
            plate->model.objects[1]->object_settings.overrides.set("layer_height", 0.25);
            return plate;
        };
        // The print_z of the extrusions of both objects in the G-code of an identity
        // post-processor.
        const auto identity = make_plate([](const LineView& body) { return body; });
        identity->slice(plan({plan_entry("org.test.identity")}));
        REQUIRE_FALSE(identity->results.empty());
        CHECK_FALSE(has_warning(*identity, Biz::Slicing::WarningCode::GCodeConflict));
        const LineView& gcode{*identity->results.back().result.const_gcode()};
        std::set<int64_t> heights[2];
        for (size_t i = 0; i < gcode.size(); ++i) {
            const Biz::libpgcode::LineContext& context{gcode.context(i)};
            if (context.layer >= 0
                && (context.object == 0 || context.object == 1)
                && is_planar_extrusion(gcode[i]))
                heights[context.object].insert(std::llround(context.z * 1000.f));
        }
        // A layer of the first object above 3 mm at a height where the other one has no layer.
        std::optional<int64_t> moved_z;
        for (const int64_t z : heights[0])
            if (z > 3000 && !heights[1].contains(z)) {
                moved_z = z;
                break;
            }
        INFO("layers of the first object: " << heights[0].size());
        INFO("layers of the second object: " << heights[1].size());
        REQUIRE(moved_z);
        const auto below = std::prev(heights[0].find(*moved_z));

        // Its paths moved onto the other object: only a comparison of overlapping layers finds
        // the conflict, the other object has no paths at the same print_z.
        const auto plate = make_plate(
            [z = float(*moved_z) / 1000.f](const LineView& body)
            { return moved_extrusions(body, z, 0, 1); }
        );
        plate->slice(plan({plan_entry("org.test.move")}));
        const std::vector<Biz::Slicing::Warning> conflicts =
            plate->warnings_of(Biz::Slicing::WarningCode::GCodeConflict);
        REQUIRE(conflicts.size() == 1);
        const auto* payload =
            std::get_if<Biz::Slicing::GCodeConflictWarningPayload>(&conflicts.front().payload);
        REQUIRE(payload != nullptr);
        // Found while the moved layer is current. Like the check of the print objects, the
        // current layers of the objects are compared, and the height is the top of the lowest one.
        INFO("moved layer from " << *below << " to " << *moved_z << " um");
        CHECK(payload->height > float(*below) / 1000.f - 1e-4f);
        CHECK(payload->height < float(*moved_z) / 1000.f + 1e-4f);
    }
}

TEST_CASE("Each thumbnail size is rendered once and written in its formats", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(identity_run);

    SECTION("a size configured in two formats and requested by a post-processor")
    {
        TestConfig config = plate_config();
        config.printer.items.opt("thumbnails").set(std::string{"16x16/PNG, 16x16/QOI"});
        Plate plate{hook, config};
        plate.slice(
            plan({plan_entry("org.test.a", PostProcessorList::Print, 0, {{16, 16}, {32, 32}})})
        );
        REQUIRE(plate.thumbnail_generator.requests.size() == 1);
        CHECK(
            plate.thumbnail_generator.requests.front().front().params.sizes
            == Domain::Sizes{{16, 16}, {32, 32}}
        );
        REQUIRE(hook->runs.size() == 1);
        const std::vector<std::pair<Domain::Size, bool>>
            expected{{{16, 16}, true}, {{32, 32}, false}};
        CHECK(hook->runs.front().thumbnails == expected);
        REQUIRE_FALSE(plate.results.empty());
        const std::string gcode{plate.results.back().result.const_gcode()->str()};
        CHECK(boost::algorithm::contains(gcode, "; thumbnail begin 16x16 "));
        CHECK(boost::algorithm::contains(gcode, "; thumbnail_QOI begin 16x16 "));
        CHECK_FALSE(boost::algorithm::contains(gcode, "begin 32x32 "));
    }
    SECTION("a size configured in two formats without post-processors")
    {
        TestConfig config = plate_config();
        config.printer.items.opt("thumbnails").set(std::string{"16x16/PNG, 16x16/QOI"});
        Plate plate{nullptr, config};
        plate.slice({});
        REQUIRE(plate.thumbnail_generator.requests.size() == 1);
        CHECK(
            plate.thumbnail_generator.requests.front().front().params.sizes
            == Domain::Sizes{{16, 16}}
        );
        REQUIRE_FALSE(plate.results.empty());
        const std::string gcode{plate.results.back().result.const_gcode()->str()};
        CHECK(boost::algorithm::contains(gcode, "; thumbnail begin 16x16 "));
        CHECK(boost::algorithm::contains(gcode, "; thumbnail_QOI begin 16x16 "));
    }
    SECTION("images in another order or missing")
    {
        TestConfig config = plate_config();
        config.printer.items.opt("thumbnails").set(std::string{"16x16/PNG, 32x24/QOI"});
        const bool omit_first{GENERATE(false, true)};
        Plate plate{hook, config};
        plate.thumbnail_generator.rendered_sizes = [omit_first](const Domain::Sizes& sizes)
        {
            Domain::Sizes rendered{sizes.rbegin(), sizes.rend()};
            if (omit_first)
                std::erase(rendered, Domain::Size{16, 16});
            return rendered;
        };
        plate.slice(plan({plan_entry("org.test.a", PostProcessorList::Print, 0, {{64, 48}})}));
        REQUIRE_FALSE(plate.results.empty());
        const std::string gcode{plate.results.back().result.const_gcode()->str()};
        CHECK(boost::algorithm::contains(gcode, "; thumbnail begin 16x16 ") != omit_first);
        CHECK(boost::algorithm::contains(gcode, "; thumbnail_QOI begin 32x24 "));
        CHECK_FALSE(boost::algorithm::contains(gcode, "thumbnail_QOI begin 16x16 "));
        CHECK_FALSE(boost::algorithm::contains(gcode, "; thumbnail begin 32x24 "));
        CHECK_FALSE(boost::algorithm::contains(gcode, "begin 64x48 "));

        REQUIRE(hook->runs.size() == 1);
        std::vector<std::pair<Domain::Size, bool>> expected{{{64, 48}, false}, {{32, 24}, true}};
        if (!omit_first)
            expected.push_back({{16, 16}, true});
        CHECK(hook->runs.front().thumbnails == expected);
    }
}

TEST_CASE("A plan change replaces the post-processed preview", "[PostProcessHook]")
{
    auto hook = std::make_shared<FakeHook>(identity_run);
    Plate plate{hook};
    const PostProcessPlan chain{plan({plan_entry("org.test.a")})};
    plate.slice(chain);
    REQUIRE_FALSE(plate.results.empty());
    REQUIRE(plate.results.back().before);
    const size_t results{plate.results.size()};

    SECTION("the same plan")
    {
        plate.update(chain);
        CHECK(plate.results.size() == results);
    }
    SECTION("no post-processors")
    {
        plate.update({});
        REQUIRE(plate.results.size() == results + 1);
        CHECK_FALSE(plate.results.back().before);
        CHECK(plate.results.back().post_processors.empty());
    }
}

TEST_CASE("A post-processor adding a layer change is reported", "[PostProcessHook]")
{
    SECTION("an annotated layer change")
    {
        Plate plate{std::make_shared<FakeHook>(
            [](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                PostProcessOutput output;
                output.body = replaced_body(
                    input.body,
                    ";END_MARK\n",
                    ";LAYER_CHANGE annotated\n;END_MARK\n"
                );
                return output;
            }
        )};
        const FDMResultPayload payload = plate.export_gcode(plan({plan_entry("org.test.a")}));
        REQUIRE(payload.before);
        const std::vector<Biz::Slicing::Warning> warnings = plate.post_processor_warnings();
        REQUIRE(warnings.size() == 1);
        CHECK(
            warning_message(warnings.front())
            == "The number of layers changed from "
                + std::to_string(payload.before->layer_changes)
                + " to "
                + std::to_string(payload.before->layer_changes + 1)
                + "."
        );
        CHECK(payload.result.layer_changes == payload.before->layer_changes + 1);
    }
    SECTION("the entry is found by its position, also for the same post-processor twice")
    {
        const std::string layer_change{layer_change_line()};
        Plate plate{std::make_shared<FakeHook>(
            [&](const PostProcessPlan&, const PostProcessInput& input, const std::function<bool()>&)
            {
                const size_t layers = count_lines(input.body.str(), layer_change);
                PostProcessOutput output;
                output.body =
                    replaced_body(input.body, ";END_MARK\n", layer_change + ";END_MARK\n");
                output.run_info.push_back({.plugin_id = "org.test.same", .layer_changes = layers});
                output.run_info.push_back(
                    {.plugin_id = "org.test.same", .layer_changes = layers + 1}
                );
                return output;
            }
        )};
        plate.export_gcode(plan({
            plan_entry("org.test.same", PostProcessorList::Print, 0),
            plan_entry("org.test.same", PostProcessorList::Print, 1),
        }));
        const std::vector<Biz::Slicing::Warning> warnings = plate.post_processor_warnings();
        REQUIRE(warnings.size() == 1);
        const auto* payload =
            std::get_if<Biz::Slicing::PostProcessorWarningPayload>(&warnings.front().payload);
        REQUIRE(payload != nullptr);
        CHECK(payload->entry == PostProcessorEntryRef{PostProcessorList::Print, 1});
    }
}

TEST_CASE("The progress of the post-processing", "[PostProcessHook]")
{
    using Biz::Slicing::ProgressInfo;
    const auto progress_of = [](const Plate& plate, const ProgressInfo info)
    {
        std::vector<Biz::Slicing::Progress> out;
        for (const Biz::Slicing::Progress& progress : plate.progress)
            if (progress.progress_info == info)
                out.push_back(progress);
        return out;
    };

    SECTION("the running post-processor is named, the analysis reports its progress")
    {
        Plate plate{std::make_shared<FakeHook>(identity_run)};
        plate.export_gcode(plan({plan_entry("org.test.a")}));
        const std::vector<Biz::Slicing::Progress> hook =
            progress_of(plate, ProgressInfo::PostProcessingGCode);
        CHECK(
            std::ranges::any_of(
                hook,
                [](const Biz::Slicing::Progress& progress)
                { return progress.detail == "Title of org.test.a"; }
            )
        );
        const std::vector<Biz::Slicing::Progress> analysis =
            progress_of(plate, ProgressInfo::AnalysingPostProcessedGCode);
        CHECK(analysis.size() > 2);
    }
    SECTION("a cancel during the analysis stops it")
    {
        Biz::JThread::StopSource stop = std::make_unique<std::atomic<bool>>(false);
        Plate plate{std::make_shared<FakeHook>(identity_run)};
        plate.update(plan({plan_entry("org.test.a")}));
        plate.print.validate();
        plate.print.process();
        plate.print.stop_token = Biz::JThread::StopToken{stop};
        plate.on_progress      = [&](const Biz::Slicing::Progress& progress)
        {
            if (progress.progress_info == ProgressInfo::AnalysingPostProcessedGCode)
                stop->store(true);
        };
        CHECK_THROWS_AS(plate.print.process_gcode(), Biz::Slicing::CanceledException);
        CHECK(progress_of(plate, ProgressInfo::AnalysingPostProcessedGCode).size() == 1);
        CHECK_FALSE(plate.print.is_step_done(psGCodeExport));
    }
}
