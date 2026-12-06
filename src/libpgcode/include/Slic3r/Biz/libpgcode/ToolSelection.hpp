#pragma once

#include "Slic3r/Domain/GCodeFlavor.hpp"

#include <cstddef>
#include <optional>
#include <string_view>

namespace Slic3r::Biz::libpgcode {

/**
 * @brief The tool number of a tool command (`T1`, `t1`): the integer following the first character,
 * which has to be the whole rest of the command. std::nullopt for `T1.5`, `Tx` or `T`.
 */
std::optional<int> tool_number(std::string_view command);

/**
 * @brief The tool command of a legacy tool selection (M108 of Sailfish, M135 of MakerWare): the rest of
 * the line starting at the first `T`, std::nullopt if there is none.
 */
std::optional<std::string_view> legacy_tool_command(std::string_view line);

/**
 * @brief The tool selected by a line of G-code, read the way the G-code processor reads it.
 *
 * The command is the first word of the line (see GCodeReader::GCodeLine::cmd()): `T<n>` or `t<n>` for all
 * flavors, `M108` for Sailfish and `M135` for MakerWare followed by the tool command (see
 * legacy_tool_command()). Returns the tool if it is lower than `tool_count`, -1 for `T-1` on RepRap
 * firmwares (which deselect all tools with it), std::nullopt otherwise.
 */
std::optional<int>
tool_selection(std::string_view line, Domain::GCodeFlavor flavor, size_t tool_count);

} // namespace Slic3r::Biz::libpgcode
