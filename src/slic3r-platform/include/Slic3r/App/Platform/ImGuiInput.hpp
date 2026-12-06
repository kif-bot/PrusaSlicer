#pragma once

#include <cstdint>
#include <optional>

#include <imgui/imgui.h>

namespace Slic3r::App::Platform {

/**
 * @brief True while an ImGui text field is being edited, as of the last rendered frame
 * @note Unlike ImGuiIO::WantTextInput, which ImGui publishes only in the next NewFrame(), it is
 * current between frames, when the platform delivers keyboard events to the scene
 */
bool imgui_text_edit_active();

/**
 * @brief Queues a key change to ImGui (ImGuiIO::AddKeyEvent())
 * @return the id of the queued input event, nullopt when ImGui dropped it as a duplicate
 * (e.g. an auto-repeated key-down)
 */
std::optional<uint32_t> imgui_add_key_event(ImGuiKey key, bool down);

/**
 * @brief Removes an input event from the ImGui queue, if ImGui did not process it yet
 *
 * Lets the scene take a key event that ImGui would otherwise act on in the next frame.
 */
void imgui_discard_input_event(uint32_t event_id);

} // namespace Slic3r::App::Platform
