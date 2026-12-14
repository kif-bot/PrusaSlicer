/**
 * Table-driven mutation test of the hardware and project configuration read from outside the
 * application.
 *
 * Valid inputs of each entry point (project configuration of a 3MF and of --load, a stored physical
 * printer, a printer reported by Prusa Connect) are taken for several printers (single tool,
 * multi-tool, MMU, INDX, SLA). Every hardware and project field of them is mutated systematically,
 * and each mutated input is driven through the path the application takes:
 *
 * - 3MF: reading the project, preset reconciliation, material selection, G-code metadata.
 * - --load: the same configuration through load_preset_and_config() and a new project.
 * - Stored physical printer: loading the storage, selecting the printer.
 * - Connect: the printer list, selecting the printer, the list entry shown in the UI, and the
 *   automatic selection of the printer remembered by a project.
 *
 * Each mutated input has to end either in an error reported to the user, or in a consistent
 * configuration which completes the path. An assertion, an exception escaping to the caller, an
 * inconsistent configuration, a project left behind by a failed load, a stored file lost, a
 * refusal which tells nobody why, or a printer used although its hardware was rejected is a
 * defect.
 *
 * The default test run checks a pinned set of cases with their expected outcome. The exhaustive
 * matrix of all mutations is hidden, run it with:
 *
 *     slic3r-shared-tests "[HwConfigMutationExhaustive]"
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Assert.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Biz/Connect/ConnectMessageHandler.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/JsonValueJson.hpp"
#include "Slic3r/Biz/Network/MockHttp.hpp"
#include "Slic3r/Biz/Network/MockHttpFactory.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/PrinterPresetSelector.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"

#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include <boost/filesystem.hpp>
#include <fmt/format.h>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace fs = boost::filesystem;
using nlohmann::ordered_json;

namespace {

using Slic3r::Domain::SelectionId;
using Slic3r::Domain::Preset::HwPrinterConfig;

// Assertions ------------------------------------------------------------------------------------

struct AssertionFailure : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

std::size_t assertion_count{0};

/**
 * Counts the assertion and throws instead of aborting. The count also catches an assertion whose
 * exception was caught and reported as an ordinary error by the code under test.
 */
[[noreturn]] void throwing_assert_handler(const libassert::assertion_info& info)
{
    Slic3r::handle_assert(
        info,
        "",
        [](const std::string& message)
        {
            ++assertion_count;
            throw AssertionFailure{message};
        }
    );
}

// Outcomes --------------------------------------------------------------------------------------

enum class Outcome
{
    Reported,
    Completed,
    Defect,
    Skipped
};

constexpr std::array<const char*, 4> OUTCOME_NAMES{"reported", "completed", "DEFECT", "skipped"};

/**
 * A case which aborts the process (an assertion in a destructor or a crash) cannot be reported by
 * the test itself. Each case is therefore printed before it runs and its outcome after it. A script
 * resumes the run in a new process, and HW_CONFIG_MUTATION_DONE names a file with the cases which
 * already ran, one "[entry / printer] mutation" per line. The cases are named, not numbered: the
 * application can write a project of the same printer differently in another process, so the
 * number of the cases before a case can change.
 */
const std::set<std::string>& cases_done()
{
    static const std::set<std::string> done{
        []
        {
            std::set<std::string> lines;
            if (const char* path{std::getenv("HW_CONFIG_MUTATION_DONE")}) {
                boost::nowide::ifstream file{path};
                for (std::string line; std::getline(file, line);) {
                    lines.insert(line);
                }
            }
            return lines;
        }()
    };
    return done;
}

std::size_t case_index{0};

struct CaseResult
{
    std::string entry;
    std::string fixture;
    std::string mutation;
    Outcome outcome;
    std::string detail;
};

/**
 * Runs @p drive, which returns the error reported to the user, or nothing when the path completed,
 * and turns everything else into a defect.
 */
CaseResult run_case(
    const std::string& entry,
    const std::string& fixture,
    const std::string& mutation,
    const std::function<std::optional<std::string>(std::string& defect)>& drive
)
{
    CaseResult result{entry, fixture, mutation, Outcome::Completed, {}};
    const std::size_t index{case_index++};
    if (cases_done().contains("[" + entry + " / " + fixture + "] " + mutation)) {
        result.outcome = Outcome::Skipped;
        return result;
    }
    std::cout
        << "CASE "
        << index
        << " ["
        << entry
        << " / "
        << fixture
        << "] "
        << mutation
        << std::endl;
    const std::size_t assertions_before{assertion_count};
    std::string defect;
    try {
        if (std::optional<std::string> error{drive(defect)}) {
            result.outcome = Outcome::Reported;
            result.detail  = *error;
        }
    } catch (const AssertionFailure& e) {
        defect = std::string{"assertion: "} + e.what();
    } catch (const std::exception& e) {
        defect = std::string{"exception: "} + e.what();
    } catch (...) {
        defect = "unknown exception";
    }
    if (defect.empty() && assertion_count != assertions_before) {
        defect = "assertion reported as an error: " + result.detail;
    }
    if (!defect.empty()) {
        result.outcome = Outcome::Defect;
        // The first line of an assertion message names the location.
        result.detail = defect.substr(0, defect.find('\n'));
    }
    std::cout
        << "RESULT "
        << index
        << ' '
        << OUTCOME_NAMES.at(static_cast<std::size_t>(result.outcome))
        << ": "
        << result.detail.substr(0, result.detail.find('\n'))
        << std::endl;
    return result;
}

// Mutations -------------------------------------------------------------------------------------

struct Mutation
{
    std::string name;
    std::function<void(ordered_json&)> apply;
};

using Mutations = std::vector<Mutation>;

void erase_at(ordered_json& root, const ordered_json::json_pointer& pointer)
{
    ordered_json& parent{root[pointer.parent_pointer()]};
    if (parent.is_array()) {
        parent.erase(std::stoul(pointer.back()));
    } else {
        parent.erase(pointer.back());
    }
}

Mutation
set_value(const ordered_json::json_pointer& pointer, const std::string& name, ordered_json value)
{
    return {
        pointer.to_string() + " " + name,
        [pointer, value = std::move(value)](ordered_json& root) { root[pointer] = value; }
    };
}

/**
 * Mutations of one value: removed, of a wrong type, empty and, for numbers, the boundaries of the
 * integer types the value may be narrowed to.
 */
void add_value_mutations(
    Mutations& mutations,
    const ordered_json::json_pointer& pointer,
    const ordered_json& value
)
{
    mutations.push_back(
        {pointer.to_string() + " removed",
         [pointer](ordered_json& root) { erase_at(root, pointer); }}
    );
    mutations.push_back(set_value(pointer, "null", nullptr));
    if (value.is_string()) {
        mutations.push_back(set_value(pointer, "number", 7));
        mutations.push_back(set_value(pointer, "empty", ""));
        mutations.push_back(set_value(pointer, "unknown", "unknown_value"));
    } else if (value.is_number()) {
        mutations.push_back(set_value(pointer, "string", "1"));
        mutations.push_back(set_value(pointer, "-1", -1));
        mutations.push_back(set_value(pointer, "0", 0));
        mutations.push_back(set_value(pointer, "fraction", 1.5));
        mutations.push_back(set_value(pointer, "255", 255));
        mutations.push_back(set_value(pointer, "256", 256));
        mutations.push_back(set_value(pointer, "65536", 65536));
        const std::uint64_t wrapped{
            (std::uint64_t{1} << 32) + (value.is_number_unsigned() ? value.get<std::uint64_t>() : 1)
        };
        mutations.push_back(set_value(pointer, "2^32+k", wrapped));
    } else if (value.is_boolean()) {
        mutations.push_back(set_value(pointer, "string", "true"));
        mutations.push_back(set_value(pointer, "number", 2));
    } else if (value.is_object()) {
        mutations.push_back(set_value(pointer, "array", ordered_json::array()));
        mutations.push_back(set_value(pointer, "empty", ordered_json::object()));
    } else if (value.is_array()) {
        mutations.push_back(set_value(pointer, "object", ordered_json::object()));
        mutations.push_back(set_value(pointer, "empty", ordered_json::array()));
        if (!value.empty()) {
            mutations.push_back(
                {pointer.to_string() + " one more",
                 [pointer](ordered_json& root) { root[pointer].push_back(root[pointer].back()); }}
            );
            mutations.push_back(
                {pointer.to_string() + " one less",
                 [pointer](ordered_json& root) { root[pointer].erase(root[pointer].size() - 1); }}
            );
        }
    }
}

/**
 * Mutations of a value and of everything it contains, down to @p depth levels.
 */
void add_tree_mutations(
    Mutations& mutations,
    const ordered_json::json_pointer& pointer,
    const ordered_json& value,
    const int depth,
    const std::vector<std::string>& skipped_keys = {}
)
{
    add_value_mutations(mutations, pointer, value);
    if (depth <= 0) {
        return;
    }
    if (value.is_object()) {
        for (const auto& [key, child] : value.items()) {
            if (std::ranges::find(skipped_keys, key) == skipped_keys.end()) {
                add_tree_mutations(mutations, pointer / key, child, depth - 1, skipped_keys);
            }
        }
    } else if (value.is_array() && !value.empty()) {
        // The first and the last element stand for all of them.
        add_tree_mutations(mutations, pointer / 0, value.front(), depth - 1, skipped_keys);
        if (value.size() > 1) {
            add_tree_mutations(
                mutations,
                pointer / (value.size() - 1),
                value.back(),
                depth - 1,
                skipped_keys
            );
        }
    }
}

/**
 * Representative keys of an object of nodes keyed by address: the first and the last tool and the
 * first node of every other depth.
 */
std::vector<std::string> representative_addresses(const ordered_json& nodes)
{
    std::vector<std::string> keys;
    std::map<std::size_t, std::string> first_of_depth;
    std::string last_tool;
    for (const auto& [key, node] : nodes.items()) {
        const std::size_t depth{static_cast<std::size_t>(std::ranges::count(key, '.'))};
        if (depth == 0) {
            if (keys.empty()) {
                keys.push_back(key);
            }
            last_tool = key;
        } else if (!first_of_depth.contains(depth)) {
            first_of_depth[depth] = key;
        }
    }
    if (!last_tool.empty() && (keys.empty() || keys.front() != last_tool)) {
        keys.push_back(last_tool);
    }
    for (const auto& [depth, key] : first_of_depth) {
        keys.push_back(key);
    }
    return keys;
}

