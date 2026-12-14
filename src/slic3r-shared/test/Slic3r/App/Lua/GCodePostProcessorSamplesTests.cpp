#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "GCodePostProcessorTestUtils.hpp"

#include "Slic3r/Biz/ResultExport/IGCodeExportHook.hpp"
#include "Slic3r/Biz/libpgcode/ModalState.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/GCodeFlavor.hpp"
#include "Slic3r/Domain/Image.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

#include <fmt/format.h>

#include <cmath>
#include <numbers>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

// The sample post-processors shipped in resources/lua/com.prusa3d.slicer.postprocessors (spec
// E06, 14.1), each run by the runner on a small body built here, with its whole output checked.

using namespace Slic3r;
using namespace Slic3r::Test::PostProcessors;
using Catch::Matchers::StartsWith;

namespace {

const std::string SAMPLES{"com.prusa3d.slicer.postprocessors"};

const std::vector<std::string> SAMPLE_IDS{
    "arc_fitting",
    "brick_layers",
    "change_at_z",
    "feature_fan_acceleration",
    "label_objects",
    "pause_at_height",
    "progress_lcd",
    "rename_counter",
    "search_replace",
    "vendor_thumbnail",
};

/**
 * @brief The shipped bundle of the samples, scanned like the shipped bundles of the app.
 */
struct Samples
{
    Samples()
    {
        registry.scan_bundle((fs::path{TEST_RESOURCES_DIR} / "lua" / SAMPLES).string(), true);
        resolver.update(registry);
    }

    Domain::PostProcessPlan
    plan(const std::string& id, const Domain::PostProcessorParams& params = {}) const
    {
        Domain::Preset::HwPrinterConfig hw_config;
        hw_config.model = {.model = "COREONE", .base_model = "COREONE"};
        Domain::PostProcessPlan plan{
            resolver.resolve({entry(SAMPLES + "." + id, params)}, {}, hw_config)
        };
        REQUIRE(plan.errors.empty());
        return plan;
    }

    App::Lua::PluginRegistry registry;
    PostProcessPlanResolver resolver;
};

// The context of a line of a layer.
LineContext layer(
    const int32_t index,
    const float z,
    const GCodeExtrusionRole role = GCodeExtrusionRole::ExternalPerimeter,
    const int32_t object          = 0,
    const int16_t depth           = -1
)
{
    return LineContext{
        .layer           = index,
        .z               = z,
        .role            = role,
        .object          = object,
        .tool            = 0,
        .perimeter_depth = depth,
    };
}

const LineContext END{.source = LineSource::EndGCode};

/**
 * @brief A body with line contexts: the move kinds of the lines are derived from their text, as
 * the G-code generator derives them.
 */
struct Body
{
    Body& add(const LineContext& context, std::initializer_list<std::string> texts)
    {
        for (const std::string& text : texts) {
            lines.emplace_back(text, context);
        }
        return *this;
    }

    LineView view() const
    {
        std::string text;
        auto table = std::make_shared<LineContextTable>();
        std::vector<uint32_t> ids;
        Biz::libpgcode::ModalStateScanner scanner;
        for (const auto& [line, context] : lines) {
            const Biz::libpgcode::GCodeWords words{Biz::libpgcode::parse_gcode_words(line)};
            LineContext c{context};
            c.kind = Biz::libpgcode::derive_move_kind(words, scanner.state(), scanner.in_wipe());
            scanner.apply(words);
            ids.push_back(table->intern(c));
            text += line + "\n";
        }
        LineView body{std::move(text)};
        body.set_contexts(std::move(table), std::move(ids));
        body.set_objects(objects);
        return body;
    }

