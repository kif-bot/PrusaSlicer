#pragma once

#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/Size.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::Domain {

/**
 * @brief The files of a plugin bundle: relative path -> content.
 */
using PostProcessBundleFiles = std::map<std::string, std::string>;

/**
 * @brief A post-processor of a plate, resolved against the installed plugins.
 */
struct PostProcessPlanEntry
{
    // The config entry the post-processor comes from.
    PostProcessorEntryRef source;
    // Full id: <bundle id>.<plugin id>.
    std::string plugin_id;
    std::string bundle_id;
    std::string bundle_version;
    // Hash of all files of the bundle, it changes with any of them.
    std::string content_hash;
    std::string title;
    // The file of the post-processor in the bundle, relative to the bundle directory, '/'
    // separated (a key of bundle_files).
    std::string script;
    // All parameters of the plugin, the defaults completed.
    PostProcessorParams params;
    // Thumbnail sizes the plugin requests in addition to those of the config.
    Sizes thumbnail_sizes;
    // The files of the bundle the post-processor runs from, shared and never changed.
    std::shared_ptr<const PostProcessBundleFiles> bundle_files;

    /**
     * @brief Compares all fields except the bundle files, content_hash covers them.
     */
    bool operator==(const PostProcessPlanEntry& other) const;
};

/**
 * @brief A problem of a plan, an error makes the G-code export fail.
 */
struct PostProcessPlanIssue
{
    // The config entry the issue is about, if any.
    std::optional<PostProcessorEntryRef> source;
    std::string plugin_id;
    std::string message;
    PostProcessorIssueKind kind{PostProcessorIssueKind::Other};
    // The config value of the entry, as the list stores it, if `source` is set. It tells this
    // entry apart from another entry of the same post-processor which takes its place later.
    std::string source_value;

    bool operator==(const PostProcessPlanIssue&) const = default;
};

/**
 * @brief The G-code post-processors of a plate, in the order they run.
 *
 * Changing a plan by value invalidates only the G-code export of the plate.
 */
struct PostProcessPlan
{
    std::vector<PostProcessPlanEntry> entries;
    std::vector<PostProcessPlanIssue> errors;
    std::vector<PostProcessPlanIssue> warnings;
    // The 1-based position of the plate the plan runs for, as the user sees it (`ctx.plate.index`),
    // 0 if unknown. The slicing sets it for a plan with entries, so a plate that is renumbered
    // gets a different plan and its post-processed result is replaced.
    size_t plate_index{0};

    /**
     * @brief True if the G-code export runs no post-processor and fails for no issue of the plan.
     */
    bool empty() const
    {
        return entries.empty() && errors.empty();
    }

    /**
     * @brief The thumbnail sizes the entries request, each size once, in the order of the first
     * request.
     */
    Sizes thumbnail_sizes() const;

    bool operator==(const PostProcessPlan&) const = default;
};

} // namespace Slic3r::Domain