std::string free_tool_address(const ordered_json& nodes)
{
    std::size_t index{};
    while (nodes.contains(std::to_string(index))) {
        ++index;
    }
    return std::to_string(index);
}

/**
 * Mutations of the addresses of the nodes of an object keyed by address: addresses with extra
 * components, out of range, not canonical, dangling, duplicated nodes, and a feeder moved away
 * from its tool.
 */
void add_address_mutations(
    Mutations& mutations,
    const ordered_json::json_pointer& nodes_pointer,
    const ordered_json& nodes,
    const std::string& feeder_key
)
{
    const auto move = [nodes_pointer](const std::string& from, const std::string& to)
    {
        return [nodes_pointer, from, to](ordered_json& root)
        {
            ordered_json& nodes_json{root[nodes_pointer]};
            ordered_json node = nodes_json.at(from);
            nodes_json.erase(from);
            nodes_json[to] = std::move(node);
        };
    };
    const auto copy = [nodes_pointer](const std::string& from, const std::string& to)
    {
        return [nodes_pointer, from, to](ordered_json& root)
        {
            ordered_json& nodes_json{root[nodes_pointer]};
            nodes_json[to] = nodes_json.at(from);
        };
    };
    const std::string prefix{nodes_pointer.to_string() + " "};
    const std::string free_tool{free_tool_address(nodes)};
    for (const std::string& key : representative_addresses(nodes)) {
        for (const std::string& to :
             std::vector<std::string>{
                 key + ".0",
                 key + ".0.0.0",
                 "255",
                 "256",
                 "-1",
                 "",
                 "0" + key,
                 key + ".",
                 "x",
                 free_tool,
             })
        {
            if (to != key) {
                mutations.push_back(
                    {prefix + "'" + key + "' moved to '" + to + "'", move(key, to)}
                );
            }
        }
        mutations.push_back(
            {prefix + "'" + key + "' duplicated at '" + free_tool + "'", copy(key, free_tool)}
        );
        mutations.push_back(
            {prefix + "'" + key + "' duplicated at '" + key + ".0'", copy(key, key + ".0")}
        );
    }
    // A feeder under a missing parent and at a missing tool.
    for (const auto& [key, node] : nodes.items()) {
        if (!node.is_object() || !node.contains(feeder_key)) {
            continue;
        }
        for (const std::string& to : std::vector<std::string>{key + ".7.0", free_tool}) {
            mutations.push_back(
                {prefix + "feeder of '" + key + "' moved to '" + to + "'",
                 [nodes_pointer, feeder_key, key, to](ordered_json& root)
                 {
                     ordered_json& nodes_json{root[nodes_pointer]};
                     ordered_json feeder = nodes_json.at(key).at(feeder_key);
                     nodes_json.at(key).erase(feeder_key);
                     nodes_json[to][feeder_key] = std::move(feeder);
                 }}
            );
        }
    }
}

/**
 * Mutations of a hardware configuration as the application writes it (HwConfigJson).
 */
Mutations
hw_config_mutations(const ordered_json::json_pointer& pointer, const ordered_json& hw_config)
{
    Mutations mutations;
    for (const auto& [key, value] : hw_config.items()) {
        if (key == "tools") {
            add_value_mutations(mutations, pointer / key, value);
            for (const std::string& address : representative_addresses(value)) {
                add_tree_mutations(mutations, pointer / key / address, value.at(address), 3);
            }
            add_address_mutations(mutations, pointer / key, value, "feeder");
        } else {
            add_tree_mutations(mutations, pointer / key, value, 2);
        }
    }

    const ordered_json::json_pointer tool_count{pointer / "tool_count"};
    const ordered_json::json_pointer tools{pointer / "tools"};
    // The tool count does not match the tools, in each direction.
    for (const int delta : {-1, 1}) {
        mutations.push_back(
            {tool_count.to_string() + (delta > 0 ? " one more" : " one less"),
             [tool_count, delta](ordered_json& root)
             { root[tool_count] = root[tool_count].get<int>() + delta; }}
        );
    }
    // A tool more, with and without counting it.
    const std::string free_tool{free_tool_address(hw_config.at("tools"))};
    for (const bool counted : {false, true}) {
        mutations.push_back(
            {tools.to_string()
                 + " tool added at '"
                 + free_tool
                 + "'"
                 + (counted ? " and counted" : ""),
             [tools, tool_count, free_tool, counted](ordered_json& root)
             {
                 root[tools][free_tool] = root[tools].at("0");
                 root[tools][free_tool].erase("feeder");
                 if (counted) {
                     root[tool_count] = root[tool_count].get<int>() + 1;
                 }
             }}
        );
    }
    // A feeder of several slots at the first tool.
    mutations.push_back(
        {tools.to_string() + " feeder of 5 slots added to '0'",
         [tools](ordered_json& root)
         {
             root[tools]["0"]["feeder"] = {
                 {"id", "mmu3"},
                 {"slot_count", 5},
                 {"type", "mmu"},
                 {"model", "MMU3"},
                 {"base_model", "MMU3"},
                 {"features", ordered_json::object()},
             };
         }}
    );
    return mutations;
}

/**
 * Mutations of the configuration of a project, as a 3MF and --load store it: the preset metadata
 * with its hardware configuration, and the configuration.
 */
Mutations project_config_mutations(const ordered_json& config_container)
{
    using Slic3r::Biz::Format::ProjectFileConstants::CONFIGURATION;
    using Slic3r::Biz::Format::ProjectFileConstants::PRESET_METADATA;

    const ordered_json::json_pointer preset{
        ordered_json::json_pointer{} / std::string{PRESET_METADATA}
    };
    const ordered_json::json_pointer configuration{
        ordered_json::json_pointer{} / std::string{CONFIGURATION}
    };

    Mutations mutations;
    add_value_mutations(mutations, preset, config_container.at(PRESET_METADATA));
    for (const auto& [key, value] : config_container.at(PRESET_METADATA).items()) {
        if (key == "hw_config") {
            add_value_mutations(mutations, preset / key, value);
            for (Mutation& mutation : hw_config_mutations(preset / key, value)) {
                mutations.push_back(std::move(mutation));
            }
        } else {
            // A preset is checked as a whole, its configuration values by ConfigLoad.
            add_tree_mutations(mutations, preset / key, value, 2, {"config"});
        }
    }
    if (!config_container.at(PRESET_METADATA).contains("material_matdb_uuids")) {
        const std::size_t materials{config_container.at(PRESET_METADATA).at("materials").size()};
        for (const std::size_t count : {materials, materials + 1}) {
            mutations.push_back(
                {preset.to_string()
                     + " "
                     + std::to_string(count)
                     + " material database identifiers",
                 [preset, count](ordered_json& root)
                 {
                     root[preset]["material_matdb_uuids"] =
                         std::vector<std::string>(count, "00000000-0000-0000-0000-000000000000");
                 }}
            );
        }
    }

    add_value_mutations(mutations, configuration, config_container.at(CONFIGURATION));
    for (const auto& [location, settings] : config_container.at(CONFIGURATION).items()) {
        add_value_mutations(mutations, configuration / location, settings);
        if (!settings.is_object()) {
            continue;
        }
        // Values per tool or per material slot: one more and one less for all of them.
        for (const int delta : {-1, 1}) {
            mutations.push_back(
                {(configuration / location).to_string()
                     + (delta > 0 ? " one more of each list" : " one less of each list"),
                 [settings_pointer = configuration / location, delta](ordered_json& root)
                 {
                     for (auto& [key, value] : root[settings_pointer].items()) {
                         if (!value.is_array() || value.empty()) {
                             continue;
                         }
                         if (delta > 0) {
                             value.push_back(value.back());
                         } else {
                             value.erase(value.size() - 1);
                         }
                     }
                 }}
            );
        }
    }
    return mutations;
}

/**
 * Mutations of a printer reported by Prusa Connect.
 */
Mutations connect_printer_mutations(const ordered_json& printer)
{
    Mutations mutations;
    const ordered_json::json_pointer root{};
    for (const auto& [key, value] : printer.items()) {
        if (key == "uuid" || key == "name" || key == "connect_state") {
            continue;
        }
        if (key == "tools") {
            add_value_mutations(mutations, root / key, value);
            for (const std::string& address : representative_addresses(value)) {
                add_tree_mutations(
                    mutations,
                    root / key / address,
                    value.at(address),
                    3,
                    {"telemetry", "package"}
                );
            }
            add_address_mutations(mutations, root / key, value, "feeder");
        } else {
            add_tree_mutations(mutations, root / key, value, 1);
        }
    }
    for (const auto& [key, value] :
         std::vector<std::pair<std::string, ordered_json>>{
             {"vendor_id", "PrusaResearch"},
             {"repo_id", "prusa-research-fff"},
         })
    {
        // A known vendor in another repository, an unknown vendor, a known vendor without the
        // technology.
        for (const auto& [name, vendor] :
             std::vector<std::pair<std::string, ordered_json>>{
                 {"known", value},
                 {"unknown", "UnknownVendor"},
             })
        {
            mutations.push_back(
                {"/" + key + " " + name,
                 [key, vendor](ordered_json& printer_json) { printer_json[key] = vendor; }}
            );
        }
    }
    mutations.push_back(
        {"/vendor_id and /repo_id of an unknown vendor",
         [](ordered_json& printer_json)
         {
             printer_json["vendor_id"] = "UnknownVendor";
             printer_json["repo_id"]   = "unknown-repository";
         }}
    );
    mutations.push_back(
        {"/vendor_id and /repo_id of an SLA vendor",
         [](ordered_json& printer_json)
         {
             printer_json["vendor_id"] = "PrusaResearchSLA";
             printer_json["repo_id"]   = "prusa-research-sla";
         }}
    );
    return mutations;
}

// Downstream ------------------------------------------------------------------------------------

/**
 * The checks of the users of a loaded configuration: the hardware invariants, the presets per tool
 * and material slot, the material selection and the legacy configuration of G-code metadata.
 *
 * @return Description of a defect.
 */