    std::vector<std::pair<std::string, LineContext>> lines;
    std::vector<Biz::libpgcode::ObjectInfo> objects{Biz::libpgcode::ObjectInfo{
        .id       = 0,
        .name     = "cube",
        .instance = 0,
        .bbox     = Domain::BoundingBox3d{{0., 0., 0.}, {20., 20., 1.}},
    }};
};

std::string lines_text(std::initializer_list<std::string> lines)
{
    std::string text;
    for (const std::string& line : lines) {
        text += line + "\n";
    }
    return text;
}

std::string text_of(const LineView& gcode)
{
    return std::string{gcode.str()};
}

std::vector<std::string> warnings_of(const GCode::PostProcessOutput& output)
{
    std::vector<std::string> messages;
    for (const Biz::Slicing::Warning& warning : output.warnings) {
        const auto* payload{
            std::get_if<Biz::Slicing::PostProcessorWarningPayload>(&warning.payload)
        };
        REQUIRE(payload != nullptr);
        messages.push_back(payload->message);
    }
    return messages;
}

// The configuration of a plate with changes of the defaults.
Domain::ConfigView config_with(const std::function<void(Domain::ConfigPackFDM&)>& change)
{
    Domain::ConfigPackFDM pack;
    change(pack);
    Domain::Preset::HwPrinterConfig hw_config;
    hw_config.technology = Domain::PrinterTechnology::FFF;
    hw_config.tool_count = 1;
    hw_config.tools = {1, Domain::Preset::HwToolConfig{.features = {{"nozzle_diameter", 0.4}}}};
    Domain::ConfigView config{
        std::make_shared<const Domain::FullConfigFDM>(pack, std::vector<unsigned>{0}, hw_config),
        {}
    };
    config.finalize();
    return config;
}

} // namespace

TEST_CASE("The sample post-processors are shipped in one bundle", "[PostProcessor][samples]")
{
    const Samples samples;
    CHECK(samples.registry.load_errors().empty());
    REQUIRE(samples.registry.plugin_bundles().size() == 1);
    const App::Lua::PluginBundle& bundle{samples.registry.plugin_bundles().front()};
    CHECK(bundle.meta().id == SAMPLES);
    CHECK(bundle.load_error().empty());

    // Every top-level file is a post-processor, the module in common/ is not.
    std::vector<std::string> ids;
    for (const auto& [id, plugin] : samples.registry.plugins()) {
        CHECK(plugin.meta().type == App::Lua::PluginType::GCodePostProcessor);
        ids.push_back(id);
    }
    std::vector<std::string> expected;
    for (const std::string& id : SAMPLE_IDS) {
        expected.push_back(SAMPLES + "." + id);
    }
    CHECK(ids == expected);
}

TEST_CASE("Sample: pause at height", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    input.body =
        Body{}
            .add(start_context(), {"M83", "G1 Z0.2 F720"})
            .add(layer(0, 0.2f), {";LAYER_CHANGE", ";Z:0.2", "G1 X10 Y10 F9000"})
            .add(layer(0, 0.2f), {"G1 X20 Y10 E1 F1800"})
            .add(layer(1, 0.4f), {";LAYER_CHANGE", ";Z:0.4", "G1 Z0.4", "G1 X10 Y10"})
            .add(layer(1, 0.4f), {"G1 X20 Y10 E1"})
            .add(layer(2, 0.6f), {";LAYER_CHANGE", ";Z:0.6", "G1 Z0.6", "G1 X20 Y20 E1"})
            .add(END, {"M107"})
            .view();

    SECTION("before the first extrusion of the first layer above the height")
    {
        const RunResult result{run(
            samples.plan(
                "pause_at_height",
                {{"height", 0.3}, {"message", std::string{"Before layer {layer_num}"}}}
            ),
            input
        )};
        CHECK(
            text_of(result.output.body)
            == lines_text({
                "M83",
                "G1 Z0.2 F720",
                ";LAYER_CHANGE",
                ";Z:0.2",
                "G1 X10 Y10 F9000",
                "G1 X20 Y10 E1 F1800",
                ";LAYER_CHANGE",
                ";Z:0.4",
                "G1 Z0.4",
                "G1 X10 Y10",
                ";PAUSE_PRINT",
                ";PAUSE_PRINT_MESSAGE:Before layer 1",
                "M117 Before layer 1",
                "M601",
                "G1 X20 Y10 E1",
                ";LAYER_CHANGE",
                ";Z:0.6",
                "G1 Z0.6",
                "G1 X20 Y20 E1",
                "M107",
            })
        );
        CHECK(result.output.warnings.empty());
    }
    SECTION("the default message names the height")
    {
        const RunResult result{run(samples.plan("pause_at_height", {{"height", 0.3}}), input)};
        CHECK(text_of(result.output.body).find("M117 Paused at 0.4 mm\n") != std::string::npos);
    }
    SECTION("a print below the height is not paused")
    {
        const RunResult result{run(samples.plan("pause_at_height", {{"height", 10.}}), input)};
        CHECK(text_of(result.output.body) == text_of(input.body));
        CHECK(
            warnings_of(result.output)
            == std::vector<std::string>{"No layer is above 10 mm, the print is not paused."}
        );
    }
    SECTION("an invalid height fails")
    {
        CHECK(
            run_error(samples.plan("pause_at_height", {{"height", -1.}}), input).message
            == "The parameter height must be from 0 to 10000, not -1.0."
        );
    }
    SECTION("an invalid message fails")
    {
        CHECK_THAT(
            run_error(
                samples.plan("pause_at_height", {{"height", 0.3}, {"message", std::string{"{x"}}}),
                input
            )
                .message,
            StartsWith("The template \"{x\" is not valid: ")
        );
    }
}

