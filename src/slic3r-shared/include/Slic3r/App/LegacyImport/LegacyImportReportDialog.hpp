#pragma once

#include "Slic3r/App/LegacyImport/LegacyImportReportModel.hpp"
#include "Slic3r/App/Yoga/Dialog.hpp"

#include <functional>
#include <string>
#include <vector>

namespace Slic3r::App::Yoga {
class LayoutButton;
class ToggleButton;
} // namespace Slic3r::App::Yoga

namespace Slic3r::App {
class Navigator;
} // namespace Slic3r::App

namespace Slic3r::App::LegacyImport {

/**
 * @brief The report of an import of presets of PrusaSlicer 2.9: of a plan, which the user imports
 * or cancels, or of the result of an import (read only).
 * @note done is called exactly once: true when the user chose Import, false otherwise (also when
 * the dialog is destroyed unanswered).
 */
class LegacyImportReportDialog : public Yoga::Dialog
{
public:
    using Done = std::function<void(bool import)>;

    LegacyImportReportDialog(LegacyImportReportModel model, Done done, Navigator& navigator);
    ~LegacyImportReportDialog() override;

protected:
    void close_action() override;

private:
    void update_rows();
    void answer(bool import);

    LegacyImportReportModel m_model;
    Done m_done;
    Navigator& m_navigator;

    std::vector<Yoga::Item*> m_rows;
    Yoga::ToggleButton* m_only_problems{nullptr};
};

/**
 * @brief Asks for a file (Save file dialog) and writes the report into it. An error is shown in an
 * error dialog.
 */
void save_report_with_dialog(const std::string& report);

} // namespace Slic3r::App::LegacyImport
