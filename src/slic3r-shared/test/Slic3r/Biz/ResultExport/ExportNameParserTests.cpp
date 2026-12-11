#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/ResultExport/ExportNameParser.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using namespace Slic3r;

namespace {

// A project interactor with the test preset bundle and a new project with a cube on its bed.
struct ExportNameFixture
{
    ExportNameFixture()
    {
        // The physical printer storage reads the data directory when the interactor is created.
        set_data_dir(Tests::get_datadir().string());
        project_interactor = std::make_unique<Biz::ProjectInteractor>(
            workbench, dispatcher, thumbnail_image_generator
        );
        project_interactor->preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_id = project_interactor->new_project();
        project_interactor->scene_interactor().new_object_from_mesh(
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::make_cube(20., 20., 20.)}
        );
    }

    ~ExportNameFixture()
    {
        for (const std::string& uuid : stored_uuids) {
            physical_printers().remove_uuid(uuid);
        }
    }

    Biz::PhysicalPrinter::PhysicalPrinterInteractor& physical_printers()
    {
        return project_interactor->physical_printer_interactor();
    }

    void set_output_filename_format(const std::string& format)
    {
        Domain::ConfigContainer& cc{*workbench.project(project_id).config_containers().front()};
        Domain::Preset::SelectedPreset& preset{cc.mutable_selected_preset()};
        REQUIRE(std::holds_alternative<Domain::PrintSettings>(preset.print.values));
        std::get<Domain::PrintSettings>(preset.print.values)
            .items.opt("output_filename_format")
            .set(format);
    }

    // Saves a physical printer which exports to a file, and selects it.
    void select_stored_printer(const std::string& name)
    {
        Biz::PhysicalPrinter::PhysicalPrinterConfig printer;
        printer.payload   = Biz::PhysicalPrinter::FileSystemExport{false};
        printer.name      = name;
        printer.hw_config = project_interactor->preset_interactor().current_printer_config();
        stored_uuids.push_back(physical_printers().save_physical_printer(printer).value());
        physical_printers().select_uuid(stored_uuids.back());
    }

    std::string export_name()
    {
        const std::optional<Biz::ExportNameParser::ExportNameData> data{
            Biz::ExportNameParser::parse_export_name_before_slicing(*project_interactor)
        };
        REQUIRE(data.has_value());
        return data->filename;
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    Test::MockThumbnailImageGenerator thumbnail_image_generator;
    std::unique_ptr<Biz::ProjectInteractor> project_interactor;
    Domain::SelectionId project_id{};
    std::vector<std::string> stored_uuids;
    // Closes the dispatcher first.
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
};

} // namespace

TEST_CASE(
    "The physical printer placeholder of the output file name is the name of the selected printer",
    "[ResultExport][PhysicalPrinter]"
)
{
    ExportNameFixture fixture;

    // A printer which only exports to a file counts too (owner decision on #215).
    fixture.select_stored_printer("Office MK4 printer");
    REQUIRE(fixture.physical_printers().selected_physical_printer_data() != nullptr);
    // Edited after the printer is selected: this test setup cannot answer the question about
    // unsaved preset changes which selecting a printer may ask.
    fixture.set_output_filename_format("pp-{physical_printer_preset}-x.gcode");
    CHECK(fixture.export_name() == "pp-OfficeMK4printer-x.gcode");
}