std::optional<std::string> use_config_container(const Slic3r::Domain::ConfigContainer& container)
{
    using Slic3r::Domain::Preset::MaterialIterator;

    const Slic3r::Domain::Preset::SelectedPreset& preset{container.selected_preset()};
    const HwPrinterConfig& hw_config{preset.hw_config};
    if (const std::optional<std::string> issue{Slic3r::Biz::Config::get_hw_config_issue(hw_config)})
    {
        return "inconsistent hardware configuration: " + *issue;
    }
    if (hw_config.technology == Slic3r::Domain::PrinterTechnology::FFF
        && preset.tools.size() != hw_config.tool_count)
    {
        return std::string{"tool print presets do not match the tools"};
    }
    if (preset.materials.size() != hw_config.material_slot_count()) {
        return std::string{"materials do not match the material slots"};
    }
    for (std::size_t slot{}; slot < hw_config.material_slot_count(); ++slot) {
        if (!MaterialIterator::from_slot_index(hw_config, slot).is_valid()) {
            return "material slot " + std::to_string(slot) + " is not visited";
        }
        (void) preset.material_matdb_uuid(slot);
    }
    (void) Slic3r::Biz::serialize_as_legacy_config(container.build_print_config(), hw_config);
    return std::nullopt;
}

std::optional<std::string> use_hw_config(const HwPrinterConfig& hw_config)
{
    if (const std::optional<std::string> issue{Slic3r::Biz::Config::get_hw_config_issue(hw_config)})
    {
        return "inconsistent hardware configuration: " + *issue;
    }
    std::size_t slots{};
    for (Slic3r::Domain::Preset::MaterialIterator it{hw_config}; it.is_valid(); ++it) {
        ++slots;
    }
    if (slots != hw_config.material_slot_count()) {
        return std::string{"material slots not visited"};
    }
    return std::nullopt;
}

// Archive ---------------------------------------------------------------------------------------

using ArchiveEntries = std::vector<std::pair<std::string, std::string>>;

ArchiveEntries read_archive(const fs::path& path)
{
    using Slic3r::Biz::Algorithms::ZipArchive;
    ArchiveEntries entries;
    ZipArchive archive = ZipArchive::open(path.string(), ZipArchive::Mode::Read);
    REQUIRE(archive.is_open());
    for (int index = 0; index < archive.get_num_files(); ++index) {
        mz_zip_archive_file_stat stat;
        REQUIRE(archive.stat_file(index, stat));
        std::string data(stat.m_uncomp_size, '\0');
        REQUIRE(archive.extract_entry_to(index, data.data(), data.size()));
        entries.emplace_back(stat.m_filename, std::move(data));
    }
    return entries;
}

void write_archive(const fs::path& path, const ArchiveEntries& entries)
{
    using Slic3r::Biz::Algorithms::ZipArchive;
    ZipArchive archive = ZipArchive::open(path.string(), ZipArchive::Mode::Write);
    REQUIRE(archive.is_open());
    for (const auto& [name, data] : entries) {
        REQUIRE(archive.add_entry(name, data.data(), data.size()));
    }
    REQUIRE(archive.close());
}

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file{path.string(), std::ios::binary};
    std::stringstream content;
    content << file.rdbuf();
    return content.str();
}

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file{path.string(), std::ios::binary};
    file << content;
}

// Fixture ---------------------------------------------------------------------------------------

struct ProjectLoadCapture final : public Slic3r::Biz::IProjectsChangedListener
{
    std::optional<SelectionId> loaded;
    std::optional<std::string> failure;

    void on_project_loaded(SelectionId project_id) override
    {
        loaded = project_id;
    }

    void on_project_load_failed(const std::string& error) override
    {
        failure = error;
    }
};

struct PrinterFixture
{
    std::string name;
    std::string hw_config_id;
};

