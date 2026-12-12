#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Sections.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Domain/CustomGCode.hpp"
#include "libslic3r/ExtrusionRole.hpp"
#include "libslic3r/GCode.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"
#include "libslic3r/Print.hpp"
#include "test_data.hpp"

#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Biz::libpgcode;
using boost::algorithm::starts_with;
using Domain::CustomGCode::Info;
using Domain::CustomGCode::Item;
using Domain::CustomGCode::Mode;
using Domain::CustomGCode::Type;
using Test::TestConfig;
using Test::TestMesh;

namespace {

// Disables the emission of the line context markers while alive.
class MarkersDisabled
{
public:
    MarkersDisabled()
    {
        GCode::set_line_context_markers_enabled(false);
    }

    ~MarkersDisabled()
    {
        GCode::set_line_context_markers_enabled(true);
    }
};

struct Job
{
    std::string name;
    TestConfig config;
    std::vector<TestMesh> meshes;
    // 1-based extruder of each mesh, 0: default.
    std::vector<int> extruders;
    unsigned duplicates{1};
    std::optional<Info> custom_gcode;
    // The meshes are the side by side parts of a single object. The order of the object labels of
    // several model objects follows their addresses, which differ between the exports.
    bool parts{false};
};

struct Exported
{
    std::shared_ptr<const LineView> gcode;
    // The G-code before the post-processors, if any ran.
    std::shared_ptr<const LineView> before;
    std::vector<Biz::Slicing::Warning> warnings;
    // The configuration of a G-code processor reading the G-code, as the export configures it.
    Domain::GCodeFlavor flavor{Domain::GCodeFlavor::gcfRepRapSprinter};
    uint8_t tools{1};
    bool spiral_vase{false};
    bool sequential_print{false};
};

// Builds the arranged model of the job with the extruders of its objects (parts).
void build_model(const Job& job, Domain::Model& model)
{
    Print print;
    std::vector<Domain::TriangleMesh> meshes;
    for (const TestMesh mesh : job.meshes)
        meshes.emplace_back(Test::mesh(mesh));
    if (job.parts)
        meshes.resize(1);
    Test::init_print(std::move(meshes), print, model, job.config, job.duplicates);

    std::vector<Domain::ModelVolume*> volumes;
    for (const Domain::ModelObject* object : model.objects)
        volumes.emplace_back(object->volumes.front());
    for (size_t i = 1; job.parts && i < job.meshes.size(); ++i) {
        volumes.emplace_back(
            Biz::Algorithms::ModelObject::
                add_volume(model.objects.front(), Test::mesh(job.meshes[i]))
        );
        Biz::Algorithms::ModelVolume::translate(*volumes.back(), 25. * double(i), 0., 0.);
    }
    for (size_t i = 0; i < job.extruders.size() && i < volumes.size(); ++i) {
        if (job.extruders[i] > 0) {
            Domain::VolumeSettings settings;
            settings.overrides.set("extruder", job.extruders[i]);
            volumes[i]->volume_settings = settings;
        }
    }
}

// Exports the G-code of a model built by build_model(), with the post-processors of the plan.
Exported export_gcode(
    const Job& job,
    Domain::Model& model,
    std::shared_ptr<const GCode::IPostProcessHook> post_process_hook = nullptr,
    const Domain::PostProcessPlan& post_process_plan                 = {}
)
{
    // Apply with the extruders, the custom G-codes and a wipe tower away from the objects.
    Print print{
        [](Biz::Slicing::FDMResultPayload&&) {},
        [](Biz::Slicing::OptWipeTowerGeometry) {},
        [](Biz::Slicing::GeneratedSupportPointsSnapshot&&) {},
        std::move(post_process_hook)
    };
    Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    for (const Domain::ModelObject* object : model.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);
    bed_instance.custom_gcode        = job.custom_gcode;
    bed_instance.wipe_tower.position = Vec2d{10., 10.};
    const auto preset_metadata = Test::create_dummy_selected_preset_metadata(job.config.hw_config);
    const auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, job.config);
    const auto result          = print.update(
        model,
        job.config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, job.config),
        post_process_plan
    );
    if (const auto* invalid = std::get_if<Biz::Slicing::ApplyStatus::InvalidData>(&result.status)) {
        for (const Biz::Slicing::Error& error : invalid->errors)
            for (const std::string& key : error.item_keys)
                UNSCOPED_INFO("invalid data: error " << int(error.code) << " " << key);
    }
    REQUIRE(!std::holds_alternative<Biz::Slicing::ApplyStatus::InvalidData>(result.status));
    print.validate();

    Exported exported;
    print.append_warning_callback = [&exported](Biz::Slicing::Warning warning)
    { exported.warnings.emplace_back(std::move(warning)); };
    print.process();
    Biz::Slicing::FDMResultPayload payload = print.process_gcode();
    exported.gcode                         = payload.result.const_gcode();
    exported.before           = payload.before ? payload.before->const_gcode() : nullptr;
    exported.flavor           = print.config().get<Domain::GCodeFlavor>("gcode_flavor");
    exported.tools            = uint8_t(print.config().hw_config().material_slot_count());
    exported.spiral_vase      = print.config().get<bool>("spiral_vase");
    exported.sequential_print = print.config().get<bool>("complete_objects");
    return exported;
}

Exported export_gcode(
    const Job& job,
    std::shared_ptr<const GCode::IPostProcessHook> post_process_hook = nullptr,
    const Domain::PostProcessPlan& post_process_plan                 = {}
)
{
    Domain::Model model;
    build_model(job, model);
    return export_gcode(job, model, std::move(post_process_hook), post_process_plan);
}

// Returns the body it gets, the post-processors are not run.
class IdentityPostProcessHook : public GCode::IPostProcessHook
{
public:
    GCode::PostProcessOutput
    run(const Domain::PostProcessPlan&,
        const GCode::PostProcessInput& input,
        const std::function<bool()>&,
        const std::function<void(float, const std::string&)>&) const override
    {
        ++runs;
        GCode::PostProcessOutput output;
        output.body = input.body;
        return output;
    }

    mutable size_t runs{0};
};

Domain::PostProcessPlan identity_plan()
{
    Domain::PostProcessPlanEntry entry;
    entry.source    = {Domain::PostProcessorList::Print, 0};
    entry.plugin_id = "org.test.identity";
    entry.bundle_id = "org.test";
    Domain::PostProcessPlan plan;
    plan.entries.push_back(std::move(entry));
    return plan;
}

// The plan of a Lua post-processor which keeps every line, with its bundle in memory.
Domain::PostProcessPlan lua_identity_plan()
{
    Domain::PostProcessPlan plan{identity_plan()};
    Domain::PostProcessPlanEntry& entry{plan.entries.front()};
    entry.title        = "Identity";
    entry.script       = "identity.lua";
    entry.bundle_files = std::make_shared<
        const Domain::PostProcessBundleFiles>(Domain::PostProcessBundleFiles{
        {"identity.lua",
         "info = {id = 'identity', type = 'gcode.post_processor'}\n"
         "function process(gcode, ctx)\n"
         "    for line in gcode:lines() do\n"
         "        ctx.output:keep(line)\n"
         "    end\n"
         "end\n"}
    });
    return plan;
}

// Writes the G-code for inspection if the environment variable is set.
void dump(const std::string& name, const std::string& text)
{
    if (const char* dir = std::getenv("LINE_CONTEXT_TEST_DUMP_DIR"); dir != nullptr) {
        std::string file_name = name;
        std::replace_if(
            file_name.begin(),
            file_name.end(),
            [](const char c) { return !std::isalnum(static_cast<unsigned char>(c)); },
            '_'
        );
        boost::nowide::ofstream(std::string(dir) + "/" + file_name + ".gcode") << text;
    }
}

// The lines with their contexts, for inspection.
std::string annotated(const LineView& gcode)
{
    std::ostringstream out;
    for (size_t i = 0; i < gcode.size(); ++i) {
        const LineContext& c = gcode.context(i);
        out
            << "[l"
            << c.layer
            << " z"
            << c.z
            << " r"
            << int(c.role)
            << " k"
            << int(c.kind)
            << " o"
            << c.object
            << " t"
            << c.tool
            << " s"
            << int(c.source)
            << " d"
            << c.perimeter_depth
            << " n"
            << c.perimeter_ordinal
            << " p"
            << int(c.loop)
            << " i"
            << c.island
            << "] "
            << gcode[i];
    }
    return out.str();
}

