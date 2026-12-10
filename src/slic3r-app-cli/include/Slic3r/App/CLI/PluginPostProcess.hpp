#pragma once

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"

#include <string>
#include <utility>
#include <vector>

#include <tl/expected.hpp>

namespace Slic3r::Domain::Preset {
struct Bundle;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::App {
struct MiscParams;
struct PluginPostProcessActionParams;
} // namespace Slic3r::App

namespace Slic3r::App::CLI {

/**
 * @brief Converts the parameters given to `plugin post-process` (--param <name>=<value>) to the
 * types the post-processor declares: a bool is true, false, 1 or 0, an int a whole number, a float
 * a finite number, a value of a parameter with allowed values one of them.
 *
 * @return The parameters, or the error: an unknown parameter, one given twice, a value of the
 * wrong type, or a parameter an entry cannot store (a font).
 */
tl::expected<Domain::PostProcessorParams, std::string> parse_post_processor_params(
    const Lua::PluginParamDefs& defs,
    const std::vector<std::pair<std::string, std::string>>& given
);

/**
 * @brief The G-code text of a G-code file: its content, or a binary G-code converted to ASCII.
 * @throw std::runtime_error when the file cannot be read or converted.
 */
std::string read_gcode_text(const std::string& path);

/**
 * @brief `plugin post-process`: runs one G-code post-processor on an existing G-code file, for
 * debugging (spec E06, 12). A degraded mode of the post-processing of the slicing:
 *
 * - a binary G-code is converted to ASCII first;
 * - the sections are found by the M73 placeholders, or by the comment blocks at the start and the
 *   end of the file (libpgcode::find_file_sections());
 * - the line contexts are derived from the tags of the G-code (libpgcode::set_tag_contexts());
 * - the configuration is read from the configuration block of the file, on the printer of the
 *   preset bundle that matches its printer model; the default configuration is used when there is
 *   none (with a warning);
 * - `ctx.stats` and the layer times come from a new analysis of the file;
 * - there are no thumbnails, and `ctx.render` is not available.
 * .
 * The output is ASCII G-code: the prologue, the header lines of the post-processor, the new body
 * and the epilogue. The warnings are printed on the standard error output.
 *
 * @return The exit code: EXIT_SUCCESS, or EXIT_FAILURE with the error printed.
 */
int plugin_post_process(
    const PluginPostProcessActionParams& params,
    const MiscParams& misc,
    const Domain::Preset::Bundle& preset_bundle
);

} // namespace Slic3r::App::CLI
