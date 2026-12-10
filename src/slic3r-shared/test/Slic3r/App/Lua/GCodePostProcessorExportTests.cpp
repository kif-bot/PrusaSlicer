#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "GCodePostProcessorTestUtils.hpp"

#include "Slic3r/Biz/ResultExport/PluginStore.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Test::PostProcessors;
using Biz::ResultExport::GCodeExportHookInput;
using Biz::ResultExport::GCodeExportHookResult;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::EndsWith;

namespace {

// A temporary directory for the stores.
struct StoreDirectory
{
    StoreDirectory() :
        path(fs::temp_directory_path() / fs::unique_path("plugin-store-%%%%-%%%%-%%%%"))
    {}

    ~StoreDirectory()
    {
        boost::system::error_code ec;
        fs::remove_all(path, ec);
    }

    fs::path path;
};

struct Export
{
    std::string target{"file"};
    std::string output_name{"part.gcode"};
    std::string output_extension{".gcode"};
    bool binary{false};
    GCodePostProcessorLimits limits;
    std::function<bool()> is_canceled;
};

// Runs the on_export() entry points of a plan on the body of `input` as the exported G-code.
GCodeExportHookResult run_on_export(
    const Domain::PostProcessPlan& plan,
    const fs::path& store_directory,
    const Export& options = {},
    const Input& input    = {}
)
{
    auto context = std::make_shared<
        GCode::PostProcessExportContext>(GCode::PostProcessExportContext{
        .plan         = plan,
        .config       = input.config,
        .stats        = input.stats,
        .layer_times  = {50.f, 70.f},
        .input        = std::make_shared<const LineView>(make_body()),
        .thumbnails   = input.thumbnails,
        .slicing_id   = {.bed_instance_id = 2},
        .plate_name   = "Plate 3",
        .slicing_time = 1700000000,
    });
    const GCodeExportHookInput hook_input{
        .context          = std::move(context),
        .gcode            = std::make_shared<const LineView>(make_body()),
        .target           = options.target,
        .output_name      = options.output_name,
        .output_extension = options.output_extension,
        .binary           = options.binary,
        .timestamp        = "2026-12-08T10:20:30+01:00",
    };
    const GCodePostProcessorRunner runner{options.limits, store_directory};
    return runner.run_on_export(hook_input, options.is_canceled);
}

// A post-processor that keeps its input and has the given on_export() body.
ScriptPlugin on_export_plugin(const std::string& body)
{
    return ScriptPlugin{
        "ctx.output:keep_range(1, gcode:count())",
        ScriptPlugin::Options{.epilogue = "function on_export(info, ctx)\n" + body + "\nend\n"}
    };
}

// The plan of a plugin twice.
Domain::PostProcessPlan twice(const ScriptPlugin& plugin)
{
    Domain::PostProcessPlan plan{plugin.plan};
    plan.entries.push_back(plan.entries.front());
    return plan;
}

const std::string PLUGIN{"org.test.script.main"};

} // namespace

TEST_CASE("on_export() reads the export", "[PostProcessor]")
{
    StoreDirectory store;
    const ScriptPlugin plugin{on_export_plugin(
        "ctx.log.warn(table.concat({info.target, info.output_name, tostring(info.binary),"
        " info.timestamp, info.gcode:count(), tostring(info.gcode:line(1)), type(ctx.output),"
        " type(ctx.header), type(ctx.store), ctx.plate.name, ctx.plugin.id, #ctx.stats.layer_times,"
        " type(geom), type(image)}, ' '))"
    )};
    const GCodeExportHookResult result{run_on_export(
        plugin.plan,
        store.path,
        {.target           = "removable_media",
         .output_name      = "part.bgcode",
         .output_extension = ".bgcode",
         .binary           = true}
    )};
    CHECK_FALSE(result.error);
    CHECK_FALSE(result.canceled);
    CHECK(result.output_name == "part.bgcode");
    REQUIRE(result.warnings.size() == 1);
    CHECK(
        result.warnings[0]
        == PLUGIN
            + ": removable_media part.bgcode true 2026-12-08T10:20:30+01:00 13 G90 nil nil table"
              " Plate 3 org.test.script.main 2 table table"
    );
}

