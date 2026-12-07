#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"

#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Preset/ValueMapBuilder.hpp"
#include "Slic3r/Biz/ResultExport/CaseFolding.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Uuid.hpp"

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/property_tree/ini_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <fmt/format.h>
#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>

#include <algorithm>
#include <cerrno>
#include <array>
#include <cstdio>
#include <memory>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <stdio.h>
#endif

namespace Slic3r::Biz::Preset {

namespace fs = boost::filesystem;
using Domain::Preset::PresetKind;
using Domain::Preset::PresetNode;
using Domain::Preset::RootPresetNode;
using Outcome = LegacyPresetImportEntry::Outcome;

namespace {

// The folders of a data directory and the sections of a config bundle, by kind.
const std::vector<std::pair<std::string, LegacyPresetKind>>& legacy_preset_kinds()
{
    static const std::vector<std::pair<std::string, LegacyPresetKind>> kinds{
        {"print", LegacyPresetKind::Print},
        {"filament", LegacyPresetKind::Filament},
        {"sla_print", LegacyPresetKind::SlaPrint},
        {"sla_material", LegacyPresetKind::SlaMaterial},
        {"printer", LegacyPresetKind::Printer},
        {"physical_printer", LegacyPresetKind::PhysicalPrinter},
    };
    return kinds;
}

std::string read_text_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open " + path.string());
    std::ostringstream text;
    text << file.rdbuf();
    if (file.bad())
        throw std::runtime_error("Cannot read " + path.string());
    std::string result{text.str()};
    // A UTF-8 byte order mark is not a part of the first key.
    if (boost::starts_with(result, "\xEF\xBB\xBF"))
        result.erase(0, 3);
    return result;
}

std::optional<Domain::PrinterTechnology> technology_of(LegacyPresetKind kind)
{
    switch (kind) {
    case LegacyPresetKind::Print:
    case LegacyPresetKind::Filament: return Domain::PrinterTechnology::FFF;
    case LegacyPresetKind::SlaPrint:
    case LegacyPresetKind::SlaMaterial: return Domain::PrinterTechnology::SLA;
    default: return std::nullopt;
    }
}

PresetKind preset_kind_of(LegacyPresetKind kind)
{
    switch (kind) {
    case LegacyPresetKind::Filament: return PresetKind::FdmMaterial;
    case LegacyPresetKind::SlaPrint: return PresetKind::SlaPrint;
    case LegacyPresetKind::SlaMaterial: return PresetKind::SlaMaterial;
    default: return PresetKind::FdmPrint;
    }
}

using Domain::Preset::EvaluatedMaterialPreset;
using Domain::Preset::EvaluatedPrinterPreset;
using Domain::Preset::EvaluatedPrintPreset;

// A system preset of PrusaSlicer 3.0 as evaluated for a printer configuration, with the presets it
// was evaluated with: the parent of an imported preset.
struct EvaluatedParent
{
    std::string vendor_id;
    std::string repo_id;
    const Domain::Preset::VendorInfo* vendor_info{nullptr};
    const EvaluatedPrinterPreset* printer{nullptr};
    // The print preset: the parent, or the print preset the parent material was evaluated with.
    const EvaluatedPrintPreset* print{nullptr};
    // The parent material and its material slot, or none for a print preset.
    const EvaluatedMaterialPreset::Preset* material{nullptr};
    std::size_t slot{0};
};

// Finds the parent of a 2.x preset as the user finds it in PrusaSlicer 3.0: the evaluated preset of
// the kind and the name on a printer configuration. The configurations are the user's ones, then,
// per vendor, each printer model as it comes and with each nozzle the model can have (on all its
// tools); the first one where the preset evaluates wins. They are evaluated when needed.
class ParentResolver
{
public:
    explicit ParentResolver(const Domain::Preset::Bundle& bundle) : m_bundle{bundle} {}

    // Whether the vendors may have a system preset of the kind and the name, without evaluating:
    // whether a system preset node has its short name (the name before "@"; an evaluated name is
    // the name of a node with the tags of the variants it evaluated through, also of the presets
    // it inherits).
    bool has_name(PresetKind kind, const std::string& name)
    {
        if (!m_names_collected) {
            m_names_collected = true;
            for (const auto& [vendor_id, vendor_bundle] : m_bundle.vendor_bundles) {
                for (const auto& [presets_kind, roots] : vendor_bundle.presets)
                    for (const RootPresetNode& root : roots)
                        if (root.origin == Domain::Preset::PresetOrigin::System)
                            collect_names(presets_kind, root, {});
                for (const auto& [names_kind, names] : vendor_bundle.preset_names)
                    for (const Domain::Preset::PresetName& preset_name : names)
                        if (preset_name.origin == Domain::Preset::PresetOrigin::System)
                            add_name(names_kind, preset_name.name);
            }
        }
        return m_short_names.count({kind, std::string{Domain::Preset::short_name(name)}}) > 0;
    }

    // Whether a system preset node has the name (as the evaluator derives it within its root).
    bool has_node_name(PresetKind kind, const std::string& name)
    {
        has_name(kind, name);
        return m_names.count({kind, name}) > 0;
    }

    const EvaluatedParent* find(PresetKind kind, const std::string& name)
    {
        if (!has_name(kind, name))
            return nullptr;
        if (!m_candidates_made)
            make_candidates();
        for (;;) {
            if (const auto it = m_found.find({kind, name}); it != m_found.end())
                return &it->second;
            if (m_next_candidate == m_candidates.size())
                return nullptr;
            evaluate_next();
        }
    }

    // The printer configurations evaluated so far, and all of them.
    std::size_t evaluated_count() const { return m_next_candidate; }
    std::size_t candidate_count() const { return m_candidates.size(); }

private:
    struct Candidate
    {
        std::string vendor_id;
        Domain::Preset::HwPrinterConfig hw_config;
        // Evaluated already in the bundle (a configuration of the user), or none.
        const std::vector<EvaluatedPrinterPreset>* evaluated{nullptr};
    };

