#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Domain/Bed.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ConfigDef.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

using Slic3r::Domain::BoundingBox3d;
using Slic3r::Domain::FloatOrPercentage;
using Slic3r::Domain::ModelObject;
using Slic3r::Domain::Project;
using Slic3r::Domain::Vec2d;
using Slic3r::Domain::Vec3d;

using namespace Slic3r;
using namespace Slic3r::App;
using namespace Slic3r::Biz;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

TEST_CASE("CLI slices a single-tool 3MF project", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path     = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path exported_3mf_path = temp_dir.path() / "cube.3mf";
    const fs::path gcode_path        = temp_dir.path() / "print.gcode";

    for (const TestProfileSet& profile_set : resolved_profile_sets()) {
        App::InitParams export_params = make_params(profile_set);
        export_params.input.input_files.push_back(cube_stl_path.string());
        export_params.action.export_3mf = true;
        export_params.misc.output       = exported_3mf_path.string();

        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
        REQUIRE(fs::exists(exported_3mf_path));

        App::InitParams slice_params;
        slice_params.input.input_files.push_back(exported_3mf_path.string());
        slice_params.action.export_gcode = true;
        slice_params.misc.output         = gcode_path.string();

        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(fs::exists(gcode_path));
        REQUIRE(fs::file_size(gcode_path) > 0);
    }
}

TEST_CASE("CLI slices multiple STL inputs into separate G-codes", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path first_cube_stl_path  = write_cube_stl(temp_dir.path(), "cube_a.stl", 20.);
    const fs::path second_cube_stl_path = write_cube_stl(temp_dir.path(), "cube_b.stl", 20.);

    App::InitParams slice_params = make_params(resolved_profile_sets().front());
    slice_params.input.input_files.push_back(first_cube_stl_path.string());
    slice_params.input.input_files.push_back(second_cube_stl_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = temp_dir.path().string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    REQUIRE(count_gcode_files(temp_dir.path()) == 2);
}

TEST_CASE("CLI fails for objects scaled outside the print volume instead of freezing", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "huge.gcode";

    App::InitParams slice_params = make_params(resolved_profile_sets().front());
    slice_params.input.input_files.push_back(cube_stl_path.string());
    slice_params.transform.scale     = FloatOrPercentage{100.0};
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = gcode_path.string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_FAILURE);
    REQUIRE_FALSE(fs::exists(gcode_path));
    REQUIRE(count_gcode_files(temp_dir.path()) == 0);
}

TEST_CASE("CLI centers a loaded STL on the bed", "[cli][timeout]")
{
    constexpr double cube_size = 20.;

    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path     = write_cube_stl(temp_dir.path(), "cube.stl", cube_size);
    const fs::path exported_3mf_path = temp_dir.path() / "cube.3mf";

    const auto export_and_load = [&](const bool dont_arrange)
    {
        App::InitParams export_params = make_params(resolved_profile_sets().front());
        export_params.input.input_files.push_back(cube_stl_path.string());
        export_params.transform.dont_arrange = dont_arrange;
        export_params.action.export_3mf      = true;
        export_params.misc.output            = exported_3mf_path.string();

        REQUIRE(CLI::run(export_params) == EXIT_SUCCESS);
        return FileLoadingLogic::load_file_as_project(
            exported_3mf_path,
            Domain::Preset::Bundle{},
            nullptr
        );
    };

    const Project centered_project       = export_and_load(false);
    const ModelObject& centered_object   = *centered_project.model().objects.front();
    const Vec3d centered_instance_center = Algorithms::BoundingBox::center(
        Algorithms::ModelObject::instance_bounding_box(centered_object, 0, false)
    );
    const Vec2d bed_center = centered_project.config_containers().front()->bed().center();

    CHECK(centered_instance_center.x() == Catch::Approx(bed_center.x()).margin(Domain::EPSILON));
    CHECK(centered_instance_center.y() == Catch::Approx(bed_center.y()).margin(Domain::EPSILON));

    // Only the instance transformation may change, the mesh keeps the coordinates of the STL.
    const BoundingBox3d mesh_bounding_box = centered_object.volumes.front()->mesh().bounding_box();
    CHECK(mesh_bounding_box.min.x() == Catch::Approx(0.).margin(Domain::EPSILON));
    CHECK(mesh_bounding_box.max.x() == Catch::Approx(cube_size).margin(Domain::EPSILON));

    // --dont-arrange keeps the original XY coordinates of the source file.
    const Project original_project       = export_and_load(true);
    const Vec3d original_instance_center = Algorithms::BoundingBox::center(
        Algorithms::ModelObject::instance_bounding_box(
            *original_project.model().objects.front(),
            0,
            false
        )
    );

    CHECK(original_instance_center.x() == Catch::Approx(cube_size / 2.).margin(1e-3));
    CHECK(original_instance_center.y() == Catch::Approx(cube_size / 2.).margin(1e-3));
}

