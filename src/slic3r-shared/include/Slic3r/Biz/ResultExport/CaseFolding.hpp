#pragma once

#include <string>
#include <string_view>

namespace Slic3r::Biz::ResultExport {

/**
 * @brief Returns the UTF-8 text @p text with every character replaced by its simple case folding
 * (Unicode 16.0), e.g. "Étage" becomes "étage" and "ΣΊΣΥΦΟΣ" becomes "σίσυφοσ".
 *
 * Texts that differ only in letter case are equal after folding. The text is not normalized:
 * "é" and "e" followed by a combining acute accent stay different, although some file systems
 * treat such names as the same. The folding is the same on every platform and does not depend on
 * the installed locales. Bytes that are not valid UTF-8 are kept.
 */
std::string simple_case_fold(std::string_view text);

} // namespace Slic3r::Biz::ResultExport
