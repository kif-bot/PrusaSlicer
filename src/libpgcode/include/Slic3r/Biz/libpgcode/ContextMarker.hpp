#pragma once

#include "Slic3r/Biz/libpgcode/LineContext.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Slic3r::Biz::libpgcode {

/**
 * @brief Prefix of a line context marker: ";@ctx key=value key=value ...".
 *
 * Markers are private to the G-code generator. They are emitted at every context change with the
 * changed fields only and stripped from the G-code text by the output stream, which keeps the
 * running context and stamps every following line with it.
 */
inline constexpr std::string_view CONTEXT_MARKER = ";@ctx";

/**
 * @brief The marker keyword as checked by the reserved keyword validation of custom G-code
 * (comment text without the leading ';').
 */
inline constexpr std::string_view CONTEXT_MARKER_TAG = "@ctx";

/**
 * @brief Checks whether a line (with or without its trailing newline) is a context marker.
 */
bool is_context_marker(std::string_view line);

/**
 * @brief Encodes the fields of `to` that differ from `from` (all fields if `full` is set) as a
 * marker line terminated by '\n'. Returns an empty string if there is nothing to encode.
 * LineContext::kind is never encoded.
 */
std::string
encode_context_marker(const LineContext& from, const LineContext& to, bool full = false);

/**
 * @brief Applies the fields of a marker line to `context`. Unknown keys and malformed values are
 * ignored. Returns false if the line is not a marker.
 */
bool decode_context_marker(std::string_view line, LineContext& context);

/**
 * @brief Rewrites ";@ctx" at the start of any line of `text` to "; @ctx", so that text which does
 * not come from the generator itself (custom G-code, substitutions) cannot inject markers.
 * Returns true if anything was rewritten.
 */
bool escape_context_markers(std::string& text);

/**
 * @brief G-code text with its context markers taken out, see mask_context_markers().
 */
struct MaskedContextMarkers
{
    // The text without marker lines.
    std::string text;
    // Marker lines (including '\n') with the number of text lines preceding them.
    std::vector<std::pair<size_t, std::string>> markers;
};

/**
 * @brief Takes the marker lines out of `gcode` so that a text transformation (gcode_substitutions)
 * sees exactly the text it would see without markers.
 */
MaskedContextMarkers mask_context_markers(const std::string& gcode);

/**
 * @brief Puts the markers back into a transformed text, each before the line with the same index
 * as in the masked text. Markers beyond the last line are appended at the end. If the transformation
 * changed the number of lines, the contexts of the lines in between may shift, but every marker is
 * kept and their order is preserved, so the context after the text is not affected.
 */
std::string unmask_context_markers(const std::string& text, const MaskedContextMarkers& masked);

} // namespace Slic3r::Biz::libpgcode
