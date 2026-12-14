#include "Slic3r/App/WX/UnitsDialog.hpp"

#include "Slic3r/App/WX/I18N.hpp"
#include "Slic3r/App/WX/MsgDialog.hpp"
#include "Slic3r/App/WX/WidgetsConfig.hpp"

#include "fmt/format.h"

#include <wx/app.h>
#include <wx/checkbox.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace Slic3r::App::WX {

using Biz::Algorithms::LengthUnit::Unit;

namespace {

constexpr std::array<Unit, 3> UNITS{Unit::Millimeter, Unit::Inch, Unit::Meter};

wxString unit_label(Unit unit)
{
    switch (unit) {
    case Unit::Inch:
        return _L("Inches (each value is multiplied by 25.4)");
    case Unit::Meter:
        return _L("Meters (each value is multiplied by 1000)");
    case Unit::Millimeter:
        break;
    }
    return _L("Millimeters (the file is kept as it is)");
}

wxString title(const std::string& filename)
{
    // TRN Dialog title. {} is the name of the file being loaded.
    return wxString::FromUTF8(fmt::format(fmt::runtime(Biz::_u8L("Units of {}")), filename));
}

} // namespace

UnitsDialog::UnitsDialog(const std::string& filename, Unit guess) :
    wxDialog(
        wxTheApp->GetTopWindow(),
        wxID_ANY,
        title(filename),
        wxDefaultPosition,
        wxDefaultSize,
        wxDEFAULT_DIALOG_STYLE
    )
{
    SetFont(w_config()->normal_font());
    const int em = w_config()->em_unit();

    wxBoxSizer* main_sizer = new wxBoxSizer(wxVERTICAL);
    wxStaticText* text     = new wxStaticText(
        this,
        wxID_ANY,
        _L("The part is very small in millimeters. Its file may be defined in another unit. "
               "Select the unit of the file:")
    );
    text->Wrap(40 * em);
    main_sizer->Add(text, 0, wxALL, em);

    for (std::size_t i = 0; i < UNITS.size(); ++i) {
        // The first button starts the group of the radio buttons.
        m_unit_buttons[i] = new wxRadioButton(
            this,
            wxID_ANY,
            unit_label(UNITS[i]),
            wxDefaultPosition,
            wxDefaultSize,
            i == 0 ? wxRB_GROUP : 0
        );
        m_unit_buttons[i]->SetValue(UNITS[i] == guess);
        main_sizer->Add(m_unit_buttons[i], 0, wxLEFT | wxRIGHT | wxTOP, em);
    }

    m_apply_to_all =
        new wxCheckBox(this, wxID_ANY, _L("Apply to all remaining small files of this loading"));
    main_sizer->Add(m_apply_to_all, 0, wxALL, em);

    main_sizer->Add(new StaticLine(this), 0, wxEXPAND | wxLEFT | wxRIGHT, em);
    main_sizer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, em);

    SetSizer(main_sizer);
    main_sizer->SetSizeHints(this);
    CenterOnParent();

    // Keyboard users start on the pre-selected unit.
    for (std::size_t i = 0; i < UNITS.size(); ++i) {
        if (UNITS[i] == guess) {
            m_unit_buttons[i]->SetFocus();
        }
    }
}

Unit UnitsDialog::get_unit() const
{
    for (std::size_t i = 0; i < UNITS.size(); ++i) {
        if (m_unit_buttons[i]->GetValue()) {
            return UNITS[i];
        }
    }
    return Unit::Millimeter;
}

bool UnitsDialog::is_apply_to_all() const
{
    return m_apply_to_all->GetValue();
}

} // namespace Slic3r::App::WX
