#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"

#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Biz/Config/Legacy/PrintConfig.hpp"
#include "Slic3r/Biz/Parser/PlaceholderParser.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Preset/IO/UserPresetState.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"
#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Preset/ValueMapBuilder.hpp"
#include "Slic3r/Biz/ResultExport/CaseFolding.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Uuid.hpp"

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/property_tree/ini_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <fmt/format.h>
#include <nlohmann/json.hpp>
#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>

#include <algorithm>
#include <cerrno>
#include <array>
#include <cstdio>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <variant>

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
using Domain::Preset::EvaluatedToolPrintPreset;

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

    // The presets evaluated for each of the printer configurations (of the vendors of the bundle),
    // in their order: of the bundle for its configurations, otherwise evaluated once (several at
    // once, in parallel).
    std::vector<const std::vector<EvaluatedPrinterPreset>*> evaluate(
        const std::vector<const Domain::Preset::HwPrinterConfig*>& configs
    )
    {
        std::vector<const std::vector<EvaluatedPrinterPreset>*> result(configs.size(), nullptr);
        std::vector<std::size_t> own_index(configs.size(), m_own.size());
        std::vector<std::size_t> to_evaluate;
        for (std::size_t i{0}; i < configs.size(); ++i) {
            const Domain::Preset::HwPrinterConfig& hw_config{*configs[i]};
            if (const auto evaluated = m_bundle.evaluated_presets.find(hw_config.id);
                evaluated != m_bundle.evaluated_presets.end() && m_bundle.printer_configs.contains(hw_config.id))
            {
                result[i] = &evaluated->second;
                continue;
            }
            const auto own = std::ranges::find_if(m_own, [&hw_config](const auto& evaluated) {
                return evaluated.first.vendor_id == hw_config.vendor_id && evaluated.first.has_same_values(hw_config);
            });
            own_index[i] = static_cast<std::size_t>(own - m_own.begin());
            if (own != m_own.end())
                continue;
            evaluator_of(hw_config.vendor_id);
            m_own.emplace_back(hw_config, std::make_unique<std::vector<EvaluatedPrinterPreset>>());
            to_evaluate.push_back(m_own.size() - 1);
        }
        tbb::parallel_for(tbb::blocked_range<std::size_t>(0, to_evaluate.size()), [&](const tbb::blocked_range<std::size_t>& range) {
            for (std::size_t i{range.begin()}; i != range.end(); ++i) {
                auto& [hw_config, presets] = m_own[to_evaluate[i]];
                try {
                    *presets = m_evaluators.at(hw_config.vendor_id)->evaluate(hw_config);
                } catch (const std::exception&) {
                    presets->clear();
                }
            }
        });
        for (std::size_t i{0}; i < configs.size(); ++i)
            if (result[i] == nullptr)
                result[i] = m_own.at(own_index[i]).second.get();
        return result;
    }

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
        for (std::size_t i{begin}; i < end; ++i)
            if (m_candidates[i].evaluated == nullptr)
                evaluator_of(m_candidates[i].vendor_id);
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

    const PresetEvaluator& evaluator_of(const std::string& vendor_id)
    {
        auto& evaluator = m_evaluators[vendor_id];
        if (!evaluator) {
            const Domain::Preset::VendorBundle& vendor_bundle{m_bundle.vendor_bundles.at(vendor_id)};
            evaluator = std::make_unique<PresetEvaluator>(vendor_bundle.presets, vendor_bundle.vendor_data.info);
        }
        return *evaluator;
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
    // The printer configurations evaluated by evaluate().
    std::vector<std::pair<Domain::Preset::HwPrinterConfig, std::unique_ptr<std::vector<EvaluatedPrinterPreset>>>> m_own;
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
        // The key as an imported key (a moved key, first_layer_infill_speed = 40mm, sets only its
        // destination; brim_width = 0mm sets the width and the type), and the option the
        // approximated value is imported into.
        add_key(issue.key);
        if (!issue.new_key.empty())
            result.insert(issue.new_key);
    }
    return result;
}

bool is_metadata_key(const std::string& key)
{
    return key == "printer_technology" || key == "print_settings_id" || key == "filament_settings_id"
        || key == "sla_print_settings_id" || key == "sla_material_settings_id" || key == "printer_settings_id"
        || key == "printer_model" || key == "printer_notes"
        // The printer configuration of an imported printer: its model, variant and nozzles.
        || key == "printer_variant" || key == "nozzle_diameter" || key == "nozzle_high_flow";
}