    void add_name(PresetKind kind, const std::string& name)
    {
        m_names.emplace(kind, name);
        m_short_names.emplace(kind, std::string{Domain::Preset::short_name(name)});
    }

    void collect_names(PresetKind kind, const PresetNode& node, const std::string& parent_name)
    {
        const std::string name{
            node.name.has_value() ? Domain::Preset::derive_name(*node.name, parent_name) : parent_name
        };
        if (node.name.has_value()) {
            add_name(kind, *node.name);
            add_name(kind, name);
        }
        for (const PresetNode& variant : node.variants)
            collect_names(kind, variant, name);
    }

    void add_candidate(Candidate candidate)
    {
        if (std::ranges::any_of(m_candidates, [&candidate](const Candidate& c) {
                return c.vendor_id == candidate.vendor_id && c.hw_config.has_same_values(candidate.hw_config);
            }))
            return;
        m_candidates.push_back(std::move(candidate));
    }

    void make_candidates()
    {
        m_candidates_made = true;
        for (const auto& [id, hw_config] : m_bundle.printer_configs) {
            if (!m_bundle.vendor_bundles.contains(hw_config.vendor_id))
                continue;
            const auto evaluated = m_bundle.evaluated_presets.find(id);
            add_candidate(Candidate{
                hw_config.vendor_id,
                hw_config,
                evaluated == m_bundle.evaluated_presets.end() ? nullptr : &evaluated->second,
            });
        }
        const HwConfigEvaluator evaluator;
        for (const auto& [vendor_id, vendor_bundle] : m_bundle.vendor_bundles) {
            const Domain::Preset::VendorData& vendor_data{vendor_bundle.vendor_data};
            for (const Domain::Preset::HwPrinterConfigTemplate& printer_template : vendor_data.printer_configs) {
                Domain::Preset::HwPrinterConfig hw_config;
                try {
                    hw_config = evaluator.create_printer_config(printer_template, vendor_data);
                } catch (const std::exception&) {
                    continue;
                }
                if (hw_config.technology == Domain::PrinterTechnology::FFF && !hw_config.tools.empty())
                    while (hw_config.tool_count > hw_config.tools.size())
                        hw_config.tools.emplace_back(hw_config.tools.front());
                add_candidate(Candidate{vendor_id, hw_config});
                const auto defs = vendor_data.defs.find(hw_config.technology);
                if (hw_config.technology != Domain::PrinterTechnology::FFF || defs == vendor_data.defs.end()
                    || hw_config.tools.empty())
                    continue;
                // The same model with another nozzle, as when the user changes it (on each tool:
                // the configurations of mixed nozzles are not tried).
                for (const Domain::Preset::HwToolConfigDef& tool_def :
                     evaluator.iterate_tools(hw_config, defs->second.tools))
                {
                    Domain::Preset::HwPrinterConfig with_tool{hw_config};
                    const Domain::Preset::HwToolConfig tool{from_def(vendor_data, tool_def)};
                    for (Domain::Preset::HwToolConfig& t : with_tool.tools)
                        t = tool;
                    add_candidate(Candidate{vendor_id, std::move(with_tool)});
                }
            }
        }
    }

    // Evaluates the next printer configurations (several at once, in parallel) and indexes their
    // presets in the order of the configurations.
    void evaluate_next()
    {
        constexpr std::size_t batch_size{16};
        const std::size_t begin{m_next_candidate};
        const std::size_t end{std::min(m_candidates.size(), begin + batch_size)};
        std::vector<std::vector<EvaluatedPrinterPreset>> batch(end - begin);
        for (std::size_t i{begin}; i < end; ++i) {
            const Candidate& candidate{m_candidates[i]};
            auto& evaluator = m_evaluators[candidate.vendor_id];
            if (!evaluator && candidate.evaluated == nullptr) {
                const Domain::Preset::VendorBundle& vendor_bundle{m_bundle.vendor_bundles.at(candidate.vendor_id)};
                evaluator = std::make_unique<PresetEvaluator>(vendor_bundle.presets, vendor_bundle.vendor_data.info);
            }
        }
        // PresetEvaluator::evaluate() is const, the application evaluates in parallel too.
        tbb::parallel_for(tbb::blocked_range<std::size_t>(begin, end), [&](const tbb::blocked_range<std::size_t>& range) {
            for (std::size_t i{range.begin()}; i != range.end(); ++i) {
                const Candidate& candidate{m_candidates[i]};
                if (candidate.evaluated != nullptr)
                    continue;
                try {
                    batch[i - begin] = m_evaluators.at(candidate.vendor_id)->evaluate(candidate.hw_config);
                } catch (const std::exception&) {
                    // A configuration that cannot be evaluated offers no presets.
                    batch[i - begin].clear();
                }
            }
        });
        for (std::size_t i{begin}; i < end; ++i) {
            const Candidate& candidate{m_candidates[i]};
            const std::vector<EvaluatedPrinterPreset>* printers{candidate.evaluated};
            if (printers == nullptr) {
                m_evaluated.push_back(
                    std::make_unique<std::vector<EvaluatedPrinterPreset>>(std::move(batch[i - begin]))
                );
                printers = m_evaluated.back().get();
            }
            index(candidate, *printers);
        }
        m_next_candidate = end;
    }

