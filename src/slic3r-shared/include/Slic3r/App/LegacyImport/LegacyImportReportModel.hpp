#pragma once

#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"

#include <boost/filesystem/path.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::App::LegacyImport {

/**
 * @brief What the report dialog of an import of PrusaSlicer 2.9 presets shows: the rows of the
 * presets, the filter, the summary, the hint about passwords and whether the import can be started.
 *
 * Of a plan (before anything is written, the user confirms the import), or of the result of an
 * import (read only), or of one configuration of PrusaSlicer 2.x imported into a new project
 * (Import Config, read only).
 */
class LegacyImportReportModel
{
public:
    enum class Mode
    {
        Plan,
        Result,
        /// One configuration (Import Config): a single row of its values not imported as they were.
        Configuration
    };

    struct Row
    {
        /// The index of its entry.
        std::size_t entry{0};
        /// The kind of the preset, e.g. "Print".
        std::string kind;
        /// The name in PrusaSlicer 2.9, followed by the name in PrusaSlicer 3.0 when it differs.
        std::string title;
        /// What happens (happened) to the preset.
        std::string outcome;
        /// Why, and the parent preset it is based on in PrusaSlicer 3.0.
        std::string reason;
        /// The compatibility that is not imported, and a line per value issue.
        std::vector<std::string> details;
        /// Not imported as it was: renamed, skipped, failed, or with value issues.
        bool problem{false};
    };

    struct Counts
    {
        /// Presets imported (or to import), renamed ones included; physical printers not.
        std::size_t presets{0};
        /// Presets and physical printers imported (or to import) under another name.
        std::size_t renamed{0};
        /// Presets and physical printers not imported. Sections of a config bundle that are no
        /// presets are not counted.
        std::size_t skipped{0};
        /// Presets and physical printers whose file could not be written.
        std::size_t failed{0};
        std::size_t physical_printers{0};
        std::size_t printer_configs{0};
    };

    static LegacyImportReportModel from_plan(const Biz::Preset::LegacyPresetImportPlan& plan);
    /**
     * @param planned_printer_configs The printer configurations of the plan; they were added
     * when the result has the file of the printer configurations.
     */
    static LegacyImportReportModel from_result(
        const Biz::Preset::LegacyPresetImportResult& result,
        std::size_t planned_printer_configs
    );

    /**
     * @brief Of Import Config: the values of the configuration of `source` (a file name) that were
     * not imported as they were, in one row.
     */
    static LegacyImportReportModel
    from_config_report(const Biz::LegacyImportReport& report, const std::string& source);

    Mode mode() const
    {
        return m_mode;
    }

    const std::vector<Biz::Preset::LegacyPresetImportEntry>& entries() const
    {
        return m_entries;
    }

    const std::vector<Row>& rows() const
    {
        return m_rows;
    }

    const Counts& counts() const
    {
        return m_counts;
    }

    bool only_problems() const
    {
        return m_only_problems;
    }

    void set_only_problems(bool only_problems)
    {
        m_only_problems = only_problems;
    }

    bool row_visible(std::size_t index) const;
    std::size_t visible_row_count() const;

    /// One line with the counts.
    std::string summary() const;
    /**
     * @brief A hint to enter the passwords of the physical printers again, whose passwords
     * PrusaSlicer 2.9 kept in the password store of the system ("stored"). Empty when there is none.
     */
    std::string password_hint() const;
    /// Plan only: whether the import would write anything.
    bool can_import() const;
    /// The plain text report (Save report..., Copy).
    std::string report_text() const;

    /// The text of the notification after an import, e.g. "Imported 3 presets and 1 physical
    /// printer from PrusaSlicer 2.9 (2 skipped)", or "Imported the configuration of a.ini with 2
    /// differences" (Configuration).
    std::string result_notification_text() const;

    bool has_failures() const
    {
        return m_counts.failed > 0;
    }

private:
    LegacyImportReportModel(
        Mode mode,
        std::vector<Biz::Preset::LegacyPresetImportEntry> entries,
        std::size_t printer_configs,
        bool writes
    );

    Mode m_mode;
    std::vector<Biz::Preset::LegacyPresetImportEntry> m_entries;
    std::vector<Row> m_rows;
    Counts m_counts;
    /// Configuration: the file and the values not imported as they were.
    std::string m_source;
    Biz::LegacyImportReport m_config_report;
    bool m_writes{false};
    bool m_only_problems{false};
};

/**
 * @brief Writes the report into a file. Returns the error, none when it is written.
 */
std::optional<std::string>
write_report_file(const boost::filesystem::path& path, const std::string& report);

} // namespace Slic3r::App::LegacyImport