TEST_CASE("Sample: change at Z", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    input.body =
        Body{}
            .add(start_context(), {"M83", "M104 S215", "G1 Z0.2 F720"})
            .add(layer(0, 0.2f), {";LAYER_CHANGE", "G1 X10 Y10 E1"})
            .add(layer(1, 0.4f), {";LAYER_CHANGE", "G1 Z0.4", "M104 S210"})
            .add(layer(1, 0.4f), {"G1 X20 Y10 E1"})
            .add(layer(2, 0.6f), {";LAYER_CHANGE", "G1 Z0.6", "M109 S205"})
            .add(layer(2, 0.6f), {"G1 X20 Y20 E1"})
            .add(layer(3, 0.8f), {";LAYER_CHANGE", "G1 Z0.8", "G1 X10 Y20 E1"})
            .add(END, {"M104 S0"})
            .view();
    const Domain::PostProcessorParams tower{
        {"start_height", 0.3},
        {"step_height", 0.4},
        {"temperature", 230},
        {"temperature_step", -10},
        {"speed", 90},
        {"speed_step", 10},
    };

    SECTION("each step sets its values, the sliced temperatures within the steps are rewritten")
    {
        const RunResult result{run(samples.plan("change_at_z", tower), input)};
        CHECK(
            text_of(result.output.body)
            == lines_text({
                "M83",
                "M104 S215",
                "G1 Z0.2 F720",
                ";LAYER_CHANGE",
                "G1 X10 Y10 E1",
                ";LAYER_CHANGE",
                "G1 Z0.4",
                "M104 S210",
                "M104 S230",
                "M220 S90",
                "G1 X20 Y10 E1",
                ";LAYER_CHANGE",
                "G1 Z0.6",
                "M109 S230",
                "G1 X20 Y20 E1",
                ";LAYER_CHANGE",
                "G1 Z0.8",
                "M104 S220",
                "M220 S100",
                "G1 X10 Y20 E1",
                // The end G-code switches the heater off.
                "M104 S0",
            })
        );
    }
    SECTION("nothing to change fails")
    {
        CHECK(
            run_error(samples.plan("change_at_z"), input).message == "Set a temperature or a speed."
        );
    }
    SECTION("a step outside the limits fails")
    {
        Domain::PostProcessorParams params{tower};
        params["temperature"]      = 120;
        params["temperature_step"] = -30;
        CHECK(
            run_error(samples.plan("change_at_z", params), input).message
            == "Step 1 would print at 90 °C, outside 100 to 450 °C."
        );
    }
}