    void index(const Candidate& candidate, const std::vector<EvaluatedPrinterPreset>& printers)
    {
        const Domain::Preset::VendorBundle& vendor_bundle{m_bundle.vendor_bundles.at(candidate.vendor_id)};
        // Only system presets: a parent is a system preset, and it is evaluated with system presets
        // (the user presets of the bundle are evaluated too).
        constexpr auto system = Domain::Preset::PresetOrigin::System;
        for (const EvaluatedPrinterPreset& printer : printers) {
            if (printer.preset.origin != system)
                continue;
            for (const EvaluatedPrintPreset& print : printer.prints) {
                if (print.preset.origin != system)
                    continue;
                const EvaluatedParent found{
                    .vendor_id   = candidate.vendor_id,
                    .repo_id     = vendor_bundle.vendor_data.info.repo_id,
                    .vendor_info = &vendor_bundle.vendor_data.info,
                    .printer     = &printer,
                    .print       = &print,
                };
                m_found.emplace(std::pair{print.preset.kind, print.preset.name}, found);
                for (std::size_t slot{0}; slot < print.materials.size(); ++slot)
                    for (const EvaluatedMaterialPreset& material : print.materials[slot]) {
                        if (material.preset.origin != system)
                            continue;
                        EvaluatedParent found_material{found};
                        found_material.material = &material.preset;
                        found_material.slot     = slot;
                        m_found.emplace(std::pair{material.preset.kind, material.preset.name}, found_material);
                    }
            }
        }
    }

