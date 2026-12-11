#pragma once

#include <tl/expected.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace Slic3r::Domain {

/**
 * @brief The config options which list the G-code post-processors of a plate.
 *
 * The post-processors of the print list run first, then the ones of the printer list.
 */
enum class PostProcessorList : uint8_t
{
    Print,
    Printer
};

/**
 * @brief Name of the config option holding the list: "print_post_processors" or
 * "printer_post_processors".
 */
std::string_view config_key(PostProcessorList list);

/**
 * @brief Position of an entry in the config options of the post-processors.
 */
struct PostProcessorEntryRef
{
    PostProcessorList list{PostProcessorList::Print};
    std::size_t index{0};

    bool operator==(const PostProcessorEntryRef&) const = default;
};

/**
 * @brief Why an entry of a post-processor cannot run, as far as the user can act on it.
 */
enum class PostProcessorIssueKind : uint8_t
{
    // Any other problem, e.g. a failure of the post-processor itself.
    Other,
    // The entry cannot be parsed (see PostProcessorEntry::parse()).
    InvalidEntry,
    // No post-processor with the id of the entry is installed.
    NotInstalled,
    // The condition of the post-processor does not match the printer.
    NotCompatible
};

using PostProcessorParamValue = std::variant<bool, int, double, std::string>;
using PostProcessorParams     = std::map<std::string, PostProcessorParamValue>;

/**
 * @brief One element of the print_post_processors or printer_post_processors config option.
 *
 * An entry is stored as a compact JSON object:
 * `{"plugin":"<bundle id>.<plugin id>","version":"1.2.0","enabled":true,"params":{"z":10.0}}`
 * - `plugin` is the full id of the post-processor,
 * - `version` is the version of the plugin bundle when the entry was added or edited,
 * - `enabled` is optional (true if missing),
 * - `params` is optional and holds only the values which differ from the plugin defaults. The
 *   values are booleans, integers, floating point numbers or strings.
 * .
 * Other keys are ignored, so that entries written by a newer version still load.
 */
struct PostProcessorEntry
{
    std::string plugin;
    std::string version;
    bool enabled{true};
    PostProcessorParams params;

    bool operator==(const PostProcessorEntry&) const = default;

    /**
     * @brief The bundle id: the plugin id up to its last dot.
     */
    std::string_view bundle_id() const;

    /**
     * @brief Parses and validates an entry.
     *
     * @return The entry, or a description of the first problem found.
     */
    static tl::expected<PostProcessorEntry, std::string> parse(std::string_view json);

    /**
     * @brief Checks the fields of the entry (see parse()).
     *
     * @return A description of the first problem found, or nothing for a valid entry.
     */
    tl::expected<void, std::string> validate() const;

    /**
     * @brief The compact JSON of the entry: the keys in the order plugin, version, enabled,
     * params, the params sorted by name. parse(serialize()) returns an equal entry for a valid
     * entry.
     */
    std::string serialize() const;
};

/**
 * @brief Why a parameter cannot be stored in an entry, nothing if it can: its name and a text
 * value must be valid UTF-8 (JSON text) and a number finite (JSON has no NaN or infinity).
 */
std::optional<std::string>
post_processor_param_problem(std::string_view name, const PostProcessorParamValue& value);

/**
 * @brief True if the text is a JSON object with "enabled": false, also when it is not a valid
 * entry. Such an entry never runs (D20).
 */
bool is_disabled_post_processor_entry(std::string_view text);

/**
 * @brief Changes a valid entry.
 *
 * Parses the entry, applies `edit` and serialises it (see PostProcessorEntry::serialize()). The
 * keys an older version does not know (written by a newer version) are kept with their values.
 *
 * @return The new text of the entry, or why the entry or the edited entry is not valid. An
 * invalid entry cannot be edited, only kept or removed (D20).
 */
tl::expected<std::string, std::string> edit_post_processor_entry(
    std::string_view text,
    const std::function<void(PostProcessorEntry&)>& edit
);

/**
 * @brief The short form of an entry on the command line (spec E06, D21):
 * `<bundle id>.<plugin id>[@<version>]`, an enabled entry without parameters.
 */
struct PostProcessorShorthand
{
    // The full id of the post-processor: <bundle id>.<plugin id>.
    std::string plugin;
    // The version of the bundle, nothing if the short form gives none.
    std::optional<std::string> version;

    bool operator==(const PostProcessorShorthand&) const = default;

    /**
     * @brief Parses the short form.
     *
     * @return The short form, or a description of the first problem found.
     */
    static tl::expected<PostProcessorShorthand, std::string> parse(std::string_view text);

    /**
     * @brief The entry of the short form with the given version of the bundle.
     */
    PostProcessorEntry entry(std::string bundle_version) const;
};

/**
 * @brief True if the text is written as a JSON entry: it starts with '{' (after white space).
 * Other text given for an entry on the command line is the short form (PostProcessorShorthand).
 */
bool is_post_processor_json_text(std::string_view text);

/**
 * @brief An enabled entry with its position in the config options.
 */
struct ChainedPostProcessorEntry
{
    PostProcessorEntryRef ref;
    PostProcessorEntry entry;

    bool operator==(const ChainedPostProcessorEntry&) const = default;
};

/**
 * @brief An entry which cannot be parsed, with the reason.
 */
struct InvalidPostProcessorEntry
{
    PostProcessorEntryRef ref;
    std::string message;

    bool operator==(const InvalidPostProcessorEntry&) const = default;
};

/**
 * @brief The post-processors of a plate in the order they run.
 */
struct PostProcessorChain
{
    // Enabled entries, those of the print list first, each list in its order. Duplicates are kept.
    std::vector<ChainedPostProcessorEntry> entries;
    // Entries which could not be parsed, except those with "enabled": false. They are kept in
    // the config unchanged, whoever runs the chain reports them.
    std::vector<InvalidPostProcessorEntry> invalid;
};

/**
 * @brief Parses the values of print_post_processors and printer_post_processors into the chain of
 * the enabled entries: the print list first, then the printer list.
 */
PostProcessorChain chain_post_processor_entries(
    const std::vector<std::string>& print_list,
    const std::vector<std::string>& printer_list
);

} // namespace Slic3r::Domain