// The text without the header line, which contains the time of the export.
// The G-code without the lines containing the export time.
std::string normalized(const LineView& gcode)
{
    std::string out;
    for (const std::string_view line : gcode)
        if (!starts_with(line, "; generated by ") && !starts_with(line, ";     \"time\": "))
            out += line;
    return out;
}

TestConfig base_config(const int extruders = 1)
{
    TestConfig config = extruders > 1 ? TestConfig{extruders} : TestConfig{};
    config.printer.items.opt("remaining_times").set(true);
    config.print.items.opt("gcode_label_objects").set(Domain::LabelObjectsStyle::Octoprint);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
    config.printer.items.opt("start_gcode").set(";START_MARK\nG28\nG1 Z5 F5000");
    config.printer.items.opt("end_gcode").set(";END_MARK\nM84");
    config.printer.items.opt("before_layer_gcode").set(";BEFORE_LAYER_MARK [layer_num]");
    config.printer.items.opt("layer_gcode").set(";LAYER_MARK [layer_num]\n");
    return config;
}

std::vector<Job> corpus()
{
    std::vector<Job> jobs;

    {
        Job job{"vase mode", base_config(), {TestMesh::cube_20x20x20}};
        job.config.print.items.opt("perimeters").set(1);
        job.config.print.items.opt("fill_density").set(Domain::Percentage{0});
        job.config.print.items.opt("top_solid_layers").set(0);
        job.config.print.items.opt("bottom_solid_layers").set(1);
        job.config.print.items.opt("spiral_vase").set(true);
        jobs.emplace_back(std::move(job));
    }
    {
        Job job{"pressure equalizer", base_config(), {TestMesh::cube_with_hole}};
        job.config.print.items.opt("max_volumetric_extrusion_rate_slope_positive").set(2.);
        job.config.print.items.opt("max_volumetric_extrusion_rate_slope_negative").set(2.);
        jobs.emplace_back(std::move(job));
    }
    {
        Job job{"cooling slowdown", base_config(), {TestMesh::cube_2x20x10}};
        job.config.filament[0].items.opt("cooling").set(true);
        job.config.filament[0].items.opt("slowdown_below_layer_time").set(60.0);
        job.config.filament[0].items.opt("min_print_speed").set(5.);
        // The consistent surface logic splits the moves before the perimeters it does not slow down.
        job.config.filament[0]
            .items.opt("cooling_slowdown_logic")
            .set(Domain::CoolingSlowdownLogicType::ConsistentSurface);
        job.config.filament[0].items.opt("cooling_perimeter_transition_distance").set(2.);
        jobs.emplace_back(std::move(job));
    }
    {
        Job job{"arc fitting", base_config(), {TestMesh::cube_with_hole}};
        job.config.print.items.opt("arc_fitting").set(Domain::ArcFittingType::EmitCenter);
        jobs.emplace_back(std::move(job));
    }
    {
        Job job{
            "multi-tool with wipe tower",
            base_config(2),
            {TestMesh::cube_20x20x20, TestMesh::cube_20x20x20}
        };
        job.extruders = {1, 2};
        job.parts     = true;
        job.config.print.items.opt("wipe_tower").set(true);
        // The wipe tower requires relative extrusions (with a reset at each layer) and supports
        // printed without a tool change.
        job.config.printer.items.opt("use_relative_e_distances").set(true);
        job.config.printer.items.opt("layer_gcode").set(";LAYER_MARK [layer_num]\nG92 E0");
        job.config.print.items.opt("support_material_extruder").set(0);
        job.config.print.items.opt("support_material_interface_extruder").set(0);
        job.config.printer.items.opt("toolchange_gcode").set(";TOOLCHANGE_MARK\nT[next_extruder]");
        for (int i = 0; i < 2; ++i) {
            job.config.filament[i]
                .items.opt("start_filament_gcode")
                .set(std::string{";START_FILAMENT_MARK"});
            job.config.filament[i]
                .items.opt("end_filament_gcode")
                .set(std::string{";END_FILAMENT_MARK"});
        }
        jobs.emplace_back(std::move(job));
    }
    {
        // The tool change G-code of the wipe tower is unescaped C-style before it is written: the tool
        // selection is on its own line only after the unescaping. The writer selects the tool as well.
        Job job{
            "multi-tool with wipe tower, escaped tool change G-code",
            base_config(2),
            {TestMesh::cube_20x20x20, TestMesh::cube_20x20x20}
        };
        job.extruders = {1, 2};
        job.parts     = true;
        job.config.print.items.opt("wipe_tower").set(true);
        job.config.printer.items.opt("use_relative_e_distances").set(true);
        job.config.printer.items.opt("layer_gcode").set(";LAYER_MARK [layer_num]\nG92 E0");
        job.config.print.items.opt("support_material_extruder").set(0);
        job.config.print.items.opt("support_material_interface_extruder").set(0);
        job.config.printer.items.opt("toolchange_gcode")
            .set(";TOOLCHANGE_MARK\\nT[next_extruder]\\n;AFTER_SELECTION_MARK");
        jobs.emplace_back(std::move(job));
    }
    {
        // Relative extrusion (M83) kept over a custom relative lift (G91 ... G90) after each layer
        // change. The escaped tool change G-code of the wipe tower selects the tool in lower case, the
        // G-code processor accepts it, the writer selects the tool once more after it.
        Job job{
            "relative extrusion, custom positioning, lower case tool selection",
            base_config(2),
            {TestMesh::cube_20x20x20, TestMesh::cube_20x20x20}
        };
        job.extruders = {1, 2};
        job.parts     = true;
        job.config.print.items.opt("wipe_tower").set(true);
        job.config.printer.items.opt("use_relative_e_distances").set(true);
        job.config.printer.items.opt("layer_gcode")
            .set(
                ";LAYER_MARK [layer_num]\nG92 E0\nG91\nG1 Z0.2 F600\nG1 Z-0.2\nG90\n;POSITIONING_MARK"
            );
        job.config.print.items.opt("support_material_extruder").set(0);
        job.config.print.items.opt("support_material_interface_extruder").set(0);
        job.config.printer.items.opt("toolchange_gcode")
            .set(";TOOLCHANGE_MARK\\nt[next_extruder]\\n;AFTER_SELECTION_MARK");
        jobs.emplace_back(std::move(job));
    }
    {
        // A single island with its perimeters and its infill printed by different tools, without
        // a wipe tower. The custom tool change G-code does not select the tool, the writer does.
        Job job{"multi-tool split island", base_config(2), {TestMesh::cube_20x20x20}};
        job.config.print.items.opt("perimeter_extruder").set(1);
        job.config.print.items.opt("infill_extruder").set(2);
        job.config.print.items.opt("solid_infill_extruder").set(2);
        job.config.print.items.opt("support_material_extruder").set(0);
        job.config.print.items.opt("support_material_interface_extruder").set(0);
        job.config.printer.items.opt("toolchange_gcode").set(";TOOLCHANGE_MARK");
        for (int i = 0; i < 2; ++i) {
            job.config.filament[i]
                .items.opt("start_filament_gcode")
                .set(std::string{";START_FILAMENT_MARK"});
            job.config.filament[i]
                .items.opt("end_filament_gcode")
                .set(std::string{";END_FILAMENT_MARK"});
        }
        jobs.emplace_back(std::move(job));
    }
    {
        // Instances of a single object, see Job::parts.
        Job job{"sequential print", base_config(), {TestMesh::cube_20x20x20}, {}, 2};
        job.config.print.items.opt("complete_objects").set(true);
        job.config.printer.items.opt("between_objects_gcode").set(";BETWEEN_OBJECTS_MARK");
        jobs.emplace_back(std::move(job));
    }
    {
        Job job{"gcode substitutions", base_config(), {TestMesh::cube_20x20x20}};
        job.config.print.items.opt("gcode_substitutions")
            .set(
                std::vector<std::string>{
                    // Plain text.
                    "G28",
                    "G28 ; home",
                    "",
                    "",
                    // A multi-line regular expression: swap the role and the width tags.
                    "(;TYPE:External perimeter\\n)(;WIDTH:[^\\n]*\\n)",
                    "${2}${1}",
                    "r",
                    "",
                    // A multi-line regular expression spanning the markers ('.' matches the newlines).
                    "(;TYPE:Perimeter\\n.*?)(;TYPE:)",
                    "${1}; end of perimeters\\n${2}",
                    "rs",
                    "",
                    // A multi-line regular expression across a retraction and the next line.
                    "(G1 E-[^\\n]*\\n)(G92 E0\\n)",
                    "${1}; retracted\\n${2}",
                    "r",
                    "",
                }
            );
        jobs.emplace_back(std::move(job));
    }
    {
        // Without object labels the object stop writes an empty text, a substitution of the empty
        // text (\A\z) applies to it. The other substitutions change the number of lines within
        // a custom G-code block.
        Job job{
            "labels disabled, line count changing substitutions",
            base_config(),
            {TestMesh::cube_20x20x20}
        };
        job.config.print.items.opt("gcode_label_objects").set(Domain::LabelObjectsStyle::Disabled);
        job.config.printer.items.opt("start_gcode")
            .set(";START_MARK\n;DELETE_MARK\nG28\nG1 Z5 F5000");
        job.config.print.items.opt("gcode_substitutions")
            .set(
                std::vector<std::string>{
                    // An empty text.
                    "\\A\\z",
                    "; empty write\\n",
                    "r",
                    "",
                    // One line expanded into two lines.
                    "(;BEFORE_LAYER_MARK [^\\n]*\\n)",
                    "${1};EXPANDED_MARK\\n",
                    "r",
                    "",
                    // One line deleted.
                    ";DELETE_MARK\\n",
                    "",
                    "",
                    "",
                }
            );
        jobs.emplace_back(std::move(job));
    }
    {
        Job job{
            "color change, pause and custom G-code",
            base_config(),
            {TestMesh::cube_20x20x20},
            {},
            2
        };
        job.config.printer.items.opt("color_change_gcode").set("M600 ;COLOR_CHANGE_MARK");
        job.config.printer.items.opt("pause_print_gcode").set("M601 ;PAUSE_MARK");
        job.config.printer.items.opt("template_custom_gcode").set(";TEMPLATE_MARK");
        job.custom_gcode = Info{
            Mode::SingleExtruder,
            {
                Item{.print_z = 2.0, .type = Type::ColorChange, .extruder = 1, .color = "#FF0000"},
                Item{
                    .print_z  = 4.0,
                    .type     = Type::PausePrint,
                    .extruder = 1,
                    .extra    = "Pause message"
                },
                Item{.print_z = 6.0, .type = Type::Template, .extruder = 1},
                Item{
                    .print_z  = 8.0,
                    .type     = Type::Custom,
                    .extruder = 1,
                    .extra    = ";SLIDER_CUSTOM_MARK"
                },
            }
        };
        jobs.emplace_back(std::move(job));
    }
    return jobs;
}

