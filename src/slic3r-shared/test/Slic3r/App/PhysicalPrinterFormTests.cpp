#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include <boost/filesystem/operations.hpp>

#include "Yoga/YogaComponentFixture.hpp"

#include "Slic3r/App/PhysicalPrinterForm.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/App/Yoga/AbstractButton.hpp"
#include "Slic3r/App/Yoga/ComboBoxListViewSelection.hpp"
#include "Slic3r/App/Yoga/InputTextField.hpp"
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

/** @brief A project with the multi tool printer bundle, whose printers have several sheets. */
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
{
    /** @brief A form for a printer of the selected preset; stored_sheet replaces its sheet. */
    void
    open_form(const std::string& name, const Domain::Preset::HwSheetConfig* stored_sheet = nullptr)
    {
        hw_config = project_interactor.preset_interactor().selected_printer_preset().hw_config;
        REQUIRE(hw_config.technology == Domain::PrinterTechnology::FFF);
        if (stored_sheet != nullptr) {
            hw_config.sheet = *stored_sheet;
        }
        sheet_items = project_interactor.preset_interactor().get_sheet_items(hw_config);
        REQUIRE(sheet_items.sheet_defs.size() > 1);

        Biz::PhysicalPrinter::PhysicalPrinterConfig printer;
        printer.name      = name;
        printer.hw_config = hw_config;

        form = window->emplace_back<App::PhysicalPrinterForm>(project_interactor);
        form->set_printer_config(printer);
        render();
        form->callbacks().printer_saved =
            [this](Biz::PhysicalPrinter::PhysicalPrinterConfig& config) { saved = config; };

        sheets = find_object<SheetComboBox>(form);
        REQUIRE(sheets != nullptr);
        save = find_object<App::Yoga::AbstractButton>(form, "SavePrinterButton");
        REQUIRE(save != nullptr);
    }

    /** @brief What the combo box does when the user picks an item from its popup. */
    void pick_sheet(const size_t index)
    {
        REQUIRE(sheets->callbacks().selection_changed);
        sheets->set_current_index(static_cast<int>(index));
        sheets->callbacks().selection_changed(static_cast<int>(index));
    }

    Domain::Preset::HwPrinterConfig hw_config;
    Biz::Preset::PresetInteractor::SheetItems sheet_items;
    App::PhysicalPrinterForm* form{nullptr};
    SheetComboBox* sheets{nullptr};
    App::Yoga::AbstractButton* save{nullptr};
    std::optional<Biz::PhysicalPrinter::PhysicalPrinterConfig> saved;
};

} // namespace

TEST_CASE_METHOD(
    PhysicalPrinterFormFixture,
    "Physical printer form saves the sheet the user selects",
    "[PhysicalPrinterForm]"
)
{
    open_form("Office printer");
    REQUIRE(sheets->current_index() == static_cast<int>(sheet_items.selected_sheet));
    const size_t other_sheet         = sheet_items.selected_sheet == 0 ? 1 : 0;
    const std::string other_sheet_id = sheet_items.sheet_defs.at(other_sheet).id;
    REQUIRE(other_sheet_id != hw_config.sheet.id);

    pick_sheet(other_sheet);
    save->callbacks().action();

    REQUIRE(saved.has_value());
    REQUIRE(saved->hw_config.has_value());
    CHECK(saved->hw_config->sheet.id == other_sheet_id);
}

TEST_CASE_METHOD(
    PhysicalPrinterFormFixture,
    "Physical printer form saves the sheet it shows when the stored sheet is not offered",
    "[PhysicalPrinterForm]"
)
{
    // E.g. a sheet that a vendor update removed: the combo box shows the first offered sheet.
    const Domain::Preset::HwSheetConfig removed{.id = "removed_sheet", .name = "Removed sheet"};
    open_form("Office printer", &removed);
    REQUIRE(sheet_items.selected_sheet == 0);
    REQUIRE(sheets->current_index() == 0);

    save->callbacks().action();

    REQUIRE(saved.has_value());
    REQUIRE(saved->hw_config.has_value());
    CHECK(saved->hw_config->sheet.id == sheet_items.sheet_defs.front().id);
}

TEST_CASE_METHOD(
    PhysicalPrinterFormFixture,
    "Picking a sheet in the physical printer form updates the Save button",
    "[PhysicalPrinterForm]"
)
{
    // Without a name the form cannot be saved.
    open_form("");
    REQUIRE_FALSE(save->enabled());

    // Give it a name without the update of the name field, so that only the sheet pick can
    // enable Save.
    auto* name = find_object<App::Yoga::InputTextField>(form);
    REQUIRE(name != nullptr);
    name->callbacks().text_changed = nullptr;
    name->set_text("Office printer");
    REQUIRE_FALSE(save->enabled());

    pick_sheet(sheet_items.selected_sheet == 0 ? 1 : 0);
    CHECK(save->enabled());
}