struct HwConfigMutationFixture :
    public Slic3r::Biz::Connect::IConnectHandlerListener,
    public Slic3r::Biz::Preset::IPrinterPresetSelectorListener
{
    HwConfigMutationFixture()
    {
        using namespace Slic3r::Biz;
        Platform::PlatformServices::instance().set_secret_store(
            std::make_unique<SecretStoreDummy>()
        );
        Platform::PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        Platform::PlatformServices::instance().set_job_manager(
            std::make_unique<Platform::JobManager::JobManager>(dispatcher)
        );
        Slic3r::set_data_dir(::Tests::get_datadir().string());

        Network::configure_http_factory_with_mock();
        Network::MockHttpProvider::get().set_create_fn(
            [this](
                Network::IHttp::RequestMethod,
                const std::string& url,
                Network::IHttp::RetryFn retry_fn
            )
            {
                auto http = std::make_unique<Network::MockHttp>(url, std::move(retry_fn));
                http->set_perform_override_fn(
                    [body = connect_printer_list.dump()](
                        Network::MockHttp* performed,
                        const Network::HttpRetryOpt&
                    ) { performed->invoke_complete(body, 200); }
                );
                return http;
            }
        );

        project_interactor =
            std::make_unique<ProjectInteractor>(workbench, dispatcher, thumbnail_image_generator);
        auto paths = Preset::IO::BundlePaths::make_test_runtime(::Tests::get_datadir());
        paths.local_bundle_path = (connect_data_dir / "presets").string();
        project_interactor->preset_interactor().load_preset_bundle(paths);

        project_interactor->add_listener<IProjectsChangedListener>(&load_capture);
        project_interactor->connect_message_handler()
            .add_listener<Connect::IConnectHandlerListener>(this);
        physical_printers()
            .printer_preset_selector()
            .add_listener<Preset::IPrinterPresetSelectorListener>(this);

        fs::create_directories(temp_dir);
        base_project_id = project_interactor->new_project();
    }

    ~HwConfigMutationFixture()
    {
        using namespace Slic3r::Biz;
        physical_printers()
            .printer_preset_selector()
            .remove_listener<Preset::IPrinterPresetSelectorListener>(this);
        project_interactor->connect_message_handler()
            .remove_listener<Connect::IConnectHandlerListener>(this);
        project_interactor->remove_listener<IProjectsChangedListener>(&load_capture);

        dispatcher.close();
        project_interactor.reset();
        Platform::PlatformServices::instance().set_app_instance_message_handler(nullptr);
        Platform::PlatformServices::instance().set_job_manager(nullptr);

        boost::system::error_code ec;
        fs::remove_all(temp_dir, ec);
        fs::remove(stored_printer_path(), ec);
    }

    void on_connect_handler_error(const std::string& msg) override
    {
        messages.push_back(msg);
    }

    void on_printer_preset_selection_warning(const std::string& msg) override
    {
        messages.push_back(msg);
    }

    Slic3r::Biz::PhysicalPrinter::PhysicalPrinterInteractor& physical_printers()
    {
        return project_interactor->physical_printer_interactor();
    }

    Slic3r::Biz::Preset::PresetInteractor& presets()
    {
        return project_interactor->preset_interactor();
    }

    /**
     * Printers of the test bundle: single tool, MMU, multi-tool XL, INDX and SLA.
     */
    std::vector<PrinterFixture> printer_fixtures()
    {
        const auto& configs{workbench.preset_bundle().printer_configs};
        const auto find = [&](const std::function<bool(const HwPrinterConfig&)>& predicate)
        {
            const HwPrinterConfig* found{nullptr};
            for (const auto& [id, hw_config] : configs) {
                if (predicate(hw_config)
                    && !std::ranges::empty(presets().get_printer_presets(hw_config.id))
                    && (found == nullptr || hw_config.tool_count > found->tool_count))
                {
                    found = &hw_config;
                }
            }
            return found;
        };
        using Slic3r::Domain::PrinterTechnology;
        const std::vector<std::pair<std::string, std::function<bool(const HwPrinterConfig&)>>>
            predicates{
                {"single tool",
                 [](const HwPrinterConfig& c)
                 {
                     return c.technology == PrinterTechnology::FFF
                         && c.tool_count == 1
                         && c.feeders.empty()
                         && c.model.model == "MK4";
                 }},
                {"MMU3",
                 [](const HwPrinterConfig& c)
                 { return c.tool_count == 1 && !c.feeders.empty() && c.model.model == "MK4"; }},
                {"XL multi-tool",
                 [](const HwPrinterConfig& c)
                 { return c.model.model == "XL" && c.tool_count > 1; }},
                {"INDX",
                 [](const HwPrinterConfig& c)
                 { return c.model.model.find("INDX") != std::string::npos; }},
                {"SLA",
                 [](const HwPrinterConfig& c) { return c.technology == PrinterTechnology::SLA; }},
            };
        std::vector<PrinterFixture> fixtures;
        for (const auto& [name, predicate] : predicates) {
            const HwPrinterConfig* hw_config{find(predicate)};
            INFO(name);
            if (name == "INDX" && hw_config == nullptr) {
                continue;
            }
            REQUIRE(hw_config != nullptr);
            fixtures.push_back({name, hw_config->id});
        }
        return fixtures;
    }

    /**
     * Writes a project of the printer to a 3MF, as the application does.
     */
    fs::path store_project(const PrinterFixture& fixture)
    {
        project_interactor->select_project(base_project_id);
        presets().select_printer_config(fixture.hw_config_id);
        REQUIRE(presets().current_printer_config().id == fixture.hw_config_id);
        const fs::path path{temp_dir / ("base-" + fixture.hw_config_id + ".3mf")};
        Slic3r::store_3mf(path.string(), workbench.project(base_project_id));
        return path;
    }

    /// A project of a printer as the application writes it, with its first configuration container.
    struct BaseProject
    {
        fs::path path;
        ArchiveEntries entries;
        ordered_json project;

        const ordered_json& container() const
        {
            return project.at(Slic3r::Biz::Format::ProjectFileConstants::CONFIG_CONTAINERS).at(0);
        }
    };

    BaseProject base_project(const PrinterFixture& fixture)
    {
        return read_project(store_project(fixture));
    }

    /// A project of the current printer configuration, written as the application does.
    BaseProject base_project_of_current_printer(const std::string& name)
    {
        project_interactor->select_project(base_project_id);
        const fs::path path{temp_dir / ("base-current-" + name + ".3mf")};
        Slic3r::store_3mf(path.string(), workbench.project(base_project_id));
        return read_project(path);
    }

    BaseProject read_project(const fs::path& path)
    {
        BaseProject base{path, {}, {}};
        base.entries = read_archive(base.path);
        const auto project_entry{std::ranges::find_if(
            base.entries,
            [](const auto& entry)
            {
                return entry.first
                    == Slic3r::Biz::Format::ProjectFileConstants::PRUSA_PROJECT_FILEPATH;
            }
        )};
        REQUIRE(project_entry != base.entries.end());
        base.project = ordered_json::parse(project_entry->second);
        return base;
    }

    /// Writes the project with its configuration containers replaced.
    fs::path write_project(const BaseProject& base, const std::vector<ordered_json>& containers)
    {
        ordered_json project                                                  = base.project;
        project[Slic3r::Biz::Format::ProjectFileConstants::CONFIG_CONTAINERS] = containers;
        ArchiveEntries entries{base.entries};
        for (auto& [name, data] : entries) {
            if (name == Slic3r::Biz::Format::ProjectFileConstants::PRUSA_PROJECT_FILEPATH) {
                data = project.dump();
            }
        }
        const fs::path path{temp_dir / "mutated.3mf"};
        write_archive(path, entries);
        return path;
    }

    PrinterFixture printer_fixture(const std::string& name)
    {
        for (const PrinterFixture& fixture : printer_fixtures()) {
            if (fixture.name == name) {
                return fixture;
            }
        }
        FAIL("No printer fixture " << name);
        return {};
    }

    /// A stored physical printer of the printer, as the application writes it.
    ordered_json stored_printer(const PrinterFixture& fixture)
    {
        Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig printer;
        Slic3r::Biz::PhysicalPrinter::PrinterUpload upload;
        upload.type       = Slic3r::Domain::PrusaLink;
        upload.api_key    = "key";
        printer.payload   = upload;
        printer.host      = "printer.local";
        printer.name      = "Stored " + fixture.name;
        printer.uuid      = STORED_PRINTER_UUID;
        printer.hw_config = workbench.preset_bundle().printer_configs.at(fixture.hw_config_id);
        ordered_json json = Slic3r::Biz::PhysicalPrinter::printer_to_json(printer);
        REQUIRE(json.contains("hw_config"));
        return json;
    }

    /// A printer of the Connect printer list.
    ordered_json connect_printer(const std::string& file_name, const std::string& name)
    {
        ordered_json printer = ordered_json::parse(read_file(connect_data_dir / file_name));
        printer["name"]      = "Connect " + name;
        return printer;
    }

    void
    dispatch_until(const std::function<bool()>& finished, const std::chrono::milliseconds timeout)
    {
        const auto deadline{std::chrono::steady_clock::now() + timeout};
        while (!finished() && std::chrono::steady_clock::now() < deadline) {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    void remove_projects_except(const std::set<SelectionId>& kept)
    {
        std::vector<SelectionId> removed;
        for (const auto& [id, project] : workbench.projects()) {
            if (!kept.contains(id)) {
                removed.push_back(id);
            }
        }
        project_interactor->select_project(base_project_id);
        for (const SelectionId id : removed) {
            project_interactor->remove_project(id);
        }
    }

    std::set<SelectionId> project_ids() const
    {
        std::set<SelectionId> ids;
        for (const auto& [id, project] : workbench.projects()) {
            ids.insert(id);
        }
        return ids;
    }

    /**
     * Loads the 3MF as the desktop application does.
     */
    std::optional<std::string> load_3mf(
        const fs::path& path,
        std::string& defect,
        const std::function<void(const Slic3r::Domain::Project&)>& inspect = {}
    )
    {
        const std::set<SelectionId> projects_before{project_ids()};
        completion.reset();
        load_capture = {};
        project_interactor->load_project(path);
        dispatch_until(
            [&] { return load_capture.loaded.has_value() || load_capture.failure.has_value(); },
            std::chrono::seconds(30)
        );
        if (load_capture.failure) {
            if (project_ids() != projects_before) {
                defect = "a project is left behind by the failed load: " + *load_capture.failure;
            }
            return load_capture.failure;
        }
        if (!load_capture.loaded) {
            defect = "the load did not finish";
            return std::nullopt;
        }
        const Slic3r::Domain::Project& project{workbench.project(*load_capture.loaded)};
        for (const auto& container : project.config_containers()) {
            if (const std::optional<std::string> issue{use_config_container(*container)}) {
                defect = *issue;
            }
        }
        if (project.config_containers().empty()) {
            defect = "the project was loaded without its configuration";
        } else {
            const Slic3r::Domain::ConfigContainer& container{*project.config_containers().front()};
            completion = Completion{
                container.physical_printer_selection().uuid,
                container.selected_preset().hw_config.id,
                container.selected_preset().hw_config.name
            };
        }
        if (inspect) {
            inspect(project);
        }
        remove_projects_except(projects_before);
        return std::nullopt;
    }

    /**
     * Loads the configuration as the command line --load does.
     */
    std::optional<std::string>
    load_config(const ordered_json& config_container, std::string& defect)
    {
        completion.reset();
        // --load reads the configuration from a file, numbers are typed as in a parsed file.
        const auto loaded{Slic3r::Biz::Config::load_preset_and_config(
            ordered_json::parse(config_container.dump())
        )};
        if (!loaded) {
            return loaded.error();
        }
        const std::set<SelectionId> projects_before{project_ids()};
        const tl::expected<SelectionId, std::string> project_id{
            project_interactor->new_project_with_preset(*loaded)
        };
        if (!project_id) {
            if (project_ids() != projects_before) {
                defect = "a project is left behind by the failed load: " + project_id.error();
            }
            return project_id.error();
        }
        for (const auto& container : workbench.project(*project_id).config_containers()) {
            if (const std::optional<std::string> issue{use_config_container(*container)}) {
                defect = *issue;
            }
            if (!completion) {
                completion = Completion{
                    {},
                    container->selected_preset().hw_config.id,
                    container->selected_preset().hw_config.name
                };
            }
        }
        remove_projects_except(projects_before);
        return std::nullopt;
    }

    static fs::path stored_printer_path()
    {
        return fs::path{Slic3r::data_dir()} / "physical_printer" / (STORED_PRINTER_UUID + ".json");
    }

    /**
     * Loads the stored physical printer as the application does at startup, and selects it.
     */
    std::optional<std::string> load_stored_printer(const std::string& content, std::string& defect)
    {
        using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage;
        completion.reset();
        fs::create_directories(stored_printer_path().parent_path());
        write_file(stored_printer_path(), content);

        std::optional<Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig> loaded;
        std::optional<std::string> reported;
        {
            const PhysicalPrinterStorage storage;
            const auto it{storage.all_printers().find(STORED_PRINTER_UUID)};
            if (it != storage.all_printers().end()) {
                loaded = it->second;
            } else {
                reported = stored_printer_failure(storage);
            }
        }
        if (!loaded) {
            if (!fs::exists(stored_printer_path())) {
                defect = "the stored printer which could not be loaded was deleted";
            } else if (read_file(stored_printer_path()) != content) {
                defect = "the stored printer which could not be loaded was changed";
            } else if (!reported) {
                defect = "the stored printer could not be loaded and nobody was told";
            }
            boost::system::error_code ec;
            fs::remove(stored_printer_path(), ec);
            return reported.value_or("not loaded");
        }
        boost::system::error_code ec;
        fs::remove(stored_printer_path(), ec);

        if (loaded->hw_config) {
            if (const std::optional<std::string> issue{use_hw_config(*loaded->hw_config)}) {
                defect = *issue;
                return std::nullopt;
            }
        }
        messages.clear();
        const std::string uuid{physical_printers().save_physical_printer(*loaded).value()};
        const bool selected{physical_printers().select_uuid(uuid)};
        std::optional<std::string> result;
        if (!selected) {
            if (messages.empty()) {
                defect = "the stored printer was not selected and nobody was told why";
            } else {
                result = messages.back();
            }
        } else {
            // What was selected, not what was saved: the printer selection and the printer of the
            // selected project.
            const Slic3r::Domain::ConfigContainer& container{
                project_interactor->selected_config_container()
            };
            const std::string selected_uuid{physical_printers().selected_uuid()};
            if (container.physical_printer_selection().uuid != selected_uuid) {
                defect = "the selected project does not have the selected printer";
            }
            completion = Completion{
                selected_uuid,
                presets().current_printer_config().id,
                presets().current_printer_config().name
            };
            if (const std::optional<std::string> issue{use_config_container(container)}) {
                defect = *issue;
            }
        }
        physical_printers().remove_uuid(uuid);
        return result;
    }

    /// The entry of the printer list of the printer @p uuid.
    std::optional<Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig>
    printer_list_entry(const std::string& uuid)
    {
        const auto& list{physical_printers().observable_list()};
        for (std::size_t i{}; i < list.size(); ++i) {
            if (list.at(i).uuid == uuid) {
                return list.at(i);
            }
        }
        return std::nullopt;
    }

    /// Gives the printer a new uuid, so that the selection of a previous one does not count, and
    /// makes it the only printer Connect reports.
    std::string report_connect_printer(ordered_json& printer)
    {
        const std::string uuid{
            fmt::format("c0ffee00-0000-0000-0000-{:012}", ++connect_printer_count)
        };
        printer["uuid"]      = uuid;
        connect_printer_list = {{"printers", ordered_json::array({printer})}};
        return uuid;
    }

    /**
     * A Connect printer whose hardware cannot be used may be used for uploads only: its hardware
     * cannot be read (it was not rejected by the evaluation), it reports the current printer as
     * the upload to Connect identifies it, and the current printer configuration is kept.
     *
     * @return Description of a defect.
     */
    std::optional<std::string> check_unusable_printer_use(
        const Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig& entry,
        const ordered_json& printer,
        const std::string& hw_config_id_before
    )
    {
        if (entry.hw_config_issue.empty()) {
            return std::nullopt;
        }
        if (Slic3r::Biz::PhysicalPrinter::hw_config_from_connect_json(printer.dump())) {
            return "a printer whose hardware was rejected is used: " + entry.hw_config_issue;
        }
        // The comparison by which the upload to Connect finds the printer.
        const HwPrinterConfig& current{presets().current_printer_config()};
        const auto reported = [&](const char* key)
        {
            return printer.contains(key) && printer.at(key).is_string() ?
                printer.at(key).get<std::string>() :
                std::string{};
        };
        if (reported("model") != current.model.model
            || reported("base_model") != current.model.base_model
            || !printer.contains("tool_count")
            || printer.at("tool_count") != current.tool_count
            || !printer.contains("tools")
            || printer.at("tools").size() != current.material_slot_count())
        {
            return "a printer whose hardware cannot be read is used for another printer: "
                + entry.hw_config_issue;
        }
        if (presets().current_printer_config().id != hw_config_id_before) {
            return "the printer configuration was changed by a printer whose hardware cannot be "
                   "read";
        }
        return std::nullopt;
    }

    /**
     * Selects the printer reported by Connect, as "Set as current" in Connect does, and uses its
     * entry of the printer list as the UI does.
     */
    std::optional<std::string> select_connect_printer(ordered_json printer, std::string& defect)
    {
        completion.reset();
        const std::string uuid{report_connect_printer(printer)};
        const std::string hw_config_id_before{presets().current_printer_config().id};
        messages.clear();
        project_interactor->connect_message_handler().handle_select_printer_message(
            nlohmann::json{{"uuid", uuid}}.dump()
        );
        dispatch_until(
            [&] { return physical_printers().selected_uuid() == uuid || !messages.empty(); },
            std::chrono::seconds(5)
        );
        const auto entry{printer_list_entry(uuid)};
        if (entry && entry->hw_config) {
            // The tooltip of the list entry.
            (void) presets().ui_hw_config_summary(*entry->hw_config);
            (void) Slic3r::Biz::PhysicalPrinter::has_unresolved_model(*entry);
        }
        if (physical_printers().selected_uuid() != uuid) {
            if (messages.empty()) {
                defect = "the printer was not selected and nobody was told why";
                return std::nullopt;
            }
            return messages.back();
        }
        completion = Completion{
            uuid,
            presets().current_printer_config().id,
            presets().current_printer_config().name
        };
        if (!entry) {
            defect = "the selected printer is not in the printer list";
        } else if (const auto
                       issue{check_unusable_printer_use(*entry, printer, hw_config_id_before)})
        {
            defect = *issue;
        } else if (const std::optional<std::string>
                       issue{use_config_container(project_interactor->selected_config_container())})
        {
            defect = *issue;
        }
        return std::nullopt;
    }

    /**
     * Lets Connect report the printer, then opens a project of @p base which remembers it, as
     * opening a project or a remembered printer does. The project keeps the printer only if it is
     * compatible, a printer whose hardware cannot be used never is (except for uploads only, see
     * check_unusable_printer_use()).
     *
     * @return The reason shown at the entry of the printer list when the printer was not kept.
     */
    std::optional<std::string>
    associate_connect_printer(ordered_json printer, const BaseProject& base, std::string& defect)
    {
        completion.reset();
        const std::string uuid{report_connect_printer(printer)};
        physical_printers().connect_printer_service().fetch_printer_list({}, {});
        dispatch_until(
            [&] { return printer_list_entry(uuid).has_value(); },
            std::chrono::seconds(5)
        );
        const auto entry{printer_list_entry(uuid)};
        if (!entry) {
            defect = "the printer is not in the printer list";
            return std::nullopt;
        }

        ordered_json container = base.container();
        container[std::string{Slic3r::Biz::Format::ProjectFileConstants::PHYSICAL_PRINTER}] = {
            {"uuid", uuid},
            {"name", entry->name},
        };
        bool kept{false};
        HwPrinterConfig project_hw_config;
        if (const auto load_error{load_3mf(
                write_project(base, {container}),
                defect,
                [&](const Slic3r::Domain::Project& project)
                {
                    const auto& loaded{*project.config_containers().front()};
                    kept              = loaded.physical_printer_selection().uuid == uuid;
                    project_hw_config = loaded.selected_preset().hw_config;
                }
            )})
        {
            defect = "the project was not loaded: " + *load_error;
            return std::nullopt;
        }
        if (!defect.empty()) {
            return std::nullopt;
        }
        if (!kept) {
            completion.reset();
            if (!entry->hw_config_issue.empty()) {
                return entry->hw_config_issue;
            }
            if (entry->hw_config
                && Slic3r::Biz::PhysicalPrinter::
                    is_physical_printer_compatible(*entry, project_hw_config))
            {
                defect = "a compatible printer was not kept";
            }
            return std::nullopt;
        }
        // check_unusable_printer_use() compares with the current printer configuration, which
        // has to be the one of the loaded project.
        project_interactor->select_project(base_project_id);
        presets().select_printer_config(project_hw_config.id);
        if (const auto issue{check_unusable_printer_use(*entry, printer, project_hw_config.id)}) {
            defect = *issue;
        } else if (entry->hw_config
                   && !Slic3r::Biz::PhysicalPrinter::
                          is_physical_printer_compatible(*entry, project_hw_config))
        {
            defect = "an incompatible printer was kept";
        }
        completion = Completion{uuid, project_hw_config.id, project_hw_config.name};
        return std::nullopt;
    }

    static std::optional<std::string>
    stored_printer_failure(const Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage& storage)
    {
        for (const auto& failure : storage.load_failures()) {
            if (failure.file_name == stored_printer_path().filename().string()) {
                return failure.reason;
            }
        }
        return std::nullopt;
    }

    inline static const std::string STORED_PRINTER_UUID{"0e1f2a3b-mutation-test-stored-printer"};

    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Domain::Workbench workbench;
    std::unique_ptr<Slic3r::Biz::ProjectInteractor> project_interactor;
    ProjectLoadCapture load_capture;

    /**
     * What a path selected when it completed: the physical printer and the printer configuration.
     * The id of a printer configuration is generated by each evaluation of the bundle, its name is
     * not.
     */
    struct Completion
    {
        std::string uuid;
        std::string hw_config_id;
        std::string hw_config_name;
    };

    std::optional<Completion> completion;
    SelectionId base_project_id{};
    ordered_json connect_printer_list{{"printers", ordered_json::array()}};
    std::vector<std::string> messages;
    std::size_t connect_printer_count{};
    const fs::path connect_data_dir{::Tests::get_datadir() / "hw_config_connect"};
    const fs::path temp_dir{
        fs::temp_directory_path() / fs::unique_path("slic3r-mutation-%%%%-%%%%")
    };
};

void report(const std::vector<CaseResult>& results)
{
    std::map<std::string, std::array<std::size_t, 3>> counts;
    std::size_t defects{};
    for (const CaseResult& result : results) {
        if (result.outcome == Outcome::Skipped) {
            continue;
        }
        ++counts[result.entry + " / " + result.fixture][static_cast<std::size_t>(result.outcome)];
        if (result.outcome == Outcome::Defect) {
            ++defects;
            std::cout
                << "DEFECT ["
                << result.entry
                << " / "
                << result.fixture
                << "] "
                << result.mutation
                << ": "
                << result.detail
                << '\n';
        }
    }
    for (const auto& [name, count] : counts) {
        std::cout
            << "SUMMARY ["
            << name
            << "] reported "
            << count[0]
            << ", completed "
            << count[1]
            << ", defects "
            << count[2]
            << '\n';
    }
    const auto run{std::ranges::count_if(
        results,
        [](const CaseResult& result) { return result.outcome != Outcome::Skipped; }
    )};
    std::cout << "TOTAL " << run << " cases, " << defects << " defects" << std::endl;
}

/// The names of the evaluated printer configurations of the Connect printers of the test data.
const std::map<std::string, std::string> CONNECT_HW_CONFIG_NAMES{
    {"single tool", "Prusa CORE One L & L+ 0.4 HF"},
    {"MMU3", "Prusa MK4 MMU3 0.4"},
    {"XL multi-tool", "Prusa XL 5T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"},
    {"INDX",
     "Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"},
    {"SLA", "SL1S SPEED"},
};

} // namespace

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "Mutated hardware and project configurations are reported or used consistently",
    "[.HwConfigMutationExhaustive]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    std::vector<CaseResult> results;
    case_index = 0;

    // The inputs are written before any case runs, because a case can change the state of the
    // application.
    struct BaseInputs
    {
        PrinterFixture fixture;
        BaseProject project;
        ordered_json stored_printer;
    };

    std::vector<BaseInputs> bases;
    for (const PrinterFixture& fixture : printer_fixtures()) {
        bases.push_back({fixture, base_project(fixture), stored_printer(fixture)});
    }

    for (const auto& [fixture, base, base_printer] : bases) {
        // 3MF and --load: the configuration of the project.
        // The unmodified inputs complete the paths, with the printer configuration of the fixture.
        {
            INFO(fixture.name);
            std::string defect;
            REQUIRE_FALSE(load_3mf(base.path, defect).has_value());
            REQUIRE(defect.empty());
            REQUIRE(completion);
            CHECK(completion->hw_config_id == fixture.hw_config_id);
            REQUIRE_FALSE(load_config(base.container(), defect).has_value());
            REQUIRE(defect.empty());
            REQUIRE(completion);
            CHECK(completion->hw_config_id == fixture.hw_config_id);
        }

        for (const Mutation& mutation : project_config_mutations(base.container())) {
            ordered_json container = base.container();
            mutation.apply(container);
            const fs::path path{write_project(base, {container})};
            results.push_back(run_case(
                "3MF",
                fixture.name,
                mutation.name,
                [&](std::string& defect) { return load_3mf(path, defect); }
            ));
            results.push_back(run_case(
                "--load",
                fixture.name,
                mutation.name,
                [&](std::string& defect) { return load_config(container, defect); }
            ));
        }

        // Stored physical printer.
        {
            {
                INFO(fixture.name);
                std::string defect;
                REQUIRE_FALSE(load_stored_printer(base_printer.dump(2), defect).has_value());
                REQUIRE(defect.empty());
                REQUIRE(completion);
                CHECK(completion->hw_config_id == fixture.hw_config_id);
                CHECK(completion->uuid == STORED_PRINTER_UUID);
            }
            const ordered_json::json_pointer hw_pointer{ordered_json::json_pointer{} / "hw_config"};
            for (const Mutation& mutation :
                 hw_config_mutations(hw_pointer, base_printer.at("hw_config")))
            {
                ordered_json mutated = base_printer;
                mutation.apply(mutated);
                results.push_back(run_case(
                    "stored printer",
                    fixture.name,
                    mutation.name,
                    [&](std::string& defect)
                    { return load_stored_printer(mutated.dump(2), defect); }
                ));
            }
        }
    }

    // Connect: printers of each kind as Connect reports them.
    for (const auto& [file_name, fixture_name] :
         std::vector<std::pair<std::string, std::string>>{
             {"printer_1.json", "single tool"},
             {"printer_6.json", "MMU3"},
             {"printer_4.json", "XL multi-tool"},
             {"printer_2.json", "INDX"},
             {"printer_5.json", "SLA"},
         })
    {
        const ordered_json base_printer = connect_printer(file_name, fixture_name);
        {
            std::string defect;
            INFO(fixture_name);
            REQUIRE_FALSE(select_connect_printer(base_printer, defect).has_value());
            REQUIRE(defect.empty());
            REQUIRE(completion);
            CHECK(completion->hw_config_name == CONNECT_HW_CONFIG_NAMES.at(fixture_name));
        }
        // A project of the printer, it remembers the printer of each case.
        const BaseProject connect_project{base_project_of_current_printer(fixture_name)};
        for (const Mutation& mutation : connect_printer_mutations(base_printer)) {
            ordered_json mutated = base_printer;
            mutation.apply(mutated);
            results.push_back(run_case(
                "Connect",
                fixture_name,
                mutation.name,
                [&](std::string& defect) { return select_connect_printer(mutated, defect); }
            ));
            results.push_back(run_case(
                "Connect automatic",
                fixture_name,
                mutation.name,
                [&](std::string& defect)
                { return associate_connect_printer(mutated, connect_project, defect); }
            ));
        }
    }

    report(results);
    std::size_t defects{};
    for (const CaseResult& result : results) {
        if (result.outcome == Outcome::Defect) {
            ++defects;
            UNSCOPED_INFO(
                "["
                << result.entry
                << " / "
                << result.fixture
                << "] "
                << result.mutation
                << ": "
                << result.detail
            );
        }
    }
    CHECK(defects == 0);
}

