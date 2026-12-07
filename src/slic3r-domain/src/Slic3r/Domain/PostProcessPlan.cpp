#include "Slic3r/Domain/PostProcessPlan.hpp"

#include <algorithm>

namespace Slic3r::Domain {

bool PostProcessPlanEntry::operator==(const PostProcessPlanEntry& other) const
{
    return source == other.source
        && plugin_id == other.plugin_id
        && bundle_id == other.bundle_id
        && bundle_version == other.bundle_version
        && content_hash == other.content_hash
        && title == other.title
        && script == other.script
        && params == other.params
        && thumbnail_sizes == other.thumbnail_sizes;
}

Sizes PostProcessPlan::thumbnail_sizes() const
{
    Sizes sizes;
    for (const PostProcessPlanEntry& entry : entries) {
        for (const Size& size : entry.thumbnail_sizes) {
            if (std::find(sizes.begin(), sizes.end(), size) == sizes.end()) {
                sizes.push_back(size);
            }
        }
    }
    return sizes;
}

} // namespace Slic3r::Domain