const std::string& role_tag()
{
    static const std::string tag = ";" + std::string(reserved_tag(Tags::Role));
    return tag;
}

// The tool selected by a line, the G-code processor accepts the command T or t of the default flavor.
std::optional<int> selected_tool(const std::string_view line)
{
    if (line.size() < 2
        || (line.front() != 'T' && line.front() != 't')
        || !std::isdigit(static_cast<unsigned char>(line[1])))
        return std::nullopt;
    return std::stoi(std::string(line.substr(1)));
}

// The moves of a G-code processor reading the exported G-code. The ids of the moves are the line
// numbers starting at one.
std::shared_ptr<const MoveVertices> processed_moves(const Exported& exported)
{
    ProcessorConfig config;
    config.producer            = GCodeProducer::PrusaSlicer;
    config.flavor              = exported.flavor;
    config.extruders.count     = exported.tools;
    config.spiral_vase_enabled = exported.spiral_vase;
    config.sequential_print    = exported.sequential_print;
    Processor processor(std::move(config));
    std::string text = exported.gcode->str();
    processor.process_buffer(std::move(text));
    return processor.finalize().const_moves();
}

// Collects the disagreements of the line contexts with the moves of the G-code processor reading the
// exported G-code: the tool of each move and the kind of the last move of each line. A line without
// a move is of the kind Other.
std::vector<std::string> check_processor_agreement(const LineView& gcode, const MoveVertices& moves)
{
    std::vector<std::string> errors;
    auto error = [&errors, &gcode](const size_t i, const std::string& message)
    {
        if (errors.size() < 10)
            errors.emplace_back(
                "line "
                + std::to_string(i)
                + " \""
                + std::string(gcode[i].substr(0, gcode[i].size() - 1))
                + "\": "
                + message
            );
    };
    if (!gcode.has_contexts()) {
        errors.emplace_back("the G-code has no line contexts");
        return errors;
    }

    // The kinds of the moves of the lines, a flushing move does not keep its kind.
    std::vector<std::optional<MoveKind>> kinds(gcode.size(), MoveKind::Other);
    size_t compared_tools = 0;
    for (const MoveVertex& move : moves) {
        if (move.gcode_id == 0 || move.gcode_id > gcode.size())
            continue;
        const size_t i             = move.gcode_id - 1;
        const LineContext& context = gcode.context(i);
        std::optional<MoveKind> kind;
        switch (move.type) {
        case MoveType::Extrude:
            kind = MoveKind::Extrude;
            break;
        case MoveType::MovingUnretract:
            kind = MoveKind::Unretract;
            break;
        case MoveType::Retract:
            kind = MoveKind::Retract;
            break;
        case MoveType::Unretract:
            kind = MoveKind::Unretract;
            break;
        case MoveType::Wipe:
            kind = MoveKind::Wipe;
            break;
        case MoveType::Travel:
            kind = context.kind == MoveKind::ZHop ? MoveKind::ZHop : MoveKind::Travel;
            break;
        case MoveType::Flush:
            kinds[i] = std::nullopt;
            break;
        default:
            break;
        }
        if (kind && kinds[i])
            kinds[i] = kind;
        // The moves of the color change, pause and custom G-code are stored with the following line.
        if ((kind || move.type == MoveType::ToolChange) && context.tool >= 0) {
            ++compared_tools;
            if (context.tool != move.extruder_id)
                error(
                    i,
                    "tool "
                        + std::to_string(context.tool)
                        + " instead of "
                        + std::to_string(move.extruder_id)
                );
        }
    }
    if (compared_tools == 0)
        errors.emplace_back("no move compared");
    for (size_t i = 0; i < gcode.size(); ++i)
        if (kinds[i] && gcode.context(i).kind != *kinds[i])
            error(
                i,
                "kind "
                    + std::to_string(int(gcode.context(i).kind))
                    + " instead of "
                    + std::to_string(int(*kinds[i]))
            );
    return errors;
}

