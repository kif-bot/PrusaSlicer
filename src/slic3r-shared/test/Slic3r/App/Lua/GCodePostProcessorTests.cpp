#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/App/Lua/PluginBundle.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/App/Lua/PluginSystem.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/libpgcode/LineContext.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/Image.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "libslic3r/CanceledException.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace Slic3r;
using App::Lua::GCodePostProcessorLimits;
using App::Lua::GCodePostProcessorRunner;
using App::Lua::PostProcessPlanResolver;
using Biz::libpgcode::LineContext;
using Biz::libpgcode::LineContextTable;
using Biz::libpgcode::LineSource;
using Biz::libpgcode::LineView;
using Biz::libpgcode::MoveKind;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;
using Domain::GCodeExtrusionRole;

namespace fs = boost::filesystem;

namespace {

const std::string BUNDLE{"org.test.postprocessors"};

fs::path test_bundles()
{
    return fs::path{TEST_DATA_DIR} / "post-processors";
}

void write_file(const fs::path& path, const std::string& content)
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

std::string entry(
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

Domain::PostProcessPlan resolve(const Plugins& plugins, const std::vector<std::string>& print_list)
{
    Domain::Preset::HwPrinterConfig hw_config;
    hw_config.model = {.model = "COREONE", .base_model = "COREONE"};
    return plugins.resolver.resolve(print_list, {}, hw_config);
}

const LineContext& start_context()
{
    static const LineContext context{.source = LineSource::StartGCode};
    return context;
}

// The body of a plate: start G-code, two layers of one object, end G-code.
LineView make_body()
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
Domain::ConfigView finalized_defaults()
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

RunResult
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
Biz::Slicing::PostProcessorErrorPayload run_error(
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
std::vector<std::string> written_lines(const ScriptPlugin& plugin, const Input& input = {})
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
std::string written(const std::string& expression, const Input& input = {})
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

} // namespace

// ---- The plugins and the plan -----------------------------------------------------------------

TEST_CASE("The post-processors of the test bundles are loaded", "[PostProcessor]")
{
    Plugins plugins;
    const auto& loaded{plugins.registry.plugins()};
    CHECK(loaded.contains(BUNDLE + ".identity"));
    CHECK(loaded.contains(BUNDLE + ".edit"));
    // The bundle requires a later API.
    CHECK_FALSE(loaded.contains("org.test.future.identity"));

    const Domain::PostProcessPlan plan{
        resolve(plugins, {entry("identity"), entry("edit", {{"factor", 2}})})
    };
    CHECK(plan.errors.empty());
    CHECK(plan.warnings.empty());
    REQUIRE(plan.entries.size() == 2);
    const Domain::PostProcessPlanEntry& edit{plan.entries[1]};
    CHECK(edit.plugin_id == BUNDLE + ".edit");
    CHECK(edit.bundle_id == BUNDLE);
    CHECK(edit.bundle_version == "1.2.0");
    CHECK(edit.title == "Edit");
    CHECK(edit.script == "edit.lua");
    CHECK(edit.source == Domain::PostProcessorEntryRef{Domain::PostProcessorList::Print, 1});
    // The defaults complete the parameters, an int is accepted for a float.
    CHECK(
        edit.params == Domain::PostProcessorParams{{"factor", 2.}, {"marker", std::string{"MARK"}}}
    );
    REQUIRE(edit.bundle_files);
    CHECK(edit.bundle_files->contains("lib/util.lua"));
    // An empty file does not keep the bundle from loading.
    REQUIRE(edit.bundle_files->contains("empty.txt"));
    CHECK(edit.bundle_files->at("empty.txt").empty());
    CHECK(edit.content_hash.size() == 64);
    CHECK(edit.content_hash == plan.entries[0].content_hash);
    CHECK(edit.content_hash == App::Lua::bundle_content_hash(*edit.bundle_files));
}

TEST_CASE("The plan reports the entries which cannot run", "[PostProcessor]")
{
    Plugins plugins;

    SECTION("a post-processor which is not installed")
    {
        const Domain::PostProcessPlan plan{
            resolve(plugins, {entry("identity"), entry("org.test.missing.plugin")})
        };
        REQUIRE(plan.errors.size() == 1);
        CHECK(plan.errors[0].plugin_id == "org.test.missing.plugin");
        CHECK(
            plan.errors[0].source
            == Domain::PostProcessorEntryRef{Domain::PostProcessorList::Print, 1}
        );
        CHECK_THAT(plan.errors[0].message, ContainsSubstring("is not installed"));
    }
    SECTION("a post-processor of a bundle requiring a later API is not installed")
    {
        const Domain::PostProcessPlan plan{resolve(plugins, {entry("org.test.future.identity")})};
        REQUIRE(plan.errors.size() == 1);
        CHECK_THAT(plan.errors[0].message, ContainsSubstring("is not installed"));
    }
    SECTION("an invalid entry is an error at its position")
    {
        const Domain::PostProcessPlan plan{
            resolve(plugins, {entry("identity"), R"({"plugin":"x","version":"1.2."})"})
        };
        REQUIRE(plan.errors.size() == 1);
        CHECK(
            plan.errors[0].source
            == Domain::PostProcessorEntryRef{Domain::PostProcessorList::Print, 1}
        );
        CHECK_THAT(plan.errors[0].message, ContainsSubstring("Invalid entry"));
    }
    SECTION("the condition of the post-processor must match the printer")
    {
        Domain::Preset::HwPrinterConfig other;
        other.model = {.model = "MK4S", .base_model = "MK4"};
        const Domain::PostProcessPlan plan{
            plugins.resolver.resolve({entry("printer_condition")}, {}, other)
        };
        REQUIRE(plan.errors.size() == 1);
        CHECK_THAT(
            plan.errors[0].message,
            ContainsSubstring("is not compatible with this printer")
        );
        CHECK(resolve(plugins, {entry("printer_condition")}).errors.empty());
    }
    SECTION("another major version is a warning")
    {
        const Domain::PostProcessPlan plan{resolve(plugins, {entry("identity", {}, "2.0.0")})};
        CHECK(plan.errors.empty());
        REQUIRE(plan.warnings.size() == 1);
        CHECK_THAT(
            plan.warnings[0].message,
            ContainsSubstring("configured for version 2.0.0, installed version 1.2.0")
        );
        CHECK(plan.entries.size() == 1);
    }
    SECTION("unknown parameters and parameters of a wrong type are warnings")
    {
        const Domain::PostProcessPlan plan{
            resolve(plugins, {entry("edit", {{"factor", std::string{"fast"}}, {"unknown", 1}})})
        };
        CHECK(plan.errors.empty());
        CHECK(plan.warnings.size() == 2);
        REQUIRE(plan.entries.size() == 1);
        CHECK(std::get<double>(plan.entries[0].params.at("factor")) == 1.);
        CHECK_FALSE(plan.entries[0].params.contains("unknown"));
    }
    SECTION("the errors are ordered by the entries, print first")
    {
        Domain::Preset::HwPrinterConfig hw_config;
        const Domain::PostProcessPlan plan{plugins.resolver.resolve(
            {entry("org.test.missing.a"), "not json"},
            {"not json either", entry("org.test.missing.b")},
            hw_config
        )};
        REQUIRE(plan.errors.size() == 4);
        const std::vector<Domain::PostProcessorEntryRef> expected{
            {Domain::PostProcessorList::Print, 0},
            {Domain::PostProcessorList::Print, 1},
            {Domain::PostProcessorList::Printer, 0},
            {Domain::PostProcessorList::Printer, 1},
        };
        for (size_t i = 0; i < expected.size(); ++i)
            CHECK(plan.errors[i].source == expected[i]);
    }
}

// ---- Running ----------------------------------------------------------------------------------

TEST_CASE("An identity post-processor keeps the body and its contexts", "[PostProcessor]")
{
    Plugins plugins;
    const Input input;
    const RunResult result{run(resolve(plugins, {entry("identity")}), input)};
    const LineView& body{result.output.body};
    CHECK(body.str() == input.body.str());
    REQUIRE(body.has_contexts());
    for (size_t i = 0; i < body.size(); ++i)
        CHECK(body.context(i) == input.body.context(i));
    CHECK(body.objects() == input.body.objects());
    REQUIRE(result.output.run_info.size() == 1);
    CHECK(result.output.run_info[0].plugin_id == BUNDLE + ".identity");
    CHECK(result.output.run_info[0].layer_changes == 2);
    CHECK(result.output.warnings.empty());
    REQUIRE_FALSE(result.progress.empty());
    CHECK(result.progress.back() == 1.f);
}

TEST_CASE("A post-processor edits lines and writes new ones", "[PostProcessor]")
{
    Plugins plugins;
    const Input input;
    const RunResult result{run(
        resolve(plugins, {entry("edit", {{"factor", 0.5}, {"marker", std::string{"M"}}})}),
        input
    )};
    const LineView& body{result.output.body};
    const std::vector<std::string> expected{
        "G90",
        "M83",
        "G1 Z0.2 F360 ; start",
        ";LAYER_CHANGE",
        "; M 0",
        ";Z:0.2",
        ";TYPE:External perimeter",
        "G1 X10 Y10 F900",
        "G1 X20 Y10 E1.5",
        ";LAYER_CHANGE",
        "; M 1",
        ";Z:0.4",
        "G1 Z0.4",
        "G1 X10 Y20 E0.5 F600",
        "M107",
    };
    REQUIRE(body.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
        CHECK(body[i] == expected[i] + "\n");

    REQUIRE(body.has_contexts());
    // A kept line keeps its context.
    CHECK(body.context(3) == input.body.context(3));
    CHECK(body.context(8) == input.body.context(7));
    // A written line inherits the context of the last kept line, from this post-processor.
    const LineContext& marker{body.context(4)};
    CHECK(marker.layer == 0);
    CHECK(marker.role == GCodeExtrusionRole::ExternalPerimeter);
    CHECK(marker.source == LineSource::PostProcessor);
    CHECK(marker.source_plugin == 1);
    CHECK(marker.kind == MoveKind::Other);
    // A replaced line gets the context of the last kept line too.
    CHECK(body.context(2).layer == -1);
    CHECK(body.context(2).source == LineSource::PostProcessor);
    // The move kinds of the written lines are derived from their text.
    CHECK(body.context(7).kind == MoveKind::Travel);
    CHECK(body.context(13).kind == MoveKind::Extrude);
    CHECK(body.context(13).layer == 1);

    CHECK(
        result.output.header_prepend
        == std::vector<std::string>{"; prepended by " + BUNDLE + ".edit"}
    );
    CHECK(
        result.output.header_append == std::vector<std::string>{"; appended by " + BUNDLE + ".edit"}
    );
}

TEST_CASE("The post-processors of a plan run as a chain", "[PostProcessor]")
{
    Plugins plugins;
    const Input input;
    const RunResult result{run(
        resolve(
            plugins,
            {entry("edit", {{"factor", 2}}),
             entry("modules"),
             entry("edit", {{"marker", std::string{"B"}}})}
        ),
        input
    )};
    const LineView& body{result.output.body};
    // The second edit sees the output of the first one and of the module.
    CHECK(body.str().find("G1 Z0.2 F1440 ; start\n") != std::string::npos);
    CHECK(body[body.size() - 1] == "; written by lib/util.lua\n");
    CHECK(body.context(body.size() - 1).source_plugin == 2);
    CHECK(body.str().find(";LAYER_CHANGE\n; B 0\n; MARK 0\n") != std::string::npos);
    CHECK(result.output.header_prepend.size() == 2);
    REQUIRE(result.output.run_info.size() == 3);
    CHECK(result.output.run_info[1].plugin_id == BUNDLE + ".modules");
}

TEST_CASE("The code of a plan does not change when its bundle changes on disk", "[PostProcessor]")
{
    Plugins plugins;
    const Domain::PostProcessPlan plan{resolve(plugins, {entry("modules")})};
    write_file(
        plugins.dir / BUNDLE / "lib" / "util.lua",
        "return {comment = function() return '; changed' end}\n"
    );
    // The script declares another plugin (a script at the top level of the bundle that declares
    // no post-processor, or fails, would fail the whole bundle at the next scan).
    write_file(
        plugins.dir / BUNDLE / "modules.lua",
        "info = {id = 'renamed', type = 'gcode.post_processor'}\n"
        "function process(gcode, ctx) end\n"
    );

    const Input input;
    const RunResult result{run(plan, input)};
    CHECK(result.output.body[result.output.body.size() - 1] == "; written by lib/util.lua\n");

    // A new scan sees the change, with another content hash.
    plugins.scan();
    const Domain::PostProcessPlan changed{resolve(plugins, {entry("identity")})};
    REQUIRE(changed.entries.size() == 1);
    CHECK(changed.entries[0].content_hash != plan.entries[0].content_hash);
    CHECK_FALSE(resolve(plugins, {entry("modules")}).errors.empty());
}

TEST_CASE("A failing post-processor fails the chain with its location", "[PostProcessor]")
{
    Plugins plugins;
    const Input input;

    SECTION("ctx.fail()")
    {
        const auto error{run_error(resolve(plugins, {entry("identity"), entry("failing")}), input)};
        CHECK(error.plugin_id == BUNDLE + ".failing");
        CHECK(error.entry == Domain::PostProcessorEntryRef{Domain::PostProcessorList::Print, 1});
        CHECK(error.message == "The input is not supported.");
        CHECK(error.location == "failing.lua:13");
    }
    SECTION("ctx.fail() inside pcall")
    {
        const auto error{
            run_error(resolve(plugins, {entry("failing", {{"how", std::string{"pcall"}}})}), input)
        };
        CHECK(error.message == "Failed inside pcall.");
    }
    SECTION("a Lua error")
    {
        const auto error{
            run_error(resolve(plugins, {entry("failing", {{"how", std::string{"error"}}})}), input)
        };
        CHECK(error.location == "failing.lua:20");
        CHECK_THAT(error.message, ContainsSubstring("attempt to index"));
        CHECK_THAT(error.message, !ContainsSubstring("stack traceback"));
    }
}

TEST_CASE("Errors of the API name the line of the plugin", "[PostProcessor]")
{
    const Input input;
    SECTION("an argument of a wrong type")
    {
        const ScriptPlugin plugin{"ctx.output:keep_range(1, gcode:count())\ngcode:line('x')"};
        const auto error{run_error(plugin.plan, input)};
        CHECK(error.location == "main.lua:5");
        CHECK_THAT(error.message, ContainsSubstring("must be a number"));
    }
    SECTION("a line out of range")
    {
        const ScriptPlugin plugin{"gcode:line(100)"};
        const auto error{run_error(plugin.plan, input)};
        CHECK(error.location == "main.lua:4");
        CHECK_THAT(error.message, ContainsSubstring("out of range"));
    }
    SECTION("no output")
    {
        const ScriptPlugin plugin{""};
        CHECK_THAT(run_error(plugin.plan, input).message, ContainsSubstring("produced no G-code"));
    }
    SECTION("a read-only table")
    {
        const ScriptPlugin plugin{"gcode:line(1).ctx.layer = 3"};
        CHECK_THAT(run_error(plugin.plan, input).message, ContainsSubstring("read-only"));
    }
    SECTION("an unknown context field")
    {
        const ScriptPlugin plugin{"ctx.output:write('M117', {colour = 1})"};
        CHECK_THAT(run_error(plugin.plan, input).message, ContainsSubstring("cannot be set"));
    }
    SECTION("an unknown config key")
    {
        const ScriptPlugin plugin{"ctx.config:get('no_such_key')"};
        CHECK_THAT(run_error(plugin.plan, input).message, ContainsSubstring("Unknown config key"));
    }
    SECTION("a module outside the bundle")
    {
        const ScriptPlugin plugin{"require('../escape')"};
        CHECK_THAT(run_error(plugin.plan, input).message, ContainsSubstring("not found"));
    }
}

TEST_CASE("The limits of a post-processor", "[PostProcessor]")
{
    const Input input;
    SECTION("the time limit, also inside pcall")
    {
        const ScriptPlugin plugin{"pcall(function() while true do end end)"};
        GCodePostProcessorLimits limits;
        limits.process_timeout = std::chrono::seconds{1};
        const auto error{run_error(plugin.plan, input, limits)};
        CHECK_THAT(error.message, ContainsSubstring("longer than the limit of 1 s"));
        CHECK_THAT(error.message, ContainsSubstring("0 means unlimited"));
    }
    SECTION("the memory limit")
    {
        const ScriptPlugin plugin{"local t = {}\nfor i = 1, 1e8 do t[i] = i end"};
        GCodePostProcessorLimits limits;
        limits.memory_limit = 8 * GCodePostProcessorLimits::MIB;
        const auto error{run_error(plugin.plan, input, limits)};
        CHECK_THAT(error.message, ContainsSubstring("more memory than the limit of 8 MiB"));
    }
    SECTION("the output limit")
    {
        const ScriptPlugin plugin{
            "local line = string.rep('x', 1000)\nfor i = 1, 3000 do pcall(ctx.output.write, ctx.output, line) end"
        };
        GCodePostProcessorLimits limits;
        limits.output_limit = 1 * GCodePostProcessorLimits::MIB;
        const auto error{run_error(plugin.plan, input, limits)};
        CHECK_THAT(error.message, ContainsSubstring("output exceeded the limit of 1 MiB"));
    }
    SECTION("canceling")
    {
        const ScriptPlugin plugin{"while true do end"};
        std::atomic<int> calls{0};
        const GCodePostProcessorRunner runner;
        CHECK_THROWS_AS(
            runner.run(plugin.plan, input.input(), [&calls] { return ++calls > 3; }, {}),
            Biz::Slicing::CanceledException
        );
    }
    SECTION("the limits of the preferences")
    {
        const GCodePostProcessorLimits defaults{App::Lua::limits_from_preferences(-1, -1, -1)};
        CHECK(defaults == GCodePostProcessorLimits{});
        CHECK(defaults.process_timeout_or_default() == std::chrono::seconds{600});
        CHECK(defaults.memory_limit_for(10) == 1024 * GCodePostProcessorLimits::MIB);
        CHECK(
            defaults.memory_limit_for(1024 * GCodePostProcessorLimits::MIB)
            == 4096 * GCodePostProcessorLimits::MIB
        );
        CHECK(
            defaults.output_limit_for(GCodePostProcessorLimits::MIB)
            == 72 * GCodePostProcessorLimits::MIB
        );
        const GCodePostProcessorLimits set{App::Lua::limits_from_preferences(0, 100, 0)};
        CHECK(set.process_timeout_or_default() == std::chrono::seconds{0});
        CHECK(set.memory_limit_for(10) == 100 * GCodePostProcessorLimits::MIB);
        CHECK(set.output_limit_for(10) == 0);
    }
}

TEST_CASE("A post-processor is deterministic", "[PostProcessor]")
{
    Plugins plugins;
    const Input input;
    const auto random_line = [&](const int salt)
    {
        const RunResult result{run(resolve(plugins, {entry("random", {{"salt", salt}})}), input)};
        return std::string{result.output.body[result.output.body.size() - 1]};
    };
    const std::string first{random_line(0)};
    CHECK(random_line(0) == first);
    CHECK(random_line(1) != first);
}

TEST_CASE("Warnings of a post-processor", "[PostProcessor]")
{
    const Input input;
    const ScriptPlugin plugin{
        "ctx.output:keep_range(1, gcode:count())\n"
        "for i = 1, 30 do ctx.log.warn('warning ' .. i) end\n"
        "ctx.log.warn('warning 1')\nctx.log.error('an error')"
    };
    const RunResult result{run(plugin.plan, input)};
    const auto& warnings{result.output.warnings};
    REQUIRE(warnings.size() == 21);
    const auto message = [](const Biz::Slicing::Warning& warning)
    { return std::get<Biz::Slicing::PostProcessorWarningPayload>(warning.payload).message; };
    CHECK(message(warnings[0]) == "warning 1");
    CHECK(message(warnings[19]) == "warning 20");
    CHECK(message(warnings[20]) == "11 more warning message(s) not shown, repeats included.");
    CHECK(warnings[0].code == Biz::Slicing::WarningCode::PostProcessor);
    CHECK(
        std::get<Biz::Slicing::PostProcessorWarningPayload>(warnings[0].payload).plugin_id
        == "org.test.script.main"
    );
    CHECK(result.output.run_info[0].warnings == 21);
}

// ---- The API ----------------------------------------------------------------------------------

TEST_CASE("The lines of the input", "[PostProcessor]")
{
    CHECK(written("gcode:count()") == "13");
    CHECK(written("gcode:line(3).raw") == "G1 Z0.2 F720 ; start");
    CHECK(written("gcode:line(3).index") == "3");
    CHECK(written("gcode:line(3).cmd") == "G1");
    CHECK(written("gcode:line(3).comment") == " start");
    CHECK(written("gcode:line(4).cmd") == "nil");
    CHECK(written("gcode:line(1).comment") == "nil");
    CHECK(written("gcode:line(3).Z") == "0.2");
    CHECK(written("gcode:line(3).F") == "720.0");
    CHECK(written("gcode:line(3).X") == "nil");
    CHECK(written("gcode:line(3):get('f')") == "720.0");
    CHECK(written("gcode:line(3):has('Z')") == "true");
    CHECK(written("gcode:line(3):has('X')") == "false");
    CHECK(written("tostring(gcode:line(2))") == "M83");
    CHECK(written("gcode:line(3):with{F = 1000.25, X = 1, Z = false}") == "G1 F1000.25 X1 ; start");
    CHECK(written("gcode:line(8):with{E = 0.123456, comment = 'c'}") == "G1 X20 Y10 E0.12346 ;c");
    CHECK(written("gcode:line(8):with{comment = false}") == "G1 X20 Y10 E1.5");
    CHECK(written("gcode:line(5):with{X = 1}") == "X1 ;Z:0.2");

    // Iterating over a range.
    CHECK(
        written(
            "(function() local s = '' for l in gcode:lines(11, 13) do s = s .. l.index end return s end)()"
        )
        == "111213"
    );
    CHECK(
        written("(function() local n = 0 for l in gcode:lines() do n = n + 1 end return n end)()")
        == "13"
    );
}

TEST_CASE("The contexts and states of the lines", "[PostProcessor]")
{
    CHECK(written("gcode:line(7).ctx.layer") == "0");
    CHECK(written("string.format('%.2f', gcode:line(7).ctx.z)") == "0.20");
    CHECK(written("gcode:line(7).ctx.role") == "External perimeter");
    CHECK(written("gcode:line(7).ctx.kind") == "extrude");
    CHECK(written("gcode:line(7).ctx.source") == "generated");
    CHECK(written("gcode:line(7).ctx.object.name") == "cube");
    CHECK(written("gcode:line(7).ctx.object.id") == "3");
    CHECK(written("gcode:line(7).ctx.object.bbox.max.x") == "20.0");
    CHECK(written("gcode:line(7).ctx.tool") == "0");
    CHECK(written("gcode:line(7).ctx.perimeter_depth") == "0");
    CHECK(written("gcode:line(7).ctx.island") == "nil");
    CHECK(written("gcode:line(7).ctx.loop") == "nil");
    CHECK(written("gcode:line(1).ctx.layer") == "nil");
    CHECK(written("gcode:line(1).ctx.source") == "start_gcode");
    CHECK(written("gcode:line(1).ctx.object") == "nil");
    CHECK(written("gcode:line(1).ctx.role") == "nil");
    // One table per context.
    CHECK(written("gcode:line(7).ctx == gcode:line(8).ctx") == "true");
    CHECK(written("gcode:line(7).ctx.object == ctx.objects[1]") == "true");
    CHECK(
        written(
            "(function() local n = 0 for k in pairs(gcode:line(7).ctx) do n = n + 1 end return n end)()"
        )
        == "8"
    );

    // The modal state before a line.
    CHECK(written("gcode:line(1).state.absolute_e") == "true");
    CHECK(written("gcode:line(3).state.absolute_e") == "false");
    CHECK(written("gcode:line(4).state.z") == "0.2");
    CHECK(written("gcode:line(4).state.f") == "720.0");
    CHECK(written("gcode:line(12).state.e") == "1.5");
    CHECK(written("gcode:line(12).state.x") == "20.0");
    CHECK(written("gcode:line(1).state.tool") == "nil");
}

TEST_CASE("The layers of the input", "[PostProcessor]")
{
    CHECK(
        written(
            "(function() local s = '' for r in gcode:layers() do s = s .. string.format('%d:%d-%d;', r.index, r.first, r.last) end return s end)()"
        )
        == "0:4-8;1:9-13;"
    );
    CHECK(written("#gcode:layer(1)") == "1");
    CHECK(written("gcode:layer(1)[1].first") == "9");
    CHECK(written("#gcode:layer(5)") == "0");
    CHECK(written("gcode:layer(0)[1].object") == "nil");
}

TEST_CASE("The output with context overrides", "[PostProcessor]")
{
    const Input input;
    const ScriptPlugin plugin{
        "ctx.output:keep(gcode:line(7))\n"
        "ctx.output:write('G1 X1 Y1 E1\\nG1 X2 Y2', {role = 'Perimeter', layer = 5, object = false, tool = 1})\n"
        "ctx.output:write(gcode:line(2))\n"
        "ctx.output:write(gcode.parse_line('M117 hi ; c'), {object = 1, island = 4, loop = 'hole', perimeter_ordinal = 2})\n"
        "ctx.output:write('M117 x', {object = {id = 3, instance = 0}})\n"
        "assert(ctx.output:count() == 6)"
    };
    const RunResult result{run(plugin.plan, input)};
    const LineView& body{result.output.body};
    REQUIRE(body.size() == 6);
    CHECK(body.str() == "G1 X10 Y10 F1800\nG1 X1 Y1 E1\nG1 X2 Y2\nM83\nM117 hi ; c\nM117 x\n");
    CHECK(body.context(0) == input.body.context(6));
    const LineContext& first{body.context(1)};
    CHECK(first.role == GCodeExtrusionRole::Perimeter);
    CHECK(first.layer == 5);
    CHECK(first.object == -1);
    CHECK(first.tool == 1);
    CHECK(first.kind == MoveKind::Extrude);
    CHECK(first.z == input.body.context(6).z);
    CHECK(body.context(2).kind == MoveKind::Travel);
    CHECK(body.context(3).role == GCodeExtrusionRole::ExternalPerimeter);
    const LineContext& parsed{body.context(4)};
    CHECK(parsed.object == 0);
    CHECK(parsed.island == 4);
    CHECK(parsed.loop == Biz::libpgcode::LoopKind::Hole);
    CHECK(parsed.perimeter_ordinal == 2);
    CHECK(body.context(5).object == 0);
}

TEST_CASE("The context of a post-processor", "[PostProcessor]")
{
    Input input;
    // Without a plate position in the plan.
    CHECK(written("ctx.plate.index") == "nil");
    CHECK(written("ctx.plate.id") == "2");
    CHECK(written("ctx.plate.name") == "Plate 3");
    CHECK(written("ctx.plugin.id") == "org.test.script.main");
    CHECK(written("ctx.plugin.version") == "1.0.0");
    CHECK(written("ctx.plugin.title") == "Script");
    CHECK_FALSE(written("ctx.slicer.version").empty());
    CHECK(written("#ctx.objects") == "1");
    CHECK(written("ctx.objects[1].name") == "cube");
    CHECK(written("ctx.stats.time_normal") == "120.0");
    CHECK(written("ctx.stats.time_stealth") == "nil");
    CHECK(written("ctx.stats.layer_times[2]") == "70.0");
    CHECK(written("ctx.stats.layer_count") == "2");
    CHECK(written("#ctx.stats.layer_z") == "2");
    CHECK(written("type(ctx.config:get('travel_speed'))") == "number");
    CHECK(written("ctx.config:get('nozzle_diameter', 0)") == "0.4");
    CHECK(written("type(ctx.config:get('nozzle_diameter'))") == "table");
    CHECK(written("ctx.params.x") == "nil");
    CHECK(written("#ctx.thumbnails()") == "0");
    CHECK(written("json.encode({a = 1})") == "{\"a\":1}");
    CHECK(written("gcode.format_number(1.23456, 2)") == "1.23");
    CHECK(written("gcode.format_number(-0.0001, 3)") == "0");
    CHECK(written("gcode.format_number(10, 3)") == "10");
}

TEST_CASE("ctx.render() uses the placeholder parser of the plate", "[PostProcessor]")
{
    Input input;
    input.parser.set("layer_num", 7);
    CHECK(written("ctx.render('L{layer_num} {a + 1} [b]', {a = 2, b = 'x'})", input) == "L7 3 x");
    // The timestamp is frozen to the slicing time.
    CHECK(
        written("ctx.render('{timestamp}')", input) == written("ctx.render('{timestamp}')", input)
    );
    CHECK(written("ctx.render('{year}')", input) == "2023");
    // The random generator is seeded by the plan.
    CHECK(
        written("ctx.render('{random(0, 1000000)}')", input)
        == written("ctx.render('{random(0, 1000000)}')", input)
    );
}

TEST_CASE("The thumbnails of the plate", "[PostProcessor]")
{
    Plugins plugins;
    const Domain::PostProcessPlan plan{resolve(plugins, {entry("thumbnails")})};
    REQUIRE(plan.entries.size() == 1);
    CHECK(plan.entries[0].thumbnail_sizes == Domain::Sizes{Domain::Size{32, 24}});

    Input input;
    input.thumbnails.push_back({Domain::Image{Domain::PixelFormat::RGBA8, 32, 24}, false});
    input.thumbnails.push_back({Domain::Image{Domain::PixelFormat::RGBA8, 160, 120}, true});
    const RunResult result{run(plan, input)};
    const std::string text{result.output.body.str()};
    CHECK(text.ends_with("; thumbnail 32x24 false\n; thumbnail 160x120 true\n"));
}

TEST_CASE("gcode.pause_block() and gcode.color_change_block()", "[PostProcessor]")
{
    Input input;
    const ScriptPlugin pause{
        "ctx.output:keep_range(1, gcode:count())\n"
        "ctx.output:write(gcode.pause_block('Insert magnets'))"
    };
    const std::vector<std::string> pause_lines{written_lines(pause, input)};
    REQUIRE(pause_lines.size() >= 3);
    CHECK(pause_lines[0] == ";PAUSE_PRINT");
    CHECK_THAT(pause_lines[1], ContainsSubstring("Insert magnets"));
    CHECK(pause_lines[2] == "M117 Insert magnets");

    const ScriptPlugin plugin{
        "ctx.output:keep_range(1, gcode:count())\n"
        "ctx.output:write(gcode.color_change_block('Next', 1, '#FF0000'))"
    };
    const std::vector<std::string> lines{written_lines(plugin, input)};
    REQUIRE(lines.size() >= 2);
    CHECK(lines[0] == ";COLOR_CHANGE,T1,#FF0000");
    CHECK(lines[1] == "M117 Next");
}

// ---- Round 1 of the review ----------------------------------------------------------------------

TEST_CASE("ctx.plate has the position and the id of the plate", "[PostProcessor]")
{
    const Input input;
    ScriptPlugin plugin{
        "ctx.output:keep_range(1, gcode:count())\n"
        "ctx.output:write(string.format('; %s %s %s', ctx.plate.index, ctx.plate.id, ctx.plate.name))"
    };
    plugin.plan.plate_index = 1;
    CHECK(written_lines(plugin, input) == std::vector<std::string>{"; 1 2 Plate 3"});
}

TEST_CASE("The statistics are those of the chain input", "[PostProcessor]")
{
    const Input input;
    // Keeps the start G-code and layer 0.
    const ScriptPlugin first{"ctx.output:keep_range(1, 8)"};
    const ScriptPlugin second{
        "ctx.output:keep_range(1, gcode:count())\n"
        "local n = 0 for _ in gcode:layers() do n = n + 1 end\n"
        "ctx.output:write(string.format('; %d %d %d %d', ctx.stats.layer_count, #ctx.stats.layer_z, "
        "#ctx.stats.layer_times, n))"
    };
    Domain::PostProcessPlan plan;
    plan.entries = {first.plan.entries.front(), second.plan.entries.front()};
    const RunResult result{run(plan, input)};
    const LineView& body{result.output.body};
    REQUIRE(body.size() == 9);
    CHECK(body[8] == "; 2 2 2 1\n");
}

TEST_CASE("The header counts towards the output limit", "[PostProcessor]")
{
    const Input input;
    GCodePostProcessorLimits limits;
    limits.output_limit = 1 * GCodePostProcessorLimits::MIB;
    SECTION("the header alone")
    {
        const ScriptPlugin plugin{
            "ctx.output:keep_range(1, gcode:count())\n"
            "local text = string.rep('x', 1000)\n"
            "for i = 1, 1400 do pcall(ctx.header.prepend, ctx.header, text) end"
        };
        CHECK_THAT(
            run_error(plugin.plan, input, limits).message,
            ContainsSubstring("output exceeded the limit of 1 MiB")
        );
    }
    SECTION("the header and the body together")
    {
        const ScriptPlugin plugin{
            "local text = string.rep('x', 600 * 1024)\n"
            "ctx.header:append(text)\n"
            "ctx.output:write(text)"
        };
        CHECK_THAT(
            run_error(plugin.plan, input, limits).message,
            ContainsSubstring("output exceeded the limit of 1 MiB")
        );
    }
}

TEST_CASE("The line contexts are read-only", "[PostProcessor]")
{
    const Input input;
    const auto error = [&input](const std::string& code)
    {
        const ScriptPlugin plugin{"ctx.output:keep_range(1, gcode:count())\n" + code};
        return run_error(plugin.plan, input).message;
    };
    CHECK_THAT(error("rawset(gcode:line(7).ctx, 'layer', 9)"), ContainsSubstring("table expected"));
    CHECK_THAT(error("gcode:line(7).ctx.object.bbox.max.x = 1"), ContainsSubstring("read-only"));
    CHECK_THAT(error("ctx.objects[1].bbox.min = {}"), ContainsSubstring("read-only"));
    CHECK_THAT(error("ctx.objects[1].name = 'x'"), ContainsSubstring("read-only"));
    CHECK_THAT(error("getmetatable(gcode:line(7).ctx)"), ContainsSubstring("metadata target"));
    // pairs() does not hand out the table behind the view.
    CHECK(written("select(2, pairs(gcode:line(7).ctx)) == gcode:line(7).ctx") == "true");
    CHECK(
        written(
            "(function() local t = {} for k, v in pairs(gcode:line(7).ctx.object.bbox.max) do "
            "t[#t + 1] = k end table.sort(t) return table.concat(t, ',') end)()"
        )
        == "x,y,z"
    );
    CHECK(written("gcode:line(7).ctx.layer") == "0");
    CHECK(written("#ctx.objects") == "1");
    // The types of D24: the ctx argument and its list of objects are tables, the views userdata.
    CHECK(
        written(
            "table.concat({type(ctx), type(ctx.objects), type(gcode:line(7).ctx), "
            "type(ctx.objects[1]), type(ctx.objects[1].bbox), type(ctx.objects[1].bbox.min)}, ':')"
        )
        == "table:table:userdata:userdata:userdata:userdata"
    );
}

TEST_CASE("Tables of the plugin are read without their metamethods", "[PostProcessor]")
{
    const Input input;
    const ScriptPlugin plugin{
        "ctx.output:keep(gcode:line(7))\n"
        "local object = setmetatable({}, {__index = function() error('from __index') end})\n"
        "ctx.output:write('M117', {object = object})"
    };
    const std::string message{run_error(plugin.plan, input).message};
    CHECK_THAT(message, ContainsSubstring("object.id must be a number"));
    CHECK_THAT(message, !ContainsSubstring("from __index"));
    // An object of ctx.objects is accepted.
    const ScriptPlugin view{
        "ctx.output:keep(gcode:line(7))\nctx.output:write('M117', {object = ctx.objects[1]})"
    };
    const RunResult result{run(view.plan, input)};
    CHECK(result.output.body.context(1).object == 0);
}

TEST_CASE("Parameters are read with the grammar of the G-code reader", "[PostProcessor]")
{
    CHECK(written("gcode.parse_line('G1 X 20 Y10').X") == "20.0");
    CHECK(written("gcode.parse_line('G1 X 20 Y10'):with{X = 25}") == "G1 X25 Y10");
    CHECK(written("gcode.parse_line('G1 X1 X2 Y3'):with{X = 5}") == "G1 X5 Y3");
    CHECK(written("gcode.parse_line('G1 X1 *12 Y3'):with{Y = false}") == "G1 X1 *12");
    CHECK(written("gcode.parse_line('G1 x10').X") == "nil");
}

TEST_CASE("Bare axis words are kept by the edits of a line", "[PostProcessor]")
{
    // G28 homes the axes it names, all of them if it names none.
    CHECK(written("gcode.parse_line('G28 X Y'):with{X = false}") == "G28 Y");
    CHECK(written("gcode.parse_line('G28 X Y'):with{Y = false}") == "G28 X");
    CHECK(written("gcode.parse_line('G28 X Y Z'):with{Y = false}") == "G28 X Z");
    CHECK(written("gcode.parse_line('G28 X Y'):with{Z = 5}") == "G28 X Y Z5");
    CHECK(written("gcode.parse_line('G28 X Y ; home'):with{X = 1}") == "G28 X1 Y ; home");
    CHECK(
        written(
            "(function() local l = gcode.parse_line('G28 X Y') return tostring(l:has('X')) .. "
            "tostring(l:has('Y')) .. tostring(l:has('Z')) .. tostring(l.Y) end)()"
        )
        == "truetruefalsenil"
    );
    // G92 with bare and valued words.
    CHECK(written("gcode.parse_line('G92 E0 X Y'):with{E = false}") == "G92 X Y");
    CHECK(written("gcode.parse_line('G92 X 0 Y'):with{X = false}") == "G92 Y");
    CHECK(written("gcode.parse_line('G92 X Y Z0.5'):with{Y = false}") == "G92 X Z0.5");
}

TEST_CASE("The modes of E are those of the analyser", "[PostProcessor]")
{
    Input input;
    input.body = LineView{std::string{"M83\nG90\nG1 X20 E1\nG1 X21 E0.5\n"}};
    CHECK(written("gcode:line(4).state.absolute_xyz", input) == "true");
    CHECK(written("gcode:line(4).state.absolute_e", input) == "false");
    CHECK(written("gcode:line(4).state.e", input) == "1.0");
}

TEST_CASE("Layer ranges of a sequential print have one object each", "[PostProcessor]")
{
    Input input;
    LineContext a{.layer = 0, .z = 0.2f, .kind = MoveKind::Extrude, .object = 0};
    LineContext travel{a};
    travel.object = -1;
    travel.kind   = MoveKind::Travel;
    LineContext b{a};
    b.object = 1;
    const std::vector<std::pair<std::string, LineContext>> lines{
        {"G1 X1 E1", a},
        {"G1 X2 E1", a},
        {"G1 X50", travel},
        {"G1 X51 E1", b},
        {"G1 X52", travel},
        {"G1 X53 E1", b},
    };
    std::string text;
    auto table = std::make_shared<LineContextTable>();
    std::vector<uint32_t> ids;
    for (const auto& [line, context] : lines) {
        text += line + "\n";
        ids.push_back(table->intern(context));
    }
    input.body = LineView{std::move(text)};
    input.body.set_contexts(std::move(table), std::move(ids));
    input.body.set_objects({
        Biz::libpgcode::ObjectInfo{.id = 3, .name = "a"},
        Biz::libpgcode::ObjectInfo{.id = 4, .name = "b"},
    });
    const std::string ranges{
        "(function() local s = '' for r in gcode:layers() do s = s .. string.format('%d:%d-%d:%s;', "
        "r.index, r.first, r.last, r.object and r.object.name or '-') end return s end)()"
    };
    SECTION("sequential: the lines without an object belong to the range they are in")
    {
        Domain::ConfigPackFDM pack;
        pack.print.items.opt("complete_objects").set(true);
        Domain::Preset::HwPrinterConfig hw_config;
        hw_config.technology = Domain::PrinterTechnology::FFF;
        hw_config.tool_count = 1;
        hw_config.tools = {1, Domain::Preset::HwToolConfig{.features = {{"nozzle_diameter", 0.4}}}};
        input.config    = Domain::ConfigView{
            std::make_shared<
                   const Domain::FullConfigFDM>(pack, std::vector<unsigned>{0}, hw_config),
               {}
        };
        input.config.finalize();
        CHECK(written(ranges, input) == "0:1-3:a;0:4-6:b;");
        // Each object has its own layer, as the analyser times them: two one-layer objects
        // have two layers, two heights and two times.
        CHECK(
            written(
                "string.format('%d %d %d %.1f %.1f', ctx.stats.layer_count, #ctx.stats.layer_z, "
                "#ctx.stats.layer_times, ctx.stats.layer_z[1], ctx.stats.layer_z[2])",
                input
            )
            == "2 2 2 0.2 0.2"
        );
    }
    SECTION("not sequential: one range per layer")
    {
        CHECK(written(ranges, input) == "0:1-6:-;");
    }
}

TEST_CASE("Errors name the nearest Lua frame", "[PostProcessor]")
{
    const Input input;
    SECTION("ctx.fail() called by pcall")
    {
        const ScriptPlugin plugin{"pcall(ctx.fail, 'invalid height')"};
        const auto error{run_error(plugin.plan, input)};
        CHECK(error.message == "invalid height");
        CHECK(error.location == "main.lua:4");
    }
    SECTION("a file name with spaces")
    {
        const ScriptPlugin plugin{
            "ctx.output:keep_range(1, gcode:count())\ngcode:line('x')",
            ScriptPlugin::Options{.script = "pause at height.lua"}
        };
        const auto error{run_error(plugin.plan, input)};
        CHECK(error.location == "pause at height.lua:5");
        CHECK_THAT(error.message, ContainsSubstring("must be a number"));
        const ScriptPlugin
            positioned{"error('stop')", ScriptPlugin::Options{.script = "pause at height.lua"}};
        const auto positioned_error{run_error(positioned.plan, input)};
        CHECK(positioned_error.location == "pause at height.lua:4");
        CHECK(positioned_error.message == "stop");
    }
}

TEST_CASE("A cancellation during a native call stops the run", "[PostProcessor]")
{
    Input input;
    std::string text;
    for (int i = 0; i < 70000; ++i) {
        text += "G1 X1\n";
    }
    input.body = LineView{std::move(text)};
    // One call, no Lua instructions for the count hook to poll; the progress of the call
    // requests the cancellation.
    const ScriptPlugin plugin{"ctx.output:keep_range(1, gcode:count())"};
    std::atomic<bool> cancel{false};
    const GCodePostProcessorRunner runner;
    CHECK_THROWS_AS(
        runner.run(
            plugin.plan,
            input.input(),
            [&cancel] { return cancel.load(); },
            [&cancel](const float fraction, const std::string&)
            {
                if (fraction > 0.f) {
                    cancel = true;
                }
            }
        ),
        Biz::Slicing::CanceledException
    );
    CHECK(cancel);
}

TEST_CASE("Discovery loads the modules of the bundle like the run", "[PostProcessor]")
{
    const Input input;
    // The module gets its name as the argument, at discovery and in the run.
    const ScriptPlugin plugin{
        "ctx.output:keep_range(1, gcode:count())\nctx.output:write(helper.comment())",
        ScriptPlugin::Options{
            .prelude = "local helper = require('lib.helper')\n",
            .files =
                {{"lib/helper.lua",
                  "local name = assert(..., 'no module name')\n"
                  "return {comment = function() return '; helped by ' .. name end}\n"}},
        }
    };
    CHECK(written_lines(plugin, input) == std::vector<std::string>{"; helped by lib.helper"});

    // The globals of the run: a module and the top level use the `gcode` module.
    const ScriptPlugin globals{
        "ctx.output:keep_range(1, gcode:count())\nctx.output:write(helper.comment() .. number)",
        ScriptPlugin::Options{
            .prelude = "local helper = require('lib.helper')\n"
                       "local number = gcode.format_number(1.25, 1)\n",
            .files =
                {{"lib/helper.lua",
                  "local parse_line = gcode.parse_line\n"
                  "return {comment = function() return parse_line('; helped ').raw end}\n"}},
        }
    };
    CHECK(written_lines(globals, input) == std::vector<std::string>{"; helped 1.3"});
}

TEST_CASE("A module that failed or is loading does not run again", "[PostProcessor]")
{
    const Input input;
    // The top level runs at discovery and in the run; each records its summary.
    const auto summary = [&](const std::string& prelude, const ScriptPlugin::Options& options)
    {
        ScriptPlugin::Options with{options};
        with.prelude    = prelude;
        with.info_extra = "menu = summary";
        const ScriptPlugin plugin{
            "ctx.output:keep_range(1, gcode:count())\nctx.output:write('; ' .. summary)",
            with
        };
        const auto& menu{plugin.registry.plugins().at("org.test.script.main").meta().menu};
        const std::vector<std::string> written{written_lines(plugin, input)};
        return std::pair{
            menu.size() == 1 ? menu.front() : std::string{"no menu"},
            written.size() == 1 ? written.front() : std::string{"no line"}
        };
    };

    SECTION("a failed module raises its error again")
    {
        const auto [discovered, run] = summary(
            "local ok_1, error_1 = pcall(require, 'lib.x')\n"
            "local ok_2, error_2 = pcall(require, 'lib/x.lua')\n"
            "local summary = runs .. ' ' .. tostring(ok_1) .. ' ' .. tostring(ok_2) .. ' '\n"
            "    .. tostring(string.find(error_1, 'broken module', 1, true) ~= nil) .. ' '\n"
            "    .. tostring(string.find(error_2, 'broken module', 1, true) ~= nil)\n",
            ScriptPlugin::Options{
                .files = {{"lib/x.lua", "runs = (runs or 0) + 1\nerror('broken module')\n"}},
            }
        );
        CHECK(discovered == "1 false false true true");
        CHECK(run == "; 1 false false true true");
    }
    SECTION("a circular require raises an error")
    {
        const auto [discovered, run] = summary(
            "local a = require('lib.a')\n"
            "local summary = runs .. ' ' .. tostring(a.ok) .. ' '\n"
            "    .. tostring(string.find(a.error, \"circular require of 'lib.a'\", 1, true) ~= nil)\n",
            ScriptPlugin::Options{
                .files =
                    {{"lib/a.lua",
                      "runs = (runs or 0) + 1\n"
                      "local ok, error = pcall(require, 'lib.b')\n"
                      "return {ok = ok, error = error}\n"},
                     {"lib/b.lua", "return require('lib.a')\n"}},
            }
        );
        CHECK(discovered == "1 false true");
        CHECK(run == "; 1 false true");
    }
}

TEST_CASE("Discovery stops a script at its limits and the scan goes on", "[PostProcessor]")
{
    using namespace std::chrono_literals;
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    const auto bundle = [&dir](const std::string& id, const std::string& top_level)
    {
        write_file(
            dir / id / "manifest.json",
            R"({"id": ")" + id + R"(", "name": "Script", "license": "AGPL-3.0-only",
                "min_slicer_version": "3.0.0-alpha1", "version": "1.0.0", "author": "test",
                "description": "A test script",
                "required_apis": {"gcode.post_processor": "1.0.0"}})"
        );
        write_file(
            dir / id / "main.lua",
            top_level
                + "\ninfo = {id = 'main', type = 'gcode.post_processor', title = 'Script'}\n"
                  "function process(gcode, ctx) end\n"
        );
    };
    bundle("org.test.loop", "while true do end");
    bundle(
        "org.test.bomb",
        "local t = {}\nfor i = 1, 1e9 do t[i] = string.rep('x', 1024) .. i end"
    );
    // The scan reads `info` and the globals without running a metamethod of the script.
    bundle(
        "org.test.metamethods",
        "setmetatable(_G, {__index = function() while true do end end})"
    );
    write_file(
        dir / "org.test.metamethods" / "other.lua",
        "info = setmetatable({id = 'other', type = 'gcode.post_processor'},\n"
        "    {__index = function() while true do end end})\n"
        "function process(gcode, ctx) end\n"
    );
    bundle("org.test.good", "");
    // Metadata too large to copy, through a table shared by many parameters.
    bundle("org.test.large", "");
    write_file(
        dir / "org.test.large" / "main.lua",
        "local param = {name = 'p', type = 'string', allowed_values = {'a', 'b'}}\n"
        "local params = {}\nfor i = 1, 10000 do params[i] = param end\n"
        "info = {id = 'main', type = 'gcode.post_processor', params = params}\n"
        "function process(gcode, ctx) end\n"
    );

    App::Lua::PluginRegistry registry;
    registry.set_discovery_limits({.time = 500ms, .memory = 16 * 1024 * 1024});
    const auto start{std::chrono::steady_clock::now()};
    registry.scan(dir.string(), false);
    CHECK(std::chrono::steady_clock::now() - start < 20s);

    CHECK(registry.plugins().contains("org.test.good.main"));
    CHECK(registry.plugins().contains("org.test.metamethods.main"));
    CHECK(registry.plugins().contains("org.test.metamethods.other"));
    CHECK_FALSE(registry.plugins().contains("org.test.loop.main"));
    CHECK_FALSE(registry.plugins().contains("org.test.bomb.main"));
    CHECK_FALSE(registry.plugins().contains("org.test.large.main"));
    const auto& errors{registry.load_errors()};
    REQUIRE(errors.size() == 3);
    const auto error_of = [&](const std::string& id)
    {
        const auto it{errors.find((dir / id).string())};
        return it == errors.end() ? std::string{} : it->second;
    };
    CHECK(
        error_of("org.test.loop")
        == "main.lua exceeded the time limit of 0.5 s of the plugin discovery"
    );
    CHECK(
        error_of("org.test.bomb")
        == "main.lua exceeded the memory limit of 16 MiB of the plugin discovery"
    );
    CHECK(
        error_of("org.test.large")
        == "main.lua failed at the plugin discovery: its metadata (info) have more than 4096 "
           "values"
    );

    // The failed bundles are still installed bundles, with their reason.
    std::map<std::string, std::string> listed;
    for (const App::Lua::InstalledBundle& installed : App::Lua::installed_bundles(registry)) {
        listed.emplace(installed.id, installed.load_error);
    }
    CHECK(listed.size() == 5);
    CHECK(listed["org.test.loop"] == error_of("org.test.loop"));
    CHECK(listed["org.test.bomb"] == error_of("org.test.bomb"));
    CHECK(listed["org.test.large"] == error_of("org.test.large"));
    CHECK(listed["org.test.good"].empty());
    CHECK(listed["org.test.metamethods"].empty());

    // The resolver does not take a post-processor from a failed bundle.
    PostProcessPlanResolver resolver;
    resolver.update(registry);
    Domain::PostProcessorEntry entry;
    entry.plugin  = "org.test.loop.main";
    entry.version = "1.0.0";
    Domain::Preset::HwPrinterConfig hw_config;
    CHECK_FALSE(resolver.resolve({entry.serialize()}, {}, hw_config).errors.empty());

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("A bundle that fails at discovery can be uninstalled", "[PostProcessor]")
{
    using namespace std::chrono_literals;
    const std::string previous_data_dir{data_dir()};
    const fs::path data{
        fs::temp_directory_path() / fs::unique_path("post-processor-data-%%%%-%%%%-%%%%")
    };
    set_data_dir(data.string());
    const fs::path bundle{data / "lua" / "org.test.loop"};
    write_file(
        bundle / "manifest.json",
        R"({"id": "org.test.loop", "name": "Script", "license": "AGPL-3.0-only",
            "min_slicer_version": "3.0.0-alpha1", "version": "1.0.0", "author": "test",
            "description": "A test script",
            "required_apis": {"gcode.post_processor": "1.0.0"}})"
    );
    write_file(bundle / "main.lua", "while true do end\n");
    {
        App::Lua::PluginRegistry registry;
        registry.set_discovery_limits({.time = 200ms, .memory = 16 * 1024 * 1024});
        registry.scan((data / "lua").string(), false);
        REQUIRE(registry.plugin_bundles().size() == 1);
        CHECK_FALSE(registry.plugin_bundles().front().load_error().empty());
        CHECK(registry.plugins().empty());

        const App::Lua::PluginInstallResult result{registry.uninstall("org.test.loop", "1.0.0")};
        CHECK(result.has_value());
        CHECK_FALSE(fs::exists(bundle));
    }
    set_data_dir(previous_data_dir);
    boost::system::error_code ec;
    fs::remove_all(data, ec);
}

