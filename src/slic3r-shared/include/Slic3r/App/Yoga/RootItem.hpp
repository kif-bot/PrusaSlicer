#pragma once

#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/App/Yoga/ItemEvents.hpp"
#include "Slic3r/App/Platform/KeyboardEvent.hpp"

#include <functional>
#include <list>
#include <optional>
#include <vector>

namespace Slic3r::App::Yoga {

class Popup;
class IDialogGeometryStore;

/**
 * @brief Part of the viewport that is free for content, in logical pixels
 */
struct WorkArea
{
    Vec2f pos;
    Vec2f size;
};

class RootItem : public Item
{
public:
    using WorkAreaFunction = std::function<std::optional<WorkArea>()>;

    RootItem();
    ~RootItem();

    void root_render(const SizeInfo& size_info);

    int last_rendered_frame() const;

    void set_style_dirty() override;

    void style_node() override;

    void open_popup(Popup* popup);
    void close_popup(Popup* popup);

    /**
     * @brief Hierarchical Esc: one press acts on the innermost open layer of this tree only
     *
     * Layers from the innermost: a text field being edited (ImGui cancels the edit), an open
     * ImGui popup (combo list, menu, context menu), the topmost modal popup, the most recently
     * focused non-modal dialog (an open child dialog before its parent). A non-closable dialog
     * is never closed; a modal one still takes Esc.
     * A press taken here keeps its auto-repeats and its release; when this tree acted on it,
     * they are also removed from the ImGui input queue (Platform::KeyboardEvent::imgui_event_id),
     * so ImGui navigation or IsKeyPressed() users never act on another layer with it.
     * Call it with the scene keyboard events, before the next frame lets ImGui process them.
     * @return true when the event was taken and lower layers (tools, selection) must ignore it
     */
    bool handle_escape_key(const Platform::KeyboardEvent& event);

    IDialogGeometryStore* dialog_geometry_store() const;
    /**
     * @brief Store used by pinnable dialogs in this tree, nullptr disables persistence
     */
    void set_dialog_geometry_store(IDialogGeometryStore* store);

    /**
     * @brief Work area of the layout (e.g. without the top bar and side panels), where a dialog
     * maximizes; std::nullopt means the whole viewport
     */
    std::optional<WorkArea> work_area() const;
    void set_work_area_function(WorkAreaFunction work_area_function);

    const SizeInfo& size_info() const;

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
    WorkAreaFunction m_work_area_function;

private:
    enum class EscapeResult
    {
        NotHandled,
        /// ImGui acts on it (a text edit, a modal of another UI); lower layers must ignore it
        LeftToImGui,
        /// A layer of this tree acted on it, ImGui must not see it
        Handled,
    };
    EscapeResult handle_escape();

    int m_last_rendered_frame = -1;

    /// The current Esc press was taken by this tree, its auto-repeats and release too
    bool m_escape_press_taken = false;
    /// ... and removed from the ImGui input queue
    bool m_escape_press_hidden = false;
};

} // namespace Slic3r::App::Yoga