// A value of the 2.x preset whose option PrusaSlicer 3.0 has in other settings than the preset (the
// filament load time is the filament change time of the printer) is not imported: the report says
// so instead of reporting it as imported. `boxes` are the settings of the preset (of a printer: the
// printer and the tool print settings).
void report_other_settings(
    LegacyImportReport& report,
    const std::vector<const Domain::ConfigBox*>& boxes,
    LegacyPresetKind kind,
    Domain::PrinterTechnology technology,
    const boost::property_tree::ptree& source
)
{
    const auto in_boxes = [&boxes](const std::string& name) {
        return std::ranges::any_of(boxes, [&name](const Domain::ConfigBox* box) { return has_option(*box, name); });
    };
    const auto reason = [&](const std::string& name) {
        return "PrusaSlicer 3.0 has it in the " + settings_of(name, technology) + " settings, which a "
            + to_string(kind) + " preset does not set: it is not imported.";
    };
    for (LegacyImportIssue& issue : report.issues) {
        if (issue.new_key.empty() || issue.kind == LegacyImportIssue::Kind::Dropped
            || issue.kind == LegacyImportIssue::Kind::Invalid || in_boxes(issue.new_key))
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
        bool applied{name.empty() || is_metadata_key(name) || in_boxes(name)};
        for (const auto& [legacy_key, override_name] : legacy_override_keys(technology))
            applied = applied || (legacy_key == name && in_boxes(override_name));
        const auto [first, last] = migrated_keys().equal_range(name);
        for (auto it = first; it != last; ++it)
            applied = applied || in_boxes(it->second);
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

// The keys of a preset of the kind of PrusaSlicer 2.9.7 (Preset::print_options(), filament_options(),
// sla_print_options(), sla_material_options()).
const std::vector<std::string>& legacy_preset_keys(LegacyPresetKind kind)
{
    static const std::vector<std::string> print{
        "layer_height", "first_layer_height", "perimeters", "spiral_vase", "slice_closing_radius",
        "slicing_mode", "top_solid_layers", "top_solid_min_thickness", "bottom_solid_layers",
        "bottom_solid_min_thickness", "ensure_vertical_shell_thickness", "extra_perimeters",
        "extra_perimeters_on_overhangs", "avoid_crossing_curled_overhangs", "avoid_crossing_perimeters",
        "thin_walls", "overhangs", "seam_position", "staggered_inner_seams", "seam_gap_distance",
        "external_perimeters_first", "fill_density", "fill_pattern", "top_fill_pattern",
        "bottom_fill_pattern", "scarf_seam_placement", "scarf_seam_only_on_smooth",
        "scarf_seam_start_height", "scarf_seam_entire_loop", "scarf_seam_length",
        "scarf_seam_max_segment_length", "scarf_seam_on_inner_perimeters", "infill_every_layers",
        "solid_infill_every_layers", "fill_angle", "bridge_angle", "solid_infill_below_area",
        "only_retract_when_crossing_perimeters", "infill_first", "ironing", "ironing_type",
        "ironing_flowrate", "ironing_speed", "ironing_spacing", "max_print_speed", "max_volumetric_speed",
        "avoid_crossing_perimeters_max_detour", "fuzzy_skin", "fuzzy_skin_thickness",
        "fuzzy_skin_point_dist", "max_volumetric_extrusion_rate_slope_positive",
        "max_volumetric_extrusion_rate_slope_negative", "perimeter_speed", "small_perimeter_speed",
        "external_perimeter_speed", "infill_speed", "solid_infill_speed", "enable_dynamic_overhang_speeds",
        "overhang_speed_0", "overhang_speed_1", "overhang_speed_2", "overhang_speed_3",
        "top_solid_infill_speed", "support_material_speed", "support_material_xy_spacing",
        "support_material_interface_speed", "bridge_speed", "over_bridge_speed", "gap_fill_speed",
        "gap_fill_enabled", "travel_speed", "travel_speed_z", "first_layer_speed",
        "first_layer_infill_speed", "first_layer_speed_over_raft", "perimeter_acceleration",
        "infill_acceleration", "external_perimeter_acceleration", "top_solid_infill_acceleration",
        "solid_infill_acceleration", "travel_acceleration", "wipe_tower_acceleration",
        "bridge_acceleration", "first_layer_acceleration", "first_layer_acceleration_over_raft",
        "default_acceleration", "skirts", "skirt_distance", "skirt_height", "draft_shield",
        "min_skirt_length", "brim_width", "brim_separation", "brim_type", "support_material",
        "support_material_auto", "support_material_threshold", "support_material_enforce_layers",
        "raft_layers", "raft_first_layer_density", "raft_first_layer_expansion", "raft_contact_distance",
        "raft_expansion", "support_material_pattern", "support_material_with_sheath",
        "support_material_spacing", "support_material_closing_radius", "support_material_style",
        "support_material_synchronize_layers", "support_material_angle",
        "support_material_interface_layers", "support_material_bottom_interface_layers",
        "support_material_interface_pattern", "support_material_interface_spacing",
        "support_material_interface_contact_loops", "support_material_contact_distance",
        "support_material_bottom_contact_distance", "support_material_buildplate_only",
        "support_tree_angle", "support_tree_angle_slow", "support_tree_branch_diameter",
        "support_tree_branch_diameter_angle", "support_tree_branch_diameter_double_wall",
        "support_tree_top_rate", "support_tree_branch_distance", "support_tree_tip_diameter",
        "dont_support_bridges", "thick_bridges", "notes", "custom_parameters_print", "complete_objects",
        "gcode_comments", "gcode_label_objects", "output_filename_format", "post_process",
        "gcode_substitutions", "perimeter_extruder", "infill_extruder", "solid_infill_extruder",
        "support_material_extruder", "support_material_interface_extruder", "ooze_prevention",
        "standby_temperature_delta", "interface_shells", "extrusion_width", "first_layer_extrusion_width",
        "perimeter_extrusion_width", "external_perimeter_extrusion_width", "infill_extrusion_width",
        "solid_infill_extrusion_width", "top_infill_extrusion_width", "support_material_extrusion_width",
        "infill_overlap", "infill_anchor", "infill_anchor_max", "bridge_flow_ratio",
        "elefant_foot_compensation", "xy_size_compensation", "resolution", "gcode_resolution",
        "arc_fitting", "wipe_tower", "wipe_tower_width", "wipe_tower_cone_angle", "wipe_tower_brim_width",
        "wipe_tower_bridging", "single_extruder_multi_material_priming", "mmu_segmented_region_max_width",
        "mmu_segmented_region_interlocking_depth", "wipe_tower_extruder", "wipe_tower_no_sparse_layers",
        "wipe_tower_extra_flow", "wipe_tower_extra_spacing", "compatible_printers",
        "compatible_printers_condition", "inherits", "perimeter_generator", "wall_transition_length",
        "wall_transition_filter_deviation", "wall_transition_angle", "wall_distribution_count",
        "min_feature_size", "min_bead_width", "top_one_perimeter_type", "only_one_perimeter_first_layer",
        "automatic_extrusion_widths", "automatic_infill_combination",
        "automatic_infill_combination_max_layer_height", "bed_temperature_extruder", "interlocking_beam",
        "interlocking_orientation", "interlocking_beam_layer_count", "interlocking_depth",
        "interlocking_boundary_avoidance", "interlocking_beam_width", "travel_short_distance_acceleration",
        "toolchange_ordering"
    };
    static const std::vector<std::string> filament{
        "filament_colour", "filament_diameter", "filament_type", "filament_soluble", "filament_abrasive",
        "filament_notes", "filament_max_volumetric_speed", "filament_infill_max_speed",
        "filament_infill_max_crossing_speed", "extrusion_multiplier", "filament_density", "filament_cost",
        "filament_spool_weight", "filament_loading_speed", "filament_loading_speed_start",
        "filament_load_time", "filament_unloading_speed", "filament_unloading_speed_start",
        "filament_unload_time", "filament_toolchange_delay", "filament_cooling_moves",
        "filament_stamping_loading_speed", "filament_stamping_distance", "filament_cooling_initial_speed",
        "filament_purge_multiplier", "filament_cooling_final_speed", "filament_ramming_parameters",
        "filament_minimal_purge_on_wipe_tower", "filament_multitool_ramming",
        "filament_multitool_ramming_volume", "filament_multitool_ramming_flow", "filament_flush_volume",
        "filament_flush_speed", "temperature", "idle_temperature", "first_layer_temperature",
        "bed_temperature", "first_layer_bed_temperature", "fan_always_on", "cooling",
        "cooling_slowdown_logic", "cooling_perimeter_transition_distance", "min_fan_speed", "max_fan_speed",
        "bridge_fan_speed", "disable_fan_first_layers", "full_fan_speed_layer", "fan_below_layer_time",
        "slowdown_below_layer_time", "min_print_speed", "custom_parameters_filament",
        "start_filament_gcode", "end_filament_gcode", "enable_dynamic_fan_speeds", "chamber_temperature",
        "chamber_minimal_temperature", "overhang_fan_speed_0", "overhang_fan_speed_1",
        "overhang_fan_speed_2", "overhang_fan_speed_3", "filament_retract_length", "filament_retract_lift",
        "filament_retract_lift_above", "filament_retract_lift_below", "filament_retract_speed",
        "filament_deretract_speed", "filament_retract_restart_extra", "filament_retract_before_travel",
        "filament_retract_layer_change", "filament_wipe", "filament_retract_before_wipe",
        "filament_retract_length_toolchange", "filament_retract_restart_extra_toolchange",
        "filament_travel_ramping_lift", "filament_travel_slope", "filament_travel_max_lift",
        "filament_travel_lift_before_obstacle", "filament_vendor", "compatible_prints",
        "compatible_prints_condition", "compatible_printers", "compatible_printers_condition", "inherits",
        "filament_shrinkage_compensation_xy", "filament_shrinkage_compensation_z",
        "filament_seam_gap_distance"
    };
    static const std::vector<std::string> sla_print{
        "layer_height", "faded_layers", "supports_enable", "support_tree_type",
        "support_head_front_diameter", "support_head_penetration", "support_head_width",
        "support_pillar_diameter", "support_small_pillar_diameter_percent", "support_max_bridges_on_pillar",
        "support_max_weight_on_model", "support_pillar_connection_mode", "support_buildplate_only",
        "support_enforcers_only", "support_pillar_widening_factor", "support_base_diameter",
        "support_base_height", "support_base_safety_distance", "support_critical_angle",
        "support_max_bridge_length", "support_max_pillar_link_distance", "support_object_elevation",
        "branchingsupport_head_front_diameter", "branchingsupport_head_penetration",
        "branchingsupport_head_width", "branchingsupport_pillar_diameter",
        "branchingsupport_small_pillar_diameter_percent", "branchingsupport_max_bridges_on_pillar",
        "branchingsupport_max_weight_on_model", "branchingsupport_pillar_connection_mode",
        "branchingsupport_buildplate_only", "branchingsupport_pillar_widening_factor",
        "branchingsupport_base_diameter", "branchingsupport_base_height",
        "branchingsupport_base_safety_distance", "branchingsupport_critical_angle",
        "branchingsupport_max_bridge_length", "branchingsupport_max_pillar_link_distance",
        "branchingsupport_object_elevation", "support_points_density_relative", "slice_closing_radius",
        "slicing_mode", "pad_enable", "pad_wall_thickness", "pad_wall_height", "pad_brim_size",
        "pad_max_merge_distance", "pad_wall_slope", "pad_object_gap", "pad_around_object",
        "pad_around_object_everywhere", "pad_object_connector_stride", "pad_object_connector_width",
        "pad_object_connector_penetration", "hollowing_enable", "hollowing_min_thickness",
        "hollowing_quality", "hollowing_closing_distance", "output_filename_format",
        "default_sla_print_profile", "compatible_printers", "compatible_printers_condition", "inherits"
    };
    static const std::vector<std::string> sla_material{
        "material_colour", "material_type", "initial_layer_height", "bottle_cost", "material_uuid",
        "bottle_volume", "bottle_weight", "material_density", "exposure_time", "initial_exposure_time",
        "material_correction", "material_correction_x", "material_correction_y", "material_correction_z",
        "material_notes", "material_vendor", "material_print_speed", "area_fill", "printing_temperature",
        "default_sla_material_profile", "zcorrection_layers", "compatible_prints",
        "compatible_prints_condition", "compatible_printers", "compatible_printers_condition", "inherits",
        "material_ow_support_head_front_diameter", "material_ow_support_head_penetration",
        "material_ow_support_head_width", "material_ow_support_pillar_diameter",
        "material_ow_branchingsupport_head_front_diameter", "material_ow_branchingsupport_head_penetration",
        "material_ow_branchingsupport_head_width", "material_ow_branchingsupport_pillar_diameter",
        "material_ow_support_critical_angle", "material_ow_branchingsupport_critical_angle",
        "material_ow_support_max_bridge_length", "material_ow_branchingsupport_max_bridge_length",
        "material_ow_support_max_pillar_link_distance",
        "material_ow_branchingsupport_max_pillar_link_distance",
        "material_ow_support_small_pillar_diameter_percent",
        "material_ow_branchingsupport_small_pillar_diameter_percent",
        "material_ow_support_max_bridges_on_pillar", "material_ow_branchingsupport_max_bridges_on_pillar",
        "material_ow_support_points_density_relative", "material_ow_faded_layers",
        "material_ow_absolute_correction", "material_ow_elefant_foot_compensation",
        "material_ow_pad_wall_slope", "delay_before_exposure", "delay_after_exposure", "delay_to_reflood",
        "tower_hop_height", "tower_speed", "use_tilt", "tilt_down_initial_speed",
        "tilt_down_initial_speed_slx", "tilt_down_offset_steps", "tilt_down_offset_delay",
        "tilt_down_finish_speed", "tilt_down_finish_speed_slx", "tilt_down_cycles", "tilt_down_delay",
        "tilt_up_initial_speed", "tilt_up_initial_speed_slx", "tilt_up_offset_steps",
        "tilt_up_offset_delay", "tilt_up_finish_speed", "tilt_up_finish_speed_slx", "tilt_up_cycles",
        "tilt_up_delay", "dynamic_delay_before_profile", "dynamic_delay_before_timeout",
        "dynamic_tilt_down_profile", "dynamic_tilt_up_profile"
    };
    static const std::vector<std::string> none;
    switch (kind) {
    case LegacyPresetKind::Print: return print;
    case LegacyPresetKind::Filament: return filament;
    case LegacyPresetKind::SlaPrint: return sla_print;
    case LegacyPresetKind::SlaMaterial: return sla_material;
    default: return none;
    }
}

// The keys of a preset that describe the preset, not its values: its parent, its compatibility and the
// presets selected with it (default_acceleration and the like are values).
bool is_preset_description_key(const std::string& key)
{
    static const std::set<std::string> description_keys{
        "inherits", "print_settings_id", "filament_settings_id", "sla_print_settings_id",
        "sla_material_settings_id", "printer_settings_id", "default_print_profile",
        "default_filament_profile", "default_sla_print_profile", "default_sla_material_profile"
    };
    return key.starts_with("compatible_") || description_keys.contains(key);
}

// The 2.9.7 defaults of the values of a preset of the kind.
const std::map<std::string, std::string>& legacy_preset_defaults(LegacyPresetKind kind)
{
    static std::mutex mutex;
    static std::map<LegacyPresetKind, std::map<std::string, std::string>> defaults;
    const std::lock_guard lock{mutex};
    auto it = defaults.find(kind);
    if (it == defaults.end()) {
        std::map<std::string, std::string> values;
        for (const std::string& key : legacy_preset_keys(kind)) {
            if (is_preset_description_key(key))
                continue;
            const Slic3rLegacy::ConfigOptionDef* def{Slic3rLegacy::print_config_def.get(key)};
            if (def != nullptr && def->default_value)
                values[key] = def->default_value->serialize();
        }
        it = defaults.emplace(kind, std::move(values)).first;
    }
    return it->second;
}

// The INI text of the values a 2.x preset has in PrusaSlicer 2.x: the 2.9.7 defaults of its kind, the
// values of its parent (flattened, of the vendor profiles; none without them) and its own values, as
// PrusaSlicer 2.x loads it. With the "# generated by" line of the preset.
std::string legacy_effective_ini(
    const LegacyPresetSource& source,
    const std::map<std::string, std::string>& own_values,
    const std::map<std::string, std::string>* parent_values
)
{
    std::map<std::string, std::string> values{legacy_preset_defaults(source.kind)};
    if (parent_values != nullptr)
        for (const auto& [key, value] : *parent_values)
            if (values.contains(key))
                values[key] = value;
    for (const auto& [key, value] : own_values)
        values[key] = value;
    std::string ini;
    if (source.ini.starts_with("# generated by"))
        ini = source.ini.substr(0, source.ini.find('\n') + 1);
    for (const auto& [key, value] : values)
        ini += key + " = " + value + "\n";
    return ini;
}

// Where the values of a 2.x preset come from when its parent in PrusaSlicer 3.0 is another preset than
// its 2.x parent: the values it has in PrusaSlicer 2.x (legacy_effective_ini()) replace the values of
// the parent, not only those it sets.
struct LegacyValues
{
    // Its own values.
    const std::map<std::string, std::string>* own{nullptr};
    // The values of its 2.x parent of the vendor profiles; none without them.
    const std::map<std::string, std::string>* parent{nullptr};
};

ConvertedPreset convert_preset(
    const LegacyPresetSource& source,
    const EvaluatedParent& parent,
    const std::string& name,
    const std::optional<LegacyValues>& legacy_values = std::nullopt
)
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
    LegacyConfigImport imported{import_legacy_config_ini(
        legacy_values.has_value() ? legacy_effective_ini(source, *legacy_values->own, legacy_values->parent) : source.ini,
        technology,
        base
    )};
    const LegacyConfigImport imported_base{import_legacy_config_ini({}, technology, base)};
    const Domain::ConfigBox& converted{box_of(imported.config, source.kind)};
    const Domain::ConfigBox& converted_base{box_of(imported_base.config, source.kind)};
    if (legacy_values.has_value()) {
        // The report is of the values the preset sets, and the issues of the values of its 2.x
        // parent (a custom G-code to check), not of the 2.9.7 defaults.
        const auto own_key = [&](const std::string& key) { return legacy_values->own->contains(key); };
        const auto parent_key = [&](const std::string& key) {
            return legacy_values->parent != nullptr && legacy_values->parent->contains(key)
                && legacy_preset_defaults(source.kind).contains(key);
        };
        LegacyImportReport& report{imported.report};
        std::erase_if(report.imported_keys, std::not_fn(own_key));
        std::erase_if(report.dropped_default_keys, std::not_fn(own_key));
        std::erase_if(report.preset_keys, std::not_fn(own_key));
        std::erase_if(report.issues, [&](const LegacyImportIssue& issue) {
            return !own_key(issue.key) && !parent_key(issue.key);
        });
    }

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
    report_other_settings(imported.report, {&converted}, source.kind, technology, source_tree);
    std::set<std::string> explicit_options{explicit_options_of(imported.report, technology, source_tree)};
    if (legacy_values.has_value()) {
        // All its values are those of PrusaSlicer 2.x; the saved preset stores those that differ from
        // the parent.
        for (const Domain::ConfigItem& item : converted.items.all_items())
            explicit_options.insert(item.name());
        for (const Domain::ConfigItem& item : converted.overrides.all_items())
            explicit_options.insert(item.name());
    }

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


// A list of names as PrusaSlicer 2.x writes it (unescape_strings_cstyle()): separated by ";", each
// may be enclosed in quotes with "\" escapes.
std::vector<std::string> split_names(const std::string& value)
{
    std::vector<std::string> result;
    std::size_t i{0};
    while (i < value.size()) {
        while (i < value.size() && (value[i] == ' ' || value[i] == '\t'))
            ++i;
        if (i == value.size())
            break;
        std::string name;
        if (value[i] == '"') {
            for (++i; i < value.size() && value[i] != '"'; ++i) {
                if (value[i] == '\\' && i + 1 < value.size()) {
                    ++i;
                    name += value[i] == 'n' ? '\n' : value[i];
                } else {
                    name += value[i];
                }
            }
            if (i < value.size())
                ++i;
            while (i < value.size() && value[i] != ';')
                ++i;
        } else {
            for (; i < value.size() && value[i] != ';'; ++i)
                name += value[i];
            boost::trim_right(name);
        }
        result.push_back(std::move(name));
        if (i < value.size())
            ++i; // ";"
    }
    return result;
}

// A section of an INI file of PrusaSlicer 2.x: its header (without the brackets) and its values,
// the later of a key written twice.
struct IniSection
{
    std::string header;
    std::map<std::string, std::string> values;
};

std::vector<IniSection> read_ini_sections(const std::string& text)
{
    std::vector<IniSection> sections;
    std::istringstream input{text};
    for (std::string line; std::getline(input, line);) {
        boost::trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';')
            continue;
        if (line.front() == '[') {
            if (line.back() == ']')
                sections.push_back(IniSection{.header = line.substr(1, line.size() - 2)});
            continue;
        }
        const std::size_t equals{line.find('=')};
        if (sections.empty() || equals == std::string::npos)
            continue;
        sections.back().values[boost::trim_copy(line.substr(0, equals))] = boost::trim_copy(line.substr(equals + 1));
    }
    return sections;
}

std::optional<LegacyPresetKind> preset_kind_of_section(const std::string& section_kind)
{
    for (const auto& [name, kind] : legacy_preset_kinds())
        if (name == section_kind && kind != LegacyPresetKind::PhysicalPrinter)
            return kind;
    return std::nullopt;
}

// The values of the top level of an INI text.
std::map<std::string, std::string> values_of(const boost::property_tree::ptree& tree)
{
    std::map<std::string, std::string> values;
    for (const auto& [key, node] : tree)
        if (node.empty())
            values[key] = boost::trim_copy(node.data());
    return values;
}

std::string value_of(const std::map<std::string, std::string>& values, const std::string& key)
{
    const auto it = values.find(key);
    return it == values.end() ? std::string{} : it->second;
}

Domain::PrinterTechnology technology_of(const std::map<std::string, std::string>& printer_values)
{
    return value_of(printer_values, "printer_technology") == "SLA" ? Domain::PrinterTechnology::SLA
                                                                    : Domain::PrinterTechnology::FFF;
}

std::string quoted_names(const std::vector<std::string>& names)
{
    std::vector<std::string> quoted;
    for (const std::string& name : names)
        quoted.push_back("\"" + name + "\"");
    return boost::join(quoted, ", ");
}

// The configuration of a printer of PrusaSlicer 2.x as the placeholder parser of PrusaSlicer 2.9 sees
// it in a compatibility condition: the default values with the values of the printer.
Parser::IO::Config legacy_parser_config(const std::map<std::string, std::string>& values)
{
    Slic3rLegacy::DynamicPrintConfig config{Slic3rLegacy::DynamicPrintConfig::full_print_config()};
    Slic3rLegacy::ConfigSubstitutionContext substitutions{Slic3rLegacy::ForwardCompatibilitySubstitutionRule::EnableSilent};
    for (const auto& [key, value] : values) {
        try {
            config.set_deserialize(key, value, substitutions);
        } catch (const std::exception&) {
            // An unknown key or a value that cannot be read: PrusaSlicer 2.9 has the default then.
        }
    }
    Parser::IO::Config result;
    for (const std::string& key : config.keys()) {
        const Slic3rLegacy::ConfigOption* option{config.option(key)};
        if (option == nullptr)
            continue;
        switch (option->type()) {
        case Slic3rLegacy::coFloat:
        case Slic3rLegacy::coPercent:
        case Slic3rLegacy::coFloatOrPercent: result.set(key, option->getFloat()); break;
        case Slic3rLegacy::coInt: result.set(key, option->getInt()); break;
        case Slic3rLegacy::coString:
            result.set(key, static_cast<const Slic3rLegacy::ConfigOptionString*>(option)->value);
            break;
        case Slic3rLegacy::coBool: result.set(key, option->getBool()); break;
        case Slic3rLegacy::coEnum:
            result.set(key, Parser::IO::Value{Parser::IO::Scalar::init_enum(option->getInt(), option->serialize())});
            break;
        case Slic3rLegacy::coFloats:
        case Slic3rLegacy::coPercents:
            if (const auto* floats = dynamic_cast<const Slic3rLegacy::ConfigOptionVector<double>*>(option))
                result.set(key, floats->values);
            break;
        case Slic3rLegacy::coFloatsOrPercents:
            if (const auto* floats = dynamic_cast<const Slic3rLegacy::ConfigOptionVector<Slic3rLegacy::FloatOrPercent>*>(option)) {
                std::vector<double> numbers;
                for (const Slic3rLegacy::FloatOrPercent& value : floats->values)
                    numbers.push_back(value.value);
                result.set(key, numbers);
            }
            break;
        case Slic3rLegacy::coInts:
            if (const auto* ints = dynamic_cast<const Slic3rLegacy::ConfigOptionVector<int>*>(option))
                result.set(key, ints->values);
            break;
        case Slic3rLegacy::coStrings:
            if (const auto* strings = dynamic_cast<const Slic3rLegacy::ConfigOptionVector<std::string>*>(option))
                result.set(key, strings->values);
            break;
        case Slic3rLegacy::coBools:
            if (const auto* bools = dynamic_cast<const Slic3rLegacy::ConfigOptionVector<unsigned char>*>(option)) {
                std::vector<bool> flags;
                for (unsigned char value : bools->values)
                    flags.push_back(value != 0);
                result.set(key, flags);
            }
            break;
        case Slic3rLegacy::coPoint: {
            // A point, as the placeholder parser of PrusaSlicer 2.9 has it (bed_shape: a vector of
            // points, whose size a condition may test).
            const Slic3rLegacy::Vec2d& point{static_cast<const Slic3rLegacy::ConfigOptionPoint*>(option)->value};
            result.set(key, Domain::Vec2d{point.x(), point.y()});
            break;
        }
        case Slic3rLegacy::coPoints: {
            std::vector<Domain::Vec2d> points;
            for (const Slic3rLegacy::Vec2d& point : static_cast<const Slic3rLegacy::ConfigOptionPoints*>(option)->values)
                points.emplace_back(point.x(), point.y());
            result.set(key, points);
            break;
        }
        default:
            // A 3D point or a vector of enumerations: not passed, no condition of the vendor
            // profiles of PrusaSlicer 2.9.7 uses one.
            break;
        }
    }
    return result;
}

// The first system printer preset that offers print presets.
const EvaluatedPrinterPreset* printable_system_printer(const std::vector<EvaluatedPrinterPreset>& printers)
{
    const auto it = std::ranges::find_if(printers, [](const EvaluatedPrinterPreset& printer) {
        return printer.preset.origin == Domain::Preset::PresetOrigin::System
            && std::ranges::any_of(printer.prints, [](const EvaluatedPrintPreset& print) {
                   return print.preset.origin == Domain::Preset::PresetOrigin::System;
               });
    });
    return it == printers.end() ? nullptr : &*it;
}

// The words of the suffix of a preset name ("@MK4S 0.4": "MK4S", "0.4").
std::set<std::string> suffix_words(const std::string& name)
{
    std::set<std::string> words;
    const std::size_t at{name.find('@')};
    if (at == std::string::npos)
        return words;
    std::vector<std::string> parts;
    const std::string suffix{name.substr(at + 1)};
    boost::split(parts, suffix, boost::is_any_of(" \t"), boost::token_compress_on);
    for (const std::string& part : parts)
        if (!part.empty())
            words.insert(part);
    return words;
}

// The name without the printer suffix, as names are compared (ignoring the letter case: "Esun ABS" of
// 2.x is "eSun ABS" in 3.0).
std::string short_name_of(const std::string& name)
{
    return lower(boost::trim_copy(std::string{Domain::Preset::short_name(name)}));
}

// A system preset of a printer configuration that is a parent for a 2.x preset whose parent has
// another name in PrusaSlicer 3.0.
struct RenamedParent
{
    EvaluatedParent parent;
    // The presets of the name without the suffix offered for the printer configuration; none when
    // the parent is the default preset of the kind there.
    std::size_t same_name_count{0};
};

// The system presets of a kind offered for a printer configuration, by their names without the
// printer suffix (short_name_of()), each name once, in the order they are offered.
struct ParentIndex
{
    std::map<std::string, std::vector<std::pair<std::string, EvaluatedParent>>> by_short_name;
    // The preset of the kind PrusaSlicer 3.0 selects for the printer (see default_parent()).
    std::optional<EvaluatedParent> default_parent;
};

// The value of a text option of a preset; empty when it has none.
std::string text_value(const Domain::ConfigBox& box, const std::string& name)
{
    const Domain::ConfigItem* item{box.items.find(name)};
    if (item == nullptr || !item->holds_alternative<std::string>())
        return {};
    return item->get<std::string>();
}

// Of the system presets, the one whose name without the suffix is `name` (as PresetInteractor selects
// default_print, default_material), otherwise the first one; nullptr when there are none.
template <typename Evaluated>
const Evaluated* named_or_first_system(const std::vector<Evaluated>& presets, const std::string& name)
{
    const Evaluated* first{nullptr};
    for (const Evaluated& evaluated : presets) {
        if (evaluated.preset.origin != Domain::Preset::PresetOrigin::System)
            continue;
        if (!name.empty() && evaluated.preset.short_name() == name)
            return &evaluated;
        if (first == nullptr)
            first = &evaluated;
    }
    return first;
}

ParentIndex make_parent_index(
    const std::vector<EvaluatedPrinterPreset>& printers, const Domain::Preset::Bundle& bundle, PresetKind kind
)
{
    ParentIndex index;
    constexpr auto system = Domain::Preset::PresetOrigin::System;
    const EvaluatedPrinterPreset* printer{printable_system_printer(printers)};
    if (printer == nullptr)
        return index;
    const Domain::Preset::VendorBundle& vendor_bundle{bundle.vendor_bundles.at(printer->hw_config.vendor_id)};
    const EvaluatedParent base{
        .vendor_id   = printer->hw_config.vendor_id,
        .repo_id     = vendor_bundle.vendor_data.info.repo_id,
        .vendor_info = &vendor_bundle.vendor_data.info,
        .printer     = printer,
    };
    const bool is_material{kind == PresetKind::FdmMaterial || kind == PresetKind::SlaMaterial};
    std::set<std::string> names;
    const auto add = [&](const EvaluatedParent& parent, const std::string& name) {
        if (names.insert(name).second)
            index.by_short_name[short_name_of(name)].emplace_back(name, parent);
    };
    for (const EvaluatedPrintPreset& print : printer->prints) {
        if (print.preset.origin != system)
            continue;
        EvaluatedParent with_print{base};
        with_print.print = &print;
        if (!is_material) {
            add(with_print, print.preset.name);
            continue;
        }
        for (std::size_t slot{0}; slot < print.materials.size(); ++slot)
            for (const EvaluatedMaterialPreset& material : print.materials[slot]) {
                if (material.preset.origin != system)
                    continue;
                EvaluatedParent with_material{with_print};
                with_material.material = &material.preset;
                with_material.slot     = slot;
                add(with_material, material.preset.name);
            }
    }

    // The default preset, as PresetInteractor selects the presets for a printer: the print preset
    // named by default_print of the printer preset, and the material of the first slot named by
    // default_material of that print preset (each the first one otherwise).
    const EvaluatedPrintPreset* print{
        named_or_first_system(printer->prints, text_value(printer->preset.config_box(), "default_print"))
    };
    if (print == nullptr)
        return index;
    EvaluatedParent parent{base};
    parent.print = print;
    if (is_material) {
        const EvaluatedMaterialPreset* material{
            print->materials.empty()
                ? nullptr
                : named_or_first_system(print->materials.front(), text_value(print->preset.config_box(), "default_material"))
        };
        if (material == nullptr)
            return index;
        parent.material = &material->preset;
        parent.slot     = 0;
    }
    index.default_parent = parent;
    return index;
}

// The system preset of the index whose name, without the printer suffix, is the name of the 2.x
// parent without its suffix (ignoring the letter case): of the presets of that name, the one whose
// suffix has the most words of the suffix of the 2.x name ("@0.05 SL1S": the one of the layer
// height 0.05), then the first one. When there is none and `default_otherwise`, the default preset
// of the kind.
std::optional<RenamedParent> find_renamed_parent(
    const ParentIndex& index, const std::string& legacy_name, bool default_otherwise
)
{
    const auto same_name = index.by_short_name.find(short_name_of(legacy_name));
    if (same_name == index.by_short_name.end()) {
        if (default_otherwise && index.default_parent.has_value())
            return RenamedParent{*index.default_parent};
        return std::nullopt;
    }
    const std::set<std::string> legacy_words{suffix_words(legacy_name)};
    const std::pair<std::string, EvaluatedParent>* best{nullptr};
    std::size_t best_words{0};
    for (const auto& candidate : same_name->second) {
        std::size_t words{0};
        for (const std::string& word : suffix_words(candidate.first))
            words += legacy_words.count(word);
        if (best == nullptr || words > best_words) {
            best       = &candidate;
            best_words = words;
        }
    }
    return RenamedParent{best->second, same_name->second.size()};
}

// A printer of PrusaSlicer 2.x, a printer the presets of the import may be for: a printer of the
// import, or an installed system printer.
struct TargetPrinter
{
    std::string name;
    // Its vendor profile in PrusaSlicer 2.x; empty for a printer that inherits no system printer.
    std::string vendor;
    // Its configuration: the values of the system printer it inherits with its own.
    std::map<std::string, std::string> values;
    Domain::PrinterTechnology technology{Domain::PrinterTechnology::FFF};
    // A printer of the sources (an imported one), not an installed system printer.
    bool imported{false};

    // In PrusaSlicer 3.0: its printer configuration and the presets evaluated for it; none when
    // PrusaSlicer 3.0 cannot create it (`why_not`).
    std::optional<Domain::Preset::HwPrinterConfig> hw_config;
    std::string why_not;
    // How a single extruder multi-material printer is created with a multi-material unit (#695).
    std::string mmu_mapping;
    const std::vector<EvaluatedPrinterPreset>* evaluated{nullptr};
    // Of an imported printer: its printer configuration in the plan (an index of
    // LegacyPresetImportPlan::printer_configs); none when the user has it already.
    std::optional<std::size_t> planned_config;

    // The configuration for the conditions of PrusaSlicer 2.9, made when needed.
    std::unique_ptr<Parser::IO::Config> config;
    std::unique_ptr<Parser::IO::Config> extra_config;
    // The presets offered for it by kind, made when needed (see make_parent_index()).
    std::map<PresetKind, ParentIndex> parent_indexes;
};

// Whether a system preset of PrusaSlicer 2.x applies to a printer, as PrusaSlicer 2.9 decides it
// (is_compatible_with_printer()): a preset of a vendor applies to the printers of the vendor only
// (unless the vendor profile is of templates), then compatible_printers lists the printers, or
// compatible_printers_condition decides. A condition that cannot be evaluated is reported in
// `error`, the preset applies then (as in PrusaSlicer 2.9).
bool legacy_preset_applies(
    const std::map<std::string, std::string>& preset_values,
    const std::string& preset_vendor,
    TargetPrinter& printer,
    const std::set<std::string>& template_vendors,
    std::string& error
)
{
    if (!preset_vendor.empty() && preset_vendor != printer.vendor && template_vendors.count(preset_vendor) == 0)
        return false;
    const std::vector<std::string> compatible_printers{split_names(value_of(preset_values, "compatible_printers"))};
    const std::string condition{value_of(preset_values, "compatible_printers_condition")};
    if (compatible_printers.empty() && !condition.empty()) {
        if (!printer.config) {
            printer.config       = std::make_unique<Parser::IO::Config>(legacy_parser_config(printer.values));
            printer.extra_config = std::make_unique<Parser::IO::Config>();
            printer.extra_config->set("printer_preset", printer.name);
            if (const Parser::IO::Value* nozzles = printer.config->option("nozzle_diameter");
                nozzles != nullptr && Parser::IO::is_vector(*nozzles))
                printer.extra_config->set("num_extruders", static_cast<int>(std::get<Parser::IO::Vector>(*nozzles).size()));
        }
        try {
            return Parser::PlaceholderParser::evaluate_boolean_expression(condition, *printer.config, printer.extra_config.get());
        } catch (const std::exception& e) {
            error = e.what();
            return true;
        }
    }
    return compatible_printers.empty()
        || std::ranges::find(compatible_printers, printer.name) != compatible_printers.end();
}

// Whether a tool has the nozzle of an extruder of a 2.x printer (as load_legacy_preset_metadata()
// matches them).
bool legacy_tool_matches(const Domain::Preset::HwToolConfig& tool, const LegacyHwToolConfig& legacy_tool)
{
    const auto feature = [&](const char* key) { return tool.features.find(key); };
    if (legacy_tool.nozzle_diameter) {
        const auto it = feature("nozzle_diameter");
        if (it == tool.features.end() || !std::holds_alternative<double>(it->second)
            || std::get<double>(it->second) != *legacy_tool.nozzle_diameter)
            return false;
    }
    if (legacy_tool.nozzle_high_flow) {
        const auto it = feature("nozzle_high_flow");
        if (it == tool.features.end() || !std::holds_alternative<bool>(it->second)
            || std::get<bool>(it->second) != *legacy_tool.nozzle_high_flow)
            return false;
    }
    return true;
}

// The nozzle of an extruder of a 2.x printer that PrusaSlicer 3.0 has no tool for on the printer
// model the printer is loaded as (load_legacy_preset_metadata() refuses such a printer). Tool by
// tool, as load_legacy_preset_metadata() matches them.
std::optional<std::string> missing_nozzle(const LegacyPresetMetadata& metadata, const Domain::Preset::Bundle& bundle)
{
    const HwConfigEvaluator evaluator;
    const Domain::Preset::VendorData* vendor_data{nullptr};
    Domain::Preset::HwPrinterConfig hw_config;
    for (const Domain::Preset::VendorBundle& vendor_bundle : bundle.vendor_bundles | std::views::values)
        if (const auto* templ = vendor_bundle.vendor_data.find_printer_config_template_by_legacy_printer_model(metadata.printer_model)) {
            vendor_data = &vendor_bundle.vendor_data;
            hw_config   = evaluator.create_printer_config(*templ, *vendor_data);
            break;
        }
    if (vendor_data == nullptr)
        for (const Domain::Preset::VendorBundle& vendor_bundle : bundle.vendor_bundles | std::views::values)
            if (const auto* def = vendor_bundle.vendor_data.find_printer_config_def_by_legacy_printer_model(metadata.printer_model)) {
                vendor_data = &vendor_bundle.vendor_data;
                hw_config   = from_def(*vendor_data, *def);
                break;
            }
    if (vendor_data == nullptr || hw_config.technology != Domain::PrinterTechnology::FFF || hw_config.tools.empty())
        return std::nullopt;
    while (hw_config.tool_count > hw_config.tools.size())
        hw_config.tools.emplace_back(hw_config.tools.front());
    if (metadata.tools.size() < hw_config.tools.size())
        return std::nullopt;
    const auto defs = vendor_data->defs.find(Domain::PrinterTechnology::FFF);
    for (std::size_t i{0}; i < hw_config.tools.size(); ++i) {
        const LegacyHwToolConfig& legacy_tool{metadata.tools[i]};
        if (legacy_tool_matches(hw_config.tools[i], legacy_tool))
            continue;
        bool found{false};
        if (defs != vendor_data->defs.end())
            for (const auto& tool_def : evaluator.iterate_tools(hw_config, defs->second.tools)) {
                Domain::Preset::HwToolConfig tool{from_def(*vendor_data, tool_def)};
                if (legacy_tool_matches(tool, legacy_tool)) {
                    hw_config.tools[i] = std::move(tool);
                    found = true;
                    break;
                }
            }
        if (!found) {
            std::string nozzle{
                legacy_tool.nozzle_diameter ? fmt::format("{:g} mm", *legacy_tool.nozzle_diameter) : "of an unknown diameter"
            };
            if (legacy_tool.nozzle_high_flow.value_or(false))
                nozzle += " (high flow)";
            return "PrusaSlicer 3.0 has no nozzle " + nozzle + " for the printer model \"" + metadata.printer_model + "\".";
        }
    }
    return std::nullopt;
}

// Why a multi-material printer of PrusaSlicer 2.x used with a single material (an "MMU Single"
// printer: single_extruder_multi_material = 0 on a printer model with a feeder) is not imported:
// a printer configuration of PrusaSlicer 3.0 has no such mode (feeder.single_mode).
const std::string mmu_single_mode_reason{"PrusaSlicer 3.0 cannot create the MMU single mode of this printer yet."};

// The printer configuration of PrusaSlicer 3.0 of a printer of PrusaSlicer 2.x, as a 2.x
// configuration is loaded (load_legacy_preset_metadata()): the printer model of a vendor with the
// nozzles and the extruders of the printer. Why there is none otherwise. `mapping` gets how a
// single extruder multi-material printer is loaded with a multi-material unit (empty otherwise).
tl::expected<Domain::Preset::HwPrinterConfig, std::string> legacy_hw_config(
    const std::map<std::string, std::string>& values,
    const std::string& name,
    const Domain::Preset::Bundle& bundle,
    std::string* mapping = nullptr
)
{
    if (mapping != nullptr)
        mapping->clear();
    // The printer model and the nozzles as a 2.x configuration is loaded (--load): the typed values
    // of the keys the printer has (a missing one has no value, not the 2.9.7 default).
    Slic3rLegacy::DynamicPrintConfig config_values;
    Slic3rLegacy::ConfigSubstitutionContext substitutions{Slic3rLegacy::ForwardCompatibilitySubstitutionRule::EnableSilent};
    for (const auto& [key, value] : values) {
        try {
            config_values.set_deserialize(key, value, substitutions);
        } catch (const std::exception&) {
            // An unknown key or a value that cannot be read: it has no value.
        }
    }
    if (!config_values.has("printer_technology"))
        config_values.set_deserialize("printer_technology", "FFF", substitutions);
    LegacyPresetMetadata metadata{extract_legacy_preset_metadata(config_values)};
    metadata.printer_settings_id = name;
    if (metadata.printer_model.empty())
        return tl::unexpected{std::string{"it has no printer model (a custom printer)."}};
    const Domain::ConfigPack config{
        metadata.technology == Domain::PrinterTechnology::FFF ? Domain::ConfigPack{Domain::ConfigPackFDM{1}}
                                                              : Domain::ConfigPack{Domain::ConfigPackSLA{}}
    };
    if (metadata.technology == Domain::PrinterTechnology::FFF)
        if (std::optional<std::string> missing = missing_nozzle(metadata, bundle))
            return tl::unexpected{std::move(*missing)};
    tl::expected<Domain::Preset::SelectedPresetMetadata, IO::LegacyPresetError> loaded;
    std::optional<IO::LegacyMmuVariant> mmu_variant;
    try {
        loaded = IO::load_legacy_preset_metadata(metadata, config, bundle, &mmu_variant);
    } catch (const std::exception& e) {
        return tl::unexpected{std::string{e.what()}};
    }
    if (!loaded) {
        if (loaded.error().kind == IO::LegacyPresetError::Kind::NoPrinterProfile)
            return tl::unexpected{"PrusaSlicer 3.0 has no printer model \"" + metadata.printer_model + "\"."};
        return tl::unexpected{std::move(loaded.error().message)};
    }
    Domain::Preset::HwPrinterConfig hw_config{std::move(loaded->hw_config)};
    if (!bundle.vendor_bundles.contains(hw_config.vendor_id))
        return tl::unexpected{"PrusaSlicer 3.0 has no printer model \"" + metadata.printer_model + "\"."};
    if (!hw_config.feeders.empty() && config_values.has("single_extruder_multi_material")
        && !config_values.opt_bool("single_extruder_multi_material"))
        return tl::unexpected{mmu_single_mode_reason};
    if (const std::optional<std::string> issue = Slic3r::Biz::Config::get_hw_config_issue(hw_config))
        return tl::unexpected{*issue};
    if (mapping != nullptr && mmu_variant.has_value())
        *mapping = IO::describe_legacy_mmu_variant(metadata, *mmu_variant);
    return hw_config;
}


// The configuration of a system printer preset of PrusaSlicer 3.0 with all its tools and material
// slots: the printer preset, the print preset, and the first tool print and material presets of
// each tool and material slot.
Domain::ConfigPack printer_config(const EvaluatedPrinterPreset& printer, const EvaluatedPrintPreset& print)
{
    const Domain::Preset::HwPrinterConfig& hw_config{printer.hw_config};
    if (hw_config.technology == Domain::PrinterTechnology::SLA) {
        Domain::ConfigPackSLA pack;
        pack.sla_printer_settings = std::get<Domain::SLAPrinterSettings>(printer.preset.values);
        pack.sla_print_settings   = std::get<Domain::SLAPrintSettings>(print.preset.values);
        if (!print.materials.empty() && !print.materials.front().empty())
            pack.sla_material_settings
                = std::get<Domain::SLAMaterialSettings>(first_system(print.materials.front()).preset.values);
        return pack;
    }
    const std::size_t tool_count{std::max<std::size_t>(hw_config.tools.size(), 1)};
    Domain::ConfigPackFDM pack{static_cast<int>(tool_count)};
    pack.printer = std::get<Domain::PrinterSettings>(printer.preset.values);
    pack.print   = std::get<Domain::PrintSettings>(print.preset.values);
    pack.tool.resize(tool_count);
    for (std::size_t tool{0}; tool < tool_count; ++tool)
        if (tool < print.tools.size() && !print.tools[tool].empty())
            pack.tool[tool] = std::get<Domain::ToolPrintSettings>(first_system(print.tools[tool]).preset.values);
    const std::size_t slot_count{std::max<std::size_t>(hw_config.material_slot_count(), 1)};
    pack.filament.resize(slot_count);
    for (std::size_t slot{0}; slot < slot_count; ++slot)
        if (slot < print.materials.size() && !print.materials[slot].empty())
            pack.filament[slot] = std::get<Domain::FilamentSettings>(first_system(print.materials[slot]).preset.values);
    return pack;
}

// The tool print preset PrusaSlicer 3.0 saves from `parent` with the values of an extruder of a 2.x
// printer: an option the tool overrides gets the value of the extruder where the 2.x printer sets it
// and it differs from the value the tool has with its parent (PrusaSlicer 2.x has the retraction per
// extruder; a conversion of a single extruder puts it into the print values).
RootPresetNode tool_user_preset(
    const EvaluatedToolPrintPreset::Preset& parent,
    const Domain::ConfigBox& parent_print,
    const Domain::ConfigBox& converted_tool,
    const Domain::ConfigBox& converted_base_tool,
    const Domain::ConfigBox& converted_print,
    const std::set<std::string>& explicit_options,
    const std::string& name,
    const IO::OtherPresetValues& other_values
)
{
    EvaluatedToolPrintPreset::Preset source{parent};
    source.origin                              = Domain::Preset::PresetOrigin::User;
    source.features[IO::FEATURE_BASED_ID]      = parent.id;
    source.features[IO::FEATURE_BASED_ROOT_ID] = parent.root_id;
    source.id                                  = generate_uuid();
    source.root_id                             = generate_uuid();
    source.name                                = name;
    source.user_file.reset();
    Domain::ConfigBox& box{source.config_box()};

    std::set<std::string> items{explicit_options};
    for (const std::string& item : converted_tool.items.diff_keys(converted_base_tool.items))
        items.insert(item);
    for (const std::string& item : items)
        if (Domain::ConfigItem* target = box.items.find(item); target != nullptr && converted_tool.items.find(item) != nullptr)
            *target = converted_tool.items.opt(item);

    std::vector<std::string> overrides;
    for (const Domain::ConfigItem& item : box.overrides.all_items())
        overrides.push_back(item.name());
    for (const std::string& option : overrides) {
        if (explicit_options.count(option) == 0)
            continue;
        std::optional<Domain::ConfigItem> value{converted_tool.overrides.get(option)};
        if (!value.has_value() && converted_print.items.find(option) != nullptr)
            value = converted_print.items.opt(option);
        if (!value.has_value())
            continue;
        std::optional<Domain::ConfigItem> current{parent.config_box().overrides.get(option)};
        if (!current.has_value() && parent_print.items.find(option) != nullptr)
            current = parent_print.items.opt(option);
        if (current.has_value() && *current == *value)
            continue;
        box.overrides.set(option, value->value());
    }
    return IO::transform_for_saving(source, &parent, {}, other_values);
}

// The values a 2.x printer has per extruder where its printer configuration has fewer tools (a single
// extruder multi material printer: an extruder per filament, one tool in PrusaSlicer 3.0). The
// conversion reads a value for each of the `extruder_count` extruders of the configuration it converts
// (the 2.x printer on top of its parent: one per nozzle diameter; the first value for an extruder the
// list has no value for) and keeps that of the last extruder: where the values of the extruders
// differ, the key is approximated with the value used, not imported as it was.
void report_values_per_extruder(
    LegacyImportReport& report, const boost::property_tree::ptree& source, std::size_t tool_count, std::size_t extruder_count
)
{
    std::vector<std::string> imported;
    for (const std::string& key : report.imported_keys) {
        const std::string value{boost::trim_copy(source.get<std::string>(key, std::string{}))};
        const std::string name{legacy_key_name(key, value)};
        // The value of each extruder, as the conversion reads them.
        std::vector<std::string> values;
        if (extruder_count > std::max<std::size_t>(tool_count, 1) && !name.empty()
            && has_option(Domain::ToolPrintSettings{}, name)) {
            Slic3rLegacy::DynamicPrintConfig config;
            Slic3rLegacy::ConfigSubstitutionContext substitutions{
                Slic3rLegacy::ForwardCompatibilitySubstitutionRule::EnableSilent
            };
            try {
                config.set_deserialize(key, value, substitutions);
                if (auto* vector = dynamic_cast<Slic3rLegacy::ConfigOptionVectorBase*>(config.option(key));
                    vector != nullptr && !vector->empty()) {
                    vector->resize(extruder_count);
                    values = vector->vserialize();
                }
            } catch (const std::exception&) {
            }
        }
        if (values.empty() || std::ranges::all_of(values, [&values](const std::string& v) { return v == values.front(); })) {
            imported.push_back(key);
            continue;
        }
        report.issues.push_back(LegacyImportIssue{
            LegacyImportIssue::Kind::Approximated,
            key,
            legacy_displayed_value(key, value),
            name,
            legacy_displayed_value(key, values.back()),
            fmt::format(
                "PrusaSlicer 2.x has a value for each of its {} extruders, PrusaSlicer 3.0 one for each tool of the "
                "printer ({}): the value of the last extruder is used.",
                extruder_count,
                tool_count
            )
        });
    }
    report.imported_keys = std::move(imported);
}

struct ConvertedPrinter
{
    LegacyImportReport report;
    RootPresetNode printer;
    // Per tool, the tool print preset with the values of its extruder (named as the printer preset);
    // none for a tool whose values are those of its parent.
    std::vector<std::optional<RootPresetNode>> tools;
};

// A printer of PrusaSlicer 2.x as the presets PrusaSlicer 3.0 saves from the system printer preset of
// its printer configuration and its tool print presets, with the values of the 2.x printer converted
// on top of their configuration (as convert_preset() converts a print preset).
ConvertedPrinter convert_printer(
    const LegacyPresetSource& source,
    Domain::PrinterTechnology technology,
    const EvaluatedPrinterPreset& printer,
    const Domain::Preset::VendorInfo& vendor_info,
    const std::string& name
)
{
    const EvaluatedPrintPreset& print{first_system(printer.prints)};
    const std::string base{serialize_as_legacy_config(printer_config(printer, print), printer.hw_config)};
    LegacyConfigImport imported{import_legacy_config_ini(source.ini, technology, base)};
    const LegacyConfigImport imported_base{import_legacy_config_ini({}, technology, base)};
    for (LegacyImportIssue& issue : imported.report.issues)
        if (issue.kind == LegacyImportIssue::Kind::Invalid) {
            issue.reason = "The value cannot be read, the value of the parent preset is used.";
            issue.new_key.clear();
            issue.new_value.clear();
        }
    boost::property_tree::ptree source_tree;
    {
        std::istringstream input{source.ini};
        boost::property_tree::read_ini(input, source_tree);
    }

    ConvertedPrinter result;
    if (technology == Domain::PrinterTechnology::SLA) {
        const auto& converted = std::get<Domain::ConfigPackSLA>(imported.config);
        const auto& converted_base = std::get<Domain::ConfigPackSLA>(imported_base.config);
        report_other_settings(imported.report, {&converted.sla_printer_settings}, LegacyPresetKind::Printer, technology, source_tree);
        const std::set<std::string> explicit_options{explicit_options_of(imported.report, technology, source_tree)};
        result.printer = user_preset(
            printer.preset, converted.sla_printer_settings, converted_base.sla_printer_settings, explicit_options, name, {}
        );
        result.report = std::move(imported.report);
        return result;
    }

    const auto& converted = std::get<Domain::ConfigPackFDM>(imported.config);
    const auto& converted_base = std::get<Domain::ConfigPackFDM>(imported_base.config);
    std::vector<const Domain::ConfigBox*> boxes{&converted.printer};
    if (!converted.tool.empty())
        boxes.push_back(&converted.tool.front());
    report_other_settings(imported.report, boxes, LegacyPresetKind::Printer, technology, source_tree);
    report_values_per_extruder(imported.report, source_tree, printer.hw_config.tools.size(), converted.tool.size());
    const std::set<std::string> explicit_options{explicit_options_of(imported.report, technology, source_tree)};
    result.printer = user_preset(printer.preset, converted.printer, converted_base.printer, explicit_options, name, {});

    const Biz::Expr::ValueMap values{
        other_preset_values(vendor_info, printer.preset.features, &print.preset.features, &print.preset.config_box())
    };
    for (std::size_t tool{0}; tool < printer.hw_config.tools.size(); ++tool) {
        if (tool >= print.tools.size() || print.tools[tool].empty() || converted.tool.empty()) {
            result.tools.emplace_back();
            continue;
        }
        const std::size_t extruder{std::min(tool, converted.tool.size() - 1)};
        RootPresetNode node{tool_user_preset(
            first_system(print.tools[tool]).preset,
            print.preset.config_box(),
            converted.tool[extruder],
            converted_base.tool[std::min(extruder, converted_base.tool.size() - 1)],
            converted.print,
            explicit_options,
            name,
            IO::OtherPresetValues{values, values}
        )};
        if (node.variants.front().values.empty())
            result.tools.emplace_back();
        else
            result.tools.emplace_back(std::move(node));
    }
    result.report = std::move(imported.report);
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

const LegacySystemPresets::Preset* LegacySystemPresets::find(LegacyPresetKind kind, const std::string& name) const
{
    if (const auto it = presets.find({kind, name}); it != presets.end())
        return &it->second;
    if (const auto renamed_it = renamed.find({kind, name}); renamed_it != renamed.end())
        if (const auto it = presets.find({kind, renamed_it->second}); it != presets.end())
            return &it->second;
    return nullptr;
}

LegacySystemPresets read_legacy_system_presets(const fs::path& data_dir)
{
    LegacySystemPresets result;
    boost::system::error_code error;
    std::vector<fs::path> files;
    const fs::path vendor_dir{data_dir / "vendor"};
    if (fs::is_directory(vendor_dir, error)) {
        for (fs::directory_iterator it{vendor_dir, error}; !error && it != fs::directory_iterator{}; it.increment(error))
            if (fs::is_regular_file(it->path(), error) && boost::iequals(it->path().extension().string(), ".ini"))
                files.push_back(it->path());
        if (error)
            result.errors.push_back("Cannot read " + vendor_dir.string() + ": " + error.message());
    }
    std::sort(files.begin(), files.end());

    using Key = std::pair<LegacyPresetKind, std::string>;
    // The system printers of each vendor, in the order of their sections.
    std::vector<std::pair<std::string, std::vector<std::string>>> printers;
    for (const fs::path& file : files) {
        std::vector<IniSection> sections;
        try {
            sections = read_ini_sections(read_text_file(file));
        } catch (const std::exception& e) {
            result.errors.push_back(e.what());
            continue;
        }
        const std::string vendor{file.stem().string()};
        std::map<Key, const IniSection*> by_name;
        std::vector<Key> order;
        for (const IniSection& section : sections)
            if (section.header == "vendor" && value_of(section.values, "templates_profile") == "1")
                result.template_vendors.insert(vendor);
        const bool templates{result.template_vendors.contains(vendor)};
        for (const IniSection& section : sections) {
            if (section.header == "vendor")
                continue;
            const std::size_t colon{section.header.find(':')};
            if (colon == std::string::npos || colon + 1 == section.header.size())
                continue;
            const std::optional<LegacyPresetKind> kind{preset_kind_of_section(section.header.substr(0, colon))};
            if (!kind.has_value())
                continue;
            const Key key{*kind, section.header.substr(colon + 1)};
            if (by_name.emplace(key, &section).second)
                order.push_back(key);
        }
        // The values of the presets with those they inherit (flatten_configbundle_hierarchy() of
        // PrusaSlicer 2.x): of the parents in their order, a later one wins, then the own ones.
        std::map<Key, std::map<std::string, std::string>> flattened;
        std::set<Key> in_progress;
        const std::function<const std::map<std::string, std::string>&(const Key&)> flatten =
            [&](const Key& key) -> const std::map<std::string, std::string>& {
            if (const auto it = flattened.find(key); it != flattened.end())
                return it->second;
            static const std::map<std::string, std::string> none;
            if (!in_progress.insert(key).second)
                return none; // An inheritance cycle.
            const IniSection& section{*by_name.at(key)};
            std::map<std::string, std::string> values;
            for (const std::string& parent : split_names(value_of(section.values, "inherits")))
                if (by_name.contains({key.first, parent}))
                    for (const auto& [name, value] : flatten({key.first, parent}))
                        values[name] = value;
            for (const auto& [name, value] : section.values)
                if (name != "inherits" && name != "renamed_from")
                    values[name] = value;
            in_progress.erase(key);
            return flattened.emplace(key, std::move(values)).first->second;
        };
        std::vector<std::string> vendor_printers;
        for (const Key& key : order) {
            if (key.second.starts_with("*"))
                continue;
            // PrusaSlicer 2.x names a filament of a vendor profile of templates with the suffix
            // " @Template" (PresetBundle::load_configbundle()); a preset saved from it inherits that name.
            const std::string name{
                templates && key.first == LegacyPresetKind::Filament ? key.second + " @Template" : key.second
            };
            LegacySystemPresets::Preset preset{.kind = key.first, .name = name, .vendor = vendor, .values = flatten(key)};
            if (!result.presets.emplace(Key{key.first, name}, std::move(preset)).second)
                continue; // The name is taken by a vendor profile before.
            for (const std::string& old_name : split_names(value_of(by_name.at(key)->values, "renamed_from")))
                result.renamed.emplace(Key{key.first, old_name}, name);
            if (key.first == LegacyPresetKind::Printer)
                vendor_printers.push_back(key.second);
        }
        printers.emplace_back(vendor, std::move(vendor_printers));
    }

    // The installed printer models and variants, and the selected printer (AppConfig of 2.x).
    std::map<std::string, std::map<std::string, std::set<std::string>>> installed;
    std::string selected_printer;
    const fs::path app_config{data_dir / "PrusaSlicer.ini"};
    if (fs::is_regular_file(app_config, error)) {
        try {
            for (const IniSection& section : read_ini_sections(read_text_file(app_config))) {
                if (section.header.starts_with("vendor:")) {
                    auto& models = installed[section.header.substr(std::string_view{"vendor:"}.size())];
                    for (const auto& [key, value] : section.values)
                        if (key.starts_with("model:"))
                            for (const std::string& variant : split_names(value))
                                models[key.substr(std::string_view{"model:"}.size())].insert(variant);
                } else if (section.header == "presets") {
                    selected_printer = value_of(section.values, "printer");
                }
            }
        } catch (const std::exception& e) {
            result.errors.push_back(e.what());
        }
    }
    for (const auto& [vendor, names] : printers)
        for (const std::string& name : names) {
            const auto& values = result.presets.at({LegacyPresetKind::Printer, name}).values;
            const auto models = installed.find(vendor);
            if (models == installed.end())
                continue;
            const auto variants = models->second.find(value_of(values, "printer_model"));
            if (variants != models->second.end() && variants->second.count(value_of(values, "printer_variant")) > 0)
                result.installed_printers.push_back(name);
        }
    if (!selected_printer.empty() && result.presets.contains({LegacyPresetKind::Printer, selected_printer})
        && std::ranges::find(result.installed_printers, selected_printer) == result.installed_printers.end())
        result.installed_printers.push_back(selected_printer);
    return result;
}

namespace {

// The plan of an import, made source by source.
class ImportPlanner
{
public:
    ImportPlanner(
        const std::vector<LegacyPresetSource>& sources,
        const Domain::Preset::Bundle& bundle,
        const LegacySystemPresets& system_presets,
        const std::vector<std::string>& physical_printer_names
    )
        : m_sources{sources}, m_bundle{bundle}, m_system{system_presets}, m_parents{bundle}
    {
        m_plan.entries.resize(sources.size());
        for (const std::string& name : physical_printer_names)
            m_physical_printer_names.insert(lower(name));
    }

    LegacyPresetImportPlan plan()
    {
        // The printers first: the presets are imported for them.
        std::vector<std::size_t> printer_sources;
        for (std::size_t i{0}; i < m_sources.size(); ++i)
            if (m_sources[i].kind == LegacyPresetKind::Printer)
                printer_sources.push_back(i);
        make_targets(printer_sources);
        for (std::size_t i{0}; i < printer_sources.size(); ++i)
            plan_printer(printer_sources[i], m_printer_targets[i]);
        for (std::size_t i{0}; i < m_sources.size(); ++i)
            if (m_sources[i].kind != LegacyPresetKind::Printer)
                plan_preset(i);
        return std::move(m_plan);
    }

private:
    LegacyPresetImportEntry& start_entry(std::size_t index)
    {
        const LegacyPresetSource& source{m_sources[index]};
        LegacyPresetImportEntry& entry{m_plan.entries[index]};
        entry = LegacyPresetImportEntry{.kind = source.kind, .name = source.name, .origin = source.origin};
        return entry;
    }

    static void skip(LegacyPresetImportEntry& entry, std::string reason)
    {
        entry.outcome = Outcome::Skipped;
        entry.reason  = std::move(reason);
    }

    // Whether a user preset has the name of a system preset of the vendor profiles of its kind; skips
    // it then. PrusaSlicer 2.9 loads the system presets first and ignores a user preset file of the name
    // of a loaded preset (PresetCollection::load_presets()).
    bool has_system_name(std::size_t index)
    {
        const LegacyPresetSource& source{m_sources[index]};
        if (!m_system.presets.contains({source.kind, source.name}))
            return false;
        skip(
            m_plan.entries[index],
            source.kind == LegacyPresetKind::Printer
                ? std::string{"A system printer of PrusaSlicer 2.x has the same name; PrusaSlicer 2.x uses the system printer."}
                : "A system " + to_string(source.kind) + " preset of PrusaSlicer 2.x has the same name; PrusaSlicer 2.x uses "
                  "the system preset."
        );
        return true;
    }

    // Reads a source; skips it and returns false when it cannot be imported as a preset of 2.x.
    bool read(std::size_t index, boost::property_tree::ptree& tree)
    {
        const LegacyPresetSource& source{m_sources[index]};
        LegacyPresetImportEntry& entry{m_plan.entries[index]};
        if (!source.error.empty()) {
            skip(entry, "The preset cannot be read: " + source.error);
            return false;
        }
        try {
            std::istringstream input{source.ini};
            boost::property_tree::read_ini(input, tree);
        } catch (const std::exception& e) {
            skip(entry, std::string{"The preset cannot be read: "} + e.what());
            return false;
        }
        if (is_written_by_prusaslicer_3(source.ini)) {
            skip(entry, "It was written by PrusaSlicer 3.0, not a preset of PrusaSlicer 2.x.");
            return false;
        }
        return true;
    }

    // The printers the presets may be for: the printers of the sources (one per source, in
    // m_printer_targets, also those that cannot be read), then the installed system printers.
    void make_targets(const std::vector<std::size_t>& printer_sources)
    {
        for (const std::size_t index : printer_sources) {
            const LegacyPresetSource& source{m_sources[index]};
            m_targets.push_back(TargetPrinter{.name = source.name, .imported = true});
            m_printer_targets.push_back(m_targets.size() - 1);
            TargetPrinter& target{m_targets.back()};
            boost::property_tree::ptree tree;
            start_entry(index);
            // PrusaSlicer 2.x does not load it: it is no printer there (no values, not a target).
            if (has_system_name(index)) {
                target.why_not = m_plan.entries[index].reason;
                continue;
            }
            if (!read(index, tree)) {
                target.why_not = m_plan.entries[index].reason;
                continue;
            }
            const std::map<std::string, std::string> own{values_of(tree)};
            if (const LegacySystemPresets::Preset* parent =
                    m_system.find(LegacyPresetKind::Printer, value_of(own, "inherits")))
            {
                target.vendor = parent->vendor;
                target.values = parent->values;
            }
            for (const auto& [key, value] : own)
                target.values[key] = value;
            make_hw_config(target);
            if (target.hw_config.has_value()) {
                // The configuration has the name of the printer.
                if (const std::string name{valid_preset_name(source.name)}; !name.empty())
                    target.hw_config->name = name;
            }
        }
        for (const std::string& name : m_system.installed_printers) {
            const LegacySystemPresets::Preset& preset{*m_system.find(LegacyPresetKind::Printer, name)};
            m_targets.push_back(TargetPrinter{.name = name, .vendor = preset.vendor, .values = preset.values});
            make_hw_config(m_targets.back());
        }
        // The printer configurations the user has already are used instead of new ones.
        for (TargetPrinter& target : m_targets) {
            if (!target.hw_config.has_value())
                continue;
            for (const auto& [id, hw_config] : m_bundle.printer_configs)
                if (hw_config.vendor_id == target.hw_config->vendor_id && hw_config.has_same_values(*target.hw_config)) {
                    target.hw_config = hw_config;
                    break;
                }
        }
        std::vector<const Domain::Preset::HwPrinterConfig*> configs;
        for (const TargetPrinter& target : m_targets)
            if (target.hw_config.has_value())
                configs.push_back(&*target.hw_config);
        const auto evaluated = m_parents.evaluate(configs);
        std::size_t next{0};
        for (TargetPrinter& target : m_targets) {
            if (!target.hw_config.has_value())
                continue;
            target.evaluated = evaluated[next++];
            if (printable_system_printer(*target.evaluated) == nullptr) {
                target.why_not = "PrusaSlicer 3.0 offers no system printer preset with print presets for its "
                                 "printer configuration \"" + target.hw_config->name + "\".";
                target.hw_config.reset();
                target.evaluated = nullptr;
            }
        }
    }

    void make_hw_config(TargetPrinter& target) { make_hw_config(target, m_bundle); }

    // Of the vendors of `bundle` only.
    void make_hw_config(TargetPrinter& target, const Domain::Preset::Bundle& bundle)
    {
        target.technology = technology_of(target.values);
        tl::expected<Domain::Preset::HwPrinterConfig, std::string> hw_config{
            legacy_hw_config(target.values, target.name, bundle, &target.mmu_mapping)
        };
        if (hw_config)
            target.hw_config = std::move(*hw_config);
        else if (hw_config.error() == mmu_single_mode_reason)
            target.why_not = hw_config.error();
        else
            target.why_not = "PrusaSlicer 3.0 cannot create this printer yet: " + hw_config.error();
    }

    // A name for a preset of the kind in the vendor bundle: the 2.x name, numbered when a preset of
    // the kind has it (or a preset planned before). Empty when it cannot be a name; `reasons` get
    // why the name differs.
    std::string unique_name(
        const std::string& legacy_name, const std::string& vendor_id, PresetKind kind, std::vector<std::string>& reasons
    )
    {
        const std::string base{valid_preset_name(legacy_name)};
        if (base.empty())
            return {};
        std::set<std::string> taken{m_planned_names[{vendor_id, kind}]};
        const auto& vendor_names = m_bundle.vendor_bundles.at(vendor_id).preset_names;
        if (const auto names = vendor_names.find(kind); names != vendor_names.end())
            for (const Domain::Preset::PresetName& name : names->second)
                taken.insert(lower(name.name));
        const auto is_taken = [&taken](const std::string& name) {
            return taken.count(lower(std::string{Domain::Preset::short_name(name)})) > 0;
        };
        std::string name{name_with_suffix(base, {}, kind)};
        for (int number{2}; !name.empty() && is_taken(name); ++number)
            name = name_with_suffix(base, fmt::format(" ({})", number), kind);
        if (name.empty())
            return {};
        if (base != legacy_name)
            reasons.push_back("A preset name cannot have the characters <>[]:/\\|?*\"@ or control characters.");
        if (name.size() < base.size() || !name.starts_with(base))
            reasons.push_back("The name is shortened, as its file name would be too long.");
        if (name != base && is_taken(name_with_suffix(base, {}, kind)))
            reasons.push_back("A preset named \"" + name_with_suffix(base, {}, kind) + "\" exists already.");
        return name;
    }

    void reserve_name(const std::string& vendor_id, PresetKind kind, const std::string& name)
    {
        m_planned_names[{vendor_id, kind}].insert(lower(std::string{Domain::Preset::short_name(name)}));
    }

    void add_preset(
        std::size_t entry,
        const std::string& name,
        RootPresetNode preset,
        const std::string& vendor_id,
        std::optional<std::size_t> printer_config = std::nullopt
    )
    {
        m_plan.presets.push_back(LegacyPresetImportPlan::Preset{
            .entry          = entry,
            .name           = name,
            .preset         = std::move(preset),
            .vendor_id      = vendor_id,
            .repo_id        = m_bundle.vendor_bundles.at(vendor_id).vendor_data.info.repo_id,
            .printer_config = printer_config,
        });
    }

    void plan_printer(std::size_t index, std::size_t target_index)
    {
        const LegacyPresetSource& source{m_sources[index]};
        LegacyPresetImportEntry& entry{m_plan.entries[index]};
        if (entry.outcome == Outcome::Skipped && !entry.reason.empty())
            return; // It cannot be read.
        TargetPrinter& target{m_targets[target_index]};
        if (!target.hw_config.has_value()) {
            skip(entry, target.why_not);
            return;
        }
        const Domain::Preset::HwPrinterConfig& hw_config{*target.hw_config};
        const EvaluatedPrinterPreset& printer{*printable_system_printer(*target.evaluated)};
        const std::string& vendor_id{hw_config.vendor_id};
        const PresetKind kind{Domain::Preset::printer_kind(hw_config.technology)};
        std::vector<std::string> reasons;
        if (!target.mmu_mapping.empty())
            reasons.push_back(target.mmu_mapping);
        const std::string name{unique_name(source.name, vendor_id, kind, reasons)};
        if (name.empty()) {
            skip(entry, "Its name cannot be the name of a preset of PrusaSlicer 3.0.");
            target.why_not = entry.reason;
            target.hw_config.reset();
            return;
        }
        ConvertedPrinter converted;
        try {
            converted = convert_printer(
                source, hw_config.technology, printer, m_bundle.vendor_bundles.at(vendor_id).vendor_data.info, name
            );
        } catch (const std::exception& e) {
            skip(entry, std::string{"The printer cannot be imported: "} + e.what());
            target.why_not = entry.reason;
            target.hw_config.reset();
            return;
        }
        entry.values      = std::move(converted.report);
        entry.new_name    = name;
        entry.parent_name = printer.preset.name;
        entry.outcome     = name == source.name ? Outcome::Imported : Outcome::Renamed;
        reserve_name(vendor_id, kind, name);
        add_preset(index, name, std::move(converted.printer), vendor_id);

        // A tool print preset per tool whose values differ from its parent, one for the tools of
        // the same values.
        std::vector<std::pair<std::size_t, RootPresetNode>> tools;
        for (std::size_t tool{0}; tool < converted.tools.size(); ++tool) {
            if (!converted.tools[tool].has_value())
                continue;
            const PresetNode& node{converted.tools[tool]->variants.front()};
            const bool same{std::ranges::any_of(tools, [&node](const auto& other) {
                const PresetNode& other_node{other.second.variants.front()};
                return other_node.values == node.values && other_node.unconditional_inherits == node.unconditional_inherits;
            })};
            if (!same)
                tools.emplace_back(tool, std::move(*converted.tools[tool]));
        }
        const PresetKind tool_kind{Domain::Preset::tool_print_kind(hw_config.technology)};
        std::vector<std::string> tool_names;
        for (auto& [tool, preset] : tools) {
            std::vector<std::string> tool_reasons;
            const std::string legacy_tool_name{tools.size() == 1 ? name : fmt::format("{} T{}", name, tool + 1)};
            const std::string tool_name{unique_name(legacy_tool_name, vendor_id, tool_kind, tool_reasons)};
            if (tool_name.empty())
                continue;
            preset.variants.front().name = tool_name;
            reserve_name(vendor_id, tool_kind, tool_name);
            tool_names.push_back("\"" + tool_name + "\"");
            add_preset(index, tool_name, std::move(preset), vendor_id);
        }
        if (!tool_names.empty())
            reasons.push_back(
                "The values of its extruders that differ from the tool print presets of PrusaSlicer 3.0 are "
                "imported as the tool print preset" + std::string{tool_names.size() > 1 ? "s " : " "}
                + boost::join(tool_names, ", ") + "."
            );

        // Its printer configuration, unless the user has it already (or another printer of the
        // import).
        const bool existing{m_bundle.printer_configs.contains(hw_config.id)};
        const auto planned = std::ranges::find_if(m_plan.printer_configs, [&hw_config](const auto& config) {
            return config.hw_config.id == hw_config.id
                || (config.hw_config.vendor_id == hw_config.vendor_id && config.hw_config.has_same_values(hw_config));
        });
        if (existing) {
            reasons.push_back("Its printer configuration \"" + hw_config.name + "\" exists already.");
        } else if (planned != m_plan.printer_configs.end()) {
            reasons.push_back(
                "Its printer configuration is \"" + planned->hw_config.name + "\" of the printer \""
                + m_plan.entries.at(planned->entry).name + "\"."
            );
            target.planned_config = static_cast<std::size_t>(planned - m_plan.printer_configs.begin());
        } else {
            reasons.push_back("It is added as the printer configuration \"" + hw_config.name + "\".");
            m_plan.printer_configs.push_back(LegacyPresetImportPlan::PrinterConfig{index, hw_config});
            target.planned_config = m_plan.printer_configs.size() - 1;
        }
        // Its presets are for that configuration (one shared with another printer of the import too).
        for (LegacyPresetImportPlan::Preset& preset : m_plan.presets)
            if (preset.entry == index)
                preset.printer_config = target.planned_config;
        entry.reason = boost::join(reasons, " ");
    }

    void plan_preset(std::size_t index)
    {
        const LegacyPresetSource& source{m_sources[index]};
        LegacyPresetImportEntry& entry{start_entry(index)};
        switch (source.kind) {
        case LegacyPresetKind::NotAPreset:
            skip(entry, "Not a preset: it describes the vendor profiles or the selected presets of PrusaSlicer 2.x.");
            return;
        case LegacyPresetKind::PhysicalPrinter: plan_physical_printer(index); return;
        default: break;
        }
        if (has_system_name(index))
            return;
        boost::property_tree::ptree tree;
        if (!read(index, tree))
            return;
        entry.compatibility = compatibility_of(tree);
        const std::string inherits{boost::trim_copy(tree.get<std::string>("inherits", std::string{}))};
        entry.parent_name = inherits;
        if (inherits.empty()) {
            skip(
                entry,
                "It does not inherit a system preset. Only presets based on a system preset of "
                "PrusaSlicer 3.0 are imported."
            );
            return;
        }

        // The printers of the import it applies to in PrusaSlicer 2.x.
        const std::map<std::string, std::string> own{values_of(tree)};
        const LegacySystemPresets::Preset* legacy_parent{m_system.find(source.kind, inherits)};
        Applied applied{applied_to(source.kind, own, legacy_parent)};
        // Skipped only when it depends on printers PrusaSlicer 3.0 cannot create alone: its list of
        // printers names only such printers. A condition admits printers that are not in the import
        // (a config bundle has no system printers), so it is not enough.
        if (applied.listed_only_not_creatable) {
            skip(
                entry,
                "In PrusaSlicer 2.x it applies only to printers that PrusaSlicer 3.0 cannot create yet: "
                    + quoted_names(applied.not_creatable) + "."
            );
            return;
        }

        const PresetKind kind{preset_kind_of(source.kind)};
        std::vector<std::string> reasons;
        std::optional<EvaluatedParent> parent;
        std::optional<std::size_t> printer_config;
        if (const EvaluatedParent* same_name{m_parents.has_name(kind, inherits) ? m_parents.find(kind, inherits) : nullptr}) {
            parent              = *same_name;
            entry.parent_match  = LegacyPresetImportEntry::ParentMatch::SameName;
        } else {
            std::string reason;
            parent = renamed_parent(source, kind, inherits, legacy_parent != nullptr, applied, entry, reason, printer_config);
            if (!parent.has_value()) {
                if (reason.empty() && m_parents.has_node_name(kind, inherits))
                    reason = "PrusaSlicer 3.0 has a preset named \"" + inherits
                        + "\", but offers it on none of its printer models: it has no parent to inherit.";
                if (reason.empty())
                    reason = "Its parent preset \"" + inherits + "\" has no counterpart in PrusaSlicer 3.0.";
                skip(entry, reason);
                return;
            }
            reasons.push_back(reason);
            // On another preset than its 2.x parent (the default of the printer), the values it has in
            // PrusaSlicer 2.x, not those of that preset. A parent of the name without the suffix is
            // the same preset, renamed: it gives the values the preset does not set, as of the same name.
            if (entry.parent_match == LegacyPresetImportEntry::ParentMatch::PrinterDefault)
                reasons.push_back(
                    legacy_parent != nullptr
                        ? "The values it does not set are those of \"" + inherits + "\" in PrusaSlicer 2.x."
                        : "The values it does not set are the defaults of PrusaSlicer 2.9.7 (the config bundle has "
                          "no values of \"" + inherits + "\")."
                );
        }

        std::vector<std::string> name_reasons;
        const std::string name{unique_name(source.name, parent->vendor_id, kind, name_reasons)};
        if (name.empty()) {
            const std::string reason{
                valid_preset_name(source.name).empty() ? "Its name cannot be the name of a preset of PrusaSlicer 3.0."
                                                       : "Its name is too long for a file name."
            };
            entry.parent_match = LegacyPresetImportEntry::ParentMatch::None;
            skip(entry, reason);
            return;
        }
        reasons.insert(reasons.begin(), name_reasons.begin(), name_reasons.end());

        ConvertedPreset converted;
        try {
            converted = convert_preset(
                source,
                *parent,
                name,
                entry.parent_match != LegacyPresetImportEntry::ParentMatch::PrinterDefault
                    ? std::nullopt
                    : std::optional<LegacyValues>{LegacyValues{&own, legacy_parent != nullptr ? &legacy_parent->values : nullptr}}
            );
        } catch (const std::exception& e) {
            entry.parent_match = LegacyPresetImportEntry::ParentMatch::None;
            skip(entry, std::string{"The preset cannot be imported: "} + e.what());
            return;
        }
        entry.values      = std::move(converted.report);
        entry.outcome     = name != source.name ? Outcome::Renamed : Outcome::Imported;
        entry.reason      = boost::join(reasons, " ");
        entry.new_name    = name;
        entry.parent_name = parent->material != nullptr ? parent->material->name : parent->print->preset.name;
        reserve_name(parent->vendor_id, kind, name);
        add_preset(index, name, std::move(converted.preset), parent->vendor_id, printer_config);
    }

    // A printer configuration for a physical printer: of the user, or of the plan.
    struct LinkedConfig
    {
        Domain::Preset::HwPrinterConfig hw_config;
        std::optional<std::size_t> planned;
        // How it is found, for the report.
        std::string reason;
    };

    // The printer configuration of a system printer for a physical printer: the one of the user with
    // the same values, and usable as the installed system printers are (make_targets()): PrusaSlicer
    // 3.0 offers printer presets with print presets for it.
    void make_system_hw_config(TargetPrinter& target, const Domain::Preset::Bundle* vendor_bundle = nullptr)
    {
        make_hw_config(target, vendor_bundle != nullptr ? *vendor_bundle : m_bundle);
        if (!target.hw_config.has_value())
            return;
        for (const auto& [id, hw_config] : m_bundle.printer_configs)
            if (hw_config.vendor_id == target.hw_config->vendor_id && hw_config.has_same_values(*target.hw_config)) {
                target.hw_config = hw_config;
                break;
            }
        target.evaluated = m_parents.evaluate({&*target.hw_config}).front();
        if (printable_system_printer(*target.evaluated) == nullptr) {
            target.why_not = "PrusaSlicer 3.0 offers no system printer preset with print presets for its printer "
                             "configuration \"" + target.hw_config->name + "\".";
            target.hw_config.reset();
            target.evaluated = nullptr;
        }
    }

    // The printer configuration of a printer a physical printer lists, by its 2.x name: of a printer
    // of the import (an imported one, or an installed system printer), or of a system printer of the
    // vendor profiles. Its configuration is added to the plan for `entry` when neither the user nor
    // the plan has it. Nothing when PrusaSlicer 3.0 cannot create it; `why_not` says why.
    std::optional<LinkedConfig> linked_config(const std::string& name, std::size_t entry, std::string& why_not)
    {
        // A user printer of the name of a system printer has no values: PrusaSlicer 2.x uses the
        // system printer.
        TargetPrinter* target{nullptr};
        for (TargetPrinter& t : m_targets)
            if (t.name == name && !t.values.empty()) {
                target = &t;
                break;
            }
        if (target == nullptr) {
            if (const LegacySystemPresets::Preset* preset = m_system.find(LegacyPresetKind::Printer, name)) {
                auto [it, added] = m_system_printers.try_emplace(preset->name);
                if (added) {
                    it->second = TargetPrinter{.name = preset->name, .vendor = preset->vendor, .values = preset->values};
                    make_system_hw_config(it->second);
                }
                target = &it->second;
            }
        }
        // A system printer the import has no values of (a config bundle): by its 2.9 name exactly.
        std::string identified;
        if (target == nullptr) {
            if (!m_stock_printers.has_value())
                m_stock_printers = legacy_stock_printers(m_bundle);
            const auto stock = std::ranges::find_if(*m_stock_printers, [&name](const LegacyStockPrinter& p) { return p.name == name; });
            if (stock != m_stock_printers->end()) {
                auto [it, added] = m_system_printers.try_emplace(name);
                if (added) {
                    std::map<std::string, std::string> values{
                        {"printer_model", stock->printer_model},
                        {"printer_technology", stock->technology == Domain::PrinterTechnology::SLA ? "SLA" : "FFF"},
                    };
                    if (stock->nozzle_diameter.has_value()) {
                        values["nozzle_diameter"] = boost::join(
                            std::vector<std::string>(stock->tool_count, fmt::format("{:g}", *stock->nozzle_diameter)), ","
                        );
                        values["nozzle_high_flow"] = boost::join(
                            std::vector<std::string>(stock->tool_count, stock->nozzle_high_flow ? "1" : "0"), ","
                        );
                    }
                    // A multi-material printer used with a single material ("... MMU2S Single"),
                    // which legacy_hw_config() does not create.
                    if (stock->single_mode)
                        values["single_extruder_multi_material"] = "0";
                    it->second = TargetPrinter{.name = name, .values = std::move(values)};
                    // The printer model of the vendor of the name, also when another vendor has a
                    // printer model of the same 2.x name.
                    const auto declares = [&stock](const Domain::Preset::VendorBundle& vendor_bundle) {
                        return vendor_bundle.vendor_data.find_printer_config_template_by_legacy_printer_model(stock->printer_model)
                            != nullptr
                            || vendor_bundle.vendor_data.find_printer_config_def_by_legacy_printer_model(stock->printer_model)
                            != nullptr;
                    };
                    const bool shared{std::ranges::any_of(m_bundle.vendor_bundles, [&](const auto& item) {
                        return item.first != stock->vendor_id && declares(item.second);
                    })};
                    std::optional<Domain::Preset::Bundle> vendor_only;
                    if (shared) {
                        vendor_only.emplace();
                        vendor_only->vendor_bundles.emplace(stock->vendor_id, m_bundle.vendor_bundles.at(stock->vendor_id));
                    }
                    make_system_hw_config(it->second, vendor_only.has_value() ? &*vendor_only : nullptr);
                }
                target = &it->second;
                identified = "Its printer \"" + name + "\" is identified by its name of PrusaSlicer 2.x as the printer model \""
                    + stock->printer_model + "\""
                    + (stock->nozzle_diameter.has_value()
                           ? fmt::format(" with a {}{:g} mm nozzle", stock->nozzle_high_flow ? "high flow " : "", *stock->nozzle_diameter)
                           : std::string{})
                    + ".";
            }
        }
        if (target == nullptr) {
            // A config bundle of PrusaSlicer 2.x has the user printers only: a physical printer of a
            // system printer names a printer it does not have.
            why_not = "\"" + name + "\": "
                + (m_system.empty() ? std::string{"the config bundle has no printer of the name: a config bundle of "
                                                  "PrusaSlicer 2.x has no system printers, so which printer it is cannot be "
                                                  "determined. Import the data directory of PrusaSlicer 2.x instead."}
                                    : std::string{"the import has no printer of the name."});
            return std::nullopt;
        }
        if (!target->hw_config.has_value()) {
            why_not = "\"" + name + "\": " + target->why_not;
            return std::nullopt;
        }
        const Domain::Preset::HwPrinterConfig& hw_config{*target->hw_config};
        // A printer configuration of the plan, by the entry it is added for.
        const auto identified_first = [&identified](std::string reason) {
            return identified.empty() ? reason : identified + " " + reason;
        };
        const auto of_plan = [this](const LegacyPresetImportPlan::PrinterConfig& planned) {
            const LegacyPresetImportEntry& added_for{m_plan.entries.at(planned.entry)};
            return "Its printer configuration is \"" + planned.hw_config.name + "\" "
                + (added_for.kind == LegacyPresetKind::Printer
                       ? "of the printer \"" + added_for.name + "\" of the import."
                       : "added for the physical printer \"" + added_for.name + "\".");
        };
        if (target->planned_config.has_value()) {
            const auto& planned = m_plan.printer_configs.at(*target->planned_config);
            return LinkedConfig{planned.hw_config, target->planned_config, identified_first(of_plan(planned))};
        }
        if (m_bundle.printer_configs.contains(hw_config.id))
            return LinkedConfig{hw_config, std::nullopt, identified_first(
                "Its printer configuration \"" + hw_config.name + "\" of the printer \"" + name + "\" exists already.")};
        const auto planned = std::ranges::find_if(m_plan.printer_configs, [&hw_config](const auto& config) {
            return config.hw_config.id == hw_config.id
                || (config.hw_config.vendor_id == hw_config.vendor_id && config.hw_config.has_same_values(hw_config));
        });
        if (planned != m_plan.printer_configs.end()) {
            target->planned_config = static_cast<std::size_t>(planned - m_plan.printer_configs.begin());
            return LinkedConfig{planned->hw_config, target->planned_config, identified_first(of_plan(*planned))};
        }
        m_plan.printer_configs.push_back(LegacyPresetImportPlan::PrinterConfig{entry, hw_config});
        target->planned_config = m_plan.printer_configs.size() - 1;
        return LinkedConfig{hw_config, target->planned_config, identified_first(
            "The printer configuration \"" + hw_config.name + "\" of the system printer \"" + name + "\" is added for it.")};
    }

    // A physical printer of PrusaSlicer 2.x as a physical printer of PrusaSlicer 3.0, for the first
    // printer it lists that PrusaSlicer 3.0 can create.
    void plan_physical_printer(std::size_t index)
    {
        const LegacyPresetSource& source{m_sources[index]};
        LegacyPresetImportEntry& entry{m_plan.entries[index]};
        boost::property_tree::ptree tree;
        if (!read(index, tree))
            return;
        const std::map<std::string, std::string> values{values_of(tree)};
        LegacyImportReport& report{entry.values};
        const auto issue = [&report](LegacyImportIssue::Kind kind, const std::string& key, const std::string& value, std::string reason) {
            report.issues.push_back(LegacyImportIssue{kind, key, legacy_displayed_value(key, value), {}, {}, std::move(reason)});
        };

        // The values as PrusaSlicer 2.9 reads them (PrintConfigDef::handle_legacy()): the keys
        // octoprint_host, octoprint_cafile and octoprint_apikey are the print host keys, preset_name
        // is preset_names (a list) of an older PrusaSlicer.
        static const std::set<std::string> host_keys{
            "host_type", "print_host", "printhost_apikey", "printhost_cafile", "printhost_port",
            "printhost_authorization_type", "printhost_user", "printhost_password", "printhost_ssl_ignore_revoke",
        };
        Slic3rLegacy::DynamicPrintConfig config;
        // The key of the file each value of `config` is read from.
        std::map<std::string, std::string> read_from;
        std::optional<std::vector<std::string>> preset_names;
        std::optional<std::vector<std::string>> preset_name;
        const auto normalized = [](const std::string& key) {
            std::string opt_key{key};
            std::string value;
            Slic3rLegacy::PrintConfigDef::handle_legacy(opt_key, value);
            return opt_key;
        };
        // The keys of an older PrusaSlicer first: the key of PrusaSlicer 2.9 wins when a file has both.
        std::vector<std::pair<std::string, std::string>> ordered;
        for (const auto& item : values)
            if (normalized(item.first) != item.first)
                ordered.push_back(item);
        for (const auto& item : values)
            if (normalized(item.first) == item.first)
                ordered.push_back(item);
        for (const auto& [key, value] : ordered) {
            const std::string opt_key{normalized(key)};
            if (key == "printer_technology") {
                report.preset_keys.push_back(key);
                continue;
            }
            if (opt_key == "preset_names") {
                report.preset_keys.push_back(key);
                Slic3rLegacy::DynamicPrintConfig names;
                Slic3rLegacy::ConfigSubstitutionContext substitutions{Slic3rLegacy::ForwardCompatibilitySubstitutionRule::Disable};
                try {
                    names.set_deserialize(key, value, substitutions);
                    (key == "preset_names" ? preset_names : preset_name)
                        = names.option<Slic3rLegacy::ConfigOptionStrings>("preset_names")->values;
                } catch (const std::exception&) {
                    issue(LegacyImportIssue::Kind::Invalid, key, value, "The list of printers cannot be read.");
                }
                continue;
            }
            if (!host_keys.contains(opt_key)) {
                issue(LegacyImportIssue::Kind::Dropped, key, value, "Not a setting of a physical printer of PrusaSlicer 2.9.");
                continue;
            }
            if (opt_key != key && values.contains(opt_key)) {
                issue(
                    LegacyImportIssue::Kind::Dropped, key, value,
                    "The key of an older PrusaSlicer; the file has its key " + opt_key + " too, which is used."
                );
                continue;
            }
            Slic3rLegacy::ConfigSubstitutionContext substitutions{Slic3rLegacy::ForwardCompatibilitySubstitutionRule::Enable};
            try {
                config.set_deserialize(key, value, substitutions);
                if (substitutions.substitutions.empty()) {
                    read_from[opt_key] = key;
                    continue;
                }
            } catch (const std::exception&) {
            }
            config.erase(opt_key);
            issue(LegacyImportIssue::Kind::Invalid, key, value, "The value cannot be read, the default of PrusaSlicer 3.0 is used.");
        }
        const auto text = [&config](const char* key) {
            return config.has(key) ? config.opt_string(key) : std::string{};
        };
        const auto serialized = [&config](const char* key) {
            return config.has(key) ? config.option(key)->serialize() : std::string{};
        };

        const std::string host_type{config.has("host_type") ? serialized("host_type") : std::string{"prusalink"}};
        if (host_type == "prusaconnect" || host_type == "prusaconnectnew") {
            skip(entry, "A Prusa Connect printer: PrusaSlicer 3.0 has the printers of the Prusa Account, it is not imported.");
            return;
        }

        // Its printers: preset_names, or preset_name of an older PrusaSlicer (both lists, as
        // PrusaSlicer 2.9 reads them).
        const std::vector<std::string> printers{
            preset_names.has_value() && !preset_names->empty() ? *preset_names : preset_name.value_or(std::vector<std::string>{})
        };
        if (printers.empty()) {
            skip(entry, "It is for no printer.");
            return;
        }
        std::optional<LinkedConfig> linked;
        std::vector<std::string> not_creatable;
        std::size_t chosen{0};
        for (; chosen < printers.size() && !linked.has_value(); ++chosen) {
            std::string why_not;
            linked = linked_config(printers[chosen], index, why_not);
            if (!linked.has_value())
                not_creatable.push_back(why_not);
        }
        if (!linked.has_value()) {
            skip(
                entry,
                (printers.size() == 1 ? "Its printer is not imported: " : "None of its printers is imported: ")
                    + boost::join(not_creatable, " ")
            );
            return;
        }
        const Domain::Preset::HwPrinterConfig& hw_config{linked->hw_config};

        using namespace Slic3r::Biz::PhysicalPrinter;
        PrinterUpload upload;
        static const std::map<std::string, Domain::PrintHostType> host_types{
            {"prusalink", Domain::PrusaLink}, {"octoprint", Domain::OctoPrint}, {"moonraker", Domain::Moonraker},
            {"duet", Domain::Duet}, {"flashair", Domain::FlashAir}, {"astrobox", Domain::AstroBox},
            {"repetier", Domain::Repetier}, {"mks", Domain::MKS},
        };
        const auto type = host_types.find(host_type);
        if (type == host_types.end()) {
            skip(entry, "PrusaSlicer 3.0 has no print host of the type \"" + host_type + "\".");
            return;
        }
        // PrusaSlicer 2.x sends to an SLA printer of the type "octoprint" as to an SL1.
        upload.type = type->second == Domain::OctoPrint && hw_config.technology == Domain::PrinterTechnology::SLA
            ? Domain::SL1Host
            : type->second;
        upload.auth_type = serialized("printhost_authorization_type") == "user" ? Domain::PrintHostAuthType::Digest
                                                                               : Domain::PrintHostAuthType::ApiKey;
        upload.ca_file = text("printhost_cafile");
        upload.port = text("printhost_port");
        upload.username = text("printhost_user");
        upload.ssl_revoke_best_effort = config.has("printhost_ssl_ignore_revoke") && config.opt_bool("printhost_ssl_ignore_revoke");
        upload.api_key = text("printhost_apikey");
        upload.password = text("printhost_password");
        // PrusaSlicer 2.x keeps the password in the password store of the system and writes "stored"
        // into the file instead (only the password: an API key, the password of a Duet, is in the
        // file).
        if (upload.password == "stored") {
            issue(
                LegacyImportIssue::Kind::Dropped, read_from.at("printhost_password"), upload.password,
                "PrusaSlicer 2.x keeps it in the password store of the system, not in its file: enter it in "
                "PrusaSlicer 3.0."
            );
            upload.password.clear();
            config.erase("printhost_password");
        }

        PhysicalPrinterConfig printer;
        printer.payload = upload;
        printer.host = text("print_host");
        printer.hw_config = hw_config;

        // Its name, numbered when a physical printer of the user or of the import has it.
        std::vector<std::string> reasons;
        std::string name{source.name};
        for (int number{2}; m_physical_printer_names.contains(lower(name)); ++number)
            name = fmt::format("{} ({})", source.name, number);
        if (name != source.name)
            reasons.push_back("A physical printer named \"" + source.name + "\" exists already.");
        m_physical_printer_names.insert(lower(name));
        printer.name = name;

        reasons.push_back(linked->reason);
        if (!not_creatable.empty())
            reasons.push_back("The printers it lists before are not imported: " + boost::join(not_creatable, " "));
        if (chosen < printers.size())
            reasons.push_back(
                "It was for the printers " + quoted_names({printers.begin() + chosen, printers.end()})
                + " too: a physical printer of PrusaSlicer 3.0 is for one printer configuration."
            );
        // The print host as it is imported: the values read, by the key of PrusaSlicer 2.9 (the key
        // of the file when it differs); a value that cannot be read is the default of PrusaSlicer 3.0.
        std::vector<std::string> host;
        for (const char* key : {"host_type", "print_host", "printhost_port", "printhost_authorization_type", "printhost_user",
                                "printhost_password", "printhost_apikey", "printhost_cafile"}) {
            const bool read{read_from.contains(key) && config.has(key)};
            if (read)
                report.imported_keys.push_back(read_from.at(key));
            if (key == std::string{"host_type"} && !read) {
                if (values.contains("host_type"))
                    host.push_back("host_type = prusalink (the default, its value cannot be read)");
                continue;
            }
            if (!read)
                continue;
            const std::string value{key == std::string{"host_type"} || key == std::string{"printhost_authorization_type"}
                                        ? serialized(key)
                                        : text(key)};
            if (value.empty())
                continue;
            std::string item{std::string{key} + " = " + legacy_displayed_value(key, value)};
            // The type stored when it differs from the 2.x type.
            if (key == std::string{"host_type"} && upload.type == Domain::SL1Host)
                item = "host_type = sl1 (from " + value + ", as PrusaSlicer 2.x sends to an SLA printer of it)";
            if (read_from.at(key) != key)
                item += " (from " + read_from.at(key) + ")";
            host.push_back(std::move(item));
        }
        if (read_from.contains("printhost_ssl_ignore_revoke") && config.has("printhost_ssl_ignore_revoke"))
            report.imported_keys.push_back(read_from.at("printhost_ssl_ignore_revoke"));
        if (!host.empty())
            reasons.push_back("Its print host: " + boost::join(host, ", ") + ".");

        entry.outcome = name == source.name ? Outcome::Imported : Outcome::Renamed;
        entry.new_name = name;
        entry.parent_name = hw_config.name;
        entry.reason = boost::join(reasons, " ");
        m_plan.physical_printers.push_back(LegacyPresetImportPlan::PhysicalPrinter{index, std::move(printer), linked->planned});
    }

    // The printers of the import (indices of m_targets) a 2.x preset applies to in PrusaSlicer 2.x.
    struct Applied
    {
        std::vector<std::size_t> targets;
        // Of them, those PrusaSlicer 3.0 can create, in their order, and the names of the others.
        std::vector<std::size_t> creatable;
        std::vector<std::string> not_creatable;
        // The errors of its compatibility condition.
        std::vector<std::string> condition_errors;
        // Its compatible_printers list names printers of the import only, none of which PrusaSlicer 3.0
        // can create: each name is that of a printer it cannot create and of none it can create (a user
        // printer of the name of a system printer, which PrusaSlicer 2.9 ignores, does not count).
        bool listed_only_not_creatable{false};
    };

    // The printers of the import of the technology of the kind that a 2.x preset applies to, as
    // PrusaSlicer 2.9 decides it with the compatibility of the preset: its compatible_printers list,
    // otherwise its compatible_printers_condition; a key the preset does not have is that of its 2.x
    // parent (of the vendor profiles, whose vendor it has).
    Applied applied_to(
        LegacyPresetKind kind, const std::map<std::string, std::string>& own, const LegacySystemPresets::Preset* legacy_parent
    )
    {
        std::map<std::string, std::string> compatibility;
        for (const char* key : {"compatible_printers", "compatible_printers_condition"}) {
            if (const auto it = own.find(key); it != own.end())
                compatibility[key] = it->second;
            else if (legacy_parent != nullptr)
                compatibility[key] = value_of(legacy_parent->values, key);
        }
        const std::string vendor{legacy_parent != nullptr ? legacy_parent->vendor : std::string{}};
        const Domain::PrinterTechnology technology{*technology_of(kind)};
        Applied result;
        for (std::size_t i{0}; i < m_targets.size(); ++i) {
            if (!is_target(m_targets[i], technology) || !applies(compatibility, vendor, i, result.condition_errors))
                continue;
            result.targets.push_back(i);
            if (m_targets[i].hw_config.has_value())
                result.creatable.push_back(i);
            else
                result.not_creatable.push_back(m_targets[i].name);
        }
        const std::vector<std::string> listed{split_names(value_of(compatibility, "compatible_printers"))};
        result.listed_only_not_creatable = !listed.empty() && result.creatable.empty()
            && std::ranges::all_of(listed, [&](const std::string& name) {
                   return std::ranges::find(result.not_creatable, name) != result.not_creatable.end();
               });
        return result;
    }

    // The parent in PrusaSlicer 3.0 of a preset whose 2.x parent has no preset of the same name
    // there, found for the first printer of the import it applies to that PrusaSlicer 3.0 can create:
    // the preset of the name without the printer suffix there, otherwise (with the vendor profiles of
    // 2.x) the default preset of the kind of the printer. Without the vendor profiles, the first
    // imported printer that has a preset of the name. Nothing when there is none, `reason` says why
    // then (empty when there are no printers to find it for); otherwise `reason` says how it was
    // found. `printer_config` gets the printer configuration of the plan of the printer.
    std::optional<EvaluatedParent> renamed_parent(
        const LegacyPresetSource& source,
        PresetKind kind,
        const std::string& inherits,
        bool with_vendor_profiles,
        const Applied& applied,
        LegacyPresetImportEntry& entry,
        std::string& reason,
        std::optional<std::size_t>& printer_config
    )
    {
        if (!with_vendor_profiles && !m_system.empty()) {
            reason = "Its parent preset \"" + inherits
                + "\" has no counterpart in PrusaSlicer 3.0, and the vendor profiles of PrusaSlicer 2.x do not have it.";
            return std::nullopt;
        }
        if (applied.creatable.empty()) {
            if (!applied.not_creatable.empty())
                reason = "Its parent preset \"" + inherits + "\" has no counterpart in PrusaSlicer 3.0, and of the printers "
                    "of this import it applies only to printers that PrusaSlicer 3.0 cannot create yet: "
                    + quoted_names(applied.not_creatable) + ".";
            else if (!m_targets.empty())
                reason = "Its parent preset \"" + inherits + "\" has no counterpart in PrusaSlicer 3.0, and it applies "
                    "to none of the printers of the import" + std::string{with_vendor_profiles ? " or the installed ones." : "."};
            return std::nullopt;
        }

        // The parent for a printer: of the name without the suffix, or (with the vendor profiles) the
        // default preset of the kind.
        const auto parent_for = [&](std::size_t target) {
            return find_renamed_parent(parent_index(m_targets[target], kind), inherits, with_vendor_profiles);
        };
        std::vector<std::optional<RenamedParent>> found(applied.creatable.size());
        std::size_t chosen_index{0};
        if (with_vendor_profiles) {
            found[0] = parent_for(applied.creatable[0]);
            if (!found[0].has_value()) {
                reason = "PrusaSlicer 3.0 offers no " + to_string(source.kind) + " preset for the printer \""
                    + m_targets[applied.creatable[0]].name + "\".";
                return std::nullopt;
            }
        } else {
            for (; chosen_index < applied.creatable.size(); ++chosen_index) {
                found[chosen_index] = parent_for(applied.creatable[chosen_index]);
                if (found[chosen_index].has_value())
                    break;
            }
            if (chosen_index == applied.creatable.size()) {
                reason = "Its parent preset \"" + inherits + "\" has no counterpart in PrusaSlicer 3.0. Without the "
                    "vendor profiles of PrusaSlicer 2.x (as in a config bundle), it is imported for the first printer "
                    "of the import that offers a preset of its name without the printer suffix: none does.";
                return std::nullopt;
            }
        }
        const RenamedParent& chosen{*found[chosen_index]};
        const TargetPrinter& printer{m_targets[applied.creatable[chosen_index]]};
        printer_config = printer.planned_config;
        const EvaluatedParent& parent{chosen.parent};
        const auto id_of = [](const EvaluatedParent& p) {
            return p.material != nullptr ? p.material->id : p.print->preset.id;
        };
        const std::string parent_name{parent.material != nullptr ? parent.material->name : parent.print->preset.name};

        std::string text;
        if (chosen.same_name_count == 0) {
            entry.parent_match = LegacyPresetImportEntry::ParentMatch::PrinterDefault;
            text = "PrusaSlicer 3.0 has no preset like its parent \"" + inherits + "\" for the printer \"" + printer.name
                + "\": it is based on \"" + parent_name + "\", the default " + to_string(source.kind)
                + " preset of the printer.";
        } else {
            entry.parent_match = LegacyPresetImportEntry::ParentMatch::ShortName;
            text = "Its parent \"" + inherits + "\" is \"" + parent_name + "\" in PrusaSlicer 3.0, for the printer \""
                + printer.name + "\"";
            if (chosen.same_name_count > 1)
                text += fmt::format(
                    " (of the {} presets of the name there, the one of the most similar printer suffix)",
                    chosen.same_name_count
                );
            text += ".";
        }
        if (!with_vendor_profiles)
            text += " Without the vendor profiles of PrusaSlicer 2.x (as in a config bundle), it is imported for the "
                    "first printer of the import that offers a preset of its name without the printer suffix.";
        // The other printers it applied to: where PrusaSlicer 3.0 has another parent for it, and where
        // it has none.
        std::vector<std::string> others;
        std::vector<std::string> no_match;
        for (std::size_t i{0}; i < applied.creatable.size(); ++i) {
            if (i == chosen_index)
                continue;
            if (i > chosen_index)
                found[i] = parent_for(applied.creatable[i]);
            const std::string& name{m_targets[applied.creatable[i]].name};
            if (!found[i].has_value())
                no_match.push_back(name);
            else if (id_of(found[i]->parent) != id_of(parent))
                others.push_back(name);
        }
        if (!others.empty())
            text += " In PrusaSlicer 2.x it applied to the printers " + quoted_names(others)
                + " too, where PrusaSlicer 3.0 has another parent for it: it is imported for \"" + printer.name
                + "\" only.";
        if (!no_match.empty())
            text += " In PrusaSlicer 2.x it applied to the printers " + quoted_names(no_match)
                + " too, which offer no preset of its name without the printer suffix.";
        if (!applied.not_creatable.empty())
            text += " It applied to the printers " + quoted_names(applied.not_creatable)
                + " too, which PrusaSlicer 3.0 cannot create yet.";
        if (!applied.condition_errors.empty())
            text += " The compatibility condition of PrusaSlicer 2.x cannot be evaluated (" + applied.condition_errors.front()
                + "): the preset is taken as applying to the printer, as in PrusaSlicer 2.9.";
        reason = text;
        return parent;
    }

    // A printer of the technology that could be read (a printer file that cannot be read has no
    // values).
    static bool is_target(const TargetPrinter& target, Domain::PrinterTechnology technology)
    {
        return target.technology == technology && !target.values.empty();
    }

    const ParentIndex& parent_index(TargetPrinter& target, PresetKind kind)
    {
        auto it = target.parent_indexes.find(kind);
        if (it == target.parent_indexes.end())
            it = target.parent_indexes.emplace(kind, make_parent_index(*target.evaluated, m_bundle, kind)).first;
        return it->second;
    }

    // Whether the 2.x preset applies to the target printer, as PrusaSlicer 2.9 decides it
    // (legacy_preset_applies()), once for each compatibility and printer.
    bool applies(
        const std::map<std::string, std::string>& values,
        const std::string& vendor,
        std::size_t target,
        std::vector<std::string>& errors
    )
    {
        const std::string key{
            vendor + "\n" + value_of(values, "compatible_printers") + "\n" + value_of(values, "compatible_printers_condition")
        };
        auto& [results, condition_errors] = m_applies[key];
        if (results.empty()) {
            results.assign(m_targets.size(), -1);
            condition_errors.assign(m_targets.size(), {});
        }
        if (results[target] < 0)
            results[target] = legacy_preset_applies(values, vendor, m_targets[target], m_system.template_vendors, condition_errors[target]) ? 1 : 0;
        if (!condition_errors[target].empty())
            errors.push_back(condition_errors[target]);
        return results[target] == 1;
    }

    const std::vector<LegacyPresetSource>& m_sources;
    const Domain::Preset::Bundle& m_bundle;
    const LegacySystemPresets& m_system;
    // The results of applies() by compatibility, per target printer (-1 when not known yet).
    std::map<std::string, std::pair<std::vector<signed char>, std::vector<std::string>>> m_applies;
    ParentResolver m_parents;
    LegacyPresetImportPlan m_plan;
    std::vector<TargetPrinter> m_targets;
    // The target of each printer source, in the order of the printer sources.
    std::vector<std::size_t> m_printer_targets;
    // System printers of the vendor profiles that are not printers of the import, by name, as a
    // physical printer lists them.
    std::map<std::string, TargetPrinter> m_system_printers;
    // The names (lower case) of the physical printers of the user and of those planned so far.
    std::set<std::string> m_physical_printer_names;
    // The system printers of PrusaSlicer 2.9 by their names, made when a physical printer needs them.
    std::optional<std::vector<LegacyStockPrinter>> m_stock_printers;
    // The names (lower case) of the presets planned so far, by vendor and kind.
    std::map<std::pair<std::string, PresetKind>, std::set<std::string>> m_planned_names;
};

} // namespace

LegacyPresetImportPlan plan_legacy_preset_import(
    const std::vector<LegacyPresetSource>& sources,
    const Domain::Preset::Bundle& bundle,
    const LegacySystemPresets& system_presets,
    const std::vector<std::string>& physical_printer_names
)
{
    return ImportPlanner{sources, bundle, system_presets, physical_printer_names}.plan();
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
    const LegacyPresetImportPlan& plan, const IO::BundlePaths& paths, const fs::path& physical_printer_dir
)
{
    LegacyPresetImportResult result{.entries = plan.entries};
    // The printer configurations first: the presets for a configuration that cannot be written are
    // not written.
    std::string printer_configs_error;
    if (!plan.printer_configs.empty()) {
        std::vector<Domain::Preset::HwPrinterConfig> configs;
        for (const LegacyPresetImportPlan::PrinterConfig& config : plan.printer_configs)
            configs.push_back(config.hw_config);
        const fs::path path{fs::path{paths.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME};
        std::string error;
        if (paths.user_config_path.empty()) {
            error = "there is no folder for the printer configurations.";
        } else {
            const tl::expected<std::string, IO::StoredFileError> content{
                IO::update_user_printer_configs(path, configs, false)
            };
            if (!content) {
                error = content.error() == IO::StoredFileError::NewerVersion
                    ? "the file " + path.string() + " was written by a newer version of PrusaSlicer."
                    : "the file " + path.string() + " cannot be read.";
            } else {
                boost::system::error_code create_error;
                fs::create_directories(path.parent_path(), create_error);
                if (create_error)
                    error = create_error.message();
                else if (const std::error_code write_error = Slic3r::Biz::Utils::write_file_atomically(path, *content))
                    error = "cannot write " + path.string() + ": " + write_error.message();
            }
        }
        if (error.empty()) {
            result.printer_configs_file = path.string();
        } else {
            printer_configs_error = error;
            for (const LegacyPresetImportPlan::PrinterConfig& config : plan.printer_configs) {
                LegacyPresetImportEntry& entry{result.entries.at(config.entry)};
                entry.outcome = Outcome::Failed;
                entry.reason  = "Its printer configuration cannot be saved: " + error;
            }
        }
    }
    for (const LegacyPresetImportPlan::Preset& planned : plan.presets) {
        LegacyPresetImportEntry& entry{result.entries.at(planned.entry)};
        const auto fail = [&entry](std::string reason) {
            entry.outcome = Outcome::Failed;
            entry.reason  = std::move(reason);
        };
        if (planned.printer_config.has_value() && !printer_configs_error.empty()) {
            // Its printer configuration was not saved: of its printer, or of the printer it was
            // imported for.
            if (entry.outcome != Outcome::Failed) {
                const LegacyPresetImportPlan::PrinterConfig& config{plan.printer_configs.at(*planned.printer_config)};
                fail(
                    entry.kind == LegacyPresetKind::Printer
                        ? "Its printer configuration \"" + config.hw_config.name + "\" cannot be saved: " + printer_configs_error
                        : "The printer configuration \"" + config.hw_config.name + "\" it is imported for cannot be saved: "
                            + printer_configs_error
                );
            }
            continue;
        }
        try {
            const fs::path path{IO::preset_path(
                paths, planned.preset.kind, planned.name, planned.vendor_id, planned.repo_id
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
    // The physical printers, as PhysicalPrinterStorage stores them: "<uuid>.json". The folder of the
    // application is looked up only when a physical printer is written.
    std::optional<fs::path> printers_dir;
    // The folder of this import for its files before they get their names, removed at the end (also
    // on an exception): another import has a folder of its own. Only a folder this import created
    // is removed.
    struct StageDir
    {
        // Set once the folder is created.
        fs::path path;
        ~StageDir()
        {
            if (!path.empty()) {
                boost::system::error_code ec;
                fs::remove_all(path, ec);
            }
        }
    } stage;
    for (const LegacyPresetImportPlan::PhysicalPrinter& planned : plan.physical_printers) {
        LegacyPresetImportEntry& entry{result.entries.at(planned.entry)};
        if (entry.outcome == Outcome::Failed)
            continue; // The printer configuration it added cannot be saved.
        const auto fail = [&entry](std::string reason) {
            entry.outcome = Outcome::Failed;
            entry.reason  = std::move(reason);
        };
        if (planned.printer_config.has_value() && !printer_configs_error.empty()) {
            fail(
                "The printer configuration \"" + plan.printer_configs.at(*planned.printer_config).hw_config.name
                + "\" it is for cannot be saved: " + printer_configs_error
            );
            continue;
        }
        if (!printers_dir.has_value())
            printers_dir = physical_printer_dir.empty() ? PhysicalPrinter::PhysicalPrinterStorage::default_dir()
                                                        : physical_printer_dir;
        PhysicalPrinter::PhysicalPrinterConfig printer{planned.printer};
        printer.uuid = generate_uuid();
        const fs::path path{*printers_dir / (printer.uuid + ".json")};
        // Written aside, where PhysicalPrinterStorage does not load it, on the same file system.
        fs::path staged;
        try {
            boost::system::error_code ec;
            fs::create_directories(*printers_dir, ec);
            if (ec)
                throw std::runtime_error("Cannot create " + printers_dir->string() + ": " + ec.message());
            // A new folder: one that exists already (of another import) is never used.
            for (int attempt{0}; stage.path.empty(); ++attempt) {
                if (attempt == 8)
                    throw std::runtime_error("Cannot create a new folder beside " + printers_dir->string() + ".");
                const fs::path stage_dir{legacy_physical_printer_stage_dir(*printers_dir, generate_uuid())};
                const bool created{fs::create_directory(stage_dir, ec)};
                if (ec)
                    throw std::runtime_error("Cannot create " + stage_dir.string() + ": " + ec.message());
                if (created)
                    stage.path = stage_dir;
            }
            staged = stage.path / (printer.uuid + ".json");
            const std::string json{PhysicalPrinter::printer_to_json(printer).dump(2)};
            {
                boost::nowide::ofstream out(staged.string(), std::ios::binary);
                out << json;
                out.close();
                if (!out)
                    throw std::runtime_error("Cannot write " + staged.string());
            }
            // It reads back as PhysicalPrinterStorage loads it. The diagnostic never quotes the file
            // (it has the credentials).
            {
                bool loaded{false};
                try {
                    boost::nowide::ifstream in(staged.string(), std::ios::binary);
                    // (Not braces: a json in braces is an array of it.)
                    const nlohmann::ordered_json read = nlohmann::ordered_json::parse(in);
                    const auto from_json{PhysicalPrinter::printer_from_json(read)};
                    loaded = from_json.has_value() && from_json->uuid == printer.uuid;
                } catch (const std::exception&) {
                }
                if (!loaded)
                    throw std::runtime_error("The file written does not read back as a physical printer.");
            }
            publish_new_file(staged, path);
            result.physical_printer_files.push_back(path.string());
        } catch (const std::exception& e) {
            boost::system::error_code ec;
            if (!staged.empty())
                fs::remove(staged, ec);
            fail(std::string{"The physical printer cannot be saved: "} + e.what());
        }
    }
    return result;
}

std::vector<LegacyStockPrinter> legacy_stock_printers(const Domain::Preset::Bundle& bundle)
{
    // The printer configurations of the templates of the vendors, evaluated for the name of their
    // system printer preset.
    struct Model
    {
        std::string vendor_id;
        const Domain::Preset::VendorData* vendor_data;
        const Domain::Preset::HwPrinterConfigTemplate* printer_template;
        Domain::Preset::HwPrinterConfig hw_config;
    };
    const HwConfigEvaluator evaluator;
    std::vector<Model> models;
    for (const auto& [vendor_id, vendor_bundle] : bundle.vendor_bundles)
        for (const Domain::Preset::HwPrinterConfigTemplate& printer_template : vendor_bundle.vendor_data.printer_configs) {
            Domain::Preset::HwPrinterConfig hw_config;
            try {
                hw_config = evaluator.create_printer_config(printer_template, vendor_bundle.vendor_data);
            } catch (const std::exception&) {
                continue;
            }
            if (hw_config.technology == Domain::PrinterTechnology::FFF && !hw_config.tools.empty())
                while (hw_config.tool_count > hw_config.tools.size())
                    hw_config.tools.emplace_back(hw_config.tools.front());
            models.push_back(Model{vendor_id, &vendor_bundle.vendor_data, &printer_template, std::move(hw_config)});
        }
    std::vector<const Domain::Preset::HwPrinterConfig*> configs;
    for (const Model& model : models)
        configs.push_back(&model.hw_config);
    ParentResolver resolver{bundle};
    const auto evaluated = resolver.evaluate(configs);

    // The printer names of PrusaSlicer 2.9.7 that differ from the names of the printer presets of
    // PrusaSlicer 3.0.
    static const std::map<std::string, std::string> names_2_9{
        {"Original Prusa MINI", "Original Prusa MINI & MINI+"},
        {"Prusa CORE One & One+ & One+ (Gen2)", "Prusa CORE One"},
        {"Prusa CORE One L & L+", "Prusa CORE One L"},
    };
    std::vector<LegacyStockPrinter> result;
    for (std::size_t i{0}; i < models.size(); ++i) {
        const Model& model{models[i]};
        const EvaluatedPrinterPreset* printer{printable_system_printer(*evaluated[i])};
        if (printer == nullptr)
            continue;
        const auto renamed = names_2_9.find(printer->preset.name);
        const std::string printer_name{renamed != names_2_9.end() ? renamed->second : printer->preset.name};
        // The nozzles of its tools.
        std::vector<std::pair<double, bool>> nozzles;
        if (model.hw_config.technology == Domain::PrinterTechnology::FFF && !model.hw_config.tools.empty()) {
            std::vector<Domain::Preset::HwToolConfig> tools{model.hw_config.tools.front()};
            const auto defs = model.vendor_data->defs.find(Domain::PrinterTechnology::FFF);
            if (defs != model.vendor_data->defs.end())
                for (const Domain::Preset::HwToolConfigDef& tool_def : evaluator.iterate_tools(model.hw_config, defs->second.tools))
                    tools.push_back(from_def(*model.vendor_data, tool_def));
            for (const Domain::Preset::HwToolConfig& tool : tools) {
                const auto diameter = tool.features.find("nozzle_diameter");
                if (diameter == tool.features.end() || !std::holds_alternative<double>(diameter->second))
                    continue;
                const auto high_flow = tool.features.find("nozzle_high_flow");
                const std::pair<double, bool> nozzle{
                    std::get<double>(diameter->second),
                    high_flow != tool.features.end() && std::holds_alternative<bool>(high_flow->second)
                        && std::get<bool>(high_flow->second)
                };
                if (std::ranges::find(nozzles, nozzle) == nozzles.end())
                    nozzles.push_back(nozzle);
            }
        }
        for (const std::string& printer_model : model.printer_template->legacy_printer_model) {
            // "<printer> - 2T" (tools), "<printer> MMU3" (the multi-material unit), "<printer> Input
            // Shaper" (a printer model of 2.9 with input shaping, but not of the MMU printers).
            std::string name{printer_name};
            if (model.hw_config.tool_count > 1)
                name += fmt::format(" - {}T", model.hw_config.tool_count);
            const std::size_t mmu{printer_model.find("MMU")};
            if (mmu != std::string::npos)
                name += " " + printer_model.substr(mmu);
            else if (printer_model.ends_with("IS"))
                name += " Input Shaper";
            LegacyStockPrinter stock{
                .name = name,
                .vendor_id = model.vendor_id,
                .printer_model = printer_model,
                .technology = model.hw_config.technology,
                .tool_count = std::max<std::size_t>(model.hw_config.tool_count, 1),
            };
            if (model.hw_config.technology != Domain::PrinterTechnology::FFF) {
                result.push_back(std::move(stock));
                continue;
            }
            // The printers before the MK3.5 have no suffix for their 0.4 mm nozzle.
            const bool older{
                printer_model == "MK3" || printer_model.starts_with("MK3S") || printer_model.starts_with("MK2")
                || printer_model.starts_with("MINI")
            };
            const auto add = [&](const std::string& nozzle_name, double diameter, bool high_flow) {
                LegacyStockPrinter with_nozzle{stock};
                with_nozzle.name = nozzle_name;
                with_nozzle.nozzle_diameter = diameter;
                with_nozzle.nozzle_high_flow = high_flow;
                result.push_back(std::move(with_nozzle));
            };
            for (const auto& [diameter, high_flow] : nozzles) {
                const bool default_nozzle{diameter == 0.4 && !high_flow};
                const std::string suffix{fmt::format(" {}{:g} nozzle", high_flow ? "HF" : "", diameter)};
                add(older && default_nozzle ? name : name + suffix, diameter, high_flow);
                // An older multi-material printer used with a single material ("... MMU2S Single").
                if (older && mmu != std::string::npos) {
                    add(default_nozzle ? name + " Single" : name + " Single" + suffix, diameter, high_flow);
                    result.back().single_mode = true;
                }
            }
        }
    }
    return result;
}

fs::path legacy_physical_printer_stage_dir(const fs::path& physical_printer_dir, const std::string& import_id)
{
    const fs::path dir{physical_printer_dir.filename_is_dot() ? physical_printer_dir.parent_path() : physical_printer_dir};
    return dir.parent_path() / ("." + dir.filename().string() + ".importing-" + import_id);
}

LegacyPresetImportPlan plan_legacy_preset_import(
    const LegacyPresetImportSourceType type,
    const fs::path& path,
    const Domain::Preset::Bundle& bundle,
    const std::vector<std::string>& physical_printer_names
)
{
    if (type == LegacyPresetImportSourceType::ConfigBundle)
        return plan_legacy_preset_import(
            read_legacy_config_bundle(path),
            bundle,
            {},
            physical_printer_names
        );
    const std::vector<LegacyPresetSource> sources{read_legacy_data_dir(path)};
    return plan_legacy_preset_import(
        sources,
        bundle,
        read_legacy_system_presets(path),
        physical_printer_names
    );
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