    const Domain::Preset::Bundle& m_bundle;
    bool m_names_collected{false};
    std::set<std::pair<PresetKind, std::string>> m_names;
    std::set<std::pair<PresetKind, std::string>> m_short_names;
    bool m_candidates_made{false};
    std::vector<Candidate> m_candidates;
    std::size_t m_next_candidate{0};
    std::map<std::string, std::unique_ptr<PresetEvaluator>> m_evaluators;
    std::vector<std::unique_ptr<std::vector<EvaluatedPrinterPreset>>> m_evaluated;
    // The first evaluated preset of each kind and name.
    std::map<std::pair<PresetKind, std::string>, EvaluatedParent> m_found;
};

// The first system preset of evaluated presets, or the first one.
template <typename Evaluated>
const Evaluated& first_system(const std::vector<Evaluated>& presets)
{
    const auto it = std::ranges::find_if(presets, [](const Evaluated& evaluated) {
        return evaluated.preset.origin == Domain::Preset::PresetOrigin::System;
    });
    return it == presets.end() ? presets.front() : *it;
}

// The configuration the parent was evaluated with, of the parent's tool (material slot) only: a
// preset of PrusaSlicer 2.x is of one extruder. Its printer configuration is returned in
// `hw_config`.
Domain::ConfigPack parent_config(const EvaluatedParent& parent, Domain::Preset::HwPrinterConfig& hw_config)
{
    hw_config = parent.printer->hw_config;
    const EvaluatedPrintPreset& print{*parent.print};
    const auto material_box = [&](std::size_t slot) -> const EvaluatedMaterialPreset::Preset* {
        if (parent.material != nullptr)
            return parent.material;
        if (slot < print.materials.size() && !print.materials[slot].empty())
            return &first_system(print.materials[slot]).preset;
        return nullptr;
    };
    if (hw_config.technology == Domain::PrinterTechnology::SLA) {
        Domain::ConfigPackSLA pack;
        pack.sla_printer_settings = std::get<Domain::SLAPrinterSettings>(parent.printer->preset.values);
        pack.sla_print_settings   = std::get<Domain::SLAPrintSettings>(print.preset.values);
        if (const auto* material = material_box(0))
            pack.sla_material_settings = std::get<Domain::SLAMaterialSettings>(material->values);
        return pack;
    }
    // The tool of the material slot: a slot of a feeder (MMU) is of the first tool.
    const std::size_t slot{parent.slot};
    const std::size_t tool{slot < hw_config.tools.size() ? slot : 0};
    if (!hw_config.tools.empty()) {
        hw_config.tools = {hw_config.tools.at(tool)};
        hw_config.tool_count = 1;
    }
    hw_config.feeders.clear();
    hw_config.materials.clear();
    Domain::ConfigPackFDM pack{1};
    pack.printer = std::get<Domain::PrinterSettings>(parent.printer->preset.values);
    pack.print   = std::get<Domain::PrintSettings>(print.preset.values);
    pack.tool.resize(1);
    pack.filament.resize(1);
    if (tool < print.tools.size() && !print.tools[tool].empty())
        pack.tool[0] = std::get<Domain::ToolPrintSettings>(first_system(print.tools[tool]).preset.values);
    if (const auto* material = material_box(slot))
        pack.filament[0] = std::get<Domain::FilamentSettings>(material->values);
    return pack;
}

// The box of the kind of a converted configuration.
const Domain::ConfigBox& box_of(const Domain::ConfigPack& pack, LegacyPresetKind kind)
{
    if (const auto* fdm = std::get_if<Domain::ConfigPackFDM>(&pack)) {
        if (kind == LegacyPresetKind::Print)
            return fdm->print;
        if (kind == LegacyPresetKind::Filament && !fdm->filament.empty())
            return fdm->filament.front();
    } else if (const auto* sla = std::get_if<Domain::ConfigPackSLA>(&pack)) {
        if (kind == LegacyPresetKind::SlaPrint)
            return sla->sla_print_settings;
        if (kind == LegacyPresetKind::SlaMaterial)
            return sla->sla_material_settings;
    }
    throw std::runtime_error("It is not a preset of the printer technology of its parent.");
}

// Applies to `target` the values the 2.x preset sets, converted: the options its keys convert to
// (`explicit_options`), also where they equal the converted base (a value equal to the base as 2.x
// expresses it may differ from the parent: an absolute width for a width in percent), and the
// values in which `converted` differs from `converted_base` (a value a migration derives from
// another option).
void apply_changes(
    Domain::ConfigBox& target,
    const Domain::ConfigBox& converted,
    const Domain::ConfigBox& converted_base,
    const std::set<std::string>& explicit_options
)
{
    std::set<std::string> items{explicit_options};
    for (const std::string& name : converted.items.diff_keys(converted_base.items))
        items.insert(name);
    for (const std::string& name : items)
        if (Domain::ConfigItem* item = target.items.find(name); item != nullptr && converted.items.find(name) != nullptr)
            *item = converted.items.opt(name);
    for (const Domain::ConfigItem& item : converted.overrides.all_items()) {
        const std::optional<Domain::ConfigItem> value{converted.overrides.get(item.name())};
        if ((value == converted_base.overrides.get(item.name()) && explicit_options.count(item.name()) == 0)
            || target.overrides.find(item.name()) == nullptr)
            continue;
        if (value.has_value())
            target.overrides.set(item.name(), value->value());
        else
            target.overrides.disable(item.name());
    }
}

bool has_option(const Domain::ConfigBox& box, const std::string& name)
{
    return box.items.find(name) != nullptr || box.overrides.find(name) != nullptr;
}

// The settings of PrusaSlicer 3.0 that have an option, for the report.
std::string settings_of(const std::string& name, Domain::PrinterTechnology technology)
{
    if (technology == Domain::PrinterTechnology::SLA) {
        if (has_option(Domain::SLAPrinterSettings{}, name))
            return "printer";
        if (has_option(Domain::SLAPrintSettings{}, name))
            return "print";
        if (has_option(Domain::SLAMaterialSettings{}, name))
            return "material";
        return "project";
    }
    if (has_option(Domain::PrinterSettings{}, name))
        return "printer";
    if (has_option(Domain::PrintSettings{}, name))
        return "print";
    if (has_option(Domain::ToolPrintSettings{}, name))
        return "tool print";
    if (has_option(Domain::FilamentSettings{}, name))
        return "filament";
    return "project";
}

// The options of PrusaSlicer 3.0 a migration of PrusaSlicer 2.x writes from another key.
const std::multimap<std::string, std::string>& migrated_keys()
{
    static const std::multimap<std::string, std::string> keys{
        {"first_layer_infill_speed", "first_layer_solid_infill_speed"},
        {"support_material_auto", "support_material"},
        {"brim_width", "brim_type"},
        {"raft_first_layer_density", "support_material_first_layer_density"},
        {"raft_first_layer_expansion", "support_material_first_layer_expansion"},
    };
    return keys;
}

// The keys of PrusaSlicer 2.x whose value the migration moves to another option
// (LegacyMigration.cpp, handle_legacy_project_loaded()): the 3.0 option of the same name has
// another meaning (first_layer_infill_speed is the sparse infill speed in 3.0, the solid one in
// 2.9) and is cleared. A key of `migrated_keys()` not listed keeps its value in its own option too
// (brim_width, which also decides brim_type; the raft values, copied to the supports).
bool is_moved_by_migration(const std::string& legacy_key)
{
    return legacy_key == "first_layer_infill_speed";
}

// The options of PrusaSlicer 3.0 that the keys of a 2.x preset set, converted: the option of the
// key (of its current name for an older one), the override of a filament or material key, the
// options a migration writes from it, and the option an approximated value is imported into.
std::set<std::string> explicit_options_of(
    const LegacyImportReport& report, Domain::PrinterTechnology technology, const boost::property_tree::ptree& source
)
{
    std::set<std::string> result;
    // The option of the key (as the legacy parser reads the key with its value: skirt_height = -1
    // is draft_shield), its override, and the options a migration writes from it.
    const auto add_key = [&](const std::string& key) {
        const std::string name{legacy_key_name(key, source.get<std::string>(key, std::string{}))};
        if (name.empty())
            return;
        if (!is_moved_by_migration(name))
            result.insert(name);
        for (const auto& [legacy_key, override_name] : legacy_override_keys(technology))
            if (legacy_key == name)
                result.insert(override_name);
        const auto [first, last] = migrated_keys().equal_range(name);
        for (auto it = first; it != last; ++it)
            result.insert(it->second);
    };
    for (const std::string& key : report.imported_keys)
        add_key(key);
    for (const LegacyImportIssue& issue : report.issues) {
        if (issue.kind != LegacyImportIssue::Kind::Approximated && issue.kind != LegacyImportIssue::Kind::Check)
            continue;
        // An approximated value imported into another option (first_layer_infill_speed = 40mm is
        // first_layer_solid_infill_speed): only that option is set.
        if (!issue.new_key.empty() && issue.new_key != legacy_key_name(issue.key, source.get<std::string>(issue.key, std::string{})))
            result.insert(issue.new_key);
        else
            add_key(issue.key);
    }
    return result;
}

bool is_metadata_key(const std::string& key)
{
    return key == "printer_technology" || key == "print_settings_id" || key == "filament_settings_id"
        || key == "sla_print_settings_id" || key == "sla_material_settings_id" || key == "printer_settings_id"
        || key == "printer_model" || key == "printer_notes";
}

// A value of the 2.x preset whose option PrusaSlicer 3.0 has in other settings than the preset (the
// filament load time is the filament change time of the printer) is not imported: the report says
// so instead of reporting it as imported.
void report_other_settings(
    LegacyImportReport& report,
    const Domain::ConfigBox& box,
    LegacyPresetKind kind,
    const boost::property_tree::ptree& source
)
{
    const Domain::PrinterTechnology technology{*technology_of(kind)};
    const auto reason = [&](const std::string& name) {
        return "PrusaSlicer 3.0 has it in the " + settings_of(name, technology) + " settings, which a "
            + to_string(kind) + " preset does not set: it is not imported.";
    };
    for (LegacyImportIssue& issue : report.issues) {
        if (issue.new_key.empty() || issue.kind == LegacyImportIssue::Kind::Dropped
            || issue.kind == LegacyImportIssue::Kind::Invalid || has_option(box, issue.new_key))
            continue;
        issue.reason = reason(issue.new_key) + " It would be " + issue.new_key + " = " + issue.new_value + ".";
        issue.kind   = LegacyImportIssue::Kind::Dropped;
        issue.new_key.clear();
        issue.new_value.clear();
    }
    std::vector<std::string> imported;
    for (const std::string& key : report.imported_keys) {
        const std::string name{legacy_key_name(key)};
        // A key of the preset metadata, or of an option PrusaSlicer 3.0 does not have, is not
        // a value of the box.
        bool applied{name.empty() || is_metadata_key(name) || has_option(box, name)};
        for (const auto& [legacy_key, override_name] : legacy_override_keys(technology))
            applied = applied || (legacy_key == name && has_option(box, override_name));
        const auto [first, last] = migrated_keys().equal_range(name);
        for (auto it = first; it != last; ++it)
            applied = applied || has_option(box, it->second);
        if (applied)
            imported.push_back(key);
        else
            report.issues.push_back(LegacyImportIssue{
                LegacyImportIssue::Kind::Dropped,
                key,
                legacy_displayed_value(key, source.get<std::string>(key, std::string{})),
                {},
                {},
                reason(name)
            });
    }
    report.imported_keys = std::move(imported);
}

// The user preset PrusaSlicer 3.0 saves from `parent` with the changes of the 2.x preset (see
// PresetInteractor::save_preset()).
template <typename Preset>
RootPresetNode user_preset(
    const Preset& parent,
    const Domain::ConfigBox& converted,
    const Domain::ConfigBox& converted_base,
    const std::set<std::string>& explicit_options,
    const std::string& name,
    const IO::OtherPresetValues& other_values
)
{
    Preset source{parent};
    source.origin                              = Domain::Preset::PresetOrigin::User;
    source.features[IO::FEATURE_BASED_ID]      = parent.id;
    source.features[IO::FEATURE_BASED_ROOT_ID] = parent.root_id;
    source.id                                  = generate_uuid();
    source.root_id                             = generate_uuid();
    source.name                                = name;
    source.user_file.reset();
    apply_changes(source.config_box(), converted, converted_base, explicit_options);

    RootPresetNode result{IO::transform_for_saving(source, &parent, {}, other_values)};
    // An override the parent sets and the 2.x preset does not (nil): a stored value without a value
    // disables it (the saver would store the value the override has when disabled).
    PresetNode& node{result.variants.front()};
    const Domain::ConfigBox& source_box{source.config_box()};
    const Domain::ConfigBox& parent_box{parent.config_box()};
    for (const Domain::ConfigItem& item : source_box.overrides.all_items())
        if (!source_box.overrides.get(item.name()).has_value() && parent_box.overrides.get(item.name()).has_value())
            node.values[item.name()] = std::monostate{};
    return result;
}

struct ConvertedPreset
{
    LegacyImportReport report;
    RootPresetNode preset;
};

ConvertedPreset convert_preset(const LegacyPresetSource& source, const EvaluatedParent& parent, const std::string& name)
{
    const Domain::PrinterTechnology technology{*technology_of(source.kind)};
    if (parent.printer->hw_config.technology != technology)
        throw std::runtime_error("Its parent is not a preset of the same printer technology.");
    // The 2.x preset on top of the configuration its parent was evaluated with, so that its values
    // are converted as with its parent (an extrusion width in percent of the layer height of the
    // parent), and the configuration alone: the values that differ are the ones the preset sets.
    Domain::Preset::HwPrinterConfig hw_config;
    const Domain::ConfigPack base_config{parent_config(parent, hw_config)};
    const std::string base{serialize_as_legacy_config(base_config, hw_config)};
    LegacyConfigImport imported{import_legacy_config_ini(source.ini, technology, base)};
    const LegacyConfigImport imported_base{import_legacy_config_ini({}, technology, base)};
    const Domain::ConfigBox& converted{box_of(imported.config, source.kind)};
    const Domain::ConfigBox& converted_base{box_of(imported_base.config, source.kind)};

    // The base has the value of the parent for a value that cannot be read: no value is stored.
    for (LegacyImportIssue& issue : imported.report.issues)
        if (issue.kind == LegacyImportIssue::Kind::Invalid) {
            issue.reason = "The value cannot be read, the value of the parent preset is used.";
            issue.new_key.clear();
            issue.new_value.clear();
        }
    if (source.kind == LegacyPresetKind::Print
        && std::get<Domain::ConfigPackFDM>(imported.config).macro_overrides
            != std::get<Domain::ConfigPackFDM>(imported_base.config).macro_overrides)
    {
        // The vase mode is a layer of the project in PrusaSlicer 3.0, not a print value.
        std::erase(imported.report.imported_keys, std::string{"spiral_vase"});
        imported.report.issues.push_back(LegacyImportIssue{
            LegacyImportIssue::Kind::Dropped,
            "spiral_vase",
            "1",
            {},
            {},
            "PrusaSlicer 3.0 turns the spiral vase mode on for a project (vase mode layer), not in a "
            "print preset."
        });
    }
    boost::property_tree::ptree source_tree;
    {
        std::istringstream input{source.ini};
        boost::property_tree::read_ini(input, source_tree);
    }
    report_other_settings(imported.report, converted, source.kind, source_tree);
    const std::set<std::string> explicit_options{explicit_options_of(imported.report, technology, source_tree)};

    // The values the conditions take from the other presets: they are not changed by the import.
    const Domain::Preset::FeatureValueMap& printer_features{parent.printer->preset.features};
    ConvertedPreset result{.report = std::move(imported.report)};
    if (parent.material == nullptr) {
        const Biz::Expr::ValueMap values{other_preset_values(*parent.vendor_info, printer_features)};
        result.preset = user_preset(
            parent.print->preset, converted, converted_base, explicit_options, name, IO::OtherPresetValues{values, values}
        );
    } else {
        const Biz::Expr::ValueMap values{other_preset_values(
            *parent.vendor_info, printer_features, &parent.print->preset.features, &parent.print->preset.config_box()
        )};
        result.preset = user_preset(
            *parent.material, converted, converted_base, explicit_options, name, IO::OtherPresetValues{values, values}
        );
    }
    return result;
}

// The name as names are compared: ignoring the letter case (Unicode simple case folding), as file
// names on a case-insensitive file system.
std::string lower(const std::string& text)
{
    return ResultExport::simple_case_fold(text);
}

constexpr std::size_t max_file_name_length{255};

std::size_t file_name_length(const std::string& name, PresetKind kind)
{
    return IO::preset_file_prefix(kind).size() + name.size() + std::string_view{".yaml"}.size();
}

// The name of a 2.x preset as a name of PrusaSlicer 3.0, and of its file: the characters that a
// preset name cannot have (as NameValidator checks it when a preset is saved), control characters
// among them, become "_", and the spaces around it are removed. Empty when it cannot be a name: an
// empty or reserved name, or a name with the suffix of a modified preset.
std::string valid_preset_name(const std::string& name)
{
    constexpr std::string_view illegal_chars{"<>[]:/\\|?*\"@"};
    std::string result{name};
    for (char& c : result)
        if (static_cast<unsigned char>(c) < 0x20 || illegal_chars.find(c) != std::string_view::npos)
            c = '_';
    boost::trim(result);
    if (result.empty() || result == "- default -" || result.find("(modified)") != std::string::npos)
        return {};
    return result;
}

// The name with `suffix` (a number, " (2)"), the name shortened (by whole UTF-8 characters) so that
// its file name is not too long. Empty when nothing of the name is left.
std::string name_with_suffix(const std::string& name, const std::string& suffix, PresetKind kind)
{
    std::string result{name};
    while (!result.empty() && file_name_length(result + suffix, kind) > max_file_name_length) {
        // Remove the last character, with its UTF-8 continuation bytes.
        while (!result.empty() && (static_cast<unsigned char>(result.back()) & 0xC0) == 0x80)
            result.pop_back();
        if (!result.empty())
            result.pop_back();
        boost::trim_right(result);
    }
    return result.empty() ? std::string{} : result + suffix;
}

std::string compatibility_of(const boost::property_tree::ptree& tree)
{
    std::string result;
    for (const char* key :
         {"compatible_printers", "compatible_printers_condition", "compatible_prints", "compatible_prints_condition"})
    {
        const std::string value{boost::trim_copy(tree.get<std::string>(key, std::string{}))};
        if (value.empty())
            continue;
        if (!result.empty())
            result += "; ";
        result += std::string{key} + " = " + value;
    }
    return result;
}

} // namespace