TEST_CASE("Uninstalling removes the user copy and not a failed bundled one", "[PostProcessor]")
{
    using namespace std::chrono_literals;
    const std::string previous_data_dir{data_dir()};
    const fs::path root{
        fs::temp_directory_path() / fs::unique_path("post-processor-data-%%%%-%%%%-%%%%")
    };
    set_data_dir((root / "data").string());
    const auto manifest = [](const fs::path& dir)
    {
        write_file(
            dir / "manifest.json",
            R"({"id": "org.test.dup", "name": "Script", "license": "AGPL-3.0-only",
                "min_slicer_version": "3.0.0-alpha1", "version": "1.0.0", "author": "test",
                "description": "A test script",
                "required_apis": {"gcode.post_processor": "1.0.0"}})"
        );
    };
    // A bundled copy that fails, scanned first like the resources, and a healthy user copy with
    // the same id and version.
    const fs::path bundled{root / "resources" / "org.test.dup"};
    manifest(bundled);
    write_file(bundled / "main.lua", "while true do end\n");
    const fs::path user{root / "data" / "lua" / "org.test.dup"};
    manifest(user);
    write_file(
        user / "main.lua",
        "info = {id = 'main', type = 'gcode.post_processor'}\nfunction process(gcode, ctx) end\n"
    );
    const auto scan = [&](App::Lua::PluginRegistry& registry)
    {
        registry.set_discovery_limits({.time = 200ms, .memory = 16 * 1024 * 1024});
        registry.scan((root / "resources").string(), true);
        registry.scan((root / "data" / "lua").string(), false);
    };
    {
        App::Lua::PluginRegistry registry;
        scan(registry);
        REQUIRE(registry.plugin_bundles().size() == 2);
        CHECK_FALSE(registry.plugin_bundles().front().load_error().empty());
        CHECK(registry.plugins().contains("org.test.dup.main"));
        // One record, of the user copy that loaded.
        const std::vector<App::Lua::InstalledBundle> installed{
            App::Lua::installed_bundles(registry)
        };
        REQUIRE(installed.size() == 1);
        CHECK_FALSE(installed.front().is_protected);
        CHECK(installed.front().load_error.empty());
        CHECK(installed.front().removable);

        const App::Lua::PluginInstallResult result{registry.uninstall("org.test.dup", "1.0.0")};
        CHECK(result.has_value());
        CHECK_FALSE(fs::exists(user));
        CHECK(fs::exists(bundled));
    }
    {
        // Only the bundled copy is left, it cannot be uninstalled.
        App::Lua::PluginRegistry registry;
        scan(registry);
        REQUIRE(registry.plugin_bundles().size() == 1);
        CHECK_FALSE(registry.uninstall("org.test.dup", "1.0.0").has_value());
        CHECK(fs::exists(bundled));
    }
    set_data_dir(previous_data_dir);
    boost::system::error_code ec;
    fs::remove_all(root, ec);
}

