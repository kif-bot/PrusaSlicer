
#pragma once

#include <optional>
#include <string>

#include "libslic3r/Print.hpp"
#include "libslic3r/Layer.hpp"
#include "Slic3r/Biz/libpgcode/ProcessorResult.hpp"

namespace Slic3r::Biz::Slicing {
struct ConflictResult
{
    std::string obj_name_1;
    std::string obj_name_2;
    float height{ 0.0f };
    const void* obj_1{ nullptr }; // nullptr means wipe tower
    const void* obj_2{ nullptr };

    void reset();
};

using ConflictResultOpt = std::optional<ConflictResult>;
ConflictResultOpt find_inter_of_lines_in_diff_objs(SpanOfConstPtrs<PrintObject> objs, const std::optional<WipeTowerData>& wipe_tower_data);

/**
 * @brief The same check on the extrusions of an analysed G-code (e.g. a post-processed one): the
 * extrusion moves of the layers of each object instance (by the object of their line context),
 * of its support and of the wipe tower. Like the check of the print objects, the layers of
 * different objects are compared where their height ranges overlap, also with different layer
 * heights. Skirt, brim and custom G-code extrusions are not checked, like the check of the print
 * objects. obj_1 and obj_2 of the result are nullptr; the height is the print_z of the layer.
 *
 * @pre result.const_gcode()->has_contexts(), the contexts tell the objects of the lines.
 */
ConflictResultOpt find_inter_of_lines_in_diff_objs(const Biz::libpgcode::ProcessorResult& result);
}