// Collects the disagreements of the line contexts with the reserved tags of the G-code.
std::vector<std::string> check_contexts(const LineView& gcode)
{
    std::vector<std::string> errors;
    auto error = [&errors](const size_t i, const std::string_view line, const std::string& message)
    {
        if (errors.size() < 10)
            errors.emplace_back(
                "line "
                + std::to_string(i)
                + " \""
                + std::string(line.substr(0, line.size() - 1))
                + "\": "
                + message
            );
    };

    if (!gcode.has_contexts() || gcode.context_ids().size() != gcode.size()) {
        errors.emplace_back("the G-code has no line contexts");
        return errors;
    }

    // Object table index by the label of the object.
    std::map<std::string, int> objects;
    for (size_t i = 0; i < gcode.objects().size(); ++i) {
        const ObjectInfo& object = gcode.objects()[i];
        objects
            [object.name
             + " id:"
             + std::to_string(object.id)
             + " copy "
             + std::to_string(object.instance)] = int(i);
    }

    // Without the object labels only the presence of the object is checked.
    bool labels = false;
    for (const std::string_view line : gcode)
        labels |= starts_with(line, "; printing object ");

    const SectionBounds bounds = find_sections(gcode);
    int layer                  = -1;
    std::optional<float> z;
    float layer_z = 0.f;
    std::string role;
    int object = -1;
    // The tool of the last tool selection: the lines before a selection carry the previous tool,
    // the selection and the lines after it the selected one.
    std::optional<int> tool;
    for (size_t i = 0; i < gcode.size(); ++i) {
        const std::string_view line = gcode[i];
        const LineContext& context  = gcode.context(i);

        if (is_context_marker(line))
            error(i, line, "a marker is left in the text");

        const bool prologue = i < bounds.body_begin;
        const bool epilogue = i >= bounds.body_end;
        if (prologue != (context.source == LineSource::Prologue))
            error(i, line, "the prologue is not contiguous");
        if (epilogue != (context.source == LineSource::Epilogue))
            error(i, line, "the epilogue is not contiguous");
        if ((prologue || epilogue)
            && !line.empty()
            && line.front() != ';'
            && line.front() != '\n'
            && !starts_with(line, "M73 "))
            error(i, line, "a command outside of the body");

        if (starts_with(line, ";" + std::string(reserved_tag(Tags::Layer_Change)))) {
            // The layer index restarts with each object of a sequential print, its first layer is
            // lower than the last layer of the previous object.
            const float next_z = i + 1 < gcode.size() && starts_with(gcode[i + 1], ";Z:") ?
                std::stof(std::string(gcode[i + 1].substr(3))) :
                layer_z;
            layer              = next_z < layer_z ? 0 : layer + 1;
            layer_z            = next_z;
            z.reset();
        } else if (starts_with(line, ";Z:")) {
            z = std::stof(std::string(line.substr(3)));
        }
        // The lines inserted by the post-processing inherit the context of the following line.
        const bool inserted = starts_with(line, "M73 ");
        if (inserted && context.kind != MoveKind::Other)
            error(i, line, "an inserted line with a move kind");
        if (!inserted && context.layer != layer)
            error(
                i,
                line,
                "layer " + std::to_string(context.layer) + " instead of " + std::to_string(layer)
            );
        if (!inserted && z && std::abs(context.z - *z) > 1e-4f)
            error(i, line, "z " + std::to_string(context.z) + " instead of " + std::to_string(*z));

        if (starts_with(line, role_tag()))
            role = std::string(line.substr(role_tag().size(), line.size() - role_tag().size() - 1));

        // Object labels, the header of all objects precedes the first layer.
        if (layer >= 0 && starts_with(line, "; printing object ")) {
            const auto it = objects.find(std::string(line.substr(18, line.size() - 19)));
            object        = it == objects.end() ? -2 : it->second;
        }
        if (const std::optional<int> selected = selected_tool(line))
            tool = selected;
        if (!inserted && tool && context.tool != *tool)
            error(
                i,
                line,
                "tool " + std::to_string(context.tool) + " instead of " + std::to_string(*tool)
            );

        if (labels && !inserted && context.object != object)
            error(
                i,
                line,
                "object " + std::to_string(context.object) + " instead of " + std::to_string(object)
            );
        if (layer >= 0 && starts_with(line, "; stop printing object "))
            object = -1;

        if (context.role == GCodeExtrusionRole::WipeTower
            && (context.perimeter_depth != -1
                || context.perimeter_ordinal != -1
                || context.loop != LoopKind::None
                || context.island != -1))
            error(i, line, "a wipe tower line with the path of an object");

        if (context.kind == MoveKind::Extrude && layer >= 0) {
            if (gcode_extrusion_role_to_string(context.role) != role)
                error(
                    i,
                    line,
                    "role " + gcode_extrusion_role_to_string(context.role) + " instead of " + role
                );
            const bool external  = context.role == GCodeExtrusionRole::ExternalPerimeter;
            const bool perimeter = context.role == GCodeExtrusionRole::Perimeter;
            const bool overhang  = context.role == GCodeExtrusionRole::OverhangPerimeter;
            if ((external && context.perimeter_depth != 0)
                || (perimeter && context.perimeter_depth < 1)
                || (overhang && context.perimeter_depth < 0)
                || (!external && !perimeter && !overhang && context.perimeter_depth != -1))
                error(i, line, "perimeter depth " + std::to_string(context.perimeter_depth));
            if ((external || perimeter || overhang)
                && (context.perimeter_ordinal < 0 || context.island < 0))
                error(i, line, "a perimeter without an ordinal or an island");
            if (context.object < 0
                && context.role != GCodeExtrusionRole::WipeTower
                && context.role != GCodeExtrusionRole::Skirt
                && context.role != GCodeExtrusionRole::Custom)
                error(i, line, "an object extrusion without an object");
        }
    }
    return errors;
}

// Line source of the first line containing `text`.
std::optional<LineSource>
source_of(const LineView& gcode, const std::string_view text, const size_t offset = 0)
{
    for (size_t i = 0; i < gcode.size(); ++i)
        if (gcode[i].find(text) != std::string_view::npos)
            return i + offset < gcode.size() ?
                std::optional{gcode.context(i + offset).source} :
                std::nullopt;
    return std::nullopt;
}

// Tools of the line before and of the line of each tool selection which changes the tool.
std::vector<std::pair<int, int>> tool_changes(const LineView& gcode)
{
    std::vector<std::pair<int, int>> out;
    std::optional<int> tool;
    for (size_t i = 1; i < gcode.size(); ++i) {
        const std::optional<int> selected = selected_tool(gcode[i]);
        if (!selected)
            continue;
        if (tool && *selected != *tool) {
            // The lines inserted by the post-processing inherit the context of the following line.
            size_t before = i - 1;
            while (before > 0 && starts_with(gcode[before], "M73 "))
                --before;
            out.emplace_back(gcode.context(before).tool, gcode.context(i).tool);
        }
        tool = selected;
    }
    return out;
}

// The tools of the lines starting with `text` and of the tool selections next to them.
struct ToolsAround
{
    int line;
    std::optional<int> previous_selection;
    std::optional<int> next_selection;
};

std::vector<ToolsAround> tools_around(const LineView& gcode, const std::string_view text)
{
    std::vector<ToolsAround> out;
    std::optional<int> previous;
    for (size_t i = 0; i < gcode.size(); ++i) {
        if (const std::optional<int> selected = selected_tool(gcode[i]))
            previous = selected;
        if (!starts_with(gcode[i], text))
            continue;
        std::optional<int> next;
        for (size_t j = i + 1; j < gcode.size() && !next; ++j)
            next = selected_tool(gcode[j]);
        out.push_back({gcode.context(i).tool, previous, next});
    }
    return out;
}

// The block of the lines of one source around a line: its first and last line and the sources of the
// lines before and after it. The lines inserted by the post-processing (M73) inherit the context of the
// following line, they are skipped around the block.
struct Block
{
    LineSource line;
    std::string_view first;
    std::string_view last;
    LineSource before;
    LineSource after;
};

// The blocks of `source` containing a line starting with `text`.
std::vector<Block>
blocks_of(const LineView& gcode, const std::string_view text, const LineSource source)
{
    std::vector<Block> out;
    auto inserted = [&gcode](const size_t i) { return starts_with(gcode[i], "M73 "); };
    auto in_block = [&](const size_t i)
    { return inserted(i) || gcode.context(i).source == source; };
    for (size_t i = 1; i + 1 < gcode.size(); ++i) {
        if (!starts_with(gcode[i], text))
            continue;
        size_t first = i;
        size_t begin = i;
        for (; begin > 0 && in_block(begin - 1); --begin)
            if (!inserted(begin - 1))
                first = begin - 1;
        size_t last = i;
        size_t end  = i + 1;
        for (; end < gcode.size() && in_block(end); ++end)
            if (!inserted(end))
                last = end;
        REQUIRE(begin > 0);
        REQUIRE(end < gcode.size());
        out.push_back(
            {gcode.context(i).source,
             gcode[first],
             gcode[last],
             gcode.context(begin - 1).source,
             gcode.context(end).source}
        );
        i = std::max(i, end - 1);
    }
    return out;
}

