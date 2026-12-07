#pragma once

#include <string>
#include <vector>

#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"

namespace Slic3r::Biz {

// One value of a configuration of PrusaSlicer < 3.0.0 that was not imported as it was.
struct LegacyImportIssue
{
    enum class Kind {
        // Imported with a value that only approximates the original one.
        Approximated,
        // Not imported, PrusaSlicer 3.0 has no place for it.
        Dropped,
        // The original value cannot be read; the option keeps its default.
        Invalid,
        // Imported as it was, but PrusaSlicer 3.0 may not accept it (a custom G-code template
        // using a placeholder that PrusaSlicer 3.0 does not have).
        Check,
    };

    Kind kind;
    // The key as written in the file.
    std::string key;
    // The value as written in the file. "(set)" for a secret, which is never copied here.
    std::string original_value;
    // The option of PrusaSlicer 3.0 that got a value, and that value. Empty when dropped.
    std::string new_key;
    std::string new_value;
    // What happened and why, in plain English.
    std::string reason;

    bool operator==(const LegacyImportIssue&) const = default;
};

struct LegacyImportReport
{
    std::vector<LegacyImportIssue> issues;
    // Keys imported as they were (into an option of PrusaSlicer 3.0, or into the preset metadata).
    // A key with a Check issue is imported too.
    std::vector<std::string> imported_keys;
    // Keys that were not imported, but whose value is the default of PrusaSlicer 2.9.7, so no
    // choice of the user is lost. They are not listed as issues.
    std::vector<std::string> dropped_default_keys;
    // Keys describing the presets of PrusaSlicer 2.x, not values of the configuration: their
    // compatibility (compatible_printers_condition, ...), inheritance and the presets selected
    // with them (default_print_profile, ...). They are not imported and not listed as issues.
    std::vector<std::string> preset_keys;
};

struct LegacyConfigImport
{
    Domain::ConfigPack config;
    LegacyPresetMetadata metadata;
    LegacyImportReport report;
};

// Imports a configuration written by PrusaSlicer < 3.0.0: an INI file (Export Config) or the
// configuration block of a G-code / binary G-code file.
// Every key of the file is either imported as it was (report.imported_keys), or listed in the
// report issues, or, when it has the default value of PrusaSlicer 2.9.7, in
// report.dropped_default_keys, or, when it describes a preset, in report.preset_keys. A value that cannot be read does not stop the import. A file
// written by PrusaSlicer 3.0 (the configuration block of its G-code) is not migrated from 2.x.
// Throws when the file cannot be read or has no printer technology.
LegacyConfigImport import_legacy_config_file(const std::string& filename);

// Imports several files as one configuration: a key of a later file replaces the value of an
// earlier one (as --load of PrusaSlicer 2.x, e.g. a printer, a print and a filament INI).
LegacyConfigImport import_legacy_config_files(const std::vector<std::string>& filenames);

// Is the file a configuration of PrusaSlicer < 3.0.0 (INI, G-code, binary G-code), not the JSON
// configuration of PrusaSlicer 3.0 (--save)? Decided by the content, not the file name.
// Throws when the file cannot be opened.
bool is_legacy_config_file(const std::string& filename);

std::string to_string(LegacyImportIssue::Kind kind);

// One line per issue of the report: "<kind>: <key> = <value>[ -> <new key> = <new value>]. <reason>"
std::string format_legacy_import_report(const LegacyImportReport& report);

} // namespace Slic3r::Biz
