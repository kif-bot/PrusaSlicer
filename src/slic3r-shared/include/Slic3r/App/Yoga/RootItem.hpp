#pragma once

#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/App/Yoga/ItemEvents.hpp"

#include <list>
#include <vector>

namespace Slic3r::App::Yoga {

class Popup;
class IDialogGeometryStore;

class RootItem : public Item
{
public:
    RootItem();
    ~RootItem();

    void root_render(const SizeInfo& size_info);

    int last_rendered_frame() const;

    void set_style_dirty() override;

    void style_node() override;

    void open_popup(Popup* popup);
    void close_popup(Popup* popup);

    /**
     * @brief Hierarchical Esc: acts on the innermost open layer of this tree only
     *
     * Layers from the innermost: an active ImGui widget (a text edit, a held slider; ImGui
     * cancels it), an open ImGui popup (combo list, menu, context menu), the
     * topmost modal popup, the most recently focused non-modal dialog (an open child dialog
     * before its parent). A non-closable dialog is never closed; a modal one still consumes Esc.
     * Call it between frames, after the press was queued to ImGui and before ImGui processes it:
     * a press acted on here is removed from the ImGui input queue.
     * @return true when Esc was consumed and lower layers (tools, selection) must ignore it
     */
    bool handle_escape();

    IDialogGeometryStore* dialog_geometry_store() const;
    /**
     * @brief Store used by pinnable dialogs in this tree, nullptr disables persistence
     */
    void set_dialog_geometry_store(IDialogGeometryStore* store);

    void push_event(EventPtr event) override;

    template <class F>
    void for_each_popup_reconcile(F&& fn);

protected:
    /**
     * @return popups opened in this tree, the most recently opened last
     */
    std::vector<Popup*> opened_popups() const;

    /**
     * @note intentionally hidden, use RootItem::root_render
     */
    void render(const Vec2f& pos, const Vec2f& size) override;

    /**
     * @brief Yoga recalculate whole tree
     * @note should be called only top-level item
     */
    void calculate_size();

    void render_debug_overlay();

protected:
    LoopEvents m_loop_events;

    bool m_style_dirty = true;

    SizeInfo m_size_info;

    using Popups = std::list<Popup*>;
    Popups m_popups;
    Popups m_popups_to_be_added;
    Popups m_popups_to_be_deleted;

    IDialogGeometryStore* m_dialog_geometry_store = nullptr;

private:
    int m_last_rendered_frame = -1;
};

} // namespace Slic3r::App::Yoga