// Cases found by the review of the hardware and project checks --------------------------------------

namespace {

ordered_json& hw_config_of(ordered_json& container)
{
    return container.at(std::string{Slic3r::Biz::Format::ProjectFileConstants::PRESET_METADATA})
        .at("hw_config");
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "Selecting a Connect printer whose feeder is not attached to its tool shows why",
    "[HwConfigMutation][HwConfigReview]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    // An MK4 with an MMU3, the feeder moved from the tool to its first slot.
    ordered_json printer = connect_printer("printer_6.json", "MMU3");
    ordered_json& tools{printer.at("tools")};
    tools.at("0.0")["feeder"] = tools.at("0").at("feeder");
    tools.at("0").erase("feeder");

    const CaseResult result{run_case(
        "Connect",
        "MMU3",
        "feeder at 0.0",
        [&](std::string& defect) { return select_connect_printer(printer, defect); }
    )};
    INFO(result.detail);
    CHECK(result.outcome == Outcome::Reported);
    CHECK(contains(result.detail, "The feeder at \"0.0\" is not attached"));
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "Selecting a Connect printer which cannot be evaluated shows why",
    "[HwConfigMutation][HwConfigReview]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    ordered_json printer = connect_printer("printer_1.json", "single tool");
    const std::string variant{
        GENERATE("tool 255", "unknown vendor", "vendor without the technology")
    };
    std::string reason;
    if (variant == "tool 255") {
        printer.at("tools")["255"] = printer.at("tools").at("0");
        reason                     = "it can have at most 255 tools";
    } else if (variant == "unknown vendor") {
        printer["vendor_id"] = "UnknownVendor";
        printer["repo_id"]   = "unknown-repository";
        reason               = "Cannot find vendor bundle 'UnknownVendor'";
    } else {
        printer["vendor_id"] = "PrusaResearchSLA";
        printer["repo_id"]   = "prusa-research-sla";
        reason               = "Cannot find printer definition for model 'COREONEL'";
    }

    const CaseResult result{run_case(
        "Connect",
        "single tool",
        variant,
        [&](std::string& defect) { return select_connect_printer(printer, defect); }
    )};
    INFO(variant << ": " << result.detail);
    CHECK(result.outcome == Outcome::Reported);
    CHECK(contains(result.detail, reason));
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "An SLA project with two tools is not loaded",
    "[HwConfigMutation][HwConfigReview]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    const BaseProject base{base_project(printer_fixture("SLA"))};
    ordered_json container = base.container();
    ordered_json& hw_config{hw_config_of(container)};
    hw_config.at("tools")["1"] = hw_config.at("tools").at("0");
    hw_config["tool_count"]    = 2;
    const fs::path path{write_project(base, {container})};

    for (const CaseResult& result :
         {
             run_case(
                 "3MF",
                 "SLA",
                 "two tools",
                 [&](std::string& defect) { return load_3mf(path, defect); }
             ),
             run_case(
                 "--load",
                 "SLA",
                 "two tools",
                 [&](std::string& defect) { return load_config(container, defect); }
             ),
         })
    {
        INFO(result.entry << ": " << result.detail);
        CHECK(result.outcome == Outcome::Reported);
        CHECK(contains(result.detail, "An SLA printer has to have one tool"));
    }
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "A stored physical printer which cannot be loaded is kept and reported",
    "[HwConfigMutation][HwConfigReview]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    ordered_json printer = stored_printer(printer_fixture("MMU3"));
    printer.at("hw_config").at("tools").at("0").at("feeder")["type"] = "unknown";

    // load_stored_printer() makes a lost, changed or unreported file a defect.
    const CaseResult result{run_case(
        "stored printer",
        "MMU3",
        "unknown feeder type",
        [&](std::string& defect) { return load_stored_printer(printer.dump(2), defect); }
    )};
    INFO(result.detail);
    CHECK(result.outcome == Outcome::Reported);
    CHECK(contains(result.detail, "feeder"));
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "A 3MF configuration which is not loaded reports why",
    "[HwConfigMutation][HwConfigReview]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    const BaseProject base{base_project(printer_fixture("MMU3"))};
    ordered_json container = base.container();
    ordered_json& tools{hw_config_of(container).at("tools")};
    tools["0.7.0"]["feeder"] = tools.at("0").at("feeder");
    tools.at("0").erase("feeder");
    const fs::path path{write_project(base, {container})};

    const CaseResult result{run_case(
        "3MF",
        "MMU3",
        "feeder under a missing parent",
        [&](std::string& defect) { return load_3mf(path, defect); }
    )};
    INFO(result.detail);
    CHECK(result.outcome == Outcome::Reported);
    CHECK(contains(result.detail, "The feeder at \"0.7.0\""));
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "A feeder slot count beyond 32 bits is not narrowed",
    "[HwConfigMutation][HwConfigReview]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    const BaseProject base{base_project(printer_fixture("MMU3"))};
    ordered_json container = base.container();
    ordered_json& feeder{hw_config_of(container).at("tools").at("0").at("feeder")};
    REQUIRE(feeder.at("slot_count") == 5);
    // 2^32 + 5
    feeder["slot_count"] = std::uint64_t{4294967301};
    const fs::path path{write_project(base, {container})};

    for (const CaseResult& result :
         {
             run_case(
                 "3MF",
                 "MMU3",
                 "slot count 2^32 + 5",
                 [&](std::string& defect) { return load_3mf(path, defect); }
             ),
             run_case(
                 "--load",
                 "MMU3",
                 "slot count 2^32 + 5",
                 [&](std::string& defect) { return load_config(container, defect); }
             ),
         })
    {
        INFO(result.entry << ": " << result.detail);
        CHECK(result.outcome == Outcome::Reported);
        CHECK(contains(result.detail, "slot_count"));
    }
}

// Pinned cases of the default test run --------------------------------------------------------------

namespace {

/**
 * A case of the default run with its expected end: the reported diagnostic, or the printer
 * configuration (and the physical printer) the completed path selected.
 */
struct PinnedCase
{
    std::string entry;
    std::string fixture;
    std::string mutation;
    std::string diagnostic;
    std::string hw_config_id;
    std::string uuid;
    std::string hw_config_name;
};

void check_pinned(const CaseResult& result, const PinnedCase& expected, const auto& completion)
{
    INFO(
        "["
        << result.entry
        << " / "
        << result.fixture
        << "] "
        << result.mutation
        << ": "
        << result.detail
    );
    if (!expected.diagnostic.empty()) {
        CHECK(result.outcome == Outcome::Reported);
        CHECK(contains(result.detail, expected.diagnostic));
        return;
    }
    CHECK(result.outcome == Outcome::Completed);
    REQUIRE(completion.has_value());
    if (!expected.hw_config_id.empty()) {
        CHECK(completion->hw_config_id == expected.hw_config_id);
    }
    if (!expected.hw_config_name.empty()) {
        CHECK(completion->hw_config_name == expected.hw_config_name);
    }
    if (!expected.uuid.empty()) {
        CHECK(completion->uuid == expected.uuid);
    }
}

} // namespace

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "Pinned project configurations of a 3MF and of --load end as expected",
    "[HwConfigMutation]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    using Apply                 = std::function<void(ordered_json&)>;
    const auto tool_count_delta = [](const int delta) -> Apply
    {
        return [delta](ordered_json& hw_config)
        { hw_config["tool_count"] = hw_config.at("tool_count").get<int>() + delta; };
    };
    const std::vector<std::tuple<std::string, std::string, Apply, std::string>> mutations{
        {"MMU3",
         "feeder under a missing parent",
         [](ordered_json& hw_config)
         {
             ordered_json& tools{hw_config.at("tools")};
             tools["0.7.0"]["feeder"] = tools.at("0").at("feeder");
             tools.at("0").erase("feeder");
         },
         "The feeder at \"0.7.0\""},
        {"MMU3",
         "feeder moved to a missing tool",
         [](ordered_json& hw_config)
         {
             ordered_json& tools{hw_config.at("tools")};
             tools["1"]["feeder"] = tools.at("0").at("feeder");
             tools.at("0").erase("feeder");
         },
         "The feeder at \"1\" is not attached to a tool."},
        {"single tool",
         "tool count one more",
         tool_count_delta(1),
         "Invalid tool count stored, expecting 2 but found 1"},
        {"XL multi-tool",
         "tool count one less",
         tool_count_delta(-1),
         "Invalid tool count stored, expecting 4 but found 5"},
        {"XL multi-tool",
         "last tool at 255",
         [](ordered_json& hw_config)
         {
             ordered_json& tools{hw_config.at("tools")};
             const std::string last{std::prev(tools.end()).key()};
             tools["255"] = tools.at(last);
             tools.erase(last);
         },
         "Invalid address \"255\" for tools"},
        {"MMU3",
         "slot count 2^32 + 5",
         [](ordered_json& hw_config)
         { hw_config.at("tools").at("0").at("feeder")["slot_count"] = std::uint64_t{4294967301}; },
         "slot_count"},
        {"MMU3",
         "slot count 256",
         [](ordered_json& hw_config)
         { hw_config.at("tools").at("0").at("feeder")["slot_count"] = 256; },
         "The number of materials does not match the material slot count."},
        {"XL multi-tool",
         "feeder of 5 slots at the first tool",
         [](ordered_json& hw_config)
         {
             hw_config.at("tools").at("0")["feeder"] = {
                 {"id", "mmu3"},
                 {"slot_count", 5},
                 {"type", "mmu"},
                 {"model", "MMU3"},
                 {"base_model", "MMU3"},
                 {"features", ordered_json::object()},
             };
         },
         "A printer with several tools and a feeder of several slots is not supported."},
        {"single tool",
         "nozzle diameter of a string",
         [](ordered_json& hw_config)
         { hw_config.at("tools").at("0").at("features")["nozzle_diameter"] = "0.4"; },
         "A tool has no nozzle diameter."},
        {"SLA",
         "two tools",
         [](ordered_json& hw_config)
         {
             hw_config.at("tools")["1"] = hw_config.at("tools").at("0");
             hw_config["tool_count"]    = 2;
         },
         "An SLA printer has to have one tool"},
    };

