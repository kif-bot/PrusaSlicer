#pragma once

#include "Slic3r/Biz/libpgcode/LineView.hpp"

#include <cstddef>

namespace Slic3r::Biz::libpgcode {

/**
 * @brief Boundaries of the structural sections of a generated G-code.
 *
 * Prologue: lines [0, body_begin) (header, thumbnails, notes, first M73 placeholder).
 * Body: lines [body_begin, body_end) (start G-code, layers, end G-code).
 * Epilogue: lines [body_end, size) (last M73 placeholder, config blocks, statistics placeholder).
 */
struct SectionBounds
{
    size_t body_begin{0};
    size_t body_end{0};
};

/**
 * @brief Finds the sections of a G-code.
 *
 * With line contexts, the prologue and the epilogue are the leading LineSource::Prologue and the
 * trailing LineSource::Epilogue lines. Without contexts, the boundaries are the M73 placeholder
 * tags (the first one ends the prologue, the last one starts the epilogue); if a tag is missing,
 * the respective section is empty.
 */
SectionBounds find_sections(const LineView& gcode);

/**
 * @brief The sections of a G-code as separate line views (with their contexts).
 */
struct Sections
{
    LineView prologue;
    LineView body;
    LineView epilogue;
};

Sections split_sections(const LineView& gcode);

/**
 * @brief Assembles a G-code: header_prepend + prologue + header_append + body + epilogue.
 *
 * If the prologue has contexts, header lines without contexts are tagged LineSource::Prologue.
 */
LineView assemble_sections(
    const LineView& prologue,
    const LineView& header_prepend,
    const LineView& header_append,
    const LineView& body,
    const LineView& epilogue
);

} // namespace Slic3r::Biz::libpgcode
