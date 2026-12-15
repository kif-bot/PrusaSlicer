
#pragma once

#include <array>
#include <string>
#include <vector>
#include <utility>
#include <optional>

struct stl_facet;

namespace Slic3r {

struct OCCTVolume {
    std::string            volume_name;
    std::vector<stl_facet> facets;
};

struct OCCTResult {
    std::string error_str;
    // Not filled any more, the caller names the object after the file. Kept so that the layout
    // of this struct, which crosses the boundary of the separately loaded wrapper library, stays.
    std::string object_name;
    std::vector<OCCTVolume> volumes;
};

using LoadStepFn = bool (*)(const char *path, OCCTResult* occt_result, std::optional<std::pair<double, double>> deflections);

}; // namespace Slic3r