// The filament start and end G-code of a job with a single line `;START_FILAMENT_MARK` and
// `;END_FILAMENT_MARK`: the start G-code follows the tool selection, the end G-code precedes the tool
// change G-code and, at the end of the print, the end G-code. `outer` is the source around a tool
// change.
void check_filament_blocks(const LineView& gcode, const LineSource outer)
{
    const std::vector<Block> starts =
        blocks_of(gcode, ";START_FILAMENT_MARK", LineSource::FilamentStartGCode);
    CHECK(starts.size() > 10);
    for (const Block& block : starts) {
        CHECK(block.line == LineSource::FilamentStartGCode);
        CHECK(block.first == ";START_FILAMENT_MARK\n");
        CHECK(block.last == ";START_FILAMENT_MARK\n");
        CHECK(block.before == outer);
        CHECK(block.after == outer);
    }
    const std::vector<Block> ends =
        blocks_of(gcode, ";END_FILAMENT_MARK", LineSource::FilamentEndGCode);
    REQUIRE(ends.size() > 10);
    for (size_t i = 0; i < ends.size(); ++i) {
        const Block& block = ends[i];
        INFO("end filament G-code " << i << " of " << ends.size());
        CHECK(block.line == LineSource::FilamentEndGCode);
        CHECK(block.first == ";END_FILAMENT_MARK\n");
        CHECK(block.last == ";END_FILAMENT_MARK\n");
        if (i + 1 < ends.size()) {
            CHECK(block.before == outer);
            CHECK(block.after == LineSource::ToolChangeGCode);
        } else {
            // The end G-code of each filament before the end G-code of the print.
            CHECK(block.before == LineSource::Generated);
            CHECK(block.after == LineSource::EndGCode);
        }
    }
}

bool is_perimeter(const GCodeExtrusionRole role)
{
    return role == GCodeExtrusionRole::Perimeter
        || role == GCodeExtrusionRole::ExternalPerimeter
        || role == GCodeExtrusionRole::OverhangPerimeter;
}

// The lowest feed rate of the moves, the cooling slows them down.
double min_feedrate(const LineView& gcode)
{
    double out = std::numeric_limits<double>::max();
    for (const std::string_view line : gcode) {
        if (!starts_with(line, "G1 "))
            continue;
        const size_t f = line.find(" F");
        if (f != std::string_view::npos && f < line.find(';'))
            out = std::min(out, std::stod(std::string(line.substr(f + 2))));
    }
    return out;
}

// The number of the extrusion moves, the cooling splits some of them.
size_t extrusion_moves(const LineView& gcode)
{
    size_t out = 0;
    for (const std::string_view line : gcode)
        if (starts_with(line, "G1 X") || starts_with(line, "G1 Y"))
            if (const size_t e = line.find(" E"); e != std::string_view::npos && e < line.find(';'))
                ++out;
    return out;
}

bool contains_line_starting(const LineView& gcode, const std::string_view prefix)
{
    for (const std::string_view line : gcode)
        if (starts_with(line, prefix))
            return true;
    return false;
}

} // namespace

TEST_CASE("Line context markers do not change the exported G-code", "[LineContext]")
{
    for (const Job& job : corpus()) {
        INFO(job.name);
        const Exported with_markers = export_gcode(job);
        Exported without_markers;
        {
            MarkersDisabled disabled;
            without_markers = export_gcode(job);
        }
        REQUIRE(with_markers.gcode);
        REQUIRE(without_markers.gcode);
        CHECK(with_markers.gcode->size() > 100);
        const std::string text_with_markers    = normalized(*with_markers.gcode);
        const std::string text_without_markers = normalized(*without_markers.gcode);
        const bool identical                   = text_with_markers == text_without_markers;
        // The exported G-code, also for a comparison with other builds.
        dump(job.name + " with markers", text_with_markers);
        if (!identical)
            dump(job.name + " without markers", text_without_markers);
        CHECK(identical);
    }
}

TEST_CASE(
    "An identity post-processor keeps the G-code and its line contexts",
    "[LineContext][PostProcessHook]"
)
{
    for (const Job& job : corpus()) {
        INFO(job.name);
        const Exported reference = export_gcode(job);
        auto hook                = std::make_shared<IdentityPostProcessHook>();
        const Exported processed = export_gcode(job, hook, identity_plan());
        CHECK(hook->runs == 1);
        REQUIRE(reference.gcode);
        REQUIRE(processed.gcode);
        REQUIRE(processed.before);
        // The G-code is analysed again and post-processed by the slicer once more, the same way.
        dump(job.name + " identity hook", normalized(*processed.gcode));
        CHECK(normalized(*processed.gcode) == normalized(*reference.gcode));
        CHECK(normalized(*processed.before) == normalized(*reference.gcode));
        // The contexts of the body are those the hook returned, the others are kept.
        const auto without_time = [](const std::string& text)
        {
            std::string out;
            std::istringstream lines{text};
            for (std::string line; std::getline(lines, line);)
                if (line.find("; generated by ") == std::string::npos
                    && line.find("     \"time\": ") == std::string::npos)
                    out += line + "\n";
            return out;
        };
        CHECK(
            without_time(annotated(*processed.gcode)) == without_time(annotated(*reference.gcode))
        );
        CHECK(check_contexts(*processed.gcode).empty());
    }
}

TEST_CASE(
    "An identity Lua post-processor keeps the G-code and its line contexts",
    "[LineContext][PostProcessor]"
)
{
    const auto runner = std::make_shared<App::Lua::GCodePostProcessorRunner>();
    for (const Job& job : corpus()) {
        INFO(job.name);
        const Exported reference = export_gcode(job);
        const Exported processed = export_gcode(job, runner, lua_identity_plan());
        REQUIRE(reference.gcode);
        REQUIRE(processed.gcode);
        REQUIRE(processed.before);
        const std::string text{normalized(*processed.gcode)};
        dump(job.name + " Lua identity", text);
        CHECK(text == normalized(*reference.gcode));
        CHECK(normalized(*processed.before) == normalized(*reference.gcode));
        CHECK(annotated(*processed.gcode) == annotated(*processed.before));
        CHECK(check_contexts(*processed.gcode).empty());
        CHECK(
            std::ranges::none_of(
                processed.warnings,
                [](const Biz::Slicing::Warning& warning)
                { return warning.code == Biz::Slicing::WarningCode::PostProcessor; }
            )
        );
    }
}

TEST_CASE(
    "The layer statistics of a Lua post-processor agree with the layer times",
    "[LineContext][PostProcessor]"
)
{
    // ctx.stats.layer_count and layer_z come from the line contexts of the chain input,
    // layer_times from the G-code analyser: one entry per layer change in all of them.
    Domain::PostProcessPlan plan{lua_identity_plan()};
    plan.entries.front().bundle_files = std::make_shared<
        const Domain::PostProcessBundleFiles>(Domain::PostProcessBundleFiles{
        {"identity.lua",
         "info = {id = 'identity', type = 'gcode.post_processor'}\n"
         "function process(gcode, ctx)\n"
         "    ctx.output:keep_range(1, gcode:count())\n"
         "    local s = ctx.stats\n"
         "    ctx.output:write(string.format('; layer statistics %d %d %d', s.layer_count,\n"
         "        #s.layer_z, #s.layer_times))\n"
         "end\n"}
    });
    const auto runner = std::make_shared<App::Lua::GCodePostProcessorRunner>();
    for (const Job& job : corpus()) {
        INFO(job.name);
        const Exported processed = export_gcode(job, runner, plan);
        REQUIRE(processed.gcode);
        std::optional<std::string> statistics;
        for (size_t i = 0; i < processed.gcode->size(); ++i) {
            const std::string_view line{(*processed.gcode)[i]};
            if (line.starts_with("; layer statistics ")) {
                statistics = std::string{line.substr(19)};
                while (!statistics->empty()
                       && std::isspace(static_cast<unsigned char>(statistics->back())))
                    statistics->pop_back();
            }
        }
        REQUIRE(statistics);
        INFO(*statistics);
        int count{-1}, heights{-2}, times{-3};
        std::istringstream{*statistics} >> count >> heights >> times;
        CHECK(count > 0);
        CHECK(count == heights);
        CHECK(count == times);
    }
}

