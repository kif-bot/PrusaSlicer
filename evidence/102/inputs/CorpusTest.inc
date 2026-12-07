#include <iostream>
#include <cstdlib>

TEST_CASE("Corpus: 2.9.7 system preset names resolve", "[.corpus]")
{
    const PresetFolders folders;
    const char* file = std::getenv("CORPUS_BUNDLE");
    REQUIRE(file != nullptr);
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_config_bundle(file), folders.load()
    )};
    std::map<std::string, std::map<std::string, int>> counts;
    for (const auto& e : plan.entries) {
        counts[Slic3r::Biz::Preset::to_string(e.kind)][Slic3r::Biz::Preset::to_string(e.outcome)]++;
        if (e.outcome == Outcome::Skipped)
            std::cout << "SKIPPED " << Slic3r::Biz::Preset::to_string(e.kind) << " | " << e.parent_name << " | " << e.reason << "\n";
    }
    for (const auto& [k, m] : counts)
        for (const auto& [o, c] : m)
            std::cout << "COUNT " << k << " " << o << " " << c << "\n";
}

TEST_CASE("Evidence: import of the fixture data directory", "[.evidence]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir")), folders.load()
    )};
    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths);
    std::cout << "=== REPORT\n" << Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries);
    for (const std::string& file : result.files) {
        std::cout << "=== FILE " << fs::path{file}.filename().string() << "\n" << read_file(file) << "\n";
    }
}
