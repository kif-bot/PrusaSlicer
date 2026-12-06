#include "Slic3r/App/Yoga/RootItem.hpp"

#include "Slic3r/App/Yoga/Dialog.hpp"
#include "Slic3r/App/Yoga/Popup.hpp"
#include "Slic3r/App/Platform/ImGuiInput.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"

#include <imgui_internal.h>
#include <fmt/format.h>

#include <algorithm>
#include <utility>

namespace Slic3r::App::Yoga {

namespace {

ImGuiWindow* imgui_window(const Popup& popup)
{
    return ImGui::FindWindowByName(popup.content_item()->object_name().c_str());
}

int focus_order(const Popup& popup)
{
    const ImGuiWindow* window = imgui_window(popup);
    return window ? window->FocusOrder : -1;
}

/**
 * @return the closable non-modal dialog with the highest focus order whose parent is the given
 * one (nullptr: any dialog), or nullptr
 */
Dialog* most_recently_focused_dialog(const std::vector<Dialog*>& dialogs, const Dialog* parent)
{
    Dialog* result = nullptr;
    for (Dialog* dialog : dialogs) {
        if (parent && dialog->parent_dialog() != parent) {
            continue;
        }
        if (!result || focus_order(*dialog) > focus_order(*result)) {
            result = dialog;
        }
    }
    return result;
}

} // namespace

RootItem::RootItem() : m_loop_events(*this)
{
    set_object_name("RootItem");
}

RootItem::~RootItem()
{
    // Manually mark all popups as closed (RootItem is deleted first)
    for (Popup* popup : std::as_const(m_popups)) {
        popup->close();
    }

    while (!m_popups_to_be_added.empty()) {
        m_popups_to_be_added.front()->close();
    }
}

void RootItem::render(const Vec2f& pos, const Vec2f& size) {}

IDialogGeometryStore* RootItem::dialog_geometry_store() const
{
    return m_dialog_geometry_store;
}

void RootItem::set_dialog_geometry_store(IDialogGeometryStore* store)
{
    m_dialog_geometry_store = store;
}

std::optional<WorkArea> RootItem::work_area() const
{
    return m_work_area_function ? m_work_area_function() : std::nullopt;
}

void RootItem::set_work_area_function(WorkAreaFunction work_area_function)
{
    m_work_area_function = std::move(work_area_function);
}

const SizeInfo& RootItem::size_info() const
{
    return m_size_info;
}

template <class F>
void RootItem::for_each_popup_reconcile(F&& fn)
{
    for (Popup* deleted_popup : std::as_const(m_popups_to_be_deleted)) {
        Popups::const_iterator deleted_it =
            std::find(m_popups.cbegin(), m_popups.cend(), deleted_popup);
        ASSERT(deleted_it != m_popups.cend());
        m_popups.erase(deleted_it);
    }
    m_popups_to_be_deleted.clear();

    for (Popups::iterator it = m_popups.begin(); it != m_popups.end();) {
        Popup* current = *it;
        fn(*current);

        if (!m_popups_to_be_deleted.empty()) {
            bool erased_current = false;

            for (Popup* deleted : std::as_const(m_popups_to_be_deleted)) {
                Popups::iterator deleted_it = std::find(m_popups.begin(), m_popups.end(), deleted);

                ASSERT(deleted_it != m_popups.cend());
                if (deleted_it == it) {
                    it             = m_popups.erase(it);
                    erased_current = true;
                } else {
                    m_popups.erase(deleted_it);
                }
            }
            m_popups_to_be_deleted.clear();

            if (erased_current) {
                continue;
            }
        }

        ++it;
    }
}

void RootItem::root_render(const SizeInfo& size_info)
{
    if (size_info.viewport_size_x == 0 || size_info.viewport_size_y == 0) {
        return;
    }

    m_size_info = size_info;
    const Vec2f size{size_info.viewport_size_x, size_info.viewport_size_y};

    if (!m_popups_to_be_added.empty()) {
        std::copy(
            m_popups_to_be_added.cbegin(),
            m_popups_to_be_added.cend(),
            std::back_inserter(m_popups)
        );
        m_popups_to_be_added.clear();
    }

    style_node();
    m_style_dirty = false;
    calculate_size();
    if (m_style_dirty) {
        style_node();
        calculate_size();
    }

    render_item_begin({}, size);

    render_item_end({}, size);

    for_each_popup_reconcile([&](Popup& popup) { popup.render({}, size); });

    render_debug_overlay();

    m_last_rendered_frame = ImGui::GetFrameCount();

    if (m_loop_events.process_events() || m_style_dirty) {
        // There were a number of processed events,
        // therefore we need to schedule another render pass
        // OR
        // Some item called set_style_dirty in render()
        Biz::Platform::PlatformServices::instance().render_request_handler().request_render();
    }
}

int RootItem::last_rendered_frame() const
{
    return m_last_rendered_frame;
}

void RootItem::set_style_dirty()
{
    m_style_dirty = true;
}

void RootItem::push_event(EventPtr event)
{
    m_loop_events.insert_event(std::move(event));
}

void RootItem::render_debug_overlay()
{
    if (Item* item = take_debug_item()) {
        item->render_debug_overlay(ImGui::GetForegroundDrawList());
    }
}

void RootItem::calculate_size()
{
    // Force whole tree to update its EvaluatedUnits
    resize(m_size_info);
    for_each_popup_reconcile(
        [&](Popup& popup)
        {
            if (popup.content_item())
                popup.content_item()->resize(m_size_info);
        }
    );

    // Calculate layout for root node
    YGNodeCalculateLayout(
        node(),
        static_cast<float>(m_size_info.viewport_size_x),
        static_cast<float>(m_size_info.viewport_size_y),
        YGDirectionLTR
    );
    // Calculate layout for popup nodes
    for_each_popup_reconcile([&](Popup& popup) { popup.resize(m_size_info); });

    check_resized();
    for_each_popup_reconcile([&](Popup& popup) { popup.check_resized(); });
}

void RootItem::style_node()
{
    Item::style_node();

    for_each_popup_reconcile([&](Popup& popup) { popup.style_node(); });
}

void RootItem::open_popup(Popup* popup)
{
    ASSERT(popup);
    ASSERT(popup->content_item());

    Popups::const_iterator it =
        std::find(m_popups_to_be_deleted.cbegin(), m_popups_to_be_deleted.cend(), popup);
    if (it != m_popups_to_be_deleted.cend()) {
        m_popups_to_be_deleted.erase(it);
    }

    if (std::find(m_popups.cbegin(), m_popups.cend(), popup) != m_popups.cend()
        || std::find(m_popups_to_be_added.cbegin(), m_popups_to_be_added.cend(), popup)
            != m_popups_to_be_added.cend())
    {
        return;
    }

    m_popups_to_be_added.push_back(popup);
}

std::vector<Popup*> RootItem::opened_popups() const
{
    std::vector<Popup*> popups;
    for (Popup* popup : m_popups) {
        if (std::find(m_popups_to_be_deleted.cbegin(), m_popups_to_be_deleted.cend(), popup)
            == m_popups_to_be_deleted.cend())
        {
            popups.push_back(popup);
        }
    }
    popups.insert(popups.end(), m_popups_to_be_added.cbegin(), m_popups_to_be_added.cend());
    return popups;
}

bool RootItem::handle_escape_key(const Platform::KeyboardEvent& event)
{
    if (event.code() != Platform::KeyCode::Escape) {
        return false;
    }
    const auto hide_from_imgui = [&event]
    {
        if (event.imgui_event_id()) {
            Platform::imgui_discard_input_event(*event.imgui_event_id());
        }
    };

    if (event.type() == Platform::KeyboardEvent::Type::KeyUp) {
        if (!std::exchange(m_escape_press_taken, false)) {
            return false;
        }
        if (std::exchange(m_escape_press_hidden, false)) {
            hide_from_imgui();
        }
        return true;
    }
    if (event.is_repeat()) {
        // ImGui takes a repeat of a press it never saw as a new press
        if (m_escape_press_hidden) {
            hide_from_imgui();
        }
        return m_escape_press_taken;
    }

    const EscapeResult result =
        event.key_modifiers() == 0 ? handle_escape() : EscapeResult::NotHandled;
    m_escape_press_taken  = result != EscapeResult::NotHandled;
    m_escape_press_hidden = result == EscapeResult::Handled;
    if (m_escape_press_hidden) {
        hide_from_imgui();
    }
    return m_escape_press_taken;
}

RootItem::EscapeResult RootItem::handle_escape()
{
    const ImGuiContext& context      = *ImGui::GetCurrentContext();
    const std::vector<Popup*> popups = opened_popups();
    const ImGuiPopupData* imgui_popup =
        context.OpenPopupStack.empty() ? nullptr : &context.OpenPopupStack.back();

    // A text edit (also one started in the last frame) is cancelled by ImGui itself
    if (Platform::imgui_text_edit_active()) {
        return EscapeResult::LeftToImGui;
    }

    // 1. Popup, combo list or (context) menu
    if (imgui_popup
        && !(imgui_popup->Window && (imgui_popup->Window->Flags & ImGuiWindowFlags_Modal)))
    {
        ImGui::ClosePopupToLevel(context.OpenPopupStack.Size - 1, true);
        return EscapeResult::Handled;
    }

    // 2. Topmost modal popup
    if (imgui_popup) {
        const bool yoga_modal = std::any_of(
            popups.cbegin(),
            popups.cend(),
            [&](const Popup* popup) { return imgui_window(*popup) == imgui_popup->Window; }
        );
        if (!yoga_modal) {
            // A modal of another UI handles Esc itself, but it still blocks the layers below
            return EscapeResult::LeftToImGui;
        }
    }
    const auto modal = std::find_if(
        popups.crbegin(),
        popups.crend(),
        [](const Popup* popup) { return popup->content_item()->is_modal(); }
    );
    if (modal != popups.crend()) {
        if (Dialog* dialog = dynamic_cast<Dialog*>(*modal)) {
            dialog->request_close();
        }
        return EscapeResult::Handled;
    }

    // 3. Most recently focused non-modal dialog, its open children first
    std::vector<Dialog*> dialogs;
    for (Popup* popup : popups) {
        Dialog* dialog = dynamic_cast<Dialog*>(popup);
        if (dialog && dialog->closable()) {
            dialogs.push_back(dialog);
        }
    }
    Dialog* target = most_recently_focused_dialog(dialogs, nullptr);
    if (!target) {
        return EscapeResult::NotHandled;
    }
    while (Dialog* child = most_recently_focused_dialog(dialogs, target)) {
        target = child;
    }
    target->request_close();
    return EscapeResult::Handled;
}

void RootItem::close_popup(Popup* popup)
{
    if (std::find(m_popups_to_be_deleted.cbegin(), m_popups_to_be_deleted.cend(), popup)
        != m_popups_to_be_deleted.cend())
    {
        // Popup is already scheduled to be deleted
        return;
    }

    Popups::const_iterator it =
        std::find(m_popups_to_be_added.cbegin(), m_popups_to_be_added.cend(), popup);
    if (it != m_popups_to_be_added.cend()) {
        // Popup was just scheduled to be opened
        m_popups_to_be_added.erase(it);
        return;
    }

    if (std::find(m_popups.cbegin(), m_popups.cend(), popup) != m_popups.cend()) {
        // Popup is scheduled to be deleted
        m_popups_to_be_deleted.push_back(popup);
    }
}

} // namespace Slic3r::App::Yoga