std::string to_string(LegacyPresetKind kind)
{
    for (const auto& [name, k] : legacy_preset_kinds())
        if (k == kind)
            return name;
    return "not a preset";
}

std::string to_string(LegacyPresetImportEntry::Outcome outcome)
{
    switch (outcome) {
    case Outcome::Imported: return "imported";
    case Outcome::Renamed: return "renamed";
    case Outcome::Skipped: return "skipped";
    case Outcome::Failed: return "failed";
    }
    return {};
}

std::vector<LegacyPresetSource> read_legacy_data_dir(const fs::path& data_dir)
{
    if (!fs::is_directory(data_dir))
        throw std::runtime_error(data_dir.string() + " is not a folder.");

    std::vector<LegacyPresetSource> sources;
    for (const auto& [folder, kind] : legacy_preset_kinds()) {
        const fs::path dir{data_dir / folder};
        if (!fs::is_directory(dir))
            continue;
        std::vector<fs::path> files;
        for (const fs::directory_entry& entry : fs::directory_iterator(dir))
            if (fs::is_regular_file(entry.path()) && boost::iequals(entry.path().extension().string(), ".ini"))
                files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        for (const fs::path& file : files) {
            LegacyPresetSource source{.kind = kind, .name = file.stem().string(), .origin = file.string()};
            try {
                source.ini = read_text_file(file);
            } catch (const std::exception& e) {
                source.error = e.what();
            }
            sources.push_back(std::move(source));
        }
    }
    return sources;
}

