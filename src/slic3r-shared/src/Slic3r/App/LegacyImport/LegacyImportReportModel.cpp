#include "Slic3r/App/LegacyImport/LegacyImportReportModel.hpp"

#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"

#include <boost/nowide/fstream.hpp>
#include <fmt/format.h>

#include <sstream>
#include <utility>

namespace Slic3r::App::LegacyImport {

namespace {

using Biz::Preset::LegacyPresetImportEntry;
using Biz::Preset::LegacyPresetKind;
using Outcome = LegacyPresetImportEntry::Outcome;

bool is_imported(const LegacyPresetImportEntry& entry)
{
    return entry.outcome == Outcome::Imported || entry.outcome == Outcome::Renamed;
}

bool is_preset(const LegacyPresetImportEntry& entry)
{
    return entry.kind != LegacyPresetKind::PhysicalPrinter
        && entry.kind != LegacyPresetKind::NotAPreset;
}

/**
 * @brief The physical printer is imported without the password PrusaSlicer 2.9 kept in the
 * password store of the system: the importer reports the key "printhost_password" as dropped then
 * (a password of the file is imported, not reported).
 */
bool lost_stored_password(const LegacyPresetImportEntry& entry)
{
    if (entry.kind != LegacyPresetKind::PhysicalPrinter || !is_imported(entry)) {
        return false;
    }
    for (const Biz::LegacyImportIssue& issue : entry.values.issues) {
        if (issue.key == "printhost_password"
            && issue.kind == Biz::LegacyImportIssue::Kind::Dropped)
        {
            return true;
        }
    }
    return false;
}

std::string kind_text(LegacyPresetKind kind)
{
    switch (kind) {
    case LegacyPresetKind::Print:
        // TRN Kind of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return Biz::_u8L("Print");
    case LegacyPresetKind::Filament:
        // TRN Kind of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return Biz::_u8L("Filament");
    case LegacyPresetKind::SlaPrint:
        // TRN Kind of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return Biz::_u8L("SLA print");
    case LegacyPresetKind::SlaMaterial:
        // TRN Kind of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return Biz::_u8L("SLA material");
    case LegacyPresetKind::Printer:
        // TRN Kind of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return Biz::_u8L("Printer");
    case LegacyPresetKind::PhysicalPrinter:
        // TRN Kind of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return Biz::_u8L("Physical printer");
    case LegacyPresetKind::NotAPreset:
        // TRN A section of a config bundle of PrusaSlicer 2.9 that is not a preset ([presets], [vendor]).
        return Biz::_u8L("Section");
    }
    return {};
}

std::string outcome_text(LegacyImportReportModel::Mode mode, Outcome outcome)
{
    const bool plan = mode == LegacyImportReportModel::Mode::Plan;
    switch (outcome) {
    case Outcome::Imported:
        // TRN Outcome of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return plan ? Biz::_u8L("To import") : Biz::_u8L("Imported");
    case Outcome::Renamed:
        // TRN Outcome of a preset in the report of an import of presets of PrusaSlicer 2.9:
        // imported under another name, as a preset of its name exists.
        return plan ? Biz::_u8L("To import, renamed") : Biz::_u8L("Imported, renamed");
    case Outcome::Skipped:
        // TRN Outcome of a preset in the report of an import of presets of PrusaSlicer 2.9.
        return Biz::_u8L("Skipped");
    case Outcome::Failed:
        // TRN Outcome of a preset in the report of an import of presets of PrusaSlicer 2.9:
        // its file could not be written.
        return Biz::_u8L("Failed");
    }
    return {};
}

LegacyImportReportModel::Row make_row(
    LegacyImportReportModel::Mode mode,
    std::size_t index,
    const LegacyPresetImportEntry& entry
)
{
    LegacyImportReportModel::Row row;
    row.entry   = index;
    row.kind    = kind_text(entry.kind);
    row.title   = entry.name;
    row.outcome = outcome_text(mode, entry.outcome);

    const bool imported = is_imported(entry);
    if (imported && entry.new_name != entry.name) {
        row.title += " -> " + entry.new_name;
    }
    if (imported && !entry.parent_name.empty()) {
        // TRN Report of an import of presets of PrusaSlicer 2.9. {} is the name of a preset of PrusaSlicer 3.0.
        row.reason = fmt::format(fmt::runtime(Biz::_u8L("Based on \"{}\".")), entry.parent_name);
    }
    // The reasons and the value issues come from the importer in English; their translation is a
    // follow-up of the importer (structured messages), not of this dialog.
    if (!entry.reason.empty()) {
        row.reason += (row.reason.empty() ? "" : " ") + entry.reason;
    }
    if (imported && !entry.compatibility.empty()) {
        row.details.push_back(
            fmt::format(
                // TRN Report of an import of presets of PrusaSlicer 2.9. {} is the compatibility condition of PrusaSlicer 2.9.
                fmt::runtime(
                    Biz::_u8L("Not imported, the preset applies where its parent applies: {}")
                ),
                entry.compatibility
            )
        );
    }
    std::istringstream issues{Biz::format_legacy_import_report(entry.values)};
    for (std::string line; std::getline(issues, line);) {
        row.details.push_back(line);
    }
    // A problem: not imported as it was (skipped, renamed, failed), a value not imported as it was,
    // or the compatibility condition not imported.
    row.problem = entry.kind != LegacyPresetKind::NotAPreset
        && (entry.outcome != Outcome::Imported
            || !entry.values.issues.empty()
            || (imported && !entry.compatibility.empty()));
    return row;
}

} // namespace

LegacyImportReportModel::LegacyImportReportModel(
    Mode mode,
    std::vector<LegacyPresetImportEntry> entries,
    std::size_t printer_configs,
    bool writes
) :
    m_mode(mode),
    m_entries(std::move(entries)),
    m_writes(writes)
{
    m_counts.printer_configs = printer_configs;
    for (std::size_t index = 0; index < m_entries.size(); ++index) {
        const LegacyPresetImportEntry& entry = m_entries[index];
        m_rows.push_back(make_row(m_mode, index, entry));
        if (entry.kind == LegacyPresetKind::NotAPreset) {
            continue;
        }
        if (is_imported(entry)) {
            ++(is_preset(entry) ? m_counts.presets : m_counts.physical_printers);
        }
        switch (entry.outcome) {
        case Outcome::Renamed:
            ++m_counts.renamed;
            break;
        case Outcome::Skipped:
            ++m_counts.skipped;
            break;
        case Outcome::Failed:
            ++m_counts.failed;
            break;
        case Outcome::Imported:
            break;
        }
    }
}

LegacyImportReportModel
LegacyImportReportModel::from_plan(const Biz::Preset::LegacyPresetImportPlan& plan)
{
    const bool writes =
        !plan.presets.empty() || !plan.physical_printers.empty() || !plan.printer_configs.empty();
    return LegacyImportReportModel{Mode::Plan, plan.entries, plan.printer_configs.size(), writes};
}

LegacyImportReportModel LegacyImportReportModel::from_result(
    const Biz::Preset::LegacyPresetImportResult& result,
    std::size_t planned_printer_configs
)
{
    return LegacyImportReportModel{
        Mode::Result,
        result.entries,
        result.printer_configs_file.empty() ? 0 : planned_printer_configs,
        false
    };
}

LegacyImportReportModel LegacyImportReportModel::
    from_config_report(const Biz::LegacyImportReport& report, const std::string& source)
{
    LegacyImportReportModel model{Mode::Configuration, {}, 0, false};
    model.m_source        = source;
    model.m_config_report = report;
    Row row;
    // TRN Kind of the row of Import Config in the report of an import of PrusaSlicer 2.9: the configuration of a file.
    row.kind    = Biz::_u8L("Configuration");
    row.title   = source;
    row.outcome = outcome_text(Mode::Result, Outcome::Imported);
    // The value issues come from the importer in English, as in the rows of presets.
    std::istringstream issues{Biz::format_legacy_import_report(report)};
    for (std::string line; std::getline(issues, line);) {
        row.details.push_back(line);
    }
    row.problem = !report.issues.empty();
    model.m_rows.push_back(std::move(row));
    return model;
}

bool LegacyImportReportModel::row_visible(std::size_t index) const
{
    return !m_only_problems || m_rows.at(index).problem;
}

std::size_t LegacyImportReportModel::visible_row_count() const
{
    std::size_t count = 0;
    for (std::size_t index = 0; index < m_rows.size(); ++index) {
        count += row_visible(index) ? 1 : 0;
    }
    return count;
}

std::string LegacyImportReportModel::summary() const
{
    if (m_mode == Mode::Configuration) {
        return result_notification_text() + ".";
    }
    if (m_mode == Mode::Plan) {
        return fmt::format(
            // TRN Summary of the report of an import of presets of PrusaSlicer 2.9, before the import.
            fmt::runtime(
                Biz::_u8L(
                    "Presets to import: {} (renamed: {}), skipped: {}, physical printers: {}, "
                    "printer configurations to add: {}."
                )
            ),
            m_counts.presets,
            m_counts.renamed,
            m_counts.skipped,
            m_counts.physical_printers,
            m_counts.printer_configs
        );
    }
    return fmt::format(
        // TRN Summary of the report of an import of presets of PrusaSlicer 2.9, after the import.
        fmt::runtime(
            Biz::_u8L(
                "Imported presets: {} (renamed: {}), skipped: {}, failed: {}, physical printers: {}, "
                "printer configurations added: {}."
            )
        ),
        m_counts.presets,
        m_counts.renamed,
        m_counts.skipped,
        m_counts.failed,
        m_counts.physical_printers,
        m_counts.printer_configs
    );
}

std::string LegacyImportReportModel::password_hint() const
{
    std::string names;
    for (const LegacyPresetImportEntry& entry : m_entries) {
        if (lost_stored_password(entry)) {
            names += (names.empty() ? "\"" : ", \"") + entry.new_name + "\"";
        }
    }
    if (names.empty()) {
        return {};
    }
    return fmt::format(
        // TRN Report of an import of presets of PrusaSlicer 2.9. {} lists the names of physical printers.
        fmt::runtime(
            Biz::_u8L(
                "PrusaSlicer 2.9 kept the password of the physical printers {} in the password store of "
                "the system, it is not imported. Enter the password again in the settings of the "
                "physical printer."
            )
        ),
        names
    );
}

bool LegacyImportReportModel::can_import() const
{
    return m_mode == Mode::Plan && m_writes;
}

std::string LegacyImportReportModel::report_text() const
{
    if (m_mode == Mode::Configuration) {
        // As format_legacy_preset_import_report() writes an entry.
        std::string text =
            fmt::format(
                // TRN First line of the saved report of File > Import > Import Config. {} is a file name.
                fmt::runtime(Biz::_u8L("{}: configuration: Imported.")),
                m_source
            )
            + "\n";
        std::istringstream issues{Biz::format_legacy_import_report(m_config_report)};
        for (std::string line; std::getline(issues, line);) {
            text += "    " + line + "\n";
        }
        return text;
    }
    return Biz::Preset::format_legacy_preset_import_report(m_entries);
}

std::string LegacyImportReportModel::result_notification_text() const
{
    if (m_mode == Mode::Configuration) {
        const int differences = static_cast<int>(m_config_report.issues.size());
        if (differences == 0) {
            // TRN Notification after File > Import > Import Config. {} is a file name.
            return fmt::
                format(fmt::runtime(Biz::_u8L("Imported the configuration of {}")), m_source);
        }
        return fmt::format(
            // TRN Notification after File > Import > Import Config. The first {} is a file name, the second the number of values not imported as they were.
            fmt::runtime(
                Biz::_L_PLURAL_u8(
                    "Imported the configuration of {} with {} difference",
                    "Imported the configuration of {} with {} differences",
                    differences
                )
            ),
            m_source,
            differences
        );
    }
    const std::string presets = fmt::format(
        // TRN Part of "Imported {presets} and {physical printers} from PrusaSlicer 2.9".
        fmt::runtime(
            Biz::_L_PLURAL_u8("{} preset", "{} presets", static_cast<int>(m_counts.presets))
        ),
        m_counts.presets
    );
    const std::string printers = fmt::format(
        // TRN Part of "Imported {presets} and {physical printers} from PrusaSlicer 2.9".
        fmt::runtime(
            Biz::_L_PLURAL_u8(
                "{} physical printer",
                "{} physical printers",
                static_cast<int>(m_counts.physical_printers)
            )
        ),
        m_counts.physical_printers
    );
    // TRN Notification after an import of presets of PrusaSlicer 2.9, e.g. "Imported 3 presets and 1 physical printer from PrusaSlicer 2.9".
    std::string text = fmt::format(
        fmt::runtime(Biz::_u8L("Imported {} and {} from PrusaSlicer 2.9")),
        presets,
        printers
    );

    std::string problems;
    if (m_counts.skipped > 0) {
        // TRN Part of the notification after an import of presets of PrusaSlicer 2.9: the count of presets that are skipped.
        problems = fmt::format(fmt::runtime(Biz::_u8L("{} skipped")), m_counts.skipped);
    }
    if (m_counts.failed > 0) {
        problems += problems.empty() ? "" : ", ";
        // TRN Part of the notification after an import of presets of PrusaSlicer 2.9: the count of presets whose file could not be written.
        problems += fmt::format(fmt::runtime(Biz::_u8L("{} failed")), m_counts.failed);
    }
    if (!problems.empty()) {
        text += " (" + problems + ")";
    }
    return text;
}

std::optional<std::string>
write_report_file(const boost::filesystem::path& path, const std::string& report)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        // TRN Error of Save report... of an import of presets of PrusaSlicer 2.9. {} is a file.
        return fmt::format(
            fmt::runtime(Biz::_u8L("The file {} cannot be opened for writing.")),
            path.string()
        );
    }
    file << report;
    file.close();
    if (file.fail()) {
        // TRN Error of Save report... of an import of presets of PrusaSlicer 2.9. {} is a file.
        return fmt::
            format(fmt::runtime(Biz::_u8L("The file {} cannot be written.")), path.string());
    }
    return std::nullopt;
}

} // namespace Slic3r::App::LegacyImport
