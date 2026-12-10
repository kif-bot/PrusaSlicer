#pragma once

#include "Slic3r/App/Yoga/CollapsibleWindow.hpp"
#include "Slic3r/App/Preview/Legend.hpp"
#include "Slic3r/Biz/Slicing/PostProcessView.hpp"

#include <functional>

namespace Slic3r::App::Yoga {
class Rectangle;
class ToggleButton;
class ComboBox;
}

namespace Slic3r::App::Preview {

class LegendWindow : public Yoga::CollapsibleWindow
{
public:
    LegendWindow(libvgcode::FdmViewer* viewer, FdmViewerWrapper* wrapper);
    LegendCallbacks& callbacks();
    void update_type_selector(const std::vector<std::string>& types, const std::vector<libvgcode::ViewType>& option_types, int selection);

    using PostProcessViewChanged = std::function<void(Biz::Slicing::PostProcessView view)>;
    /**
     * @brief Shows the toggle "Before / After post-processing" with the view, or hides it when
     * the plate was not post-processed.
     */
    void set_post_process_view(Biz::Slicing::PostProcessView view, bool available);
    /**
     * @brief The callback the toggle calls with the view the user selected.
     */
    void set_post_process_view_changed(PostProcessViewChanged callback);

private:
    void update_show_time_estimate(const libvgcode::FdmViewer& viewer);

private:
    Legend* m_legend{ nullptr };
    Yoga::ComboBox* m_type_selector{ nullptr };
    // Maps a combo box index to the ViewType it represents; the combo omits LayerTime* entries
    // when no layer times are available, so the index cannot be cast to ViewType directly.
    std::vector<libvgcode::ViewType> m_type_option_types;

    Yoga::ToggleButton* m_show_time_estimate{ nullptr };
    Yoga::ToggleButton* m_detail_view{ nullptr };
    // Checked: after post-processing.
    Yoga::ToggleButton* m_post_process_view{nullptr};
    PostProcessViewChanged m_post_process_view_changed;
    bool m_setting_post_process_view{false};

    Yoga::Rectangle* m_settings{ nullptr };
};

} // namespace Slic3r::App::Preview