TEST_CASE("A plugin without on_export() does not change the export", "[PostProcessor]")
{
    StoreDirectory store;
    Plugins plugins;
    const GCodeExportHookResult result{
        run_on_export(resolve(plugins, {entry("identity"), entry("edit")}), store.path)
    };
    CHECK_FALSE(result.error);
    CHECK(result.output_name == "part.gcode");
    CHECK(result.warnings.empty());
}

TEST_CASE("info:set_output_name() renames the output", "[PostProcessor]")
{
    StoreDirectory store;
    SECTION("a name without the extension gets it")
    {
        const ScriptPlugin plugin{on_export_plugin("info:set_output_name('renamed')")};
        CHECK(run_on_export(plugin.plan, store.path).output_name == "renamed.gcode");
    }
    SECTION("a name with the extension in any case keeps it")
    {
        const ScriptPlugin plugin{on_export_plugin("info:set_output_name('Renamed.GCODE')")};
        CHECK(run_on_export(plugin.plan, store.path).output_name == "Renamed.GCODE");
    }
    SECTION("a name with another extension gets the extension of the format")
    {
        const ScriptPlugin plugin{on_export_plugin("info:set_output_name('part.gcode')")};
        CHECK(
            run_on_export(
                plugin.plan,
                store.path,
                {.output_name = "part.bgcode", .output_extension = ".bgcode"}
            )
                .output_name
            == "part.gcode.bgcode"
        );
    }
    SECTION("a name which is not ASCII")
    {
        const ScriptPlugin plugin{on_export_plugin(
            "info:set_output_name('d\xc3\xadl \xc5\xa1\xc4\x8d\xc5\x99 \xe6\xa8\xa1\xe5\x9e\x8b')"
        )};
        CHECK(
            run_on_export(plugin.plan, store.path).output_name
            == "d\xc3\xadl \xc5\xa1\xc4\x8d\xc5\x99 \xe6\xa8\xa1\xe5\x9e\x8b.gcode"
        );
    }
    SECTION("the next post-processor sees the new name")
    {
        const ScriptPlugin plugin{on_export_plugin(
            "local returned = info:set_output_name(info.output_name:gsub('%.gcode$', '') .. '_x')\n"
            "ctx.log.warn(returned)"
        )};
        const GCodeExportHookResult result{run_on_export(twice(plugin), store.path)};
        CHECK(result.output_name == "part_x_x.gcode");
        CHECK(
            result.warnings
            == std::vector<std::string>{PLUGIN + ": part_x.gcode", PLUGIN + ": part_x_x.gcode"}
        );
    }
}

TEST_CASE("info:set_output_name() rejects unsafe names", "[PostProcessor]")
{
    StoreDirectory store;
    const auto rejected = [&store](const std::string& name)
    {
        const ScriptPlugin plugin{
            on_export_plugin(
                "local ok, error = pcall(info.set_output_name, info, "
                + name
                + ")\n"
                  "ctx.log.warn(tostring(ok) .. ' ' .. info.output_name .. ' ' .. tostring(error))"
            )
        };
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path)};
        REQUIRE(result.warnings.size() == 1);
        CHECK_THAT(result.warnings[0], ContainsSubstring("false part.gcode"));
        CHECK(result.output_name == "part.gcode");
        return result.warnings[0];
    };
    CHECK_THAT(rejected("''"), ContainsSubstring("The output name is empty"));
    CHECK_THAT(rejected("'../x'"), ContainsSubstring("contains the character '/'"));
    CHECK_THAT(rejected("'..\\\\x'"), ContainsSubstring("contains the character '\\'"));
    CHECK_THAT(rejected("'a..b'"), ContainsSubstring("contains '..'"));
    CHECK_THAT(rejected("'C:x'"), ContainsSubstring("contains the character ':'"));
    CHECK_THAT(rejected("'a*b'"), ContainsSubstring("contains the character '*'"));
    CHECK_THAT(rejected("'a\\nb'"), ContainsSubstring("control character"));
    CHECK_THAT(rejected("'\\xff\\xfe'"), ContainsSubstring("not valid UTF-8"));
    // An overlong encoding of '/'.
    CHECK_THAT(rejected("'a\\xc0\\xafb'"), ContainsSubstring("not valid UTF-8"));
    CHECK_THAT(rejected("'.hidden'"), ContainsSubstring("starts with a dot"));
    CHECK_THAT(rejected("'name.'"), ContainsSubstring("ends with a dot or a space"));
    CHECK_THAT(rejected("'.gcode'"), ContainsSubstring("starts with a dot"));
    CHECK_THAT(rejected("'nul'"), ContainsSubstring("reserved device name"));
    CHECK_THAT(rejected("'COM1.gcode'"), ContainsSubstring("reserved device name"));
    CHECK_THAT(rejected("string.rep('x', 250)"), ContainsSubstring("longer than 255 bytes"));
    // A huge name is refused before it is copied.
    CHECK_THAT(rejected("string.rep('x', 64 << 20)"), ContainsSubstring("longer than 255 bytes"));
    CHECK_THAT(rejected("42"), ContainsSubstring("must be a string"));
}

