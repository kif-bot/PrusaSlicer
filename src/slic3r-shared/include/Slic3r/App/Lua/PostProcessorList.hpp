#pragma once

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"

#include <tl/expected.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::Domain::Preset {
struct HwPrinterConfig;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::App::Lua {

/**
 * @brief One entry of print_post_processors or printer_post_processors as the list editor of the
 * settings shows it (spec E06, 9).
 *
 * Every entry is shown, also an invalid one and one whose post-processor is not installed, with
 * what keeps it from running (D20).
 */
struct PostProcessorListRow
{
    // The entry as the config stores it.
    std::string text;
    // The parsed entry, none for an invalid entry.
    std::optional<Domain::PostProcessorEntry> entry;
    // The title of the installed post-processor, else the id of the entry, else empty.
    std::string title;
    bool enabled{true};
    // What keeps the entry from running, also when it is disabled; none if it can run.
    std::optional<Domain::PostProcessorIssueKind> problem;
    // The description of the problem.
    std::string problem_message;
    // The warnings the entry would cause when it runs, e.g. an unknown parameter.
    std::vector<std::string> warnings;
    // The installed post-processor of the entry, none if it is not installed.
    std::optional<InstalledPostProcessor> installed;
};

/**
 * @brief The rows of the entries of one list.
 *
 * The entries are checked by the resolver of the slicing, as if they were all enabled, so the
 * editor shows the problems slicing reports for them.
 *
 * @param list Which list the values are, for the positions of the problems.
 * @param values The entries of the list.
 * @param hw_config The printer the conditions of the post-processors are checked for.
 */
std::vector<PostProcessorListRow> post_processor_list_rows(
    Domain::PostProcessorList list,
    const std::vector<std::string>& values,
    const PostProcessPlanResolver& resolver,
    const Domain::Preset::HwPrinterConfig& hw_config
);

/**
 * @brief The post-processors *Add* offers: the installed ones whose condition matches the
 * printer and whose id and version an entry can store, by title.
 */
std::vector<InstalledPostProcessor> addable_post_processors(
    const PostProcessPlanResolver& resolver,
    const Domain::Preset::HwPrinterConfig& hw_config
);

/**
 * @brief The list with a new enabled entry of the post-processor at its end, without parameters
 * (all defaults) and with the version of its bundle. The list is unchanged for a post-processor
 * whose id or version an entry cannot store.
 */
std::vector<std::string>
add_post_processor(std::vector<std::string> values, const InstalledPostProcessor& post_processor);

/**
 * @brief The list without the entry at `index`; the list unchanged if there is no such entry.
 */
std::vector<std::string> remove_post_processor(std::vector<std::string> values, std::size_t index);

/**
 * @brief The list with the entry at `index` moved one position up (earlier in the chain) or
 * down; the list unchanged if it cannot move. An invalid entry does not move, it can only be
 * removed (D20).
 */
std::vector<std::string>
move_post_processor(std::vector<std::string> values, std::size_t index, bool up);

/**
 * @brief The list with the entry at `index` enabled or disabled, or why it cannot be changed: an
 * invalid entry can only be removed (D20).
 */
tl::expected<std::vector<std::string>, std::string>
set_post_processor_enabled(std::vector<std::string> values, std::size_t index, bool enabled);

/**
 * @brief The parameters PluginDialog shows for a post-processor: each with the type its value has
 * in the slicing (a "double" is a float, a parameter whose default is of another type gets the
 * type of the default) and a default of that type. A parameter the slicing does not support (a
 * font) is not shown; set_post_processor_params() keeps its value in the entry.
 */
std::vector<PluginParamDef>
post_processor_dialog_params(const InstalledPostProcessor& post_processor);

/**
 * @brief The values PluginDialog shows for an entry: the parameters of the entry where they have
 * the type of the parameter (an integer for a float too), the defaults of the post-processor for
 * the others.
 */
PluginParamValueMap post_processor_dialog_values(
    const Domain::PostProcessorEntry& entry,
    const InstalledPostProcessor& post_processor
);

/**
 * @brief The list with the parameters of the entry at `index` set from the values PluginDialog
 * returned, or why the entry cannot be changed.
 *
 * The entry keeps only the values which differ from the defaults (spec E06, 6.2) and the
 * parameters the post-processor does not declare; its version becomes the version of the
 * installed bundle. A value an entry cannot store (a text which is not UTF-8, a number which is
 * not finite) keeps the configured value. An entry of another post-processor is not changed: the
 * list changed while the dialog was open.
 */
tl::expected<std::vector<std::string>, std::string> set_post_processor_params(
    std::vector<std::string> values,
    std::size_t index,
    const PluginParamValueMap& dialog_values,
    const InstalledPostProcessor& post_processor
);

} // namespace Slic3r::App::Lua