TEST_CASE("Sample: search and replace", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    input.body =
        Body{}
            .add(start_context(), {"M83"})
            .add(layer(0, 0.2f), {";TYPE:External perimeter", "G1 X10 Y10 E1 ; wall"})
            .add(layer(0, 0.2f), {"M106 S255"})
            .add(END, {"M107"})
            .view();
    const auto replace =
        [&](const std::string& search, const std::string& replacement, bool pattern)
    {
        return run(
            samples.plan(
                "search_replace",
                {{"search", search}, {"replace", replacement}, {"pattern", pattern}}
            ),
            input
        );
    };

    SECTION("plain text, magic characters included")
    {
        const RunResult result{replace("E1 ; wall", "E1.5 ;(wall)%", false)};
        CHECK(
            text_of(result.output.body)
            == lines_text(
                {"M83", ";TYPE:External perimeter", "G1 X10 Y10 E1.5 ;(wall)%", "M106 S255", "M107"}
            )
        );
        // The new line keeps the context of the replaced one.
        CHECK(result.output.body.context(2).role == GCodeExtrusionRole::ExternalPerimeter);
    }
    SECTION("a Lua pattern with captures and a line break")
    {
        const RunResult result{replace("^M106 S(%d+)$", "M106 S%1\\nM117 Fan %1", true)};
        CHECK(
            text_of(result.output.body)
            == lines_text(
                {"M83",
                 ";TYPE:External perimeter",
                 "G1 X10 Y10 E1 ; wall",
                 "M106 S255",
                 "M117 Fan 255",
                 "M107"}
            )
        );
    }
    SECTION("a line replaced by nothing is removed")
    {
        const RunResult result{replace("^M107$", "", true)};
        CHECK(
            text_of(result.output.body)
            == lines_text({"M83", ";TYPE:External perimeter", "G1 X10 Y10 E1 ; wall", "M106 S255"})
        );
    }
    SECTION("the reserved tags are not changed")
    {
        const RunResult result{replace("External", "Internal", false)};
        CHECK(text_of(result.output.body) == text_of(input.body));
        CHECK(
            warnings_of(result.output)
            == std::vector<std::string>{"\"External\" was not found in the G-code."}
        );
    }
    SECTION("an invalid pattern fails")
    {
        CHECK_THAT(
            run_error(
                samples.plan("search_replace", {{"search", std::string{"("}}, {"pattern", true}}),
                input
            )
                .message,
            StartsWith("The search text is not a valid Lua pattern: ")
        );
    }
}

TEST_CASE("Sample: fan and acceleration per feature", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    input.config = config_with(
        [](Domain::ConfigPackFDM& pack)
        { pack.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfMarlinFirmware); }
    );
    const LineContext perimeter{layer(0, 0.2f, GCodeExtrusionRole::Perimeter)};
    const LineContext bridge{layer(0, 0.2f, GCodeExtrusionRole::BridgeInfill)};
    input.body =
        Body{}
            .add(start_context(), {"M83", "M204 P1000", "M106 S100"})
            .add(perimeter, {"G1 X10 Y10 E1"})
            .add(bridge, {"G1 X20 Y10 F9000", "G1 X30 Y10 E1", "M106 S255", "G1 X30 Y20 E1"})
            .add(perimeter, {"G1 X10 Y20 E1"})
            .add(END, {"M107"})
            .view();

    SECTION("set in the feature, restored after it")
    {
        const RunResult result{run(
            samples.plan(
                "feature_fan_acceleration",
                {{"role", std::string{"Bridge infill"}}, {"fan", 50}, {"acceleration", 500}}
            ),
            input
        )};
        CHECK(
            text_of(result.output.body)
            == lines_text({
                "M83",
                "M204 P1000",
                "M106 S100",
                "G1 X10 Y10 E1",
                "G1 X20 Y10 F9000",
                "M106 S128",
                "M204 P500",
                "G1 X30 Y10 E1",
                // The fan of the sliced G-code within the feature is restored after it.
                "G1 X30 Y20 E1",
                "M106 S255",
                "M204 P1000",
                "G1 X10 Y20 E1",
                "M107",
            })
        );
    }
    SECTION("a feature the G-code does not have")
    {
        const RunResult result{run(
            samples
                .plan("feature_fan_acceleration", {{"role", std::string{"Ironing"}}, {"fan", 0}}),
            input
        )};
        CHECK(text_of(result.output.body) == text_of(input.body));
        CHECK(warnings_of(result.output) == std::vector<std::string>{"The G-code has no Ironing."});
    }
    SECTION("nothing to change fails")
    {
        CHECK(
            run_error(samples.plan("feature_fan_acceleration"), input).message
            == "Set a fan speed or an acceleration."
        );
    }
}

