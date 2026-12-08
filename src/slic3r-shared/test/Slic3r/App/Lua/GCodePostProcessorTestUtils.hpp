#pragma once

#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/App/Lua/PluginBundle.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/libpgcode/LineContext.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "libslic3r/CanceledException.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The helpers of the tests of the G-code post-processors.
namespace Slic3r::Test::PostProcessors {

using App::Lua::GCodePostProcessorLimits;
using App::Lua::GCodePostProcessorRunner;
using App::Lua::PostProcessPlanResolver;
using Biz::libpgcode::LineContext;
using Biz::libpgcode::LineContextTable;
using Biz::libpgcode::LineSource;
using Biz::libpgcode::LineView;
using Biz::libpgcode::MoveKind;
using Domain::GCodeExtrusionRole;

namespace fs = boost::filesystem;

inline const std::string BUNDLE{"org.test.postprocessors"};

inline fs::path test_bundles()
{
    return fs::path{TEST_DATA_DIR} / "post-processors";
}

inline void write_file(const fs::path& path, const std::string& content)
{
    fs::create_directories(path.parent_path());
    boost::nowide::ofstream file{path.string(), std::ios::binary};
    REQUIRE(bool(file));
    file << content;
}

/**
 * @brief A copy of the test bundles in a temporary directory (the tests may change it), scanned
 * by a plugin registry, and a resolver of its post-processors.
 */
struct Plugins
{
    Plugins()
    {
        dir = fs::temp_directory_path() / fs::unique_path("post-processors-%%%%-%%%%-%%%%");
        for (const fs::directory_entry& entry : fs::recursive_directory_iterator{test_bundles()}) {
            const fs::path target{dir / entry.path().lexically_relative(test_bundles())};
            if (fs::is_directory(entry.path())) {
                fs::create_directories(target);
            } else {
                fs::create_directories(target.parent_path());
                fs::copy_file(entry.path(), target);
            }
        }
        scan();
    }

    ~Plugins()
    {
        boost::system::error_code ec;
        fs::remove_all(dir, ec);
    }

    void scan()
    {
        registry.clear();
        registry.scan(dir.string(), false);
        resolver.update(registry);
    }

    fs::path dir;
    App::Lua::PluginRegistry registry;
    PostProcessPlanResolver resolver;
};

inline std::string entry(
    const std::string& plugin,
    const Domain::PostProcessorParams& params = {},
    const std::string& version                = "1.0.0"
)
{
    Domain::PostProcessorEntry entry;
    entry.plugin  = plugin.find('.') == std::string::npos ? BUNDLE + "." + plugin : plugin;
    entry.version = version;
    entry.params  = params;
    return entry.serialize();
}

inline Domain::PostProcessPlan resolve(const Plugins& plugins, const std::vector<std::string>& print_list)
{
    Domain::Preset::HwPrinterConfig hw_config;
    hw_config.model = {.model = "COREONE", .base_model = "COREONE"};
    return plugins.resolver.resolve(print_list, {}, hw_config);
}

inline const LineContext& start_context()
{
    static const LineContext context{.source = LineSource::StartGCode};
    return context;
}

// The body of a plate: start G-code, two layers of one object, end G-code.
inline LineView make_body()
{
    const LineContext layer0{
        .layer           = 0,
        .z               = 0.2f,
        .role            = GCodeExtrusionRole::ExternalPerimeter,
        .kind            = MoveKind::Extrude,
        .object          = 0,
        .tool            = 0,
        .perimeter_depth = 0,
    };
    LineContext layer1{layer0};
    layer1.layer           = 1;
    layer1.z               = 0.4f;
    layer1.role            = GCodeExtrusionRole::Perimeter;
    layer1.perimeter_depth = 1;
    LineContext end{layer1};
    end.role            = GCodeExtrusionRole::None;
    end.object          = -1;
    end.perimeter_depth = -1;
    end.source          = LineSource::EndGCode;

    const std::vector<std::pair<std::string, LineContext>> lines{
        {"G90", start_context()},
        {"M83", start_context()},
        {"G1 Z0.2 F720 ; start", start_context()},
        {";LAYER_CHANGE", layer0},
        {";Z:0.2", layer0},
        {";TYPE:External perimeter", layer0},
        {"G1 X10 Y10 F1800", layer0},
        {"G1 X20 Y10 E1.5", layer0},
        {";LAYER_CHANGE", layer1},
        {";Z:0.4", layer1},
        {"G1 Z0.4", layer1},
        {"G1 X10 Y20 E0.5 F1200", layer1},
        {"M107", end},
    };
    std::string text;
    auto table = std::make_shared<LineContextTable>();
    std::vector<uint32_t> ids;
    for (const auto& [line, context] : lines) {
        text += line + "\n";
        ids.push_back(table->intern(context));
    }
    LineView body{std::move(text)};
    body.set_contexts(std::move(table), std::move(ids));
    body.set_objects({Biz::libpgcode::ObjectInfo{
        .id       = 3,
        .name     = "cube",
        .instance = 0,
        .bbox     = Domain::BoundingBox3d{{0., 0., 0.}, {20., 20., 0.4}},
    }});
    return body;
}

// The default config of a plate.
inline Domain::ConfigView finalized_defaults()
{
    Domain::ConfigView config{
        std::make_shared<const Domain::FullConfigFDM>(Domain::FullConfigFDM::defaults()),
        {}
    };
    config.finalize();
    return config;
}

/**
 * @brief The input of a post-processing chain built around make_body().
 */
struct Input
{
    LineView body{make_body()};
    Domain::ConfigView config{finalized_defaults()};
    Domain::PrintStatistics stats{Domain::BasicPrintStatistics{
        .normal_mode_time = {.time = 120.f},
    }};
    std::vector<GCode::PostProcessThumbnail> thumbnails;
    Biz::Parser::PlaceholderParser parser;

