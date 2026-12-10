#pragma once

#include "Slic3r/App/Yoga/ButtonGroup.hpp"
#include "Slic3r/App/Yoga/Popup.hpp"
#include "Slic3r/App/Yoga/RectangleButton.hpp"
#include "Slic3r/Biz/UserAccount/UserAccountInteractor.hpp"

#include <functional>

namespace Slic3r::App {

struct PrinterToAdd;

class PrinterScreen;
class LogInScreen;
class Navigator;

class WelcomeDialog : public Yoga::Popup
{
public:
    /**
     * @param import_legacy_presets Runs File > Import > Import Presets from PrusaSlicer 2.9, for the
     * button of the offer to import the presets of PrusaSlicer 2.x (see LegacyImportOffer.hpp).
     */
    WelcomeDialog(
        Biz::ProjectInteractor& project_interactor,
        Navigator& navigator,
        std::function<void()> import_legacy_presets
    );

private:
    void on_about_to_show() override;

    Biz::ProjectInteractor& m_project_interactor;
    Navigator& m_navigator;

    Yoga::Item* m_top_bar{nullptr};
    Yoga::Item* m_content{nullptr};
    const Yoga::Item* m_current_screen{nullptr};
    Yoga::ButtonGroup m_online_decision_button_group;
    Yoga::RectangleButton* m_online_button{nullptr};
    Yoga::RectangleButton* m_offline_button{nullptr};

    Yoga::Item* m_changelog_screen{nullptr};
    Yoga::Item* m_legacy_import_offer{nullptr};
    Yoga::Item* m_online_decision_screen{nullptr};
    Yoga::Item* m_sentry_screen{nullptr};
    LogInScreen* m_login_screen{nullptr};
    PrinterScreen* m_printer_screen{nullptr};

    bool m_online{true};
    bool m_sentry_enabled{false};

    void finalize(const std::vector<PrinterToAdd>& printers);

    void reload_top_bar();

    void go_to_screen(const Yoga::Item* screen);

    void sync_config() const;

    /// Shows the offer to import the presets of PrusaSlicer 2.x when it applies, hides it otherwise.
    void update_legacy_import_offer();
    /// "Don't show again" of the offer: stored in the app config.
    void dismiss_legacy_import_offer();

    Yoga::ItemPtr create_online_decision_screen(const Theme& theme,
                                                std::function<void()> go_to_prev,
                                                std::function<void()> confirm_choice);

};
} // namespace Slic3r::App::Plater
