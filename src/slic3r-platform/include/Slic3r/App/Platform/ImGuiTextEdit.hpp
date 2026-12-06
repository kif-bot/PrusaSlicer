#pragma once

namespace Slic3r::App::Platform {

/**
 * @brief True while an ImGui text field is being edited, as of the last rendered frame
 * @note Unlike ImGuiIO::WantTextInput, which ImGui publishes only in the next NewFrame(), it is
 * current between frames, when the platform delivers keyboard events to the scene
 */
bool imgui_text_edit_active();

} // namespace Slic3r::App::Platform