TEST_CASE("Line contexts agree with the reserved tags and the G-code processor", "[LineContext]")
{
    for (const Job& job : corpus()) {
        INFO(job.name);
        const Exported exported = export_gcode(job);
        REQUIRE(exported.gcode);
        dump(job.name + " annotated", annotated(*exported.gcode));
        const std::vector<std::string> errors = check_contexts(*exported.gcode);
        for (const std::string& error : errors)
            UNSCOPED_INFO(error);
        CHECK(errors.empty());
        const std::vector<std::string> processor_errors =
            check_processor_agreement(*exported.gcode, *processed_moves(exported));
        for (const std::string& error : processor_errors)
            UNSCOPED_INFO(error);
        CHECK(processor_errors.empty());
    }
}

TEST_CASE("Line contexts tag the custom G-code blocks", "[LineContext]")
{
    const std::vector<Job> jobs = corpus();
    auto find_job               = [&jobs](const std::string& name) -> const Job&
    {
        return *std::
            find_if(jobs.begin(), jobs.end(), [&name](const Job& job) { return job.name == name; });
    };

    {
        const Exported exported = export_gcode(find_job("color change, pause and custom G-code"));
        const LineView& gcode   = *exported.gcode;
        CHECK(source_of(gcode, ";START_MARK") == LineSource::StartGCode);
        CHECK(source_of(gcode, ";END_MARK") == LineSource::EndGCode);
        CHECK(source_of(gcode, ";BEFORE_LAYER_MARK") == LineSource::BeforeLayerGCode);
        CHECK(source_of(gcode, ";LAYER_MARK") == LineSource::LayerGCode);
        CHECK(source_of(gcode, ";COLOR_CHANGE_MARK") == LineSource::ColorChange);
        CHECK(source_of(gcode, ";PAUSE_MARK") == LineSource::Pause);
        CHECK(source_of(gcode, ";TEMPLATE_MARK") == LineSource::Template);
        // The free-text custom G-code of the slider with the tags around it.
        const std::vector<Block> custom =
            blocks_of(gcode, ";SLIDER_CUSTOM_MARK", LineSource::CustomGCode);
        REQUIRE(custom.size() == 1);
        CHECK(custom[0].line == LineSource::CustomGCode);
        CHECK(custom[0].first == ";CUSTOM_GCODE\n");
        CHECK(custom[0].last == ";CUSTOM_GCODE_END\n");
        CHECK(custom[0].before == LineSource::LayerGCode);
        CHECK(custom[0].after == LineSource::Generated);
        // The default filament start G-code after the start G-code of the print, the default filament
        // end G-code (two lines) before the end G-code of the print.
        const std::vector<Block> start_filament =
            blocks_of(gcode, "; Filament gcode", LineSource::FilamentStartGCode);
        REQUIRE(start_filament.size() == 1);
        CHECK(start_filament[0].line == LineSource::FilamentStartGCode);
        CHECK(start_filament[0].first == "; Filament gcode\n");
        CHECK(start_filament[0].last == "; Filament gcode\n");
        CHECK(start_filament[0].before == LineSource::Generated);
        CHECK(start_filament[0].after == LineSource::Generated);
        const std::vector<Block> end_filament =
            blocks_of(gcode, "; Filament-specific end gcode", LineSource::FilamentEndGCode);
        REQUIRE(end_filament.size() == 1);
        CHECK(end_filament[0].line == LineSource::FilamentEndGCode);
        CHECK(end_filament[0].first == "; Filament-specific end gcode \n");
        CHECK(end_filament[0].last == ";END gcode for filament\n");
        CHECK(end_filament[0].before == LineSource::Generated);
        CHECK(end_filament[0].after == LineSource::EndGCode);
        // The source is restored after the block.
        CHECK(source_of(gcode, ";START_MARK", 3) == LineSource::Generated);
        CHECK(source_of(gcode, ";PAUSE_MARK", 1) == LineSource::Generated);
        CHECK(source_of(gcode, "; generated by ") == LineSource::Prologue);
        CHECK(source_of(gcode, "; prusaslicer_config = begin") == LineSource::Epilogue);
        CHECK(gcode.objects().size() == 2);
    }
    {
        const Exported exported = export_gcode(find_job("multi-tool with wipe tower"));
        const LineView& gcode   = *exported.gcode;
        CHECK(source_of(gcode, ";TOOLCHANGE_MARK") == LineSource::ToolChangeGCode);
        CHECK(
            source_of(gcode, ";" + std::string(reserved_tag(Tags::Role)) + "Wipe tower")
            == LineSource::WipeTower
        );
        // The tool selection is in the custom tool change G-code inside the wipe tower block.
        const std::vector<std::pair<int, int>> changes = tool_changes(gcode);
        CHECK(std::count(changes.begin(), changes.end(), std::pair{0, 1}) > 0);
        CHECK(std::count(changes.begin(), changes.end(), std::pair{1, 0}) > 0);
        for (const auto& [before, at] : changes)
            CHECK(before != at);
        // The custom tool change G-code before the selection keeps the old tool, the filament
        // start G-code after it carries the new one.
        const std::vector<ToolsAround> toolchanges = tools_around(gcode, ";TOOLCHANGE_MARK");
        CHECK(!toolchanges.empty());
        for (const ToolsAround& tools : toolchanges) {
            if (tools.previous_selection)
                CHECK(tools.line == *tools.previous_selection);
            CHECK(tools.next_selection != tools.line);
        }
        for (const ToolsAround& tools : tools_around(gcode, ";START_FILAMENT_MARK"))
            CHECK(tools.previous_selection == tools.line);
        // The filament start and end G-code inside the tool change of the wipe tower.
        check_filament_blocks(gcode, LineSource::WipeTower);
    }
    {
        // The tool selection is a line of the tool change G-code of the wipe tower only after the
        // unescaping, the writer selects the same tool after it.
        const Exported exported =
            export_gcode(find_job("multi-tool with wipe tower, escaped tool change G-code"));
        const LineView& gcode = *exported.gcode;
        dump("multi-tool with wipe tower, escaped tool change G-code annotated", annotated(gcode));
        CHECK(
            gcode.str().find("\n;TOOLCHANGE_MARK\nT1\n;AFTER_SELECTION_MARK\n") != std::string::npos
        );
        const std::vector<std::pair<int, int>> changes = tool_changes(gcode);
        CHECK(std::count(changes.begin(), changes.end(), std::pair{0, 1}) > 0);
        CHECK(std::count(changes.begin(), changes.end(), std::pair{1, 0}) > 0);
        for (const auto& [before, at] : changes)
            CHECK(before != at);
        const std::vector<ToolsAround> toolchanges = tools_around(gcode, ";TOOLCHANGE_MARK");
        CHECK(!toolchanges.empty());
        for (const ToolsAround& tools : toolchanges) {
            if (tools.previous_selection)
                CHECK(tools.line == *tools.previous_selection);
            CHECK(tools.next_selection != tools.line);
        }
        // The initial tool change is not a part of the wipe tower, its text is not unescaped.
        const std::vector<ToolsAround> after = tools_around(gcode, ";AFTER_SELECTION_MARK");
        CHECK(!after.empty());
        for (const ToolsAround& tools : after)
            CHECK(tools.previous_selection == tools.line);
    }
    {
        // The lower case selection changes the tool, the writer selects the same tool after it.
        const Exported exported = export_gcode(
            find_job("relative extrusion, custom positioning, lower case tool selection")
        );
        const LineView& gcode = *exported.gcode;
        dump(
            "relative extrusion, custom positioning, lower case tool selection annotated",
            annotated(gcode)
        );
        const std::string text = gcode.str();
        CHECK(text.find("\n;TOOLCHANGE_MARK\nt1\n;AFTER_SELECTION_MARK\n") != std::string::npos);
        CHECK(text.find("\n;TOOLCHANGE_MARK\nt0\n;AFTER_SELECTION_MARK\n") != std::string::npos);
        size_t lower_case = 0;
        // The previous selection, none before the first one.
        int previous = -1;
        for (size_t i = 1; i + 1 < gcode.size(); ++i) {
            const std::optional<int> selected = selected_tool(gcode[i]);
            if (selected && gcode[i].front() == 't') {
                ++lower_case;
                CHECK(gcode.context(i - 1).tool == previous);
                CHECK(gcode.context(i).tool == *selected);
                CHECK(gcode.context(i + 1).tool == *selected);
            }
            if (selected)
                previous = *selected;
        }
        CHECK(lower_case > 2);

        // The relative extrusion holds after the positioning round trip of the layer G-code: the next
        // extrusion is an extrusion.
        size_t round_trips = 0;
        for (size_t i = 0; i < gcode.size(); ++i) {
            if (!starts_with(gcode[i], ";POSITIONING_MARK"))
                continue;
            // The lift and the descent, the post-processing may insert lines between them.
            std::vector<size_t> before;
            for (size_t j = i; j-- > 0 && before.size() < 3;)
                if (!starts_with(gcode[j], "M73 "))
                    before.emplace_back(j);
            REQUIRE(before.size() == 3);
            CHECK(gcode[before[0]] == "G90\n");
            CHECK(gcode[before[1]] == "G1 Z-0.2\n");
            CHECK(gcode.context(before[1]).kind == MoveKind::Travel);
            CHECK(gcode[before[2]] == "G1 Z0.2 F600\n");
            CHECK(gcode.context(before[2]).kind == MoveKind::ZHop);
            for (size_t j = i + 1; j < gcode.size(); ++j) {
                const std::string_view line = gcode[j];
                const size_t e              = line.find(" E");
                if (!starts_with(line, "G1 X") || e == std::string_view::npos || line[e + 2] == '-')
                    continue;
                ++round_trips;
                CHECK(gcode.context(j).kind == MoveKind::Extrude);
                break;
            }
        }
        CHECK(round_trips > 10);
    }
    {
        // The writer selects the tool after the custom tool change G-code, outside of a wipe tower.
        const Exported exported = export_gcode(find_job("multi-tool split island"));
        const LineView& gcode   = *exported.gcode;
        dump("multi-tool split island annotated", annotated(gcode));
        const std::vector<std::pair<int, int>> changes = tool_changes(gcode);
        CHECK(std::count(changes.begin(), changes.end(), std::pair{0, 1}) > 0);
        CHECK(std::count(changes.begin(), changes.end(), std::pair{1, 0}) > 0);
        for (const auto& [before, at] : changes)
            CHECK(before != at);
        const std::vector<ToolsAround> toolchanges = tools_around(gcode, ";TOOLCHANGE_MARK");
        CHECK(!toolchanges.empty());
        for (const ToolsAround& tools : toolchanges) {
            if (tools.previous_selection)
                CHECK(tools.line == *tools.previous_selection);
            CHECK(tools.next_selection != tools.line);
        }
        for (const ToolsAround& tools : tools_around(gcode, ";END_FILAMENT_MARK"))
            if (tools.next_selection)
                CHECK(tools.next_selection != tools.line);
        for (const ToolsAround& tools : tools_around(gcode, ";START_FILAMENT_MARK"))
            CHECK(tools.previous_selection == tools.line);
        // The filament start and end G-code of the tool changes of the writer.
        check_filament_blocks(gcode, LineSource::Generated);

        // The perimeters and the infill of the single island are printed by different tools and
        // share the island id.
        std::map<int, std::set<int>> perimeter_tools;
        std::map<int, std::set<int>> infill_tools;
        std::map<int, std::set<int>> islands;
        for (size_t i = 0; i < gcode.size(); ++i) {
            const LineContext& context = gcode.context(i);
            if (context.kind != MoveKind::Extrude || context.object < 0 || context.layer < 0)
                continue;
            islands[context.layer].insert(context.island);
            (is_perimeter(context.role) ? perimeter_tools : infill_tools)[context.layer].insert(
                context.tool
            );
        }
        CHECK(islands.size() > 10);
        for (const auto& [layer, ids] : islands) {
            INFO("layer " << layer);
            CHECK(ids == std::set<int>{0});
        }
        CHECK(!perimeter_tools.empty());
        for (const auto& [layer, tools] : perimeter_tools) {
            INFO("layer " << layer);
            CHECK(tools == std::set<int>{0});
            CHECK(infill_tools[layer] == std::set<int>{1});
        }
    }
    {
        const Exported exported = export_gcode(find_job("sequential print"));
        const LineView& gcode   = *exported.gcode;
        CHECK(source_of(gcode, ";BETWEEN_OBJECTS_MARK") == LineSource::BetweenObjects);
        // The layer index restarts with each object.
        std::set<int32_t> first_layer_objects;
        for (size_t i = 0; i < gcode.size(); ++i)
            if (gcode.context(i).kind == MoveKind::Extrude
                && gcode.context(i).layer == 0
                && gcode.context(i).object >= 0)
                first_layer_objects.insert(gcode.context(i).object);
        CHECK(first_layer_objects == std::set<int32_t>{0, 1});
    }
}