TEST_CASE("on_export() warns, fails and aborts", "[PostProcessor]")
{
    StoreDirectory store;
    SECTION("warnings carry the id of the post-processor")
    {
        const ScriptPlugin plugin{
            on_export_plugin("ctx.log.warn('careful')\nctx.log.error('more careful')")
        };
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path)};
        CHECK_FALSE(result.error);
        CHECK(
            result.warnings
            == std::vector<std::string>{PLUGIN + ": careful", PLUGIN + ": more careful"}
        );
    }
    SECTION("ctx.fail() aborts the export, also inside pcall")
    {
        const ScriptPlugin plugin{on_export_plugin(
            "info:set_output_name('other')\npcall(ctx.fail, 'The printer is busy')"
        )};
        const GCodeExportHookResult result{run_on_export(twice(plugin), store.path)};
        REQUIRE(result.error);
        CHECK_THAT(*result.error, ContainsSubstring(PLUGIN));
        CHECK_THAT(*result.error, EndsWith("The printer is busy"));
        CHECK_FALSE(result.canceled);
    }
    SECTION("an error aborts the export with its location")
    {
        const ScriptPlugin plugin{on_export_plugin("error('broken')")};
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path)};
        REQUIRE(result.error);
        CHECK_THAT(*result.error, ContainsSubstring(PLUGIN + " main.lua:"));
        CHECK_THAT(*result.error, EndsWith("broken"));
    }
    SECTION("the G-code is read-only")
    {
        const ScriptPlugin plugin{on_export_plugin("info.gcode.count = nil")};
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path)};
        REQUIRE(result.error);
        CHECK_THAT(*result.error, ContainsSubstring("read-only"));
    }
    SECTION("on_export which is not a function")
    {
        const ScriptPlugin plugin{
            "ctx.output:keep_range(1, gcode:count())",
            ScriptPlugin::Options{.epilogue = "on_export = 42\n"}
        };
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path)};
        REQUIRE(result.error);
        CHECK_THAT(*result.error, ContainsSubstring("on_export is not a function"));
    }
}

TEST_CASE("The limits of on_export()", "[PostProcessor]")
{
    StoreDirectory store;
    SECTION("the time limit")
    {
        const ScriptPlugin plugin{on_export_plugin("pcall(function() while true do end end)")};
        Export options;
        options.limits.export_timeout = std::chrono::seconds{1};
        const auto start{std::chrono::steady_clock::now()};
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path, options)};
        CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
        REQUIRE(result.error);
        CHECK_THAT(
            *result.error,
            ContainsSubstring("on_export() ran longer than the limit of 1 s")
        );
    }
    SECTION("canceling")
    {
        const ScriptPlugin plugin{on_export_plugin("while true do end")};
        std::atomic<int> calls{0};
        Export options;
        options.is_canceled = [&calls] { return ++calls > 3; };
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path, options)};
        CHECK(result.canceled);
        CHECK_FALSE(result.error);
    }
    SECTION("the memory limit")
    {
        const ScriptPlugin plugin{on_export_plugin("local t = {}\nfor i = 1, 1e8 do t[i] = i end")};
        Export options;
        options.limits.memory_limit = 8 * GCodePostProcessorLimits::MIB;
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path, options)};
        REQUIRE(result.error);
        CHECK_THAT(*result.error, ContainsSubstring("more memory than the limit of 8 MiB"));
    }
    SECTION("the preferences")
    {
        CHECK(
            App::Lua::limits_from_preferences(-1, -1, -1, -1).export_timeout_or_default()
            == std::chrono::seconds{10}
        );
        CHECK(
            App::Lua::limits_from_preferences(-1, -1, -1, 3).export_timeout_or_default()
            == std::chrono::seconds{3}
        );
        CHECK(
            App::Lua::limits_from_preferences(-1, -1, -1, 0).export_timeout
            == std::chrono::seconds{0}
        );
    }
}