namespace {

// A directory bundle whose `unreadable` file cannot be read.
class UnreadableFileSource : public Biz::Crypto::IContentProvider
{
public:
    // `throws`: listing the files throws, like a directory that cannot be traversed.
    explicit UnreadableFileSource(const std::string& path, const bool throws = false) :
        m_source(Biz::Crypto::create_directory_source(path)),
        m_throws(throws)
    {}

    FileList list_files() override
    {
        if (m_throws) {
            throw std::runtime_error{"cannot list the directory"};
        }
        FileList files{m_source->list_files()};
        files.push_back("unreadable.txt");
        return files;
    }

    bool file_stream(
        const std::string& file_path,
        const StreamKernel& kernel,
        size_t buffer_size
    ) override
    {
        return file_path != "unreadable.txt"
            && m_source->file_stream(file_path, kernel, buffer_size);
    }

    const std::string& path() const override
    {
        return m_source->path();
    }

private:
    Biz::Crypto::IContentProviderPtr m_source;
    bool m_throws;
};

// Writes the manifest of a bundle into `dir`.
void write_manifest(
    const fs::path& dir,
    const std::string& id,
    const std::string& apis = R"("gcode.post_processor": "1.0.0")"
)
{
    write_file(
        dir / "manifest.json",
        R"({"id": ")"
            + id
            + R"(", "name": "Script", "license": "AGPL-3.0-only",
            "min_slicer_version": "3.0.0-alpha1", "version": "1.0.0", "author": "test",
            "description": "A test script", "required_apis": {)"
            + apis
            + "}}"
    );
}

