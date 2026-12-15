#include "Slic3r/Biz/Parser/IO.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/SLAResultCache.hpp"

#include <optional>
#include <string>

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::Biz::ExportNameParser {

enum class Technology
{
    Fdm,
    Sla
};

struct ExportNameData
{
    Technology technology;
    std::string filename;
    std::string preferred_extension;
    /** The filename was made using the bed number placeholder (ResultExport::BED_NUMBER_PLACEHOLDER). */
    bool uses_bed_number{false};
    /** The filename was made using the printer name placeholder (ResultExport::PRINTER_NAME_PLACEHOLDER). */
    bool uses_printer_name{false};
};
    
/**
 * Returns the extension of a G-code named with @p extension for a printer with or without binary
 * G-code support (the printer option binary_gcode). A printer without that support gets ASCII
 * G-code, so the binary G-code extension (.bgcode, in any case) becomes .gcode. Any other extension
 * is kept.
 */
std::string supported_gcode_extension(const std::string& extension, bool binary_gcode_supported);

/**
 * Generates export filename data based on the active printer technology. The extension of the
 * name of a G-code is one the printer supports, see supported_gcode_extension().
 * @throw Slic3r::PlaceholderParserError If the output filename format string is invalid.
 */
ExportNameData parse_export_name(const Biz::ProjectInteractor& project_interactor);

/**
 * Generates export filename data of the selected bed before it is sliced.
 * @return std::nullopt when the output filename format needs the statistics of the slicing result
 * (or it is invalid), the name is known only after slicing then.
 */
std::optional<ExportNameData>
parse_export_name_before_slicing(const Biz::ProjectInteractor& project_interactor);

/**
 * Generates export filename data without parsing output filename format.
 * Used when parsing fails.
 */
ExportNameData error_state_export_name(const Biz::ProjectInteractor& project_interactor);


} // namespace Slic3r::Biz::ExportNameParser