TEST_CASE("ctx.store keeps values between exports", "[PostProcessor]")
{
    StoreDirectory store;
    const ScriptPlugin counter{on_export_plugin(
        "local n = (ctx.store:get('count') or 0) + 1\n"
        "ctx.store:set('count', n)\n"
        "info:set_output_name(string.format('part_%03d', n))"
    )};
    CHECK(run_on_export(counter.plan, store.path).output_name == "part_001.gcode");
    CHECK(run_on_export(counter.plan, store.path).output_name == "part_002.gcode");
    CHECK(run_on_export(counter.plan, store.path).output_name == "part_003.gcode");
    // The store of the bundle is a file of its own.
    CHECK(fs::exists(Biz::ResultExport::plugin_store_path(store.path, "org.test.script")));

    SECTION("the types of the values")
    {
        const ScriptPlugin types{on_export_plugin(
            "ctx.store:set('i', 3)\nctx.store:set('f', 2.5)\nctx.store:set('b', false)\n"
            "ctx.store:set('s', 'text')\nctx.store:set('count', nil)"
        )};
        REQUIRE_FALSE(run_on_export(types.plan, store.path).error);
        const ScriptPlugin read{on_export_plugin(
            "ctx.log.warn(table.concat({math.type(ctx.store:get('i')), math.type(ctx.store:get('f')),"
            " tostring(ctx.store:get('b')), ctx.store:get('s'), tostring(ctx.store:get('count')),"
            " tostring(ctx.store:get('missing'))}, ' '))"
        )};
        const GCodeExportHookResult result{run_on_export(read.plan, store.path)};
        CHECK(
            result.warnings
            == std::vector<std::string>{PLUGIN + ": integer float false text nil nil"}
        );
    }
    SECTION("a failed export changes nothing")
    {
        const ScriptPlugin failing{on_export_plugin("ctx.store:set('count', 100)\nctx.fail('no')")};
        REQUIRE(run_on_export(failing.plan, store.path).error);
        CHECK(run_on_export(counter.plan, store.path).output_name == "part_004.gcode");
    }
    SECTION("a canceled export changes nothing")
    {
        const ScriptPlugin looping{
            on_export_plugin("ctx.store:set('count', 100)\nwhile true do end")
        };
        std::atomic<int> calls{0};
        Export options;
        options.is_canceled = [&calls] { return ++calls > 3; };
        REQUIRE(run_on_export(looping.plan, store.path, options).canceled);
        CHECK(run_on_export(counter.plan, store.path).output_name == "part_004.gcode");
    }
    SECTION("a cancellation after the last entry point changes nothing")
    {
        // The entry point does not read the store, so it runs the same in any store. Counted in
        // a run that is not canceled, the last poll of the cancellation is the check after the
        // last entry point, right before the commit.
        const ScriptPlugin setting{on_export_plugin("ctx.store:set('count', 100)")};
        int polls{0};
        {
            StoreDirectory other;
            Export counting;
            counting.is_canceled = [&polls]
            {
                ++polls;
                return false;
            };
            REQUIRE_FALSE(run_on_export(setting.plan, other.path, counting).canceled);
        }
        REQUIRE(polls > 0);
        // A failing run stops before the check after the last entry point: one poll fewer. Without
        // that check, the last poll would be the one after on_export(), and this test would not
        // notice its removal.
        int failed_polls{0};
        {
            const ScriptPlugin failing{
                on_export_plugin("ctx.store:set('count', 100)\nctx.fail('no')")
            };
            StoreDirectory other;
            Export counting;
            counting.is_canceled = [&failed_polls]
            {
                ++failed_polls;
                return false;
            };
            REQUIRE(run_on_export(failing.plan, other.path, counting).error);
        }
        REQUIRE(polls == failed_polls + 1);
        int calls{0};
        Export options;
        options.is_canceled = [&calls, polls] { return ++calls >= polls; };
        const GCodeExportHookResult result{run_on_export(setting.plan, store.path, options)};
        CHECK(result.canceled);
        CHECK_FALSE(result.error);
        // Canceled by the last poll only: the entry point ran to its end.
        CHECK(calls == polls);
        CHECK(run_on_export(counter.plan, store.path).output_name == "part_004.gcode");
    }
}

