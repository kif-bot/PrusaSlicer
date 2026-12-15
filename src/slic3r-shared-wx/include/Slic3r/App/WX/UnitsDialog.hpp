#pragma once

#include "Slic3r/Biz/Algorithms/LengthUnit.hpp"

#include <array>
#include <string>
#include <wx/dialog.h>

class wxCheckBox;
class wxRadioButton;

namespace Slic3r::App::WX {

/**
 * @brief Asks for the length unit of a file whose part looks too small in millimeters.
 *
 * The unit guessed from the size of the part is pre-selected. Millimeters keep the file as it is.
 */
class UnitsDialog : public wxDialog
{
public:
    UnitsDialog(const std::string& filename, Biz::Algorithms::LengthUnit::Unit guess);

    /**
     * @brief The selected unit.
     */
    Biz::Algorithms::LengthUnit::Unit get_unit() const;

    /**
     * @brief Whether the unit is used for the remaining files of the loading without asking.
     */
    bool is_apply_to_all() const;

private:
    std::array<wxRadioButton*, 3> m_unit_buttons{};
    wxCheckBox* m_apply_to_all{nullptr};
};

} // namespace Slic3r::App::WX
