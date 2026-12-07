// Appended to src/slic3r-shared/test/Slic3r/Biz/Preset/LegacyPresetImporterTests.cpp for the
// evidence runs only (not part of the change). Hidden tags: run with '[.corpus]' or '[.evidence]'.
#include <chrono>
#include <cstdlib>
#include <iostream>

namespace {

// A reason without the quoted names, to group the reasons.
std::string without_names(std::string reason)
{
    for (std::size_t q = reason.find('"'); q != std::string::npos; q = reason.find('"', q + 6)) {
        const std::size_t end = reason.find('"', q + 1);
        if (end == std::string::npos)
            break;
        reason.replace(q, end - q + 1, "<name>");
    }
    return reason;
}

} // namespace

// CORPUS_BUNDLE: the corpus config bundle (make_corpus.py); CORPUS_DATADIR: a data directory with
// the 2.9.7 vendor profiles (vendor/*.ini).
TEST_CASE("Corpus: 2.9.7 system presets as user presets", "[.corpus]")
{
    const PresetFolders folders;
    const char* file = std::getenv("CORPUS_BUNDLE");
    REQUIRE(file != nullptr);
    const char* data_dir = std::getenv("CORPUS_DATADIR");
    const Bundle bundle{folders.load()};
    const auto sources = Slic3r::Biz::Preset::read_legacy_config_bundle(file);
    const Slic3r::Biz::Preset::LegacySystemPresets system{
        data_dir != nullptr ? Slic3r::Biz::Preset::read_legacy_system_presets(data_dir) : Slic3r::Biz::Preset::LegacySystemPresets{}
    };
    const auto start = std::chrono::steady_clock::now();
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, bundle, system)};
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::cout << "PLAN_SECONDS " << seconds << "\n";
    std::cout << "SOURCES " << sources.size() << "\n";
    std::cout << "SYSTEM_PRESETS " << system.presets.size() << " VENDOR_ERRORS " << system.errors.size() << "\n";
    // kind -> column -> count
    std::map<std::string, std::map<std::string, int>> counts;
    std::map<std::string, int> printer_skips;
    std::map<std::string, int> preset_skips;
    int condition_errors{0};
    static const char* match_names[]{"none", "same name", "short name", "default"};
    for (const auto& e : plan.entries) {
        const std::string kind{Slic3r::Biz::Preset::to_string(e.kind)};
        const bool imported{e.outcome == Outcome::Imported || e.outcome == Outcome::Renamed};
        if (e.kind == LegacyPresetKind::Printer)
            counts[kind][imported ? "imported" : Slic3r::Biz::Preset::to_string(e.outcome)]++;
        else
            counts[kind][imported ? match_names[static_cast<int>(e.parent_match)] : Slic3r::Biz::Preset::to_string(e.outcome)]++;
        if (e.reason.find("cannot be evaluated") != std::string::npos)
            ++condition_errors;
        if (e.outcome == Outcome::Skipped) {
            if (e.kind == LegacyPresetKind::Printer)
                printer_skips[without_names(e.reason)]++;
            else
                preset_skips[kind + " | " + e.parent_name + " | " + e.reason]++;
        }
    }
    for (const auto& [k, m] : counts)
        for (const auto& [o, c] : m)
            std::cout << "COUNT " << k << " | " << o << " | " << c << "\n";
    for (const auto& [r, c] : printer_skips)
        std::cout << "PRINTER_SKIPPED " << c << " | " << r << "\n";
    for (const auto& [r, c] : preset_skips)
        std::cout << "PRESET_SKIPPED " << c << " | " << r << "\n";
    std::cout << "CONDITION_ERRORS " << condition_errors << "\n";
    std::cout << "PRINTER_CONFIGS " << plan.printer_configs.size() << " PRESETS " << plan.presets.size() << "\n";
}

// The report of the import of the fixture data directory (with its vendor profiles) and the files the
// commit writes, with paths relative to the repository and to the folders written.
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
    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths);
    const fs::path presets_root{fs::path{folders.paths.user_bundle_path}.parent_path()};
    if (!result.printer_configs_file.empty())
        std::cout << "=== " << ("<user config>" / fs::relative(fs::path{result.printer_configs_file}, folders.paths.user_config_path)).generic_string()
                  << "\n" << read_file(result.printer_configs_file) << "\n";
    std::vector<std::string> files{result.files};
    std::sort(files.begin(), files.end());
    for (const std::string& file : files)
        std::cout << "=== " << ("<user presets>" / fs::relative(fs::path{file}, presets_root)).generic_string() << "\n"
                  << read_file(file) << "\n";
    std::cout << "=== END FILES\n";
}