std::vector<LegacyPresetSource> read_legacy_config_bundle(const fs::path& bundle_file)
{
    const std::string text{read_text_file(bundle_file)};

    std::vector<LegacyPresetSource> sources;
    // The sections that are not presets, by kind: the sources of their summaries.
    std::map<std::string, std::size_t> not_presets;
    std::string generated_by;
    // The lines of the current section; none before the first one, and none of a section that is
    // not a preset or whose header is broken.
    LegacyPresetSource* section{nullptr};
    std::istringstream input{text};
    bool first_line{true};
    for (std::string line; std::getline(input, line); first_line = false) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const std::string trimmed{boost::trim_copy(line)};
        if (first_line && boost::starts_with(trimmed, "# generated by"))
            generated_by = trimmed + "\n";
        if (trimmed.empty() || trimmed.front() != '[') {
            if (section != nullptr)
                section->ini += line + "\n";
            continue;
        }
        if (trimmed.size() < 2 || trimmed.back() != ']') {
            // A broken header starts a section of its own, which cannot be read: its lines are not
            // a part of the section before it.
            sources.push_back(LegacyPresetSource{
                .kind   = LegacyPresetKind::Print,
                .name   = trimmed,
                .origin = bundle_file.string() + " " + trimmed,
                .error  = "The section header " + trimmed + " is not closed by \"]\".",
            });
            section = nullptr;
            continue;
        }
        const std::string header{trimmed.substr(1, trimmed.size() - 2)};
        const std::size_t colon{header.find(':')};
        const std::string section_kind{header.substr(0, colon)};
        const std::string name{colon == std::string::npos ? std::string{} : header.substr(colon + 1)};
        const auto kind = std::ranges::find_if(
            legacy_preset_kinds(), [&section_kind](const auto& k) { return k.first == section_kind; }
        );
        if (kind == legacy_preset_kinds().end() || name.empty()) {
            const std::string origin{bundle_file.string() + " [" + header + "]"};
            if (const auto it = not_presets.find(section_kind); it != not_presets.end()) {
                sources[it->second].origin += ", [" + header + "]";
            } else {
                not_presets.emplace(section_kind, sources.size());
                sources.push_back(LegacyPresetSource{
                    .kind = LegacyPresetKind::NotAPreset, .name = section_kind, .origin = origin
                });
            }
            section = nullptr;
            continue;
        }
        sources.push_back(LegacyPresetSource{
            .kind   = kind->second,
            .name   = name,
            .origin = bundle_file.string() + " [" + header + "]",
            .ini    = generated_by,
        });
        section = &sources.back();
    }
    return sources;
}

