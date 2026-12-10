#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/ConfigExport.hpp"
#include "Slic3r/App/Wildcards.hpp"
#include "Slic3r/Biz/Config/ConfigFile.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <iterator>
#include <memory>
#include <optional>
#include <string>

// File > Export > Export Config without the UI: the file it writes and the message of a failure.

namespace {

namespace fs = boost::filesystem;
using Slic3r::App::ConfigExport::export_config;
using Slic3r::Domain::ConfigContainer;

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::unique_ptr<ConfigContainer> make_config_container()
{
    using namespace Slic3r::Domain;
    Preset::SelectedPresetMetadata metadata{
        .hw_config = Preset::HwPrinterConfig{
            .technology = PrinterTechnology::FFF,
            .tool_count = 1,
            .tools      = Preset::HwToolConfigs(1)
        }
    };
    metadata.tools.resize(1);
    metadata.materials.resize(1);
    ConfigPackFDM config;
    config.print.items.opt("perimeters").set(5);

    auto config_container                       = std::make_unique<ConfigContainer>();
    config_container->mutable_selected_preset() = Preset::SelectedPreset::make(metadata, config);
    return config_container;
}

} // namespace

TEST_CASE("Export Config writes the configuration file of --save", "[ConfigExport]")
{
    const Tests::TestTempDir temp_dir;
    const std::unique_ptr<ConfigContainer> config_container = make_config_container();
    const fs::path path = temp_dir.path() / Slic3r::App::ConfigExport::DEFAULT_FILE_NAME;

    CHECK_FALSE(export_config(*config_container, path).has_value());
    CHECK(read_file(path) == Slic3r::Biz::Config::configuration_file_content(*config_container));
}

TEST_CASE("Export Config tells where and why it could not write the file", "[ConfigExport]")
{
    const Tests::TestTempDir temp_dir;
    const std::unique_ptr<ConfigContainer> config_container = make_config_container();
    const fs::path path = temp_dir.path() / "missing-dir" / "config.json";

    const std::optional<std::string> error = export_config(*config_container, path);
    REQUIRE(error.has_value());
    CHECK(error->find(path.string()) != std::string::npos);
    CHECK_FALSE(fs::exists(path));
}

TEST_CASE("The file dialog of Export Config offers JSON files", "[ConfigExport]")
{
    const std::string wildcards =
        Slic3r::App::Wildcards::generate_wildcards(Slic3r::App::Wildcards::TypeFlag::Config);
    CHECK(wildcards == "PrusaSlicer 3.0 configuration files (*.json)|*.json;*.JSON");
}
