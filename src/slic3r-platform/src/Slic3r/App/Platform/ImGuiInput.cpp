#include "Slic3r/App/Platform/ImGuiInput.hpp"

#include <imgui/imgui_internal.h>

namespace Slic3r::App::Platform {

bool imgui_text_edit_active()
{
    const ImGuiContext* context = ImGui::GetCurrentContext();
    return context && context->ActiveId != 0 && context->InputTextState.ID == context->ActiveId;
}

std::optional<uint32_t> imgui_add_key_event(ImGuiKey key, bool down)
{
    ImGuiContext& context     = *ImGui::GetCurrentContext();
    const ImU32 next_event_id = context.InputEventsNextEventId;
    ImGui::GetIO().AddKeyEvent(key, down);
    if (context.InputEventsNextEventId == next_event_id) {
        return std::nullopt;
    }
    return next_event_id;
}

void imgui_discard_input_event(uint32_t event_id)
{
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context) {
        return;
    }
    ImVector<ImGuiInputEvent>& queue = context->InputEventsQueue;
    for (int index = 0; index < queue.Size; ++index) {
        if (queue[index].EventId == event_id) {
            queue.erase(queue.Data + index);
            return;
        }
    }
}

} // namespace Slic3r::App::Platform
