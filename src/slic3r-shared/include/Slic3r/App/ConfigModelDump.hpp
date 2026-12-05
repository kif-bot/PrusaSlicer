#pragma once

#include <string>

namespace Slic3r::App {

/**
 * @brief Writes the JSON schema of the configuration model into a file.
 * @return false if the file could not be written.
 */
bool dump_config_model(const std::string& json_path);

} // namespace Slic3r::App