    std::map<std::string, BaseProject> bases;
    for (const PrinterFixture& fixture : printer_fixtures()) {
        bases.emplace(fixture.name, base_project(fixture));
    }
    for (const PrinterFixture& fixture : printer_fixtures()) {
        const BaseProject& base{bases.at(fixture.name)};
        const PinnedCase expected{"", fixture.name, "unmodified", "", fixture.hw_config_id, ""};
        check_pinned(
            run_case(
                "3MF",
                fixture.name,
                "unmodified",
                [&](std::string& defect) { return load_3mf(base.path, defect); }
            ),
            expected,
            completion
        );
        check_pinned(
            run_case(
                "--load",
                fixture.name,
                "unmodified",
                [&](std::string& defect) { return load_config(base.container(), defect); }
            ),
            expected,
            completion
        );
    }

    for (const auto& [fixture_name, name, apply, diagnostic] : mutations) {
        if (!bases.contains(fixture_name)) {
            continue;
        }
        const BaseProject& base{bases.at(fixture_name)};
        ordered_json container = base.container();
        apply(hw_config_of(container));
        const fs::path path{write_project(base, {container})};
        const PinnedCase expected{"", fixture_name, name, diagnostic, "", ""};
        check_pinned(
            run_case(
                "3MF",
                fixture_name,
                name,
                [&](std::string& defect) { return load_3mf(path, defect); }
            ),
            expected,
            completion
        );
        check_pinned(
            run_case(
                "--load",
                fixture_name,
                name,
                [&](std::string& defect) { return load_config(container, defect); }
            ),
            expected,
            completion
        );
    }