LegacyPresetImportPlan plan_legacy_preset_import(
    const std::vector<LegacyPresetSource>& sources, const Domain::Preset::Bundle& bundle
)
{
    LegacyPresetImportPlan plan;
    ParentResolver parents{bundle};
    // The names (lower case) of the presets planned so far, by vendor and kind.
    std::map<std::pair<std::string, PresetKind>, std::set<std::string>> planned_names;

    for (const LegacyPresetSource& source : sources) {
        LegacyPresetImportEntry entry{.kind = source.kind, .name = source.name, .origin = source.origin};
        const auto skip = [&plan, &entry](std::string reason) {
            entry.outcome = Outcome::Skipped;
            entry.reason  = std::move(reason);
            plan.entries.push_back(std::move(entry));
        };

        switch (source.kind) {
        case LegacyPresetKind::NotAPreset:
            skip("Not a preset: it describes the vendor profiles or the selected presets of PrusaSlicer 2.x.");
            continue;
        case LegacyPresetKind::Printer:
            skip("Printer presets are not imported yet.");
            continue;
        case LegacyPresetKind::PhysicalPrinter:
            skip("Physical printers are not imported yet.");
            continue;
        default: break;
        }
        if (!source.error.empty()) {
            skip("The preset cannot be read: " + source.error);
            continue;
        }

        boost::property_tree::ptree tree;
        try {
            std::istringstream input{source.ini};
            boost::property_tree::read_ini(input, tree);
        } catch (const std::exception& e) {
            skip(std::string{"The preset cannot be read: "} + e.what());
            continue;
        }
        if (is_written_by_prusaslicer_3(source.ini)) {
            skip("It was written by PrusaSlicer 3.0, not a preset of PrusaSlicer 2.x.");
            continue;
        }
        entry.compatibility = compatibility_of(tree);
        const std::string inherits{boost::trim_copy(tree.get<std::string>("inherits", std::string{}))};
        entry.parent_name = inherits;
        if (inherits.empty()) {
            skip(
                "It does not inherit a system preset. Only presets based on a system preset of "
                "PrusaSlicer 3.0 are imported."
            );
            continue;
        }

        const PresetKind kind{preset_kind_of(source.kind)};
        const EvaluatedParent* parent{parents.has_name(kind, inherits) ? parents.find(kind, inherits) : nullptr};
        if (parent == nullptr && parents.has_node_name(kind, inherits)) {
            skip(
                "PrusaSlicer 3.0 has a preset named \"" + inherits
                + "\", but offers it on none of its printer models: it has no parent to inherit."
            );
            continue;
        }
        if (parent == nullptr) {
            skip("Its parent preset \"" + inherits + "\" has no counterpart in PrusaSlicer 3.0.");
            continue;
        }

        // The name: of the 2.x preset, numbered when the name is taken.
        const std::string base{valid_preset_name(source.name)};
        if (base.empty()) {
            skip("Its name cannot be the name of a preset of PrusaSlicer 3.0.");
            continue;
        }
        std::set<std::string>& planned{planned_names[{parent->vendor_id, kind}]};
        std::set<std::string> taken{planned};
        const auto& vendor_names = bundle.vendor_bundles.at(parent->vendor_id).preset_names;
        if (const auto names = vendor_names.find(kind); names != vendor_names.end())
            for (const Domain::Preset::PresetName& name : names->second)
                taken.insert(lower(name.name));
        const auto is_taken = [&taken](const std::string& name) {
            return taken.count(lower(std::string{Domain::Preset::short_name(name)})) > 0;
        };
        std::string name{name_with_suffix(base, {}, kind)};
        for (int number{2}; !name.empty() && is_taken(name); ++number)
            name = name_with_suffix(base, fmt::format(" ({})", number), kind);
        if (name.empty()) {
            skip("Its name is too long for a file name.");
            continue;
        }
        std::vector<std::string> reasons;
        if (base != source.name)
            reasons.push_back("A preset name cannot have the characters <>[]:/\\|?*\"@ or control characters.");
        if (name.size() < base.size() || !name.starts_with(base))
            reasons.push_back("The name is shortened, as its file name would be too long.");
        if (name != base && is_taken(name_with_suffix(base, {}, kind)))
            reasons.push_back(
                "A preset named \"" + name_with_suffix(base, {}, kind) + "\" exists already."
            );

        ConvertedPreset converted;
        try {
            converted = convert_preset(source, *parent, name);
        } catch (const std::exception& e) {
            skip(std::string{"The preset cannot be imported: "} + e.what());
            continue;
        }
        entry.values = std::move(converted.report);
        if (name != source.name) {
            entry.outcome = Outcome::Renamed;
            entry.reason  = boost::join(reasons, " ");
        } else {
            entry.outcome = Outcome::Imported;
        }
        entry.new_name = name;
        planned.insert(lower(std::string{Domain::Preset::short_name(name)}));

        plan.presets.push_back(LegacyPresetImportPlan::Preset{
            .entry     = plan.entries.size(),
            .preset    = std::move(converted.preset),
            .vendor_id = parent->vendor_id,
            .repo_id   = parent->repo_id,
        });
        plan.entries.push_back(std::move(entry));
    }
    return plan;
}

