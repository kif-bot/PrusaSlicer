#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include <boost/filesystem/operations.hpp>

#include "Yoga/YogaComponentFixture.hpp"

#include "Slic3r/App/PhysicalPrinterForm.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/App/Yoga/AbstractButton.hpp"
#include "Slic3r/App/Yoga/ComboBoxListViewSelection.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

using namespace Slic3r;

namespace {

using SheetComboBox = App::Yoga::ComboBoxListViewSelection<Domain::Preset::HwSheetConfigDef>;

// Searches the children of parent that it owns, depth first.
template <typename T>
T* find_object(const App::Yoga::Object* parent, const std::string& object_name = {})
{
    for (App::Yoga::Object* child : parent->objects()) {
        if (auto* object = dynamic_cast<T*>(child);
            object != nullptr && (object_name.empty() || object->base_object_name() == object_name))
        {
            return object;
        }
        if (T* found = find_object<T>(child, object_name)) {
            return found;
        }
    }
    return nullptr;
}

/** @brief A project with the bundle of the multi tool printers, whose printers have several sheets. */
struct PhysicalPrinterProject
{
    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher main_thread_dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{
        main_thread_dispatcher
    };
    Tests::JobManagerScope job_manager_scope{main_thread_dispatcher};
    Test::MockThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor
        project_interactor{workbench, main_thread_dispatcher, thumbnail_image_generator};
    const Biz::Preset::IO::BundlePaths bundle_paths{
        Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir() / "hw_config_connect")
    };

    PhysicalPrinterProject()
    {
        project_interactor.preset_interactor().load_preset_bundle(bundle_paths);
        project_interactor.new_project();
    }

    ~PhysicalPrinterProject()
    {
        main_thread_dispatcher.close();
        boost::filesystem::remove_all(bundle_paths.user_bundle_path);
    }
};

// The project is a base listed first, so the form in the window goes before the project.
struct PhysicalPrinterFormFixture : PhysicalPrinterProject, YogaComponentFixture
{};

} // namespace

TEST_CASE_METHOD(
    PhysicalPrinterFormFixture,
    "Physical printer form saves the sheet the user selects",
    "[PhysicalPrinterForm]"
)
{
    auto& preset_interactor = project_interactor.preset_interactor();
    const Domain::Preset::HwPrinterConfig hw_config =
        preset_interactor.selected_printer_preset().hw_config;
    REQUIRE(hw_config.technology == Domain::PrinterTechnology::FFF);
    const Biz::Preset::PresetInteractor::SheetItems sheet_items =
        preset_interactor.get_sheet_items(hw_config);
    REQUIRE(sheet_items.sheet_defs.size() > 1);
    const size_t other_sheet         = sheet_items.selected_sheet == 0 ? 1 : 0;
    const std::string other_sheet_id = sheet_items.sheet_defs.at(other_sheet).id;
    REQUIRE(other_sheet_id != hw_config.sheet.id);

    Biz::PhysicalPrinter::PhysicalPrinterConfig printer;
    printer.name      = "Office printer";
    printer.hw_config = hw_config;

    auto* form = window->emplace_back<App::PhysicalPrinterForm>(project_interactor);
    form->set_printer_config(printer);
    render();
    std::optional<Biz::PhysicalPrinter::PhysicalPrinterConfig> saved;
    form->callbacks().printer_saved = [&saved](Biz::PhysicalPrinter::PhysicalPrinterConfig& config)
    { saved = config; };

    auto* sheets = find_object<SheetComboBox>(form);
    REQUIRE(sheets != nullptr);
    REQUIRE(sheets->current_index() == static_cast<int>(sheet_items.selected_sheet));
    auto* save = find_object<App::Yoga::AbstractButton>(form, "SavePrinterButton");
    REQUIRE(save != nullptr);

    // What the combo box does when the user picks an item from its popup.
    REQUIRE(sheets->callbacks().selection_changed);
    sheets->set_current_index(static_cast<int>(other_sheet));
    sheets->callbacks().selection_changed(static_cast<int>(other_sheet));
    save->callbacks().action();

    REQUIRE(saved.has_value());
    REQUIRE(saved->hw_config.has_value());
    CHECK(saved->hw_config->sheet.id == other_sheet_id);
}