TEST_CASE("The corpus exercises the covered features", "[LineContext]")
{
    const std::vector<Job> jobs = corpus();
    auto find_job               = [&jobs](const std::string& name) -> const Job&
    {
        return *std::
            find_if(jobs.begin(), jobs.end(), [&name](const Job& job) { return job.name == name; });
    };

    {
        const Exported exported = export_gcode(find_job("arc fitting"));
        CHECK((
            contains_line_starting(*exported.gcode, "G2 ")
            || contains_line_starting(*exported.gcode, "G3 ")
        ));
    }
    {
        // The cooling slows the layers down.
        const Job& job        = find_job("cooling slowdown");
        const Exported cooled = export_gcode(job);
        Job uncooled_job      = job;
        uncooled_job.config.filament[0].items.opt("cooling").set(false);
        const Exported uncooled = export_gcode(uncooled_job);
        CHECK(min_feedrate(*cooled.gcode) < min_feedrate(*uncooled.gcode));
        // The consistent surface logic splits moves to restore the speed before the perimeters.
        CHECK(extrusion_moves(*cooled.gcode) > extrusion_moves(*uncooled.gcode));
    }
    {
        const Exported exported = export_gcode(find_job("gcode substitutions"));
        const LineView& gcode   = *exported.gcode;
        const std::string text  = gcode.str();
        CHECK(text.find("\nG28 ; home\n") != std::string::npos);
        CHECK(text.find(";WIDTH:") != std::string::npos);
        CHECK(text.find(";TYPE:External perimeter\n;WIDTH:") == std::string::npos);
        CHECK(contains_line_starting(gcode, "; end of perimeters"));
        CHECK(contains_line_starting(gcode, "; retracted"));
        CHECK(contains_line_starting(gcode, "; printing object "));
    }
    {
        const Exported exported =
            export_gcode(find_job("labels disabled, line count changing substitutions"));
        const LineView& gcode = *exported.gcode;
        CHECK(!contains_line_starting(gcode, "; printing object "));
        CHECK(contains_line_starting(gcode, "; empty write"));
        CHECK(!contains_line_starting(gcode, ";DELETE_MARK"));

        // The deleted line does not move the end of the start G-code.
        CHECK(source_of(gcode, ";START_MARK") == LineSource::StartGCode);
        CHECK(source_of(gcode, ";START_MARK", 1) == LineSource::StartGCode);
        CHECK(source_of(gcode, ";START_MARK", 2) == LineSource::StartGCode);
        CHECK(source_of(gcode, ";START_MARK", 3) == LineSource::Generated);

        // The expanded line keeps the context of the before layer G-code, the next line does not.
        size_t expanded = 0;
        for (size_t i = 1; i + 2 < gcode.size(); ++i) {
            if (!starts_with(gcode[i], ";BEFORE_LAYER_MARK "))
                continue;
            ++expanded;
            CHECK(starts_with(gcode[i + 1], ";EXPANDED_MARK"));
            CHECK(gcode.context(i - 1).source == LineSource::Generated);
            CHECK(gcode.context(i).source == LineSource::BeforeLayerGCode);
            CHECK(gcode.context(i + 1).source == LineSource::BeforeLayerGCode);
            CHECK(gcode.context(i + 1).layer == gcode.context(i).layer);
            CHECK(gcode.context(i + 2).source == LineSource::Generated);
        }
        CHECK(expanded > 10);
    }
}