TEST_CASE("Sample: progress on LCD", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    input.body =
        Body{}
            .add(start_context(), {"M83"})
            .add(layer(0, 0.2f), {";LAYER_CHANGE", ";Z:0.2", ";HEIGHT:0.2", "G1 Z0.2"})
            .add(layer(0, 0.2f), {"G1 X10 Y10 E1"})
            .add(layer(1, 0.4f), {";LAYER_CHANGE", ";Z:0.4", ";HEIGHT:0.2", "G1 Z0.4"})
            .add(layer(1, 0.4f), {"G1 X20 Y10 E1"})
            .add(END, {"M107"})
            .view();

    SECTION("every layer, from the layer times of the statistics (50 s and 70 s)")
    {
        const RunResult result{run(samples.plan("progress_lcd"), input)};
        CHECK(
            text_of(result.output.body)
            == lines_text({
                "M83",
                ";LAYER_CHANGE",
                ";Z:0.2",
                ";HEIGHT:0.2",
                "M117 0% L1/2 2m00s",
                "G1 Z0.2",
                "G1 X10 Y10 E1",
                ";LAYER_CHANGE",
                ";Z:0.4",
                ";HEIGHT:0.2",
                "M117 41% L2/2 1m10s",
                "G1 Z0.4",
                "G1 X20 Y10 E1",
                "M107",
            })
        );
        CHECK(result.output.warnings.empty());
    }
    SECTION("every second layer, with a message of its own")
    {
        const RunResult result{run(
            samples.plan(
                "progress_lcd",
                {{"every", 2},
                 {"message", std::string{"Layer {progress_layer}; {progress_percent}%"}}}
            ),
            input
        )};
        const std::string text{text_of(result.output.body)};
        CHECK(text.find("M117 Layer 1, 0%\n") != std::string::npos);
        CHECK(text.find("M117 Layer 2") == std::string::npos);
    }
}

TEST_CASE("Sample: label objects", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    Body body;
    body.objects = {
        Biz::libpgcode::ObjectInfo{
            .id       = 0,
            .name     = "cube",
            .instance = 0,
            .bbox     = Domain::BoundingBox3d{{0., 0., 0.}, {20., 20., 0.4}},
        },
        Biz::libpgcode::ObjectInfo{
            .id       = 0,
            .name     = "cube",
            .instance = 1,
            .bbox     = Domain::BoundingBox3d{{30., 0., 0.}, {50., 20., 0.4}},
        },
    };
    body.add(start_context(), {"M83"})
        .add(
            layer(0, 0.2f, GCodeExtrusionRole::ExternalPerimeter, 0),
            {";LAYER_CHANGE", "G1 X10 Y10 F9000", "G1 X20 Y10 E1"}
        )
        .add(
            layer(0, 0.2f, GCodeExtrusionRole::ExternalPerimeter, 1),
            {"G1 X40 Y10 F9000", "G1 X50 Y10 E1"}
        )
        .add(
            layer(1, 0.4f, GCodeExtrusionRole::ExternalPerimeter, 1),
            {";LAYER_CHANGE", "G1 Z0.4", "G1 X40 Y20 E1"}
        )
        .add(
            layer(1, 0.4f, GCodeExtrusionRole::ExternalPerimeter, 0),
            {"G1 X10 Y20 F9000", "G1 X20 Y20 E1"}
        )
        .add(END, {"M107"});
    input.body = body.view();

    SECTION("Klipper")
    {
        input.config = config_with(
            [](Domain::ConfigPackFDM& pack)
            { pack.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfKlipper); }
        );
        const RunResult result{run(samples.plan("label_objects"), input)};
        CHECK(
            text_of(result.output.body)
            == lines_text({
                "M83",
                "EXCLUDE_OBJECT_START NAME='cube_(Instance_1)'",
                ";LAYER_CHANGE",
                "G1 X10 Y10 F9000",
                "G1 X20 Y10 E1",
                "EXCLUDE_OBJECT_END NAME='cube_(Instance_1)'",
                "EXCLUDE_OBJECT_START NAME='cube_(Instance_2)'",
                "G1 X40 Y10 F9000",
                "G1 X50 Y10 E1",
                "EXCLUDE_OBJECT_END NAME='cube_(Instance_2)'",
                "EXCLUDE_OBJECT_START NAME='cube_(Instance_2)'",
                ";LAYER_CHANGE",
                "G1 Z0.4",
                "G1 X40 Y20 E1",
                "EXCLUDE_OBJECT_END NAME='cube_(Instance_2)'",
                "EXCLUDE_OBJECT_START NAME='cube_(Instance_1)'",
                "G1 X10 Y20 F9000",
                "G1 X20 Y20 E1",
                "EXCLUDE_OBJECT_END NAME='cube_(Instance_1)'",
                "M107",
            })
        );
        CHECK(
            result.output.header_append
            == std::vector<std::string>{
                "EXCLUDE_OBJECT_DEFINE NAME='cube_(Instance_1)' CENTER=10,10 "
                "POLYGON=[[0,0],[20,0],[20,20],[0,20]]",
                "EXCLUDE_OBJECT_DEFINE NAME='cube_(Instance_2)' CENTER=40,10 "
                "POLYGON=[[30,0],[50,0],[50,20],[30,20]]",
            }
        );
    }
    SECTION("M486 with absolute extrusion")
    {
        input.config = config_with(
            [](Domain::ConfigPackFDM& pack)
            { pack.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfMarlinFirmware); }
        );
        Body absolute{body};
        absolute.lines.front().first = "M82";
        input.body                   = absolute.view();
        const RunResult result{run(samples.plan("label_objects"), input)};
        const std::string text{text_of(result.output.body)};
        CHECK_THAT(text, StartsWith(lines_text({"M82", "M486 S0", "G92 E0", ";LAYER_CHANGE"})));
        CHECK(text.find("M486 S1\nG92 E1\nG1 X40 Y10 F9000\n") != std::string::npos);
        CHECK(
            result.output.header_append
            == std::vector<std::string>{
                "M486 T2",
                "M486 S0",
                "M486 Acube (Instance 1)",
                "M486 S-1",
                "M486 S1",
                "M486 Acube (Instance 2)",
                "M486 S-1",
            }
        );
    }
    SECTION("objects labelled by the slicer are left as they are")
    {
        input.config = config_with(
            [](Domain::ConfigPackFDM& pack)
            {
                pack.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfKlipper);
                pack.print.items.opt("gcode_label_objects")
                    .set(Domain::LabelObjectsStyle::Firmware);
            }
        );
        const RunResult result{run(samples.plan("label_objects"), input)};
        CHECK(text_of(result.output.body) == text_of(input.body));
        CHECK(result.output.header_append.empty());
        CHECK(warnings_of(result.output).size() == 1);
    }
    SECTION("a flavor without labels fails")
    {
        CHECK(
            run_error(samples.plan("label_objects"), input).message
            == "Labelling objects is not supported for the G-code flavor reprap."
        );
    }
}

