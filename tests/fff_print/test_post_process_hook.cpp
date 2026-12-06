#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Sections.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Domain/PostProcessPlan.hpp"
#include "libslic3r/CanceledException.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"
#include "libslic3r/IThumbnailImageGenerator.hpp"
#include "libslic3r/Print.hpp"
#include "test_data.hpp"

#include <boost/algorithm/string/predicate.hpp>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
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

TestConfig plate_config()
{
    TestConfig config;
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
            for (const Domain::Size& size : request.params.sizes)
                result.images.emplace_back(Domain::PixelFormat::RGBA8, size.width, size.height);
            results.push_back(std::move(result));
        }
        std::promise<Biz::Slicing::ThumbnailImageResults> promise;
        promise.set_value(std::move(results));
        return promise.get_future();
    }

    void handle_enqueued_requests() override {}

    std::vector<Biz::Slicing::ThumbnailImageRequests> requests;
};

// A cube on a bed, sliced by a print with a post-processing hook.
class Plate
{
public:
    explicit Plate(
        std::shared_ptr<const GCode::IPostProcessHook> hook,
        TestConfig config = plate_config()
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
        Test::init_print({TestMesh::cube_20x20x20}, model_print, model, this->config);
        for (const Domain::ModelObject* object : model.objects)
            for (Domain::ModelInstance* instance : object->instances)
                bed_instance.model_instances.push_back(instance);
        print.append_warning_callback = [this](Biz::Slicing::Warning warning)
        { warnings.push_back(std::move(warning)); };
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

    std::vector<Biz::Slicing::Warning> post_processor_warnings() const
    {
        std::vector<Biz::Slicing::Warning> out;
        for (const Biz::Slicing::Warning& warning : warnings)
            if (warning.code == Biz::Slicing::WarningCode::PostProcessor)
                out.push_back(warning);
        return out;
    }

    TestConfig config;
    Domain::Model model;
    Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    std::vector<FDMResultPayload> results;
    std::vector<Biz::Slicing::Warning> warnings;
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
             "Not installed."}
        );
        const Biz::Slicing::Exception exception = export_error(plate, failing);
        const auto& payload                     = error_payload(exception);
        CHECK(payload.plugin_id == "org.test.missing");
        CHECK(payload.message == "Not installed.");
        CHECK(payload.entry == PostProcessorEntryRef{PostProcessorList::Printer, 2});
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