namespace {

enum class NoReplaceRename { Renamed, Exists, Unsupported };

// Renames `from` to `to` unless `to` exists, in one step, where the system can.
NoReplaceRename rename_no_replace(const fs::path& from, const fs::path& to)
{
#if defined(_WIN32)
    // Without MOVEFILE_REPLACE_EXISTING, an existing target is not replaced.
    if (::MoveFileExW(from.wstring().c_str(), to.wstring().c_str(), MOVEFILE_WRITE_THROUGH))
        return NoReplaceRename::Renamed;
    const DWORD error{::GetLastError()};
    return error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ? NoReplaceRename::Exists
                                                                       : NoReplaceRename::Unsupported;
#elif defined(__linux__) && defined(SYS_renameat2)
    constexpr unsigned rename_noreplace{1}; // RENAME_NOREPLACE of linux/fs.h
    if (::syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), rename_noreplace) == 0)
        return NoReplaceRename::Renamed;
    return errno == EEXIST ? NoReplaceRename::Exists : NoReplaceRename::Unsupported;
#elif defined(__APPLE__) && defined(RENAME_EXCL)
    if (::renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) == 0)
        return NoReplaceRename::Renamed;
    return errno == EEXIST ? NoReplaceRename::Exists : NoReplaceRename::Unsupported;
#else
    return NoReplaceRename::Unsupported;
#endif
}

[[noreturn]] void throw_exists(const fs::path& target)
{
    throw std::runtime_error("The file " + target.string() + " exists already.");
}

} // namespace

void publish_new_file(const fs::path& staged, const fs::path& target, PublishMethod first_method)
{
    boost::system::error_code ec;
    if (first_method == PublishMethod::HardLink) {
        // A hard link is created only when no file of the name exists: the check and the
        // creation are one step.
        fs::create_hard_link(staged, target, ec);
        if (!ec) {
            fs::remove(staged, ec);
            return;
        }
        if (ec == boost::system::errc::file_exists || fs::exists(target))
            throw_exists(target);
    }
    if (first_method != PublishMethod::Copy) {
        // No hard links (e.g. FAT): a rename that does not replace a file.
        switch (rename_no_replace(staged, target)) {
        case NoReplaceRename::Renamed: return;
        case NoReplaceRename::Exists: throw_exists(target);
        case NoReplaceRename::Unsupported:
            if (fs::exists(target))
                throw_exists(target);
            break;
        }
    }

    // The last resort: the file is created only when it does not exist, then filled. Another
    // program may see it before it is complete.
    std::FILE* file{boost::nowide::fopen(target.string().c_str(), "wbx")};
    if (file == nullptr) {
        if (fs::exists(target))
            throw_exists(target);
        throw std::runtime_error("Cannot create " + target.string());
    }
    bool written{false};
    {
        boost::nowide::ifstream input(staged.string(), std::ios::binary);
        if (input) {
            std::array<char, 65536> buffer;
            written = true;
            while (written && input) {
                input.read(buffer.data(), buffer.size());
                const std::size_t count{static_cast<std::size_t>(input.gcount())};
                written = std::fwrite(buffer.data(), 1, count, file) == count;
            }
            written = written && !input.bad();
        }
    }
    written = std::fclose(file) == 0 && written;
    if (!written) {
        fs::remove(target, ec);
        throw std::runtime_error("Cannot write " + target.string());
    }
    fs::remove(staged, ec);
}

LegacyPresetImportResult commit_legacy_preset_import(
    const LegacyPresetImportPlan& plan, const IO::BundlePaths& paths
)
{
    LegacyPresetImportResult result{.entries = plan.entries};
    for (const LegacyPresetImportPlan::Preset& planned : plan.presets) {
        LegacyPresetImportEntry& entry{result.entries.at(planned.entry)};
        const auto fail = [&entry](std::string reason) {
            entry.outcome = Outcome::Failed;
            entry.reason  = std::move(reason);
        };
        try {
            const fs::path path{IO::preset_path(
                paths, planned.preset.kind, entry.new_name, planned.vendor_id, planned.repo_id
            )};
            if (fs::exists(path)) {
                fail("The preset file " + path.string() + " exists already.");
                continue;
            }
            // The file is written aside and gets its name only once it reads back, as when a
            // preset is saved; it never replaces a file.
            const fs::path staged{path.parent_path() / fmt::format(".{}.saving", generate_uuid())};
            try {
                IO::save_transformed_preset_as_user(planned.preset, staged.string());
                IO::PresetLoader loader;
                std::mutex loader_mutex;
                loader.load(staged.string(), loader_mutex, Domain::Preset::PresetOrigin::User);
                const auto loaded = loader.presets().find(planned.preset.kind);
                if (loaded == loader.presets().end() || loaded->second.size() != 1)
                    throw std::runtime_error("Cannot read back " + staged.string());
                publish_new_file(staged, path);
            } catch (...) {
                boost::system::error_code ec;
                fs::remove(staged, ec);
                throw;
            }
            result.files.push_back(path.string());
        } catch (const std::exception& e) {
            fail(std::string{"The preset cannot be saved: "} + e.what());
        }
    }
    return result;
}

std::string format_legacy_preset_import_report(const std::vector<LegacyPresetImportEntry>& entries)
{
    std::string result;
    for (const LegacyPresetImportEntry& entry : entries) {
        result += entry.origin + ": ";
        if (entry.kind == LegacyPresetKind::NotAPreset)
            result += entry.name + ": ";
        else
            result += to_string(entry.kind) + " \"" + entry.name + "\": ";
        result += to_string(entry.outcome);
        const bool imported{entry.outcome == Outcome::Imported || entry.outcome == Outcome::Renamed};
        if (imported)
            result += " as \"" + entry.new_name + "\", based on \"" + entry.parent_name + "\"";
        result += ".";
        if (!entry.reason.empty())
            result += " " + entry.reason;
        result += "\n";
        if (imported && !entry.compatibility.empty())
            result += "    Not imported, the preset applies where its parent applies: " + entry.compatibility + "\n";
        std::istringstream issues{format_legacy_import_report(entry.values)};
        for (std::string line; std::getline(issues, line);)
            result += "    " + line + "\n";
    }
    return result;
}

} // namespace Slic3r::Biz::Preset
