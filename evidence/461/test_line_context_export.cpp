#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Domain/CustomGCode.hpp"
#include "libslic3r/ExtrusionRole.hpp"
#include "libslic3r/GCode.hpp"
#include "libslic3r/Print.hpp"
#include "test_data.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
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
    std::vector<Biz::Slicing::Warning> warnings;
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

// Exports the G-code of a model built by build_model().
Exported export_gcode(const Job& job, Domain::Model& model)
{
    // Apply with the extruders, the custom G-codes and a wipe tower away from the objects.
    Print print;
    Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    for (const Domain::ModelObject* object : model.objects)
        for (Domain::ModelInstance* instance : object->instances)
            bed_instance.model_instances.push_back(instance);
    bed_instance.custom_gcode        = job.custom_gcode;
    bed_instance.wipe_tower.position = Vec2d{10., 10.};
    const auto preset_metadata = Test::create_dummy_selected_preset_metadata(job.config.hw_config);
    const auto metadata = Biz::Slicing::build_gcode_metadata({}, preset_metadata, job.config);
    const auto result   = print.update(
        model,
        job.config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(metadata, preset_metadata, job.config)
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
    exported.gcode = print.process_gcode().const_gcode();
    return exported;
}

Exported export_gcode(const Job& job)
{
    Domain::Model model;
    build_model(job, model);
    return export_gcode(job, model);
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
        job.config.filament[0].items.opt("slowdown_below_layer_time").set(60);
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

} // namespace

TEST_CASE("Line context corpus export", "[LineContextExport]")
{
    for (const Job& job : corpus()) {
        const Exported exported = export_gcode(job);
        REQUIRE(exported.gcode);
        dump(job.name + " master", normalized(*exported.gcode));
    }
}
