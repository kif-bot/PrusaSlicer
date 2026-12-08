// Appended to src/slic3r-shared/test/Slic3r/Biz/Preset/LegacyPresetImporterTests.cpp for the
// evidence run only (not part of the change). Hidden tag: run with '[.evidence]'.
#include <iostream>
#include <regex>

// The report of the import of the fixture data directory (with its vendor profiles) and the files the
// commit writes, with paths relative to the repository and to the folders written. The secrets of the
// physical printer files are shown as "(set)", their uuid as <uuid>.
TEST_CASE("Evidence: import of the fixture data directory", "[.evidence]")
{
    const PresetFolders folders;
    const fs::path data_dir{fixture("legacy_2_9_7_datadir")};
    auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(data_dir);
    for (auto& source : sources)
        source.origin = ("src/slic3r-shared/test/data/legacy_2_9_7_datadir" / fs::relative(fs::path{source.origin}, data_dir)).generic_string();
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        sources, folders.load(), Slic3r::Biz::Preset::read_legacy_system_presets(data_dir)
    )};
    std::cout << "=== REPORT\n" << Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries) << "=== END REPORT\n";
    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    std::cout << "=== RESULT REPORT\n" << Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries) << "=== END RESULT REPORT\n";
    const fs::path presets_root{fs::path{folders.paths.user_bundle_path}.parent_path()};
    if (!result.printer_configs_file.empty())
        std::cout << "=== " << ("<user config>" / fs::relative(fs::path{result.printer_configs_file}, folders.paths.user_config_path)).generic_string()
                  << "\n" << read_file(result.printer_configs_file) << "\n";
    std::vector<std::string> files{result.files};
    std::sort(files.begin(), files.end());
    for (const std::string& file : files)
        std::cout << "=== " << ("<user presets>" / fs::relative(fs::path{file}, presets_root)).generic_string() << "\n"
                  << read_file(file) << "\n";
    static const std::regex secret{"(\"physical_printer_(api_key|password)\": )\"[^\"]+\""};
    for (const std::string& file : result.physical_printer_files) {
        const std::string uuid{fs::path{file}.stem().string()};
        std::string text{std::regex_replace(read_file(file), secret, "$1\"(set)\"")};
        for (std::size_t at = text.find(uuid); at != std::string::npos; at = text.find(uuid, at))
            text.replace(at, uuid.size(), "<uuid>");
        std::cout << "=== <data dir>/physical_printer/<uuid>.json\n" << text << "\n";
    }
    std::cout << "=== END FILES\n";
}
