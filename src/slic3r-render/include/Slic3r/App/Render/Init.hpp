#pragma once

#include <string>
#include <utility>

namespace Slic3r::App::Render {

/**
 * @brief Initializes the render layer in the current OpenGL context.
 *
 * @return Whether all the shaders were loaded and compiled, and the names of those that were not.
 */
std::pair<bool, std::string> initialize_render();
void shutdown_render();

}
