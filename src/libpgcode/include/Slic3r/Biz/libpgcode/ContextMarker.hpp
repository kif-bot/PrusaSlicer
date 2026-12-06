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
    // Marker lines (including '\n') with their offsets in `text`, in the order of the input.
    std::vector<std::pair<size_t, std::string>> markers;
};

/**
 * @brief Takes the marker lines out of `gcode` so that a text transformation (gcode_substitutions)
 * sees exactly the text it would see without markers.
 */
MaskedContextMarkers mask_context_markers(const std::string& gcode);

/**
 * @brief Replacement of the text range [begin, end) by `replacement`.
 */
struct TextEdit
{
    size_t begin{0};
    size_t end{0};
    std::string replacement;
};

/**
 * @brief Applies `edits` (not overlapping, ordered by position) to `masked.text` and moves the
 * markers with the text they precede.
 *
 * A marker at or before the start of an edit stays in front of its replacement, a marker after an
 * edit moves with the unchanged text. A marker inside an edited range keeps its line within the
 * replacement, or moves to the end of the replacement if the replacement has fewer lines.
 */
void apply_text_edits(MaskedContextMarkers& masked, const std::vector<TextEdit>& edits);

/**
 * @brief escape_context_markers() of `masked.text`, the markers keep their lines.
 */
bool escape_context_markers(MaskedContextMarkers& masked);

/**
 * @brief Puts the markers back into the text at their offsets. A marker whose offset is not at a
 * line start any more (an edit removed the line break in front of it) is put in front of the next
 * line. A marker is never appended to an unterminated line.
 */
std::string unmask_context_markers(const MaskedContextMarkers& masked);

} // namespace Slic3r::Biz::libpgcode
