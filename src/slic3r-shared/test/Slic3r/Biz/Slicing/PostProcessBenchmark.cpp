#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/App/Lua/GCodePostProcessorTestUtils.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Slicing/PostProcessFixture.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"
#include "Slic3r/Biz/libpgcode/ProcessorConfig.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"

#include <fmt/format.h>

#include <boost/filesystem/path.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <tuple>
#include <string>
#include <vector>

// Benchmarks of the G-code post-processing (spec E06, 14), hidden from the regular test run. Run
// them with the target post-processor-benchmark, or with
// slic3r-shared-tests "[post_processor_benchmark]"
// The sizes come from the environment:
// POST_PROCESSOR_BENCHMARK_LINES    lines of the body of the keep benchmark (4000000)
// POST_PROCESSOR_BENCHMARK_CUBES    cubes of the plate of the brick layers benchmark (16)
// POST_PROCESSOR_BENCHMARK_TIMEOUT  seconds a slicing may take (600)

using namespace Slic3r;

namespace {

using Clock = std::chrono::steady_clock;

size_t environment_size(const char* name, const size_t default_value)
{
    const char* value{std::getenv(name)};
    if (value == nullptr || *value == '\0') {
        return default_value;
    }
    return size_t(std::stoull(value));
}

double seconds(const Clock::duration duration)
{
    return std::chrono::duration<double>(duration).count();
}

double seconds(const std::chrono::milliseconds duration)
{
    return double(duration.count()) / 1000.;
}

void report(const std::string& text)
{
    std::cout << "post-processor benchmark: " << text << std::endl;
}

/**
 * @brief A body like the slicer generates: layers of a perimeter object, `lines` lines in total,
 * with line contexts.
 */
Biz::libpgcode::LineView large_body(const size_t lines)
{
    using Biz::libpgcode::LineContext;
    using Biz::libpgcode::MoveKind;
    using Domain::GCodeExtrusionRole;
    constexpr size_t LAYER_LINES{1000};
    std::string text;
    text.reserve(lines * 28);
    auto table = std::make_shared<Biz::libpgcode::LineContextTable>();
    std::vector<uint32_t> ids;
    ids.reserve(lines);
    const auto add = [&](const std::string& line, const LineContext& context)
    {
        text += line;
        text += '\n';
        ids.push_back(table->intern(context));
    };
    const LineContext start{.source = Biz::libpgcode::LineSource::StartGCode};
    add("M83", start);
    add("G90", start);
    for (int layer = 0; ids.size() < lines; ++layer) {
        const float z{0.2f * float(layer + 1)};
        const std::string z_text{fmt::format("{:.1f}", z)};
        LineContext context{
            .layer           = layer,
            .z               = z,
            .role            = GCodeExtrusionRole::ExternalPerimeter,
            .kind            = MoveKind::Other,
            .object          = 0,
            .tool            = 0,
            .perimeter_depth = 0,
        };
        add(";LAYER_CHANGE", context);
        add(";Z:" + z_text, context);
        add(";HEIGHT:0.2", context);
        context.kind = MoveKind::Travel;
        add("G1 Z" + z_text + " F720", context);
        context.kind = MoveKind::Other;
        add(";TYPE:External perimeter", context);
        context.kind = MoveKind::Extrude;
        for (size_t i = 0; i < LAYER_LINES - 5 && ids.size() < lines; ++i) {
            // Around a square, the inner perimeters in the second half of the layer.
            if (i == (LAYER_LINES - 5) / 2) {
                context.role            = GCodeExtrusionRole::Perimeter;
                context.perimeter_depth = 1;
            }
            const double t{double(i % 100) / 100.};
            const int side{int(i / 100) % 4};
            const double x{
                side == 0     ? 10. + 80. * t :
                    side == 1 ? 90. :
                    side == 2 ? 90. - 80. * t :
                                10.
            };
            const double y{
                side == 0     ? 10. :
                    side == 1 ? 10. + 80. * t :
                    side == 2 ? 90. :
                                90. - 80. * t
            };
            add(fmt::format("G1 X{:.3f} Y{:.3f} E0.03125", x, y), context);
        }
    }
    Biz::libpgcode::LineView body{std::move(text)};
    body.set_contexts(std::move(table), std::move(ids));
    body.set_objects({Biz::libpgcode::ObjectInfo{
        .id       = 0,
        .name     = "square",
        .instance = 0,
        .bbox     = Domain::BoundingBox3d{{10., 10., 0.}, {90., 90., 800.}},
    }});
    return body;
}

// The time the slicer takes to analyse a G-code again after the post-processing.
Clock::duration analysis_time(const Biz::libpgcode::LineView& gcode)
{
    const Clock::time_point start{Clock::now()};
    Biz::libpgcode::Processor processor{Biz::libpgcode::ProcessorConfig{}};
    processor.process_buffer(std::string{gcode.str()});
    [[maybe_unused]] const auto result{processor.finalize()};
    return Clock::now() - start;
}

/**
 * @brief The runner of the slicing, recording how long each chain took.
 */
class TimedRunner : public GCode::IPostProcessHook
{
public:
    GCode::PostProcessOutput
    run(const Domain::PostProcessPlan& plan,
        const GCode::PostProcessInput& input,
        const std::function<bool()>& is_canceled,
        const std::function<void(float, const std::string&)>& progress) const override
    {
        const Clock::time_point start{Clock::now()};
        GCode::PostProcessOutput output{m_runner.run(plan, input, is_canceled, progress)};
        const std::lock_guard lock{m_mutex};
        m_chain_time += Clock::now() - start;
        for (const GCode::PostProcessorRunInfo& info : output.run_info) {
            m_plugin_time += info.duration;
        }
        m_body_lines += input.body.size();
        return output;
    }

