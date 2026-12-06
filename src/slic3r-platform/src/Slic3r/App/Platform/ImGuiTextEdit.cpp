#include "Slic3r/App/Platform/ImGuiTextEdit.hpp"

#include <imgui/imgui_internal.h>

namespace Slic3r::App::Platform {

bool imgui_text_edit_active()
{
    const ImGuiContext* context = ImGui::GetCurrentContext();
    return context && context->ActiveId != 0 && context->InputTextState.ID == context->ActiveId;
}

} // namespace Slic3r::App::Platform