TEST_CASE("Sample: brick layers", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    input.config = config_with(
        [](Domain::ConfigPackFDM& pack)
        { pack.printer.items.opt("use_relative_e_distances").set(true); }
    );
    Body body;
    body.add(start_context(), {"M83"});
    for (int i = 0; i < 4; ++i) {
        const float z{0.2f * float(i + 1)};
        const std::string z_text{i == 0 ? "0.2" : i == 1 ? "0.4" : i == 2 ? "0.6" : "0.8"};
        const LineContext external{layer(i, z, GCodeExtrusionRole::ExternalPerimeter, 0, 0)};
        const LineContext inner{layer(i, z, GCodeExtrusionRole::Perimeter, 0, 1)};
        body.add(external, {";LAYER_CHANGE", "G1 Z" + z_text, "G1 X10 Y10 E1"})
            .add(inner, {"G1 X12 Y12 E1", "G1 X12 Y14 E1"})
            .add(external, {"G1 X10 Y14 E1"});
    }
    body.add(END, {"M107"});
    input.body = body.view();

    SECTION("the odd perimeters are raised by half a layer")
    {
        const RunResult result{run(samples.plan("brick_layers"), input)};
        CHECK(
            text_of(result.output.body)
            == lines_text({
                "M83",
                // The first layer is not changed.
                ";LAYER_CHANGE",
                "G1 Z0.2",
                "G1 X10 Y10 E1",
                "G1 X12 Y12 E1",
                "G1 X12 Y14 E1",
                "G1 X10 Y14 E1",
                // The first raised layer fills the gap below it.
                ";LAYER_CHANGE",
                "G1 Z0.4",
                "G1 X10 Y10 E1",
                "G1 Z0.5",
                "G1 X12 Y12 E1.5",
                "G1 X12 Y14 E1.5",
                "G1 Z0.4",
                "G1 X10 Y14 E1",
                ";LAYER_CHANGE",
                "G1 Z0.6",
                "G1 X10 Y10 E1",
                "G1 Z0.7",
                "G1 X12 Y12 E1",
                "G1 X12 Y14 E1",
                "G1 Z0.6",
                "G1 X10 Y14 E1",
                // The last one stays at the layer height, with half the extrusion.
                ";LAYER_CHANGE",
                "G1 Z0.8",
                "G1 X10 Y10 E1",
                "G1 X12 Y12 E0.5",
                "G1 X12 Y14 E0.5",
                "G1 X10 Y14 E1",
                "M107",
            })
        );
        // The raised lines keep their contexts.
        CHECK(result.output.body.context(11).perimeter_depth == 1);
    }
    SECTION("absolute extrusion fails")
    {
        input.config = finalized_defaults();
        CHECK_THAT(
            run_error(samples.plan("brick_layers"), input).message,
            StartsWith("Brick layers need relative extrusion")
        );
    }
    SECTION("nothing to do in spiral vase mode")
    {
        input.config = config_with(
            [](Domain::ConfigPackFDM& pack) { pack.print.items.opt("spiral_vase").set(true); }
        );
        const RunResult result{run(samples.plan("brick_layers"), input)};
        CHECK(text_of(result.output.body) == text_of(input.body));
        CHECK(
            warnings_of(result.output)
            == std::vector<std::string>{"Brick layers do nothing in spiral vase mode."}
        );
    }
}