TEST_CASE("CLI exports an SLA archive for every SLA printer", "[cli][sla][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);

    for (const TestProfileSet& profile_set : resolved_sla_profile_sets()) {
        INFO(profile_set.printer_profile_name);
        const fs::path output_dir = temp_dir.path() / "out";
        fs::remove_all(output_dir);
        fs::create_directories(output_dir);

        App::InitParams slice_params = make_params(profile_set);
        slice_params.input.input_files.push_back(cube_stl_path.string());
        slice_params.action.export_sla = true;
        slice_params.misc.output       = output_dir.string();

        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);

        const std::vector<fs::path> archives = find_sla_archives(output_dir);
        REQUIRE(archives.size() == 1);
        const std::string job_name = archives.front().stem().string();

        const std::optional<std::string> config_ini = read_zip_entry(archives.front(), "config.ini");
        REQUIRE(config_ini.has_value());
        CHECK(config_ini->find("jobDir = " + job_name + "\n") != std::string::npos);
        CHECK(config_ini->find("layerHeight = 0.05\n") != std::string::npos);
        // The first layer and some layer inside the 20 mm tall cube (plus support elevation and pad).
        CHECK(read_zip_entry(archives.front(), job_name + "00000.png").has_value());
        CHECK(read_zip_entry(archives.front(), job_name + "00400.png").has_value());
    }
}

TEST_CASE("CLI slices an SLA 3MF project", "[cli][sla][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path     = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path exported_3mf_path = temp_dir.path() / "cube.3mf";
    const fs::path archive_path      = temp_dir.path() / "print.sl1";

    App::InitParams export_params = make_params(resolved_sla_profile_sets().front());
    export_params.input.input_files.push_back(cube_stl_path.string());
    export_params.action.export_3mf = true;
    export_params.misc.output       = exported_3mf_path.string();

    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
    REQUIRE(fs::exists(exported_3mf_path));

    // No profiles given: everything has to come from the 3MF.
    App::InitParams slice_params;
    slice_params.input.input_files.push_back(exported_3mf_path.string());
    slice_params.action.export_sla = true;
    slice_params.misc.output       = archive_path.string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    REQUIRE(fs::exists(archive_path));
    const std::optional<std::string> config_ini = read_zip_entry(archive_path, "config.ini");
    REQUIRE(config_ini.has_value());
    CHECK(config_ini->find("layerHeight = 0.05\n") != std::string::npos);
    // The job is named after the requested output, not after the output filename format.
    CHECK(config_ini->find("jobDir = print\n") != std::string::npos);
    CHECK(read_zip_entry(archive_path, "print00000.png").has_value());
}