// The load error of the bundle at `path`, empty if it is not listed as failed.
std::string listed_error(const App::Lua::PluginRegistry& registry, const fs::path& path)
{
    for (const App::Lua::PluginBundle& bundle : registry.plugin_bundles()) {
        if (fs::path{bundle.path()} == path) {
            return bundle.load_error();
        }
    }
    return "not listed";
}

} // namespace

TEST_CASE("Uninstalling removes the user copy behind a healthy bundled one", "[PostProcessor]")
{
    const std::string previous_data_dir{data_dir()};
    const fs::path root{
        fs::temp_directory_path() / fs::unique_path("post-processor-data-%%%%-%%%%-%%%%")
    };
    set_data_dir((root / "data").string());
    // A healthy bundled copy, scanned first like the resources, and a user copy with the same
    // id and version that would fail: it is not loaded, but it is known.
    const fs::path bundled{root / "resources" / "org.test.dup"};
    write_manifest(bundled, "org.test.dup");
    write_file(
        bundled / "main.lua",
        "info = {id = 'main', type = 'gcode.post_processor'}\nfunction process(gcode, ctx) end\n"
    );
    const fs::path user{root / "data" / "lua" / "org.test.dup"};
    write_manifest(user, "org.test.dup");
    write_file(user / "main.lua", "while true do end\n");
    const auto scan = [&](App::Lua::PluginRegistry& registry)
    {
        registry.scan((root / "resources").string(), true);
        registry.scan((root / "data" / "lua").string(), false);
    };
    {
        App::Lua::PluginRegistry registry;
        scan(registry);
        REQUIRE(registry.plugin_bundles().size() == 2);
        CHECK(registry.load_errors().empty());
        const App::Lua::PluginBundle& shadowed{registry.plugin_bundles().back()};
        CHECK(fs::path{shadowed.path()} == user);
        CHECK(fs::path{shadowed.shadowed_by()} == bundled);
        CHECK(shadowed.load_error().empty());
        // One record for both copies: it describes the bundled copy that loaded, and uninstall
        // removes the user copy.
        const std::vector<App::Lua::InstalledBundle> installed{
            App::Lua::installed_bundles(registry)
        };
        REQUIRE(installed.size() == 1);
        CHECK(installed.front().id == "org.test.dup");
        CHECK(installed.front().version == "1.0.0");
        CHECK(installed.front().is_protected);
        CHECK(installed.front().load_error.empty());
        CHECK(installed.front().removable);

        // The plugin comes from the bundled copy.
        REQUIRE(registry.plugins().contains("org.test.dup.main"));
        CHECK(fs::path{registry.plugins().at("org.test.dup.main").path()}.parent_path() == bundled);
        PostProcessPlanResolver resolver;
        resolver.update(registry);
        Domain::PostProcessorEntry entry;
        entry.plugin  = "org.test.dup.main";
        entry.version = "1.0.0";
        Domain::Preset::HwPrinterConfig hw_config;
        const Domain::PostProcessPlan plan{resolver.resolve({entry.serialize()}, {}, hw_config)};
        CHECK(plan.errors.empty());
        REQUIRE(plan.entries.size() == 1);
        CHECK(plan.entries.front().bundle_files->at("main.lua").starts_with("info"));

        const App::Lua::PluginInstallResult result{registry.uninstall("org.test.dup", "1.0.0")};
        CHECK(result.has_value());
        CHECK_FALSE(fs::exists(user));
        CHECK(fs::exists(bundled));
    }
    {
        // Only the bundled copy is left, it cannot be uninstalled.
        App::Lua::PluginRegistry registry;
        scan(registry);
        REQUIRE(registry.plugin_bundles().size() == 1);
        REQUIRE(App::Lua::installed_bundles(registry).size() == 1);
        CHECK_FALSE(App::Lua::installed_bundles(registry).front().removable);
        CHECK_FALSE(registry.uninstall("org.test.dup", "1.0.0").has_value());
        CHECK(fs::exists(bundled));
    }
    set_data_dir(previous_data_dir);
    boost::system::error_code ec;
    fs::remove_all(root, ec);
}