TEST_CASE("Spoofed line context markers are escaped", "[LineContext]")
{
    Job job{"spoofing", base_config(), {TestMesh::cube_20x20x20}};
    job.config.printer.items.opt("start_gcode").set(";@ctx layer=9999 source=13\nG28");
    job.config.printer.items.opt("layer_gcode").set(";@ctx object=7");
    job.config.print.items.opt("gcode_substitutions")
        .set(std::vector<std::string>{"M84", ";@ctx tool=5\\nM84", "", ""});
    job.custom_gcode = Info{
        Mode::SingleExtruder,
        {Item{.print_z = 2.0, .type = Type::Custom, .extruder = 1, .extra = ";@ctx role=3"}}
    };

    const Exported exported = export_gcode(job);
    const LineView& gcode   = *exported.gcode;
    const std::string text  = gcode.str();
    dump(job.name, annotated(gcode));
    CHECK(text.find("\n; @ctx layer=9999 source=13\n") != std::string::npos);
    CHECK(text.find("\n; @ctx object=7\n") != std::string::npos);
    CHECK(text.find("\n; @ctx tool=5\nM84") != std::string::npos);
    CHECK(text.find("\n; @ctx role=3\n") != std::string::npos);
    for (const std::string_view line : gcode)
        CHECK(!is_context_marker(line));
    for (size_t i = 0; i < gcode.size(); ++i) {
        CHECK(gcode.context(i).layer != 9999);
        CHECK(gcode.context(i).object != 7);
        CHECK(gcode.context(i).tool != 5);
    }
    CHECK(check_contexts(gcode).empty());

    // The custom G-code is reported as containing a reserved keyword.
    const auto warning = std::find_if(
        exported.warnings.begin(),
        exported.warnings.end(),
        [](const Biz::Slicing::Warning& warning)
        { return warning.code == Biz::Slicing::WarningCode::CustomGCodeReservedKeywords; }
    );
    REQUIRE(warning != exported.warnings.end());
    const auto& reports =
        std::get<Biz::Slicing::CustomGCodeReservedKeywordsWarningPayload>(warning->payload).reports;
    CHECK(reports.find("@ctx layer=9999") != std::string::npos);
}

TEST_CASE(
    "A color change keeps the E position its G-code leaves after a firmware retraction",
    "[retraction]"
)
{
    // The color change G-code de-retracts by itself and sets E5. With absolute E, the first extrusion after it
    // continues from E5: the slicer emits no de-retraction and keeps no E reset of its own.
    const double restart_extra = GENERATE(0., -1.);
    CAPTURE(restart_extra);
    Job job{
        "color change with firmware retraction",
        base_config(),
        {TestMesh::cube_20x20x20},
        {},
        1
    };
    job.config.printer.items.opt("use_relative_e_distances").set(false);
    job.config.printer.items.opt("use_firmware_retraction").set(true);
    job.config.print.items.opt("retract_layer_change").set(true);
    job.config.print.items.opt("retract_restart_extra").set(restart_extra);
    // Travels do not retract, nothing resets E between the color change and the first extrusion after it.
    job.config.print.items.opt("retract_before_travel").set(1000.);
    job.config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    job.config.printer.items.opt("color_change_gcode")
        .set(std::string{"M600 ;COLOR_CHANGE_MARK\nG92 E5\n{e_position[0] = 5}"});
    job.custom_gcode = Info{
        Mode::SingleExtruder,
        {Item{.print_z = 2.0, .type = Type::ColorChange, .extruder = 1, .color = "#FF0000"}}
    };
    const Exported exported = export_gcode(job);
    REQUIRE(exported.gcode);

    // The E position of the firmware, which G10 and G11 do not change.
    double e{0.};
    bool after_color_change{false};
    int checked{0};
    for (const std::string_view raw : *exported.gcode) {
        std::string_view line{raw.substr(0, raw.find(';'))};
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
            line.remove_suffix(1);
        if (raw.find("COLOR_CHANGE_MARK") != std::string_view::npos)
            after_color_change = true;
        std::vector<std::string> words;
        boost::split(words, std::string{line}, boost::is_any_of(" "), boost::token_compress_on);
        if (words.empty() || words.front().empty())
            continue;
        std::optional<double> new_e;
        bool moves_xy{false};
        for (size_t i = 1; i < words.size(); ++i) {
            if (words[i].empty())
                continue;
            if (words[i][0] == 'E')
                new_e = std::stod(words[i].substr(1));
            moves_xy = moves_xy || words[i][0] == 'X' || words[i][0] == 'Y';
        }
        if (words.front() == "G92") {
            if (new_e)
                e = *new_e;
        } else if ((words.front() == "G1" || words.front() == "G2" || words.front() == "G3")
                   && new_e)
        {
            if (moves_xy) {
                INFO("An extruding move from E" << e << ", line " << raw);
                CHECK(*new_e > e);
                if (after_color_change) {
                    // The first extrusion after the color change.
                    CHECK(e == Catch::Approx(5.));
                    ++checked;
                    after_color_change = false;
                }
            }
            e = *new_e;
        }
    }
    CHECK(checked == 1);
}

namespace {
// The custom G-code block at the end of the print, which holds the filament end G-code: from the last
// role tag before the end G-code of base_config() to it.
std::string end_of_print_block(const std::string& text)
{
    const size_t end = text.find("\n;END_MARK\n");
    REQUIRE(end != std::string::npos);
    const size_t start = text.rfind("\n;TYPE:Custom\n", end);
    REQUIRE(start != std::string::npos);
    return text.substr(start, end - start + 1);
}
} // namespace

TEST_CASE("The filament end G-code ends a tool started by a tool change of the custom G-codes", "[LineContext][Multi]")
{
    // The end of the print processes the filament end G-code of the extruders the G-code uses. A tool
    // change of the custom G-codes starts an extruder that no object is assigned to.
    Job job{"tool change of the custom G-codes", base_config(2), {TestMesh::cube_20x20x20}};
    job.config.filament.at(0).items.opt("end_filament_gcode").set(std::string{"; END_FILAMENT_0"});
    job.config.filament.at(1).items.opt("end_filament_gcode").set(std::string{"; END_FILAMENT_1"});
    job.config.print.items.opt("wipe_tower").set(false);
    job.custom_gcode = Info{
        Mode::MultiAsSingle, {Item{.print_z = 2.0, .type = Type::ToolChange, .extruder = 2}}
    };
    const Exported exported = export_gcode(job);
    REQUIRE(exported.gcode);
    const std::string block = end_of_print_block(exported.gcode->str());
    CHECK(block.find("\n; END_FILAMENT_0\n") != std::string::npos);
    INFO("The extruder started by the tool change ends its filament.");
    CHECK(block.find("\n; END_FILAMENT_1\n") != std::string::npos);
}

TEST_CASE("The filament end G-code ends the extruder of the wipe tower only", "[LineContext][Multi]")
{
    // The objects print with the first two extruders, the wipe tower with the third one only.
    Job job{
        "wipe tower extruder",
        base_config(3),
        {TestMesh::cube_20x20x20, TestMesh::cube_20x20x20}
    };
    job.extruders = {1, 2};
    job.parts     = true;
    job.config.print.items.opt("wipe_tower").set(true);
    job.config.print.items.opt("wipe_tower_extruder").set(3);
    // The wipe tower requires relative extrusions (with a reset at each layer) and supports
    // printed without a tool change.
    job.config.printer.items.opt("use_relative_e_distances").set(true);
    job.config.printer.items.opt("layer_gcode").set(";LAYER_MARK [layer_num]\nG92 E0");
    job.config.print.items.opt("support_material_extruder").set(0);
    job.config.print.items.opt("support_material_interface_extruder").set(0);
    for (int i = 0; i < 3; ++i) {
        job.config.filament[i]
            .items.opt("end_filament_gcode")
            .set("; END_FILAMENT_" + std::to_string(i));
    }
    const Exported exported = export_gcode(job);
    REQUIRE(exported.gcode);
    const std::string block = end_of_print_block(exported.gcode->str());
    CHECK(block.find("\n; END_FILAMENT_0\n") != std::string::npos);
    CHECK(block.find("\n; END_FILAMENT_1\n") != std::string::npos);
    INFO("The extruder used by the wipe tower only ends its filament.");
    CHECK(block.find("\n; END_FILAMENT_2\n") != std::string::npos);
}