TEST_CASE("The limits of ctx.store", "[PostProcessor]")
{
    StoreDirectory store;
    const auto warning = [&store](const std::string& code)
    {
        const ScriptPlugin plugin{on_export_plugin(
            "local ok, error = pcall(function() " + code + " end)\nctx.log.warn(tostring(error))"
        )};
        const GCodeExportHookResult result{run_on_export(plugin.plan, store.path)};
        REQUIRE(result.warnings.size() == 1);
        return result.warnings[0];
    };
    CHECK_THAT(
        warning("ctx.store:set('big', string.rep('x', 70000))"),
        ContainsSubstring("exceed its limit of 64 KiB")
    );
    CHECK_THAT(
        warning("for i = 1, 100 do ctx.store:set('k' .. i, string.rep('x', 1000)) end"),
        ContainsSubstring("exceed its limit of 64 KiB")
    );
    CHECK_THAT(
        warning("ctx.store:set('t', {})"),
        ContainsSubstring("must be a string, a number, a boolean or nil")
    );
    CHECK_THAT(warning("ctx.store:set('n', 0/0)"), ContainsSubstring("must be finite"));
    CHECK_THAT(warning("ctx.store:set('', 1)"), ContainsSubstring("non-empty string"));
    CHECK_THAT(warning("ctx.store:set('s', '\\xff')"), ContainsSubstring("UTF-8"));
    CHECK_THAT(warning("ctx.store:get(1)"), ContainsSubstring("must be a string"));
    // Too long keys and values are refused before they are copied.
    CHECK_THAT(
        warning("ctx.store:set(string.rep('k', 2000), 1)"),
        ContainsSubstring("at most 1024 bytes")
    );
    CHECK_THAT(
        warning("ctx.store:set('k', string.rep('x', 64 << 20))"),
        ContainsSubstring("exceed its limit of 64 KiB")
    );
    CHECK_THAT(warning("error(tostring(ctx.store:get(string.rep('k', 2000))))"), EndsWith("nil"));
    // The values that fit stay, the store is still usable.
    CHECK_THAT(
        warning("ctx.store:set('a', 1)\nerror(tostring(ctx.store:get('a')))"),
        EndsWith("1")
    );
}

TEST_CASE("ctx.store is only available to on_export()", "[PostProcessor]")
{
    CHECK(written("type(ctx.store)") == "nil");

    // Without a store directory.
    const ScriptPlugin plugin{on_export_plugin("ctx.store:get('x')")};
    const GCodeExportHookResult result{run_on_export(plugin.plan, fs::path{})};
    REQUIRE(result.error);
    CHECK_THAT(*result.error, ContainsSubstring("not available"));
}

TEST_CASE("Concurrent exports use a store one after the other", "[PostProcessor]")
{
    StoreDirectory store;
    const ScriptPlugin counter{on_export_plugin(
        "local n = ctx.store:get('count') or 0\n"
        "for i = 1, 1000 do end\n"
        "ctx.store:set('count', n + 1)"
    )};
    constexpr int threads{4};
    constexpr int runs{10};
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t) {
        workers.emplace_back(
            [&]
            {
                for (int i = 0; i < runs; ++i) {
                    if (run_on_export(counter.plan, store.path).error) {
                        ++failures;
                    }
                }
            }
        );
    }
    for (std::thread& worker : workers) {
        worker.join();
    }
    CHECK(failures == 0);
    const ScriptPlugin read{on_export_plugin("ctx.log.warn(tostring(ctx.store:get('count')))")};
    CHECK(
        run_on_export(read.plan, store.path).warnings
        == std::vector<std::string>{PLUGIN + ": " + std::to_string(threads * runs)}
    );
}