    // A project whose second configuration container cannot be used.
    {
        const BaseProject& base{bases.at("single tool")};
        ordered_json invalid = base.container();
        tool_count_delta(1)(hw_config_of(invalid));
        const fs::path path{write_project(base, {base.container(), invalid})};
        check_pinned(
            run_case(
                "3MF",
                "single tool",
                "second container with a tool count one more",
                [&](std::string& defect) { return load_3mf(path, defect); }
            ),
            {"", "single tool", "", "Invalid tool count stored, expecting 2 but found 1", "", ""},
            completion
        );
    }
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "Pinned stored physical printers end as expected",
    "[HwConfigMutation]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    for (const PrinterFixture& fixture : printer_fixtures()) {
        const ordered_json printer = stored_printer(fixture);
        check_pinned(
            run_case(
                "stored printer",
                fixture.name,
                "unmodified",
                [&](std::string& defect) { return load_stored_printer(printer.dump(2), defect); }
            ),
            {"", fixture.name, "unmodified", "", fixture.hw_config_id, STORED_PRINTER_UUID},
            completion
        );
    }

    using Apply = std::function<void(ordered_json&)>;
    // load_stored_printer() makes a lost, changed or unreported file a defect.
    const std::vector<std::tuple<std::string, std::string, Apply, std::string>> mutations{
        {"MMU3",
         "feeder under a missing parent",
         [](ordered_json& hw_config)
         {
             ordered_json& tools{hw_config.at("tools")};
             tools["0.7.0"]["feeder"] = tools.at("0").at("feeder");
             tools.at("0").erase("feeder");
         },
         "The feeder at \"0.7.0\""},
        {"XL multi-tool",
         "tool count one less",
         [](ordered_json& hw_config)
         { hw_config["tool_count"] = hw_config.at("tool_count").get<int>() - 1; },
         "Invalid tool count stored, expecting 4 but found 5"},
        {"MMU3",
         "slot count 257",
         [](ordered_json& hw_config)
         { hw_config.at("tools").at("0").at("feeder")["slot_count"] = 257; },
         "'slot_count' 257 is not from 1 to 256"},
        {"MMU3",
         "unknown feeder type",
         [](ordered_json& hw_config)
         { hw_config.at("tools").at("0").at("feeder")["type"] = "unknown"; },
         "feeder"},
    };
    for (const auto& [fixture_name, name, apply, diagnostic] : mutations) {
        ordered_json printer = stored_printer(printer_fixture(fixture_name));
        apply(printer.at("hw_config"));
        check_pinned(
            run_case(
                "stored printer",
                fixture_name,
                name,
                [&](std::string& defect) { return load_stored_printer(printer.dump(2), defect); }
            ),
            {"", fixture_name, name, diagnostic, "", ""},
            completion
        );
    }
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "A stored physical printer file which cannot be loaded is kept and reported",
    "[HwConfigMutation][HwConfigReview]"
)
{
    using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage;
    const fs::path dir{stored_printer_path().parent_path()};
    fs::create_directories(dir);
    const fs::path copy{dir / "printer-backup.json"};
    const std::string valid{stored_printer(printer_fixture("single tool")).dump(2)};
    ordered_json rejected_json = stored_printer(printer_fixture("XL multi-tool"));
    ordered_json& rejected_hw_config{rejected_json.at("hw_config")};
    rejected_hw_config["tool_count"] = rejected_hw_config.at("tool_count").get<int>() - 1;
    const std::string rejected{rejected_json.dump(2)};
    const auto reason = [](const PhysicalPrinterStorage& storage, const fs::path& path)
    {
        for (const auto& failure : storage.load_failures()) {
            if (failure.file_name == path.filename().string()) {
                return std::optional<std::string>{failure.reason};
            }
        }
        return std::optional<std::string>{};
    };

    SECTION("a differently named file failing the checks")
    {
        write_file(copy, rejected);
        {
            const PhysicalPrinterStorage storage;
            CHECK_FALSE(storage.all_printers().contains(STORED_PRINTER_UUID));
            const std::optional<std::string> failure{reason(storage, copy)};
            REQUIRE(failure);
            CHECK(failure->find("Invalid tool count stored") != std::string::npos);
        }
        CHECK(read_file(copy) == rejected);
        CHECK_FALSE(fs::exists(stored_printer_path()));
    }
    SECTION("a file which is not a valid JSON")
    {
        const std::string broken{valid.substr(0, valid.size() / 2)};
        write_file(copy, broken);
        {
            const PhysicalPrinterStorage storage;
            CHECK_FALSE(storage.all_printers().contains(STORED_PRINTER_UUID));
            CHECK(reason(storage, copy));
        }
        CHECK(read_file(copy) == broken);
        CHECK_FALSE(fs::exists(stored_printer_path()));
    }
    SECTION("a file which ends inside a password")
    {
        // The message of the JSON parser quotes what it read last; the reason must not.
        const std::string broken{"{\"printhost_password\": \"Sx-secret-4417"};
        write_file(copy, broken);
        {
            const PhysicalPrinterStorage storage;
            const std::optional<std::string> failure{reason(storage, copy)};
            REQUIRE(failure);
            CHECK(failure->find("not a valid JSON (error at byte ") != std::string::npos);
            CHECK(failure->find("Sx-secret") == std::string::npos);
        }
        CHECK(read_file(copy) == broken);
    }
    // The file of the uuid fails the checks and a differently named copy loads: the rejected file
    // is moved aside unchanged, then the copy is consolidated as before.
    const fs::path rejected_dir{dir / "rejected"};
    const auto check_moved_aside =
        [&](const PhysicalPrinterStorage& storage, const std::string& name)
    {
        REQUIRE(storage.all_printers().contains(STORED_PRINTER_UUID));
        CHECK(storage.all_printers().at(STORED_PRINTER_UUID).name == "Stored single tool");
        const std::optional<std::string> failure{reason(storage, dir / name)};
        REQUIRE(failure);
        CHECK(failure->find("Invalid tool count stored") != std::string::npos);
        CHECK(failure->find("rejected/" + name) != std::string::npos);
        CHECK(read_file(rejected_dir / name) == rejected);
        CHECK_FALSE(fs::exists(copy));
        CHECK(fs::is_regular_file(stored_printer_path()));
    };
    const auto check_removal_and_edit = [&](const std::vector<std::string>& moved_names)
    {
        SECTION("removed, then started again")
        {
            {
                PhysicalPrinterStorage storage;
                REQUIRE(storage.all_printers().contains(STORED_PRINTER_UUID));
                CHECK(storage.load_failures().empty());
                storage.remove_one(STORED_PRINTER_UUID);
            }
            const PhysicalPrinterStorage storage;
            CHECK_FALSE(storage.all_printers().contains(STORED_PRINTER_UUID));
        }
        SECTION("edited, then started again")
        {
            {
                PhysicalPrinterStorage storage;
                auto printer{storage.all_printers().at(STORED_PRINTER_UUID)};
                printer.host = "edited.local";
                storage.save_or_create(printer);
            }
            const PhysicalPrinterStorage storage;
            REQUIRE(storage.all_printers().contains(STORED_PRINTER_UUID));
            CHECK(storage.all_printers().at(STORED_PRINTER_UUID).host == "edited.local");
        }
        for (const std::string& name : moved_names) {
            CHECK(read_file(rejected_dir / name) == rejected);
        }
    };
    SECTION("the file of the uuid fails the checks, a differently named copy loads")
    {
        write_file(stored_printer_path(), rejected);
        write_file(copy, valid);
        const std::string name{stored_printer_path().filename().string()};
        {
            const PhysicalPrinterStorage storage;
            check_moved_aside(storage, name);
        }
        check_removal_and_edit({name});
    }
    SECTION(
        "a differently spelled file of the uuid fails the checks, a differently named copy loads"
    )
    {
        // On a case-insensitive volume "<uuid>.JSON" is the file "<uuid>.json". A case-sensitive
        // file system cannot show that, two hard links name one file the same way: the file
        // "<uuid>.JSON" is found as the file of the uuid by the file system, not by its name.
        const std::string spelled{STORED_PRINTER_UUID + ".JSON"};
        const std::string file_name{stored_printer_path().filename().string()};
        write_file(dir / spelled, rejected);
        boost::system::error_code setup_ec;
        const bool case_insensitive{
            fs::exists(stored_printer_path(), setup_ec)
            && fs::equivalent(dir / spelled, stored_printer_path(), setup_ec)
        };
        std::vector<std::string> moved_names{spelled};
        if (!case_insensitive) {
            setup_ec.clear();
            fs::create_hard_link(dir / spelled, stored_printer_path(), setup_ec);
            moved_names.push_back(file_name);
        }
        const auto entry_names = [](const fs::path& path)
        {
            std::set<std::string> names;
            boost::system::error_code ec;
            for (fs::directory_iterator it{path, ec}, end; !ec && it != end; it.increment(ec)) {
                names.insert(it->path().filename().string());
            }
            return names;
        };
        if (setup_ec) {
            WARN("No hard links here, skipped: " << setup_ec.message());
        } else {
            write_file(copy, valid);
            {
                const PhysicalPrinterStorage storage;
                check_moved_aside(storage, spelled);
                CHECK(
                    entry_names(rejected_dir)
                    == std::set<std::string>{moved_names.begin(), moved_names.end()}
                );
                CHECK_FALSE(entry_names(dir).contains(spelled));
            }
            check_removal_and_edit(moved_names);
        }
    }
    SECTION("the file of the uuid fails the checks and cannot be moved aside")
    {
        // A file in place of the directory of moved files.
        write_file(rejected_dir, "");
        write_file(stored_printer_path(), rejected);
        write_file(copy, valid);
        for (int start = 0; start < 2; ++start) {
            PhysicalPrinterStorage storage;
            REQUIRE(storage.all_printers().contains(STORED_PRINTER_UUID));
            bool reported{false};
            for (const auto& failure : storage.load_failures()) {
                reported = reported
                    || (failure.file_name == stored_printer_path().filename().string()
                        && failure.reason.find("could not be moved aside") != std::string::npos);
            }
            CHECK(reported);
            // Neither startup nor an edit or a removal deletes or writes a file of the printer. The
            // edit and the removal are reported, and the printer stays as the next start loads it.
            auto printer{storage.all_printers().at(STORED_PRINTER_UUID)};
            const std::string host{printer.host};
            printer.host = "edited.local";
            CHECK_FALSE(storage.save_or_create(printer).has_value());
            CHECK_FALSE(storage.remove_one(STORED_PRINTER_UUID).has_value());
            REQUIRE(storage.all_printers().contains(STORED_PRINTER_UUID));
            CHECK(storage.all_printers().at(STORED_PRINTER_UUID).host == host);
            CHECK(read_file(stored_printer_path()) == rejected);
            CHECK(read_file(copy) == valid);
        }
    }

    boost::system::error_code ec;
    fs::remove(copy, ec);
    fs::remove(stored_printer_path(), ec);
    fs::remove(dir / (STORED_PRINTER_UUID + ".JSON"), ec);
    fs::remove_all(rejected_dir, ec);
}

