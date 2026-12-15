#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/ResultExport/ExportNameParser.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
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

#include <chrono>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

using namespace Slic3r;

namespace {

// The status updates of the slicing, so that a failed slicing shows its errors.
struct StatusUpdateLog : public Biz::Slicing::IStatusListener
{
    void
    on_status_changed(const Biz::Slicing::StatusUpdate status, const Domain::SlicingId) override
    {
        std::ostringstream line;
        line << status;
        lines.push_back(line.str());
    }

    std::vector<std::string> lines;
};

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
        project_interactor->slicing_interactor().add_listener<Biz::Slicing::IStatusListener>(
            &status_listener
        );
        project_interactor->slicing_interactor().add_listener<Biz::Slicing::IStatusListener>(
            &status_update_log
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

    void set_binary_gcode(const bool supported)
    {
        Domain::ConfigContainer& cc{*workbench.project(project_id).config_containers().front()};
        Domain::Preset::SelectedPreset& preset{cc.mutable_selected_preset()};
        REQUIRE(std::holds_alternative<Domain::PrinterSettings>(preset.printer.values));
        std::get<Domain::PrinterSettings>(preset.printer.values)
            .items.opt("binary_gcode")
            .set(supported);
    }

    void set_end_gcode(const std::string& gcode)
    {
        Domain::ConfigContainer& cc{*workbench.project(project_id).config_containers().front()};
        Domain::Preset::SelectedPreset& preset{cc.mutable_selected_preset()};
        REQUIRE(std::holds_alternative<Domain::PrinterSettings>(preset.printer.values));
        std::get<Domain::PrinterSettings>(preset.printer.values).items.opt("end_gcode").set(gcode);
    }

    // Passes the edited configuration to the process of the selected bed, as the CLI does.
    void update_selected_bed_process()
    {
        // The test preset bundle evaluates its single-tool printer with every tool override
        // enabled, which Print::apply() rejects (ToolOverridesInSingleToolPrint). This happens
        // with or without a selected physical printer. Disable the overrides, the tool then
        // uses the print values.
        Domain::ConfigContainer& selected{
            *workbench.project(project_id).config_containers().front()
        };
        for (auto& tool : selected.mutable_selected_preset().tools) {
            Domain::ConfigOverrides& overrides{tool.config_box().overrides};
            std::vector<std::string> keys;
            for (const Domain::ConfigItem& item : overrides.overridden_items()) {
                keys.push_back(item.name());
            }
            for (const std::string& key : keys) {
                overrides.disable(key);
            }
        }

        Domain::Project& project{workbench.project(project_id)};
        const Domain::ConfigContainer& cc{project_interactor->selected_config_container()};
        const Domain::BedInstance* bed_instance{project.find_bed_instance_by_id(
            project_interactor->selected_bed_slicing_id().bed_instance_id
        )};
        REQUIRE(bed_instance != nullptr);
        project_interactor->slicing_interactor().update_process(
            project.model(),
            project.metadata(),
            project_interactor->slicing_preset_metadata(project_id, cc),
            cc.build_print_config(),
            *bed_instance
        );
    }

    // Slices the selected bed and returns the line of its G-code which starts with @p prefix.
    std::string slice_selected_bed(const std::string& prefix)
    {
        using namespace std::chrono_literals;
        const Domain::SlicingId id{project_interactor->selected_bed_slicing_id()};
        status_listener.status_events.clear();
        project_interactor->slicing_interactor().slice_bed(id);
        REQUIRE(
            Test::wait_for_status(
                dispatcher,
                status_listener,
                60s,
                [](const Test::StatusEvents& events)
                {
                    return !events.empty()
                        && (events.back().status_code == Biz::Slicing::StatusCode::Finished
                            || events.back().status_code == Biz::Slicing::StatusCode::InvalidData);
                }
            )
        );
        for (const std::string& line : status_update_log.lines) {
            UNSCOPED_INFO(line);
        }
        REQUIRE(
            status_listener.status_events.back().status_code == Biz::Slicing::StatusCode::Finished
        );
        const std::optional<Biz::FDMResultRef> result{
            project_interactor->fdm_result_cache().get_result(id)
        };
        REQUIRE(result.has_value());
        const std::string gcode{result->get().const_gcode()->str()};
        const size_t begin{gcode.find(prefix)};
        if (begin == std::string::npos) {
            return {};
        }
        return gcode.substr(begin, gcode.find('\n', begin) - begin);
    }

    std::string export_name()
    {
        return export_name_data().filename;
    }

    Biz::ExportNameParser::ExportNameData export_name_data()
    {
        const std::optional<Biz::ExportNameParser::ExportNameData> data{
            Biz::ExportNameParser::parse_export_name_before_slicing(*project_interactor)
        };
        REQUIRE(data.has_value());
        return data.value();
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    Test::MockThumbnailImageGenerator thumbnail_image_generator;
    std::unique_ptr<Biz::ProjectInteractor> project_interactor;
    Domain::SelectionId project_id{};
    std::vector<std::string> stored_uuids;
    Test::StatusListener status_listener;
    StatusUpdateLog status_update_log;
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

TEST_CASE(
    "The custom G-code gets the physical printer name of the output file name",
    "[ResultExport][PhysicalPrinter][timeout]"
)
{
    ExportNameFixture fixture;

    fixture.select_stored_printer("Office MK4 printer");
    REQUIRE(fixture.physical_printers().selected_physical_printer_data() != nullptr);
    // Edited after the printer is selected, see the test above.
    fixture.set_end_gcode("; PP <{physical_printer_preset}>");
    fixture.set_output_filename_format("pp-{physical_printer_preset}-x.gcode");
    fixture.update_selected_bed_process();
    CHECK(fixture.slice_selected_bed("; PP ") == "; PP <Office MK4 printer>");
    CHECK(fixture.export_name() == "pp-OfficeMK4printer-x.gcode");

    // The selected printer is renamed and selected again: the presets stay, only the name of the
    // printer changes, and the G-code is exported again with it.
    Biz::PhysicalPrinter::PhysicalPrinterConfig printer{
        *fixture.physical_printers().selected_physical_printer_data()
    };
    printer.name = "Home MK4 printer";
    REQUIRE(fixture.physical_printers().save_physical_printer(printer) == printer.uuid);
    fixture.physical_printers().select_default();
    CHECK(fixture.slice_selected_bed("; PP ") == "; PP <Home MK4 printer>");
    CHECK(fixture.export_name() == "pp-HomeMK4printer-x.gcode");
}

TEST_CASE(
    "A G-code for a printer without binary G-code support gets the ASCII G-code extension",
    "[ResultExport]"
)
{
    using Biz::ExportNameParser::supported_gcode_extension;

    CHECK(supported_gcode_extension(".bgcode", false) == ".gcode");
    CHECK(supported_gcode_extension(".BGCode", false) == ".gcode");
    CHECK(supported_gcode_extension(".gcode", false) == ".gcode");
    CHECK(supported_gcode_extension(".GCODE", false) == ".GCODE");
    CHECK(supported_gcode_extension("", false).empty());
    CHECK(supported_gcode_extension(".txt", false) == ".txt");
    CHECK(supported_gcode_extension(".bgcode", true) == ".bgcode");
    CHECK(supported_gcode_extension(".BGCODE", true) == ".BGCODE");
    CHECK(supported_gcode_extension(".gcode", true) == ".gcode");
}

TEST_CASE("The output file name follows the binary G-code support of the printer", "[ResultExport]")
{
    ExportNameFixture fixture;

    SECTION("A printer without binary G-code support gets the ASCII G-code extension")
    {
        fixture.set_binary_gcode(false);

        fixture.set_output_filename_format("job.bgcode");
        Biz::ExportNameParser::ExportNameData data = fixture.export_name_data();
        CHECK(data.filename == "job.gcode");
        CHECK(data.preferred_extension == ".gcode");
        CHECK(
            Biz::ExportNameParser::error_state_export_name(*fixture.project_interactor)
                .preferred_extension
            == ".gcode"
        );

        fixture.set_output_filename_format("job.BGCODE");
        CHECK(fixture.export_name() == "job.gcode");

        fixture.set_output_filename_format("job.gcode");
        CHECK(fixture.export_name() == "job.gcode");

        fixture.set_output_filename_format("job");
        CHECK(fixture.export_name() == "job");

        // The binary G-code extension is made by a placeholder expression.
        fixture.set_output_filename_format("job{\".bgcode\"}");
        CHECK(fixture.export_name() == "job.gcode");
    }

    SECTION("A printer with binary G-code support keeps the extension of the name format")
    {
        fixture.set_binary_gcode(true);

        fixture.set_output_filename_format("job.bgcode");
        const Biz::ExportNameParser::ExportNameData data = fixture.export_name_data();
        CHECK(data.filename == "job.bgcode");
        CHECK(data.preferred_extension == ".bgcode");
        CHECK(
            Biz::ExportNameParser::error_state_export_name(*fixture.project_interactor)
                .preferred_extension
            == ".bgcode"
        );

        fixture.set_output_filename_format("job.gcode");
        CHECK(fixture.export_name() == "job.gcode");

        fixture.set_output_filename_format("job{\".bgcode\"}");
        CHECK(fixture.export_name() == "job.bgcode");
    }
}