TEST_CASE("Uninstall and the installed list agree on what can be removed", "[PostProcessor]")
{
    const std::string previous_data_dir{data_dir()};
    const fs::path root{
        fs::temp_directory_path() / fs::unique_path("post-processor-data-%%%%-%%%%-%%%%")
    };
    set_data_dir((root / "data").string());
    const auto bundle = [](const fs::path& dir, const std::string& id)
    {
        write_manifest(dir, id);
        write_file(
            dir / "main.lua",
            "info = {id = 'main', type = 'gcode.post_processor'}\n"
            "function process(gcode, ctx) end\n"
        );
    };
    // A bundled copy, and a user copy with the same id and version extracted by hand into a
    // directory with a version suffix.
    const fs::path bundled{root / "resources" / "org.test.dup"};
    bundle(bundled, "org.test.dup");
    const fs::path user{root / "data" / "lua" / "org.test.dup-1.0.0"};
    bundle(user, "org.test.dup");
    // A copy outside the user installation root, e.g. from a plugin directory of the command
    // line: not shipped, but uninstall refuses it.
    const fs::path outside{root / "elsewhere" / "org.test.outside"};
    bundle(outside, "org.test.outside");
    const auto scan = [&](App::Lua::PluginRegistry& registry)
    {
        registry.scan((root / "resources").string(), true);
        registry.scan((root / "data" / "lua").string(), false);
        registry.scan((root / "elsewhere").string(), false);
    };
    const auto record = [](const App::Lua::PluginRegistry& registry, const std::string& id)
    {
        std::optional<App::Lua::InstalledBundle> found;
        int count{0};
        for (const App::Lua::InstalledBundle& installed : App::Lua::installed_bundles(registry)) {
            if (installed.id == id) {
                found = installed;
                ++count;
            }
        }
        return count == 1 ? found : std::nullopt;
    };
    {
        App::Lua::PluginRegistry registry;
        scan(registry);
        const auto dup{record(registry, "org.test.dup")};
        REQUIRE(dup);
        CHECK(dup->removable);
        const auto refused{record(registry, "org.test.outside")};
        REQUIRE(refused);
        CHECK_FALSE(refused->removable);
        CHECK_FALSE(refused->is_protected);

        CHECK(registry.uninstall("org.test.dup", "1.0.0").has_value());
        CHECK_FALSE(fs::exists(user));
        CHECK(fs::exists(bundled));

        CHECK_FALSE(registry.uninstall("org.test.outside", "1.0.0").has_value());
        CHECK(fs::exists(outside));
    }
    {
        // Only the bundled copy is left: not removable, and uninstall refuses it.
        App::Lua::PluginRegistry registry;
        scan(registry);
        const auto dup{record(registry, "org.test.dup")};
        REQUIRE(dup);
        CHECK_FALSE(dup->removable);
        CHECK_FALSE(registry.uninstall("org.test.dup", "1.0.0").has_value());
        CHECK(fs::exists(bundled));
    }
    set_data_dir(previous_data_dir);
    boost::system::error_code ec;
    fs::remove_all(root, ec);
}