TEST_CASE_METHOD(
    HwConfigMutationFixture,
    "Pinned Connect printers end as expected when selected and when remembered",
    "[HwConfigMutation][HwConfigReview]"
)
{
    const Slic3r::ScopedAssertHandler assert_scope{throwing_assert_handler};
    std::map<std::string, BaseProject> projects;
    for (const auto& [file_name, fixture_name] :
         std::vector<std::pair<std::string, std::string>>{
             {"printer_6.json", "MMU3"},
             {"printer_4.json", "XL multi-tool"},
             {"printer_2.json", "INDX"},
             {"printer_5.json", "SLA"},
             {"printer_1.json", "single tool"},
         })
    {
        const ordered_json printer = connect_printer(file_name, fixture_name);
        const std::string hw_config_name{CONNECT_HW_CONFIG_NAMES.at(fixture_name)};
        check_pinned(
            run_case(
                "Connect",
                fixture_name,
                "unmodified",
                [&](std::string& defect) { return select_connect_printer(printer, defect); }
            ),
            {"", fixture_name, "unmodified", "", "", "", hw_config_name},
            completion
        );
        projects.emplace(fixture_name, base_project_of_current_printer(fixture_name));
        check_pinned(
            run_case(
                "Connect automatic",
                fixture_name,
                "unmodified",
                [&](std::string& defect)
                { return associate_connect_printer(printer, projects.at(fixture_name), defect); }
            ),
            {"", fixture_name, "unmodified", "", "", "", hw_config_name},
            completion
        );
    }

    // The last selected printer is the single tool one, the cases below compare with it.
    const std::string single_tool_name{CONNECT_HW_CONFIG_NAMES.at("single tool")};
    using Apply = std::function<void(ordered_json&)>;
    const std::vector<std::tuple<std::string, std::string, std::string, Apply, std::string>>
        mutations{
            // Rejected by the evaluation.
            {"printer_6.json",
             "MMU3",
             "feeder at 0.0",
             [](ordered_json& printer)
             {
                 ordered_json& tools{printer.at("tools")};
                 tools.at("0.0")["feeder"] = tools.at("0").at("feeder");
                 tools.at("0").erase("feeder");
             },
             "The feeder at \"0.0\" is not attached"},
            {"printer_1.json",
             "single tool",
             "model without a printer definition",
             [](ordered_json& printer)
             {
                 printer["model"]      = "UNKNOWNMODEL";
                 printer["base_model"] = "UNKNOWNMODEL";
             },
             "Cannot find vendor bundle for model: 'UNKNOWNMODEL'"},
            {"printer_1.json",
             "single tool",
             "tool 255",
             [](ordered_json& printer)
             { printer.at("tools")["255"] = printer.at("tools").at("0"); },
             "it can have at most 255 tools"},
            {"printer_1.json",
             "single tool",
             "unknown vendor",
             [](ordered_json& printer)
             {
                 printer["vendor_id"] = "UnknownVendor";
                 printer["repo_id"]   = "unknown-repository";
             },
             "Cannot find vendor bundle 'UnknownVendor'"},
            {"printer_1.json",
             "single tool",
             "vendor without the technology",
             [](ordered_json& printer)
             {
                 printer["vendor_id"] = "PrusaResearchSLA";
                 printer["repo_id"]   = "prusa-research-sla";
             },
             "Cannot find printer definition for model 'COREONEL'"},
            // Hardware which cannot be read, of another printer.
            {"printer_1.json",
             "single tool",
             "unreadable tool features of another model",
             [](ordered_json& printer)
             {
                 printer["model"]                        = "MK4";
                 printer["base_model"]                   = "MK4";
                 printer.at("tools").at("0")["features"] = nullptr;
             },
             "type must be object, but is null"},
            // Hardware which cannot be read, with a tool count which matches one tool only when
            // narrowed.
            {"printer_1.json",
             "single tool",
             "unreadable tool features, tool count 257",
             [](ordered_json& printer)
             {
                 printer.at("tools").at("0")["features"] = nullptr;
                 printer["tool_count"]                   = 257;
             },
             "type must be object, but is null"},
            {"printer_1.json",
             "single tool",
             "unreadable tool features, tool count 1e300",
             [](ordered_json& printer)
             {
                 printer.at("tools").at("0")["features"] = nullptr;
                 printer["tool_count"]                   = 1e300;
             },
             "type must be object, but is null"},
            // Used for uploads only, the current printer configuration is kept.
            {"printer_1.json",
             "single tool",
             "unreadable tool features",
             [](ordered_json& printer) { printer.at("tools").at("0")["features"] = nullptr; },
             ""},
            {"printer_1.json",
             "single tool",
             "no model",
             [](ordered_json& printer) { printer.erase("model"); },
             ""},
        };

    const ordered_json single_tool = connect_printer("printer_1.json", "single tool");
    for (const auto& [file_name, fixture_name, name, apply, diagnostic] : mutations) {
        ordered_json printer = connect_printer(file_name, fixture_name);
        apply(printer);
        // The current printer is the single tool one for each case.
        {
            std::string defect;
            REQUIRE_FALSE(select_connect_printer(single_tool, defect).has_value());
            REQUIRE(defect.empty());
        }
        const PinnedCase expected{"", fixture_name, name, diagnostic, "", "", single_tool_name};
        messages.clear();
        const CaseResult selected{run_case(
            "Connect",
            fixture_name,
            name,
            [&](std::string& defect) { return select_connect_printer(printer, defect); }
        )};
        check_pinned(selected, expected, completion);
        if (name == "unreadable tool features" && completion) {
            // A warning is shown, and the printer is the destination of an upload.
            INFO("warning shown: " << (messages.empty() ? "" : messages.back()));
            REQUIRE_FALSE(messages.empty());
            CHECK(contains(messages.back(), "could not be applied"));
            CHECK(
                project_interactor->connect_message_handler().uuid_for_upload() == completion->uuid
            );
        }
        check_pinned(
            run_case(
                "Connect automatic",
                fixture_name,
                name,
                [&](std::string& defect)
                { return associate_connect_printer(printer, projects.at("single tool"), defect); }
            ),
            expected,
            completion
        );
    }
}