TEST_CASE("CLI does not export G-code for an SLA printer", "[cli][sla]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "print.gcode";

    App::InitParams slice_params = make_params(resolved_sla_profile_sets().front());
    slice_params.input.input_files.push_back(cube_stl_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = gcode_path.string();

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK_FALSE(fs::exists(gcode_path));
    CHECK(count_gcode_files(temp_dir.path()) == 0);
    CHECK(find_sla_archives(temp_dir.path()).empty());
}

namespace {

struct VaseGCode
{
    // The values of the configuration block.
    std::map<std::string, std::string> config;
    // Per layer: whether it has extrusions with a Z move (the spiral vase filter raises Z along the
    // extrusions of the spiral) and extrusions without one.
    std::vector<std::pair<bool, bool>> layers;

    // A spiral layer has extrusions with a Z move only. The first layer is not one, it also has the
    // purge line of the start G-code.
    static bool is_spiral(const std::pair<bool, bool>& layer)
    {
        return layer.first && !layer.second;
    }

    std::size_t spiral_layers() const
    {
        return std::ranges::count_if(layers, is_spiral);
    }

    // The layers with flat extrusions after the first spiral layer. The last layer is flat in vase mode as well:
    // the spiral ends on it.
    std::vector<std::size_t> flat_layers_in_spiral() const
    {
        std::vector<std::size_t> result;
        const auto first{std::ranges::find_if(layers, is_spiral)};
        for (auto it = first; it != layers.end() && it != layers.end() - 1; ++it) {
            if (it->second) {
                result.push_back(static_cast<std::size_t>(it - layers.begin()));
            }
        }
        return result;
    }
};

// Reads an ASCII G-code with relative extrusion distances.
VaseGCode read_vase_gcode(const fs::path& path)
{
    boost::nowide::ifstream file(path.string());
    REQUIRE(bool(file));
    VaseGCode result;
    bool relative_e{false};
    for (std::string line; std::getline(file, line);) {
        if (line.starts_with("M83")) {
            relative_e = true;
        }
        if (line.starts_with(";LAYER_CHANGE")) {
            result.layers.emplace_back(false, false);
            continue;
        }
        if (line.starts_with("; ")) {
            const std::size_t separator{line.find(" = ")};
            if (separator != std::string::npos) {
                result.config[line.substr(2, separator - 2)] = line.substr(separator + 3);
            }
            continue;
        }
        if (!line.starts_with("G1 ") || result.layers.empty()) {
            continue;
        }
        std::istringstream words{line.substr(3, line.find(';') - 3)};
        bool xy{false};
        bool z{false};
        double e{0.};
        for (std::string word; words >> word;) {
            xy = xy || word.front() == 'X' || word.front() == 'Y';
            z  = z || word.front() == 'Z';
            if (word.front() == 'E') {
                e = std::stod(word.substr(1));
            }
        }
        if (!xy || e <= 0.) {
            continue;
        }
        REQUIRE(relative_e);
        (z ? result.layers.back().first : result.layers.back().second) = true;
    }
    return result;
}

} // namespace

TEST_CASE("CLI slices spiral vase of a configuration file in vase mode", "[cli][timeout]")
{
    // A configuration of PrusaSlicer 3.0 with spiral vase set as a print value, and print values
    // that spiral vase cannot print: the configuration slices as in vase mode.
    using Biz::Format::ProjectFileConstants::CONFIGURATION;
    const ScopedTempDir temp_dir;
    const fs::path config_path            = temp_dir.path() / "config.json";
    App::InitParams save_params           = make_params(resolved_profile_sets().front());
    save_params.action.configuration_save = true;
    save_params.misc.output               = config_path.string();
    REQUIRE(App::CLI::run(save_params) == EXIT_SUCCESS);

    nlohmann::ordered_json config;
    {
        boost::nowide::ifstream file(config_path.string());
        config = nlohmann::ordered_json::parse(file);
    }
    nlohmann::ordered_json& print{
        config.at(CONFIGURATION).at(Domain::get_location_name(Domain::FDMConfigLocation::Print))
    };
    print.at("spiral_vase")      = true;
    print.at("perimeters")       = 3;
    print.at("top_solid_layers") = 5;
    {
        boost::nowide::ofstream file(config_path.string());
        file << config.dump(2);
    }

    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "vase.gcode";
    App::InitParams slice_params;
    slice_params.input.config_files = {config_path.string()};
    slice_params.input.input_files.push_back(cube_stl_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = gcode_path.string();
    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);

    const VaseGCode gcode{read_vase_gcode(gcode_path)};
    // The configuration block has the values of the presets, without the vase mode layer.
    CHECK(gcode.config.at("spiral_vase") == "1");
    // Every layer above the solid bottom of the 20 mm cube is a part of the spiral.
    CHECK(gcode.spiral_layers() > gcode.layers.size() / 2);
    INFO("layers: " << gcode.layers.size());
    CHECK(gcode.flat_layers_in_spiral() == std::vector<std::size_t>{});

    // Saved files keep what the user set: the plain print value, without the vase mode layer that
    // is added for slicing only.
    const std::string macro_overrides{
        Domain::get_location_name(Domain::FDMConfigLocation::MacroOverrides)
    };
    const auto has_vase_mode_layer = [&macro_overrides](const auto& configuration)
    {
        return configuration.contains(macro_overrides)
            && configuration.at(macro_overrides).contains(Domain::vase_mode_layer_id());
    };
    const std::string print_location{Domain::get_location_name(Domain::FDMConfigLocation::Print)};

    // --save of the loaded configuration (the file of Export Config).
    const fs::path saved_config_path = temp_dir.path() / "saved.json";
    App::InitParams resave_params;
    resave_params.input.config_files        = {config_path.string()};
    resave_params.action.configuration_save = true;
    resave_params.misc.output               = saved_config_path.string();
    REQUIRE(App::CLI::run(resave_params) == EXIT_SUCCESS);
    nlohmann::ordered_json saved_config_file;
    {
        boost::nowide::ifstream file(saved_config_path.string());
        saved_config_file = nlohmann::ordered_json::parse(file);
    }
    const nlohmann::ordered_json& saved_configuration{saved_config_file.at(CONFIGURATION)};
    CHECK(saved_configuration.at(print_location).at("spiral_vase") == true);
    CHECK(saved_configuration.at(print_location).at("perimeters") == 3);
    CHECK_FALSE(has_vase_mode_layer(saved_configuration));

    // The saved configuration slices the same toolpaths.
    const fs::path resaved_gcode_path = temp_dir.path() / "vase-saved.gcode";
    slice_params.input.config_files = {saved_config_path.string()};
    slice_params.misc.output        = resaved_gcode_path.string();
    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    CHECK(read_gcode_commands(resaved_gcode_path) == read_gcode_commands(gcode_path));

    // The 3MF project stores the plain print value as well, and slices the same toolpaths.
    const fs::path project_path = temp_dir.path() / "vase.3mf";
    App::InitParams export_params;
    export_params.input.config_files = {config_path.string()};
    export_params.input.input_files.push_back(cube_stl_path.string());
    export_params.action.export_3mf = true;
    export_params.misc.output       = project_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
    using Biz::Format::ProjectFileConstants::CONFIG_CONTAINERS;
    using Biz::Format::ProjectFileConstants::PRUSA_PROJECT_FILEPATH;
    const std::optional<std::string> project_json{
        read_zip_entry(project_path, std::string{PRUSA_PROJECT_FILEPATH})
    };
    REQUIRE(project_json.has_value());
    const nlohmann::json project = nlohmann::json::parse(*project_json);
    const nlohmann::json& project_configuration{
        project.at(std::string{CONFIG_CONTAINERS}).front().at(std::string{CONFIGURATION})
    };
    CHECK(project_configuration.at(print_location).at("spiral_vase") == true);
    CHECK_FALSE(has_vase_mode_layer(project_configuration));

    const fs::path project_gcode_path = temp_dir.path() / "vase-project.gcode";
    App::InitParams project_slice_params;
    project_slice_params.input.input_files.push_back(project_path.string());
    project_slice_params.action.export_gcode = true;
    project_slice_params.misc.output         = project_gcode_path.string();
    REQUIRE(App::CLI::run(project_slice_params) == EXIT_SUCCESS);
    CHECK(read_gcode_commands(project_gcode_path) == read_gcode_commands(gcode_path));
}