TEST_CASE("Sample: arc fitting", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    // A half circle of radius 10 around (50, 50) in 48 moves, counterclockwise, with the same
    // extrusion per mm.
    const auto point = [](const int i)
    {
        const double angle{std::numbers::pi * i / 48.};
        return std::pair{50. + 10. * std::cos(angle), 50. + 10. * std::sin(angle)};
    };
    // Three decimals without trailing zeros, as the G-code generator writes them.
    const auto number = [](const double value)
    {
        std::string text{fmt::format("{:.3f}", value)};
        text.erase(text.find_last_not_of('0') + 1);
        if (text.back() == '.') {
            text.pop_back();
        }
        return text == "-0" ? std::string{"0"} : text;
    };
    std::vector<std::string> moves;
    double extrusion{0.};
    for (int i = 1; i <= 48; ++i) {
        const auto [x, y] = point(i);
        moves.push_back(
            "G1 X" + number(x) + " Y" + number(y) + " E0.0327" + (i == 1 ? " F1800" : "")
        );
        extrusion += 0.0327;
    }
    Body body;
    body.add(start_context(), {"M83", "G1 X60 Y50 F9000"});
    for (const std::string& move : moves) {
        body.add(layer(0, 0.2f), {move});
    }
    body.add(END, {"M107"});
    input.body = body.view();

    SECTION("the half circle becomes arcs")
    {
        const RunResult result{run(samples.plan("arc_fitting", {{"tolerance", 20}}), input)};
        const LineView& output{result.output.body};
        REQUIRE(output.size() < input.body.size());
        CHECK(output[0] == "M83\n");
        CHECK(output[1] == "G1 X60 Y50 F9000\n");
        CHECK(output[output.size() - 1] == "M107\n");
        double written{0.};
        bool arc{false};
        for (size_t i = 2; i + 1 < output.size(); ++i) {
            const Biz::libpgcode::GCodeWords words{Biz::libpgcode::parse_gcode_words(output[i])};
            arc = arc || words.command == "G3";
            CHECK(words.command != "G2");
            REQUIRE(words.get('E'));
            written += *words.get('E');
            CHECK(output.context(i).role == GCodeExtrusionRole::ExternalPerimeter);
            CHECK(output.context(i).kind == MoveKind::Extrude);
        }
        CHECK(arc);
        CHECK(std::abs(written - extrusion) < 1e-5);
        // The first move keeps the feed rate, the last one ends where the half circle ends.
        CHECK(Biz::libpgcode::parse_gcode_words(output[2]).get('F') == 1800.);
        const Biz::libpgcode::GCodeWords last{
            Biz::libpgcode::parse_gcode_words(output[output.size() - 2])
        };
        CHECK(last.get('X') == 40.);
        CHECK(last.get('Y') == 50.);
    }
    SECTION("arcs fitted by the slicer are left as they are")
    {
        input.config = config_with(
            [](Domain::ConfigPackFDM& pack)
            { pack.print.items.opt("arc_fitting").set(Domain::ArcFittingType::EmitCenter); }
        );
        const RunResult result{run(samples.plan("arc_fitting"), input)};
        CHECK(text_of(result.output.body) == text_of(input.body));
        CHECK(warnings_of(result.output).size() == 1);
    }
}