    App::Lua::GCodePostProcessorRunner m_runner;
    mutable std::mutex m_mutex;
    mutable Clock::duration m_chain_time{0};
    mutable std::chrono::milliseconds m_plugin_time{0};
    mutable size_t m_body_lines{0};
};

} // namespace

TEST_CASE("Benchmark: a post-processor which keeps a large body", "[.][post_processor_benchmark]")
{
    using namespace Test::PostProcessors;
    const size_t lines{environment_size("POST_PROCESSOR_BENCHMARK_LINES", 4'000'000)};
    Input input;
    input.body = large_body(lines);
    REQUIRE(input.body.size() == lines);
    report(
        fmt::format(
            "body of {} lines, {:.1f} MiB",
            lines,
            double(input.body.size_in_bytes()) / (1 << 20)
        )
    );

    const struct
    {
        std::string name;
        std::string process;
    } variants[]{
        {"keep_range", "ctx.output:keep_range(1, gcode:count())"},
        {"keep each line",
         "local out = ctx.output\nfor line in gcode:lines() do out:keep(line) end"},
        {"read the context of each line",
         "local out = ctx.output\nlocal n = 0\nfor line in gcode:lines() do\n"
         "  if line.ctx.kind == 'extrude' and line.E then n = n + 1 end\n"
         "  out:keep(line)\nend"},
    };

    for (const auto& variant : variants) {
        const ScriptPlugin plugin{variant.process};
        const Clock::time_point start{Clock::now()};
        const RunResult result{run(plugin.plan, input)};
        const Clock::duration chain{Clock::now() - start};
        REQUIRE(result.output.body.size() == lines);
        REQUIRE(result.output.run_info.size() == 1);
        const double plugin_time{seconds(result.output.run_info.front().duration)};
        const double analysis{seconds(analysis_time(result.output.body))};
        report(
            fmt::format(
                "{}: plugin {:.3f} s ({:.0f} lines/s), runner {:.3f} s, re-analysis {:.3f} s",
                variant.name,
                plugin_time,
                plugin_time > 0. ? double(lines) / plugin_time : 0.,
                seconds(chain),
                analysis
            )
        );
    }
}

TEST_CASE("Benchmark: the sample brick layers in the slicing", "[.][post_processor_benchmark]")
{
    using namespace Test;
    namespace fs = boost::filesystem;
    const size_t cubes{environment_size("POST_PROCESSOR_BENCHMARK_CUBES", 16)};
    const std::chrono::seconds timeout{environment_size("POST_PROCESSOR_BENCHMARK_TIMEOUT", 600)};

    App::Lua::PluginRegistry registry;
    registry.scan_bundle(
        (fs::path{TEST_RESOURCES_DIR} / "lua" / "com.prusa3d.slicer.postprocessors").string(),
        true
    );
    const auto resolver = std::make_shared<App::Lua::PostProcessPlanResolver>();
    resolver->update(registry);

    // The same plate without and with brick layers.
    const auto slice = [&](const std::vector<std::string>& entries)
    {
        const auto runner = std::make_shared<TimedRunner>();
        PostProcessFixture fixture{runner, resolver};
        fixture.timeout = timeout;
        auto bed        = get_cubes_model(int(cubes), 4);
        fdm(bed).printer.items.opt("use_relative_e_distances").set(true);
        fdm(bed).print.items.opt("print_post_processors").set(entries);
        const Clock::time_point start{Clock::now()};
        const SlicingId id{fixture.slice(bed)};
        const Clock::duration slicing{Clock::now() - start};
        CHECK(fixture.status_listener.errors.empty());
        const auto result{fixture.cache.get_result(id)};
        REQUIRE(result);
        return std::tuple{slicing, result->get().const_gcode()->size(), runner};
    };
    Domain::PostProcessorEntry entry;
    entry.plugin  = "com.prusa3d.slicer.postprocessors.brick_layers";
    entry.version = "1.0.0";
    const auto [plain, plain_lines, plain_runner] = slice({});
    static_cast<void>(plain_runner);
    const auto [brick, brick_lines, brick_runner] = slice({entry.serialize()});
    report(
        fmt::format(
            "brick layers, {} cubes: slicing {:.3f} s without, {:.3f} s with ({} lines); "
            "chain {:.3f} s, plugin {:.3f} s on {} lines",
            cubes,
            seconds(plain),
            seconds(brick),
            brick_lines,
            seconds(brick_runner->m_chain_time),
            seconds(brick_runner->m_plugin_time),
            brick_runner->m_body_lines
        )
    );
    CHECK(brick_lines > plain_lines);
}
