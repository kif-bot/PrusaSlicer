// Appended to src/slic3r-shared/test/Slic3r/Biz/Preset/LegacyPresetImporterTests.cpp for the
// coverage run only (not part of the change). Hidden tag: run with '[.corpus]'.
#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/split.hpp>
#include <cstdlib>
#include <iostream>

// STOCK_PROFILES: vendor profiles of PrusaSlicer 2.9.7 (PrusaResearch.ini, PrusaResearchSLA.ini),
// separated by ';'. Counts the printer sections whose names legacy_stock_printers() has.
TEST_CASE("Corpus: 2.9.7 stock printer names", "[.corpus]")
{
    const char* files = std::getenv("STOCK_PROFILES");
    REQUIRE(files != nullptr);
    const PresetFolders folders;
    const auto printers = Slic3r::Biz::Preset::legacy_stock_printers(folders.load());
    std::set<std::string> generated;
    for (const auto& p : printers)
        generated.insert(p.name);
    std::cout << "GENERATED " << printers.size() << " UNIQUE " << generated.size() << "\n";
    std::vector<std::string> paths;
    boost::split(paths, std::string{files}, boost::is_any_of(";"));
    int total{0}, matched{0};
    std::set<std::string> names;
    for (const std::string& path : paths) {
        std::istringstream in{read_file(path)};
        for (std::string line; std::getline(in, line);) {
            if (!line.starts_with("[printer:") || line.starts_with("[printer:*"))
                continue;
            const std::string name{line.substr(9, line.find(']') - 9)};
            names.insert(name);
            ++total;
            if (generated.contains(name))
                ++matched;
            else
                std::cout << "MISS " << name << "\n";
        }
    }
    std::cout << "MATCHED " << matched << " OF " << total << "\n";
    for (const std::string& name : generated)
        if (!names.contains(name))
            std::cout << "EXTRA " << name << "\n";
}