    GCode::PostProcessInput input() const
    {
        return GCode::PostProcessInput{
            .body               = body,
            .config             = config,
            .stats              = stats,
            .layer_times        = {50.f, 70.f},
            .thumbnails         = thumbnails,
            .slicing_id         = {.bed_instance_id = 2},
            .plate_name         = "Plate 3",
            .slicing_time       = 1700000000,
            .placeholder_parser = &parser,
        };
    }
};

struct RunResult
{
    GCode::PostProcessOutput output;
    std::vector<float> progress;
};

inline RunResult
run(const Domain::PostProcessPlan& plan,
    const Input& input,
    const GCodePostProcessorLimits& limits   = {},
    const std::function<bool()>& is_canceled = {})
{
    REQUIRE(plan.errors.empty());
    REQUIRE_FALSE(plan.entries.empty());
    const GCodePostProcessorRunner runner{limits};
    RunResult result;
    try {
        result.output = runner.run(
            plan,
            input.input(),
            is_canceled,
            [&result](const float fraction, const std::string&)
            { result.progress.push_back(fraction); }
        );
    } catch (const Biz::Slicing::Exception& e) {
        const auto* payload{
            std::get_if<Biz::Slicing::PostProcessorErrorPayload>(&e.error().payload)
        };
        FAIL(
            "The post-processing failed: "
            << (payload ? payload->location + " " + payload->message : std::string{"?"})
        );
    }
    return result;
}

// The error of a run which fails.
inline Biz::Slicing::PostProcessorErrorPayload run_error(
    const Domain::PostProcessPlan& plan,
    const Input& input,
    const GCodePostProcessorLimits& limits = {}
)
{
    const GCodePostProcessorRunner runner{limits};
    try {
        runner.run(plan, input.input(), {}, {});
    } catch (const Biz::Slicing::Exception& e) {
        REQUIRE(e.error().code == Biz::Slicing::ErrorCode::PostProcessor);
        const auto* payload{
            std::get_if<Biz::Slicing::PostProcessorErrorPayload>(&e.error().payload)
        };
        REQUIRE(payload != nullptr);
        return *payload;
    }
    FAIL("The post-processing did not fail");
    return {};
}

/**
 * @brief A bundle with one post-processor whose process() has the given body, in a temporary
 * directory.
 */
struct ScriptPlugin
{
    struct Options
    {
        // Added to the `info` table.
        std::string info_extra;
        // Top-level code before `info`.
        std::string prelude;
        // Other files of the bundle.
        std::map<std::string, std::string> files;
        std::string script{"main.lua"};
        // Top-level code after process(), e.g. on_export().
        std::string epilogue;
    };

    explicit ScriptPlugin(const std::string& process_body, const std::string& info_extra = {}) :
        ScriptPlugin(process_body, Options{.info_extra = info_extra})
    {}

    ScriptPlugin(const std::string& process_body, const Options& options)
    {
        const std::string& info_extra{options.info_extra};
        dir = fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%");
        write_file(
            dir / "org.test.script" / "manifest.json",
            R"({"id": "org.test.script", "name": "Script", "license": "AGPL-3.0-only",
                "min_slicer_version": "3.0.0-alpha1", "version": "1.0.0", "author": "test",
                "description": "A test script",
                "required_apis": {"gcode.post_processor": "1.0.0"}})"
        );
        for (const auto& [name, content] : options.files) {
            write_file(dir / "org.test.script" / name, content);
        }
        write_file(
            dir / "org.test.script" / options.script,
            options.prelude
                + "info = {id = 'main', type = 'gcode.post_processor', title = 'Script'"
                + (info_extra.empty() ? std::string{} : ", " + info_extra)
                + "}\n\nfunction process(gcode, ctx)\n"
                + process_body
                + "\nend\n"
                + options.epilogue
        );
        registry.scan(dir.string(), false);
        resolver.update(registry);
        Domain::PostProcessorEntry entry;
        entry.plugin  = "org.test.script.main";
        entry.version = "1.0.0";
        Domain::Preset::HwPrinterConfig hw_config;
        plan = resolver.resolve({entry.serialize()}, {}, hw_config);
        REQUIRE(plan.errors.empty());
        REQUIRE(plan.entries.size() == 1);
    }

    ~ScriptPlugin()
    {
        boost::system::error_code ec;
        fs::remove_all(dir, ec);
    }

    fs::path dir;
    App::Lua::PluginRegistry registry;
    PostProcessPlanResolver resolver;
    Domain::PostProcessPlan plan;
};

// The lines the script wrote after keeping the body.
inline std::vector<std::string> written_lines(const ScriptPlugin& plugin, const Input& input = {})
{
    const RunResult result{run(plugin.plan, input)};
    std::vector<std::string> lines;
    for (size_t i = input.body.size(); i < result.output.body.size(); ++i) {
        std::string line{result.output.body[i]};
        line.pop_back();
        lines.push_back(std::move(line));
    }
    return lines;
}

// A script which keeps the body and writes the result of a Lua expression as a comment.
inline std::string written(const std::string& expression, const Input& input = {})
{
    const ScriptPlugin plugin{
        "ctx.output:keep_range(1, gcode:count())\nctx.output:write('; ' .. tostring("
        + expression
        + "))"
    };
    const std::vector<std::string> lines{written_lines(plugin, input)};
    REQUIRE(lines.size() == 1);
    return lines.front().substr(2);
}


} // namespace Slic3r::Test::PostProcessors
