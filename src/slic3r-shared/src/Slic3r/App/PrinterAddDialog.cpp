#include "Slic3r/App/PrinterAddDialog.hpp"

#include "Slic3r/App/AddPrinterPanel.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"

#include <fmt/format.h>

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

PrinterAddDialog::PrinterAddDialog(
    Biz::ProjectInteractor& project_interactor,
    Navigator& navigator
) :
    Dialog({"Add printer"}, "PrinterAddDialog"),
    m_project_interactor(project_interactor),
    m_navigator(navigator)
{
    set_movable(true);
    content_item()->set_width(100_ww);
    content_item()->set_height(100_wh);
    content_item()->set_max_width(800_fpx);
    content_item()->set_max_height(600_fpx);
    content_item()->set_padding(0);
    m_add_printer_panel = content()->emplace_back<AddPrinterPanel>(
        m_project_interactor,
        nullptr,
        [this](const Biz::PhysicalPrinter::PhysicalPrinterConfig& printer)
        {
            using StoreOutcome = Biz::PhysicalPrinter::PhysicalPrinterInteractor::StoreOutcome;
            const tl::expected<StoreOutcome, std::string> stored =
                m_project_interactor.physical_printer_interactor()
                    .create_or_save_physical_printer(printer);
            if (!stored.has_value()) {
                AppServices::instance().dialog_manager().show_error_dialog(
                    fmt::format(
                        // TRN Error when a physical printer is added or edited. {} is the reason.
                        fmt::runtime(Biz::_u8L("The printer could not be saved: {}")),
                        stored.error()
                    )
                );
                return false;
            }
            if (stored.value() == StoreOutcome::Canceled) {
                return false;
            }
            m_navigator.close_dialog(this);
            return true;
        }
    );
    m_add_printer_panel->set_flex_grow(1);
}
} // namespace Slic3r::App