TEST_CASE("Sample: vendor thumbnail", "[PostProcessor][samples]")
{
    const Samples samples;
    Input input;
    Domain::Image rgba{Domain::PixelFormat::RGBA8, 32, 24};
    for (size_t i = 0; i < rgba.pixels.size(); ++i) {
        rgba.pixels[i] = static_cast<unsigned char>(i % 251);
    }
    input.thumbnails.push_back({std::move(rgba), false});

    SECTION("a PNG block at the top of the file")
    {
        const RunResult result{run(
            samples.plan(
                "vendor_thumbnail",
                {{"keyword", std::string{"neptune"}}, {"width", 16}, {"height", 16}}
            ),
            input
        )};
        CHECK(text_of(result.output.body) == text_of(input.body));
        const std::vector<std::string>& lines{result.output.header_prepend};
        REQUIRE(lines.size() >= 5);
        CHECK(lines.front() == ";");
        CHECK_THAT(lines[1], StartsWith("; neptune begin 16x16 "));
        // The base64 text of a PNG.
        CHECK_THAT(lines[2], StartsWith("; iVBORw0KGgo"));
        size_t length{0};
        for (size_t i = 2; i + 2 < lines.size(); ++i) {
            CHECK(lines[i].size() <= 80);
            length += lines[i].size() - 2;
        }
        CHECK(lines[1] == "; neptune begin 16x16 " + std::to_string(length));
        CHECK(lines[lines.size() - 2] == "; neptune end");
        CHECK(lines.back() == ";");
    }
    SECTION("without thumbnails nothing is added")
    {
        input.thumbnails.clear();
        const RunResult result{run(samples.plan("vendor_thumbnail"), input)};
        CHECK(result.output.header_prepend.empty());
        CHECK(
            warnings_of(result.output)
            == std::vector<
                std::string>{"No thumbnail is available, the vendor thumbnail is not added."}
        );
    }
    SECTION("the keywords of the slicer are refused")
    {
        CHECK(
            run_error(
                samples.plan("vendor_thumbnail", {{"keyword", std::string{"thumbnail"}}}),
                input
            )
                .message
            == "The keyword thumbnail is the keyword of the thumbnails of the slicer."
        );
    }
}

TEST_CASE("Sample: rename with counter", "[PostProcessor][samples]")
{
    const Samples samples;
    const Input input;
    const fs::path store{fs::temp_directory_path() / fs::unique_path("samples-store-%%%%-%%%%")};
    const Domain::PostProcessPlan plan{samples.plan("rename_counter", {{"digits", 3}})};

    // process() keeps the G-code.
    CHECK(text_of(run(plan, input).output.body) == text_of(input.body));

    const auto export_as = [&](const std::string& name, const std::string& extension)
    {
        auto context = std::make_shared<
            GCode::PostProcessExportContext>(GCode::PostProcessExportContext{
            .plan         = plan,
            .config       = input.config,
            .stats        = input.stats,
            .input        = std::make_shared<const LineView>(make_body()),
            .thumbnails   = input.thumbnails,
            .plate_name   = "Plate 1",
            .slicing_time = 1700000000,
        });
        const Biz::ResultExport::GCodeExportHookInput hook_input{
            .context          = std::move(context),
            .gcode            = std::make_shared<const LineView>(make_body()),
            .target           = "file",
            .output_name      = name,
            .output_extension = extension,
            .binary           = extension == ".bgcode",
            .timestamp        = "2026-12-11T10:20:30+01:00",
        };
        const GCodePostProcessorRunner runner{{}, store};
        const Biz::ResultExport::GCodeExportHookResult result{runner.run_on_export(hook_input, {})};
        CHECK_FALSE(result.error);
        CHECK(result.warnings.empty());
        return result.output_name;
    };
    // The counter continues across exports, whatever the name and the format.
    CHECK(export_as("part.gcode", ".gcode") == "part_001.gcode");
    CHECK(export_as("part.gcode", ".gcode") == "part_002.gcode");
    CHECK(export_as("box 0.2mm.bgcode", ".bgcode") == "box 0.2mm_003.bgcode");

    boost::system::error_code ec;
    fs::remove_all(store, ec);
}