TEST_CASE("Each file of a bundle with post-processors runs at most once", "[PostProcessor]")
{
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    const fs::path bundle{dir / "org.test.once"};
    write_manifest(bundle, "org.test.once");
    // A module that needs its name: it fails if it runs as an entry, without one. It counts its
    // runs in the engine of the entry.
    write_file(
        bundle / "lib" / "counter.lua",
        "local name = ...\n"
        "assert(type(name) == 'string', 'run without a module name')\n"
        "runs = (runs or 0) + 1\n"
        "return {name = name}\n"
    );
    // Two names of the same module load it once.
    write_file(
        bundle / "first.lua",
        "local a = require('lib.counter')\n"
        "local b = require('lib/counter.lua')\n"
        "info = {id = 'first', type = 'gcode.post_processor',\n"
        "    title = a.name .. ' ' .. tostring(a == b) .. ' ' .. runs}\n"
        "function process(gcode, ctx) end\n"
    );
    // Another entry loads it in its own engine, once.
    write_file(
        bundle / "second.lua",
        "local c = require('lib.counter')\n"
        "info = {id = 'second', type = 'gcode.post_processor', title = c.name .. ' ' .. runs}\n"
        "function process(gcode, ctx) end\n"
    );
    // A script in a subdirectory is never an entry.
    write_file(
        bundle / "extra" / "unused.lua",
        "info = {id = 'unused', type = 'gcode.post_processor'}\n"
        "function process(gcode, ctx) end\n"
    );

    App::Lua::PluginRegistry registry;
    registry.scan(dir.string(), false);
    CHECK(registry.load_errors().empty());
    const auto& plugins{registry.plugins()};
    CHECK(plugins.size() == 2);
    REQUIRE(plugins.contains("org.test.once.first"));
    CHECK(plugins.at("org.test.once.first").meta().title == "lib.counter true 1");
    REQUIRE(plugins.contains("org.test.once.second"));
    CHECK(plugins.at("org.test.once.second").meta().title == "lib.counter 1");
    CHECK_FALSE(plugins.contains("org.test.once.unused"));

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("A bundle with post-processors fails without its snapshot", "[PostProcessor]")
{
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    write_file(
        dir / "manifest.json",
        R"({"id": "org.test.script", "name": "Script", "license": "AGPL-3.0-only",
            "min_slicer_version": "3.0.0-alpha1", "version": "1.0.0", "author": "test",
            "description": "A test script",
            "required_apis": {"gcode.post_processor": "1.0.0"}})"
    );
    write_file(
        dir / "main.lua",
        "info = {id = 'main', type = 'gcode.post_processor'}\nfunction process(gcode, ctx) end\n"
    );
    App::Lua::PluginBundle
        bundle{std::make_unique<UnreadableFileSource>(dir.string()), dir.string(), false};
    REQUIRE(bundle.load_meta().has_value());
    CHECK_FALSE(bundle.load_snapshot().has_value());
    // No discovery from the disk without the limits.
    CHECK(bundle.load_plugins().empty());
    CHECK(bundle.load_error() == "Cannot read file unreadable.txt");

    // An exception while the files are listed.
    App::Lua::PluginBundle
        throwing{std::make_unique<UnreadableFileSource>(dir.string(), true), dir.string(), false};
    REQUIRE(throwing.load_meta().has_value());
    CHECK_FALSE(throwing.load_snapshot().has_value());
    CHECK(throwing.load_plugins().empty());
    CHECK(
        throwing.load_error() == "Cannot read the files of the bundle: cannot list the directory"
    );

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("A bundle whose directory cannot be listed stays listed as failed", "[PostProcessor]")
{
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    // A bundle with post-processors and a bundle of project plugins, each with a directory
    // that cannot be traversed.
    write_manifest(dir / "org.test.post", "org.test.post");
    write_file(
        dir / "org.test.post" / "main.lua",
        "info = {id = 'main', type = 'gcode.post_processor'}\nfunction process(gcode, ctx) end\n"
    );
    write_manifest(dir / "org.test.project", "org.test.project", R"("project.plugin": "1.0.0")");
    write_file(
        dir / "org.test.project" / "main.lua",
        "info = {id = 'main', type = 'project.plugin', title = 'P'}\nfunction execute() end\n"
    );
    const std::vector<fs::path>
        locked{dir / "org.test.post" / "assets", dir / "org.test.project" / "assets"};
    for (const fs::path& path : locked) {
        write_file(path / "asset.txt", "asset");
        fs::permissions(path, fs::perms::no_perms);
    }
    boost::system::error_code probe;
    fs::directory_iterator{locked.front(), probe};
    if (probe) {
        App::Lua::PluginRegistry registry;
        registry.scan(dir.string(), false);
        CHECK(registry.plugins().empty());
        CHECK_THAT(
            listed_error(registry, dir / "org.test.post"),
            ContainsSubstring("Cannot read the files of the bundle")
        );
        CHECK_FALSE(listed_error(registry, dir / "org.test.project").empty());
        CHECK(listed_error(registry, dir / "org.test.project") != "not listed");
        CHECK(registry.load_errors().size() == 2);
    } else {
        WARN("The directory can be listed without permissions, the test is skipped");
    }
    for (const fs::path& path : locked) {
        fs::permissions(path, fs::perms::owner_all);
    }
    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("Any failure of the limited discovery fails the bundle", "[PostProcessor]")
{
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    // Each failing entry declares a post-processor after the failure: a failed entry gives no
    // plugin, the bundle fails as a whole, and no script runs again in another state.
    const std::string declaration{
        "\ninfo = {id = 'other', type = 'gcode.post_processor', title = 'Other'}\n"
        "function process(gcode, ctx) end\n"
    };
    const auto bundle = [&](const std::string& id, const std::string& code)
    {
        write_manifest(dir / id, id);
        write_file(
            dir / id / "main.lua",
            "info = {id = 'main', type = 'gcode.post_processor'}\n"
            "function process(gcode, ctx) end\n"
        );
        write_file(dir / id / "other.lua", code + declaration);
    };
    // The string-size guard of the profile, a Lua error, a syntax error, the guard of
    // math.randomseed() and an error of the API.
    bundle("org.test.size", "local s = string.rep('x', 32 * 1024 * 1024)");
    bundle("org.test.error", "error('broken')");
    bundle("org.test.syntax", "info = {");
    bundle("org.test.seed", "math.randomseed()");
    bundle("org.test.api", "gcode.format_number('x', 1)");

    App::Lua::PluginRegistry registry;
    registry.set_discovery_limits({.time = std::chrono::seconds{5}, .memory = 16 * 1024 * 1024});
    registry.scan(dir.string(), false);
    CHECK(registry.plugins().empty());
    CHECK(registry.load_errors().size() == 5);
    const auto error = [&](const std::string& id) { return listed_error(registry, dir / id); };
    CHECK_THAT(
        error("org.test.size"),
        StartsWith("other.lua failed at the plugin discovery: ")
            && ContainsSubstring("exceeds the output limit")
    );
    CHECK(
        error("org.test.error") == "other.lua failed at the plugin discovery: other.lua:1: broken"
    );
    CHECK_THAT(error("org.test.syntax"), StartsWith("other.lua failed at the plugin discovery: "));
    CHECK_THAT(error("org.test.seed"), ContainsSubstring("math.randomseed() needs a seed"));
    CHECK_THAT(error("org.test.api"), StartsWith("other.lua failed at the plugin discovery: "));

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("A failed copy of a bundle does not hide a copy that loads", "[PostProcessor]")
{
    using namespace std::chrono_literals;
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    // The same bundle id and version in two scanned directories, the failed copy first.
    write_manifest(dir / "failed" / "org.test.dup", "org.test.dup");
    write_file(dir / "failed" / "org.test.dup" / "main.lua", "while true do end\n");
    write_manifest(dir / "healthy" / "org.test.dup", "org.test.dup");
    write_file(
        dir / "healthy" / "org.test.dup" / "main.lua",
        "info = {id = 'main', type = 'gcode.post_processor', title = 'Dup'}\n"
        "function process(gcode, ctx) ctx.output:keep_range(1, gcode:count()) end\n"
    );

    App::Lua::PluginRegistry registry;
    registry.set_discovery_limits({.time = 200ms, .memory = 16 * 1024 * 1024});
    registry.scan((dir / "failed").string(), false);
    registry.scan((dir / "healthy").string(), false);
    CHECK(registry.plugins().contains("org.test.dup.main"));
    CHECK_THAT(
        listed_error(registry, dir / "failed" / "org.test.dup"),
        ContainsSubstring("time limit")
    );
    CHECK(listed_error(registry, dir / "healthy" / "org.test.dup").empty());

    PostProcessPlanResolver resolver;
    resolver.update(registry);
    Domain::PostProcessorEntry entry;
    entry.plugin  = "org.test.dup.main";
    entry.version = "1.0.0";
    Domain::Preset::HwPrinterConfig hw_config;
    const Domain::PostProcessPlan plan{resolver.resolve({entry.serialize()}, {}, hw_config)};
    CHECK(plan.errors.empty());
    REQUIRE(plan.entries.size() == 1);
    CHECK(plan.entries.front().script == "main.lua");

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("A bundle with post-processors contains only post-processors", "[PostProcessor]")
{
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    const std::string mixed{R"("gcode.post_processor": "1.0.0", "project.plugin": "1.0.0")"};
    // A bundle with a valid post-processor and one other top-level script.
    const auto bundle = [&](const std::string& id, const std::string& code)
    {
        write_manifest(dir / id, id, mixed);
        write_file(
            dir / id / "main.lua",
            "info = {id = 'main', type = 'gcode.post_processor'}\n"
            "function process(gcode, ctx) end\n"
        );
        write_file(dir / id / "other.lua", code);
    };
    bundle(
        "org.test.project",
        "info = {id = 'other', type = 'project.plugin', title = 'Project'}\n"
        "function execute(params) end\n"
    );
    // The type is read through the `__index` tables of the metatables.
    bundle(
        "org.test.inherited",
        "local base = {id = 'other', type = 'project.plugin', title = 'Inherited'}\n"
        "info = setmetatable({}, {__index = base})\n"
        "function execute(params) end\n"
    );
    bundle(
        "org.test.mode",
        "info = {id = 'other', type = 'print.print_mode', title = 'Mode'}\n"
        "function execute(params) end\n"
    );
    bundle("org.test.missing", "info = {id = 'other', type = 'gcode.post_processor'}\n");
    // A table of printer constraints is not a condition.
    bundle(
        "org.test.condition",
        "info = {id = 'other', type = 'gcode.post_processor',\n"
        "    condition = {printer = {model = 'MK4S'}}}\n"
        "function process(gcode, ctx) end\n"
    );
    bundle("org.test.module", "return {answer = 42}\n");
    // An `__index` function is never called: the script declares no type.
    bundle(
        "org.test.function",
        "info = setmetatable({id = 'other'}, {__index = function() while true do end end})\n"
        "function process(gcode, ctx) end\n"
    );
    // An entry is never a module.
    write_manifest(dir / "org.test.require", "org.test.require");
    write_file(
        dir / "org.test.require" / "main.lua",
        "local other = require('other')\n"
        "info = {id = 'main', type = 'gcode.post_processor'}\n"
        "function process(gcode, ctx) end\n"
    );
    write_file(
        dir / "org.test.require" / "other.lua",
        "info = {id = 'other', type = 'gcode.post_processor'}\n"
        "function process(gcode, ctx) end\n"
    );
    // A valid bundle: a post-processor whose type is inherited from a table, and one that
    // catches the refusal of the string-size guard; its entry comes from the limited run, the
    // only run of the script.
    write_manifest(dir / "org.test.valid", "org.test.valid");
    write_file(
        dir / "org.test.valid" / "inherited.lua",
        "info = setmetatable({id = 'inherited'}, {__index = {type = 'gcode.post_processor'}})\n"
        "function process(gcode, ctx) end\n"
    );
    write_file(
        dir / "org.test.valid" / "caught.lua",
        "local unlimited = pcall(string.rep, 'x', 128 * 1024 * 1024)\n"
        "info = {id = unlimited and 'unlimited' or 'limited', type = 'gcode.post_processor'}\n"
        "function process(gcode, ctx) end\n"
    );

    App::Lua::PluginRegistry registry;
    registry.scan(dir.string(), false);
    const auto error = [&](const std::string& id) { return listed_error(registry, dir / id); };
    CHECK(
        error("org.test.project")
        == "other.lua: a bundle with post-processors cannot contain project plugins"
    );
    CHECK(
        error("org.test.inherited")
        == "other.lua: a bundle with post-processors cannot contain project plugins"
    );
    CHECK(
        error("org.test.mode")
        == "other.lua: a bundle with post-processors cannot contain print modes"
    );
    CHECK(
        error("org.test.missing")
        == "other.lua is not a valid post-processor: process must be a function, not a nil"
    );
    CHECK(
        error("org.test.condition")
        == "other.lua is not a valid post-processor: info.condition must be a string, not a table"
    );
    const std::string no_post_processor{
        "other.lua declares no post-processor; the modules of a bundle with post-processors are "
        "in its subdirectories"
    };
    CHECK(error("org.test.module") == no_post_processor);
    CHECK(error("org.test.function") == no_post_processor);
    CHECK_THAT(
        error("org.test.require"),
        StartsWith("main.lua failed at the plugin discovery: ")
            && ContainsSubstring("Module 'other' is an entry of the bundle")
    );
    CHECK(registry.load_errors().size() == 8);
    CHECK(error("org.test.valid").empty());

    // Only the valid bundle has plugins; the failed ones are listed with their reason.
    std::set<std::string> ids;
    for (const auto& [id, plugin] : registry.plugins()) {
        ids.insert(id);
    }
    CHECK(ids == std::set<std::string>{"org.test.valid.inherited", "org.test.valid.limited"});
    CHECK(App::Lua::installed_bundles(registry).size() == 9);

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("The metadata of a post-processor are checked by their types", "[PostProcessor]")
{
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    // A bundle whose post-processor has `info` (or the fields added to a valid one).
    const auto bundle = [&](const std::string& id, const std::string& info)
    {
        write_manifest(dir / id, id);
        write_file(dir / id / "main.lua", info + "\nfunction process(gcode, ctx) end\n");
    };
    const auto with = [](const std::string& fields)
    { return "info = {id = 'main', type = 'gcode.post_processor', " + fields + "}"; };
    const std::map<std::string, std::string> cases{
        {"org.test.info", "info = 'main'"},
        {"org.test.id", "info = {id = {}, type = 'gcode.post_processor'}"},
        {"org.test.title", with("title = 42")},
        {"org.test.menu", with("menu = true")},
        // A helper that is not called.
        {"org.test.thumbnails",
         "local function sizes() return {{w = 32, h = 24}} end\n" + with("thumbnails = sizes")},
        {"org.test.thumbnail", with("thumbnails = {32}")},
        {"org.test.width", with("thumbnails = {{w = '32', h = 24}}")},
        {"org.test.params", with("params = 'p'")},
        {"org.test.param_type", with("params = {{name = 'p', type = function() end}}")},
        {"org.test.default", with("params = {{name = 'p', type = 'string', default = {}}}")},
        {"org.test.allowed",
         with("params = {{name = 'p', type = 'string', allowed_values = {'a', function() end}}}")},
        // Inherited from a table: checked the same way.
        {"org.test.inherited",
         "info = setmetatable({id = 'main', type = 'gcode.post_processor'},\n"
         "    {__index = {thumbnails = 'large'}})"},
    };
    for (const auto& [id, info] : cases) {
        bundle(id, info);
    }
    // Every field with a value of its type.
    bundle(
        "org.test.valid",
        with(
            "title = 'T', menu = 'M', condition = [[printer.model == \"MK4S\"]],\n"
            "thumbnails = {{w = 32, h = 24}}, params = {\n"
            "    {name = 'p', label = 'P', type = 'string', default = 'a', unit = 'mm',\n"
            "        allowed_values = {'a', 'b'}},\n"
            "    {name = 'q', type = 'bool', default = true}}"
        )
    );

    App::Lua::PluginRegistry registry;
    registry.scan(dir.string(), false);
    const auto error = [&](const std::string& id) { return listed_error(registry, dir / id); };
    const std::string prefix{"main.lua is not a valid post-processor: "};
    CHECK(error("org.test.info") == prefix + "info must be a table, not a string");
    CHECK(error("org.test.id") == prefix + "info.id must be a string, not a table");
    CHECK(error("org.test.title") == prefix + "info.title must be a string, not a number");
    CHECK(error("org.test.menu") == prefix + "info.menu must be a string, not a boolean");
    CHECK(
        error("org.test.thumbnails") == prefix + "info.thumbnails must be a table, not a function"
    );
    CHECK(
        error("org.test.thumbnail") == prefix + "info.thumbnails[1] must be a table, not a number"
    );
    CHECK(
        error("org.test.width") == prefix + "info.thumbnails[1].w must be a number, not a string"
    );
    CHECK(error("org.test.params") == prefix + "info.params must be a table, not a string");
    CHECK(
        error("org.test.param_type")
        == prefix + "info.params[1].type must be a string, not a function"
    );
    CHECK(
        error("org.test.default")
        == prefix + "info.params[1].default must be a string, a number or a boolean, not a table"
    );
    CHECK(
        error("org.test.allowed")
        == prefix + "info.params[1].allowed_values[2] must be a string, not a function"
    );
    CHECK(error("org.test.inherited") == prefix + "info.thumbnails must be a table, not a string");
    CHECK(registry.load_errors().size() == cases.size());

    CHECK(error("org.test.valid").empty());
    REQUIRE(registry.plugins().contains("org.test.valid.main"));
    const App::Lua::PluginMeta& meta{registry.plugins().at("org.test.valid.main").meta()};
    CHECK(meta.title == "T");
    REQUIRE(meta.params.size() == 2);
    CHECK(meta.thumbnails.size() == 1);
    CHECK(registry.plugins().size() == 1);

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("The fields a post-processor requires are checked", "[PostProcessor]")
{
    const fs::path dir{
        fs::temp_directory_path() / fs::unique_path("post-processor-%%%%-%%%%-%%%%")
    };
    const std::string process{"\nfunction process(gcode, ctx) end\n"};
    const auto bundle = [&](const std::string& id, const std::string& script)
    {
        write_manifest(dir / id, id);
        write_file(dir / id / "main.lua", script);
    };
    const auto with = [&](const std::string& fields)
    { return "info = {id = 'main', type = 'gcode.post_processor', " + fields + "}" + process; };
    const auto param = [&](const std::string& fields)
    { return with("params = {{" + fields + "}}"); };
    const auto thumbnail = [&](const std::string& size)
    { return with("thumbnails = {{" + size + "}}"); };
    // The bundle id, its script and the reason it fails.
    const std::vector<std::tuple<std::string, std::string, std::string>> cases{
        {"org.test.no_id",
         "info = {type = 'gcode.post_processor'}" + process,
         "info.id is missing"},
        {"org.test.numeric_id",
         "info = {id = 42, type = 'gcode.post_processor'}" + process,
         "info.id must be a string, not a number"},
        {"org.test.empty_id",
         "info = {id = '', type = 'gcode.post_processor'}" + process,
         "info.id is empty"},
        {"org.test.dot_id",
         "info = {id = 'main.', type = 'gcode.post_processor'}" + process,
         "info.id 'main.' must not start or end with a dot"},
        {"org.test.leading_dot",
         "info = {id = '.main', type = 'gcode.post_processor'}" + process,
         "info.id '.main' must not start or end with a dot"},
        {"org.test.no_process",
         "info = {id = 'main', type = 'gcode.post_processor'}\n",
         "process must be a function, not a nil"},
        {"org.test.process_table",
         "info = {id = 'main', type = 'gcode.post_processor'}\nprocess = {}\n",
         "process must be a function, not a table"},
        {"org.test.callable",
         "info = {id = 'main', type = 'gcode.post_processor'}\n"
         "process = setmetatable({}, {__call = function() end})\n",
         "process must be a function, not a table"},
        {"org.test.no_name", param("type = 'string'"), "info.params[1].name is missing"},
        {"org.test.empty_name",
         param("name = '', label = 'Count', type = 'int', default = 3"),
         "info.params[1].name is empty"},
        {"org.test.no_type", param("name = 'p'"), "info.params[1].type is missing"},
        {"org.test.empty_type", param("name = 'p', type = ''"), "info.params[1].type is empty"},
        {"org.test.second_param",
         with("params = {{name = 'p', type = 'string'}, {name = 'q'}}"),
         "info.params[2].type is missing"},
        {"org.test.fraction",
         thumbnail("w = 32.5, h = 24"),
         "info.thumbnails[1].w must be an integer from 1 to 999, not 32.5"},
        {"org.test.zero",
         thumbnail("w = 32, h = 0"),
         "info.thumbnails[1].h must be an integer from 1 to 999, not 0"},
        {"org.test.negative",
         thumbnail("w = -32, h = 24"),
         "info.thumbnails[1].w must be an integer from 1 to 999, not -32"},
        {"org.test.above",
         thumbnail("w = 1000, h = 24"),
         "info.thumbnails[1].w must be an integer from 1 to 999, not 1000"},
        {"org.test.large",
         thumbnail("w = 1024, h = 768"),
         "info.thumbnails[1].w must be an integer from 1 to 999, not 1024"},
        {"org.test.huge",
         thumbnail("w = 32, h = 2147483648"),
         "info.thumbnails[1].h must be an integer from 1 to 999, not 2147483648"},
        {"org.test.infinite",
         thumbnail("w = math.huge, h = 24"),
         "info.thumbnails[1].w must be an integer from 1 to 999, not inf"},
        {"org.test.no_height", thumbnail("w = 32"), "info.thumbnails[1].h is missing"},
    };
    for (const auto& [id, script, reason] : cases) {
        bundle(id, script);
    }
    // The smallest and the largest sizes, and an integer written as a float.
    bundle(
        "org.test.valid",
        with(
            "params = {{name = 'p', type = 'string'}},\n"
            "thumbnails = {{w = 1, h = 999}, {w = 300.0, h = 300}}"
        )
    );

    App::Lua::PluginRegistry registry;
    registry.scan(dir.string(), false);
    for (const auto& [id, script, reason] : cases) {
        INFO(id);
        CHECK(
            listed_error(registry, dir / id) == "main.lua is not a valid post-processor: " + reason
        );
    }
    CHECK(registry.load_errors().size() == cases.size());

    CHECK(listed_error(registry, dir / "org.test.valid").empty());
    REQUIRE(registry.plugins().contains("org.test.valid.main"));
    const App::Lua::PluginMeta& meta{registry.plugins().at("org.test.valid.main").meta()};
    REQUIRE(meta.params.size() == 1);
    CHECK(meta.params.front().label == "p");
    REQUIRE(meta.thumbnails.size() == 2);
    CHECK(meta.thumbnails[0] == Domain::Size{1, 999});
    CHECK(meta.thumbnails[1] == Domain::Size{300, 300});
    CHECK(registry.plugins().size() == 1);
    CHECK(App::Lua::installed_bundles(registry).size() == cases.size() + 1);

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
}
