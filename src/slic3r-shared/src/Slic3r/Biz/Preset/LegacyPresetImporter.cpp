#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"

#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Expr/Simplify.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Uuid.hpp"

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/property_tree/ini_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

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

// A system preset of PrusaSlicer 3.0 found by its name, and where it applies.
struct SystemPresetMatch
{
    const RootPresetNode* root{nullptr};
    const PresetNode* node{nullptr};
    std::string vendor_id;
    std::string repo_id;
    // The conditions under which the node is an evaluated preset, in the order of evaluation.
    std::vector<Domain::Expr::ExprAst> conditions;
};

class SystemPresetFinder
{
public:
    SystemPresetFinder(const Domain::Preset::Bundle& bundle, PresetKind kind, std::string name) :
        m_bundle{bundle}, m_kind{kind}, m_name{std::move(name)}
    {}

    // The first system preset of the name, by vendor and in the order of the presets.
    std::optional<SystemPresetMatch> find()
    {
        for (const auto& [vendor_id, vendor_bundle] : m_bundle.vendor_bundles) {
            const auto presets = vendor_bundle.presets.find(m_kind);
            if (presets == vendor_bundle.presets.end())
                continue;
            m_roots.clear();
            for (const RootPresetNode& root : presets->second)
                if (root.origin == Domain::Preset::PresetOrigin::System)
                    m_roots.emplace(root.id, &root);
            for (const RootPresetNode& root : presets->second) {
                if (root.origin != Domain::Preset::PresetOrigin::System)
                    continue;
                // The conditions of the root and of the presets it inherits, as evaluated.
                std::vector<Domain::Expr::ExprAst> conditions;
                std::set<std::string> visited;
                append_root_conditions(root, conditions, visited);
                m_match.reset();
                visit(root, {}, root_match_mode(root), conditions);
                if (m_match.has_value()) {
                    m_match->root      = &root;
                    m_match->vendor_id = vendor_id;
                    m_match->repo_id   = vendor_bundle.vendor_data.info.repo_id;
                    return m_match;
                }
            }
        }
        return std::nullopt;
    }

private:
    // A node with a condition is evaluated under it, its inherited presets (top-level nodes) are
    // not; a node without one is evaluated under the conditions of the presets it inherits.
    void append_root_conditions(
        const PresetNode& node, std::vector<Domain::Expr::ExprAst>& conditions, std::set<std::string>& visited
    ) const
    {
        if (node.condition.has_value()) {
            conditions.push_back(*node.condition->expr);
            return;
        }
        for (const std::string& id : node.inherits) {
            const auto it = m_roots.find(id);
            if (it == m_roots.end() || !visited.insert(id).second)
                continue;
            append_root_conditions(*it->second, conditions, visited);
        }
    }

    Domain::Preset::ConditionMatchMode root_match_mode(const RootPresetNode& root) const
    {
        if (root.match_mode.has_value())
            return *root.match_mode;
        for (const std::string& id : root.inherits)
            if (const auto it = m_roots.find(id); it != m_roots.end() && it->second->match_mode.has_value())
                return *it->second->match_mode;
        return Domain::Preset::ConditionMatchMode::FirstMatch;
    }

    void visit(
        const PresetNode& node,
        const std::string& parent_name,
        Domain::Preset::ConditionMatchMode match_mode,
        const std::vector<Domain::Expr::ExprAst>& conditions
    )
    {
        const std::string name{
            node.name.has_value() ? Domain::Preset::derive_name(*node.name, parent_name) : parent_name
        };
        if (node.match_mode.has_value())
            match_mode = *node.match_mode;
        if (node.name.has_value() && (*node.name == m_name || name == m_name)) {
            // The node is an evaluated preset where none of its variants applies: a variant that
            // applies replaces it.
            SystemPresetMatch match{.node = &node, .conditions = conditions};
            for (const PresetNode& variant : node.variants)
                if (variant.condition.has_value())
                    match.conditions.push_back(negated(*variant.condition->expr));
            m_match = std::move(match);
            return;
        }
        // The conditions of the variants before this one that do not apply: with the first match
        // mode, only the first variant that applies is evaluated.
        std::vector<Domain::Expr::ExprAst> not_applying;
        for (const PresetNode& variant : node.variants) {
            std::vector<Domain::Expr::ExprAst> variant_conditions{conditions};
            if (match_mode == Domain::Preset::ConditionMatchMode::FirstMatch)
                variant_conditions.insert(variant_conditions.end(), not_applying.begin(), not_applying.end());
            if (variant.condition.has_value()) {
                variant_conditions.push_back(*variant.condition->expr);
                not_applying.push_back(negated(*variant.condition->expr));
            }
            visit(variant, name, match_mode, variant_conditions);
            if (m_match.has_value())
                return;
        }
    }

    static Domain::Expr::ExprAst negated(const Domain::Expr::ExprAst& condition)
    {
        return Domain::Expr::Unary{Domain::Expr::UnaryOp::Not, condition};
    }

    const Domain::Preset::Bundle& m_bundle;
    PresetKind m_kind;
    std::string m_name;
    std::map<std::string, const RootPresetNode*> m_roots;
    std::optional<SystemPresetMatch> m_match;
};

std::optional<Domain::Preset::ParsedExpr> conjunction(const std::vector<Domain::Expr::ExprAst>& conditions)
{
    if (conditions.empty())
        return std::nullopt;
    Domain::Expr::ExprAst condition{conditions.front()};
    for (std::size_t i{1}; i < conditions.size(); ++i)
        condition = Domain::Expr::Binary{Domain::Expr::BinaryOp::And, condition, conditions[i]};
    condition = Biz::Expr::simplify(condition);
    Domain::Preset::ParsedExpr result{Domain::Preset::SourceLocatedExpr{condition}};
    result.expr_str = Domain::Expr::to_string(condition);
    return result;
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

// The values of the user preset: the values the 2.x preset sets (the keys of its file, converted),
// the values a migration derived from them, and the overrides the 2.x preset sets or disables.
// Every other value is the parent's: an option PrusaSlicer 2.x did not have, and an option of the
// box that is not in the preset (a value of a 2.x printer, which the conversion filled with its
// 2.9.7 default). A value that could not be read is left to the parent.
template <typename Box>
Domain::Preset::PresetValueMap preset_values(
    const Box& box,
    Domain::PrinterTechnology technology,
    const std::set<std::string>& source_keys,
    const std::set<std::string>& excluded
)
{
    IO::KeySet included;
    for (const Domain::ConfigItem& item : box.items.all_items())
        if (source_keys.count(item.name()) > 0)
            included.insert(item.name());
    for (const std::string& key : source_keys) {
        const auto [first, last] = migrated_keys().equal_range(key);
        for (auto it = first; it != last; ++it)
            if (box.items.find(it->second) != nullptr)
                included.insert(it->second);
    }

    std::vector<std::string> disabled_overrides;
    for (const auto& [legacy_key, name] : legacy_override_keys(technology)) {
        if (source_keys.count(legacy_key) == 0 || box.overrides.find(name) == nullptr)
            continue;
        if (box.overrides.get(name).has_value())
            included.insert(name);
        else
            disabled_overrides.push_back(name);
    }
    for (const std::string& name : excluded)
        included.erase(name);

    Domain::Preset::PresetValueMap values{IO::Details::config_box_to_values(box, included)};
    // A preset value without a value disables the override of the parent.
    for (const std::string& name : disabled_overrides)
        values[name] = std::monostate{};
    return values;
}

std::string lower(const std::string& text)
{
    return boost::to_lower_copy(text);
}

// The name of a 2.x preset as a name of PrusaSlicer 3.0, and of its file: the characters that a
// preset name cannot have (as NameValidator checks it when a preset is saved), control characters
// among them, become "_", and the spaces around it are removed. Empty when it cannot be a name: an
// empty or reserved name, a name with the suffix of a modified preset, or a file name too long.
std::string valid_preset_name(const std::string& name, PresetKind kind)
{
    constexpr std::string_view illegal_chars{"<>[]:/\\|?*\"@"};
    std::string result{name};
    for (char& c : result)
        if (static_cast<unsigned char>(c) < 0x20 || illegal_chars.find(c) != std::string_view::npos)
            c = '_';
    boost::trim(result);
    constexpr std::size_t max_file_name_length{255};
    if (result.empty()
        || result == "- default -"
        || result.find("(modified)") != std::string::npos
        || IO::preset_file_prefix(kind).size() + result.size() + std::string_view{".yaml"}.size()
            > max_file_name_length)
        return {};
    return result;
}

// The 2.x preset converted to the values of a user preset.
struct ConvertedPreset
{
    LegacyImportReport report;
    Domain::Preset::PresetValueMap values;
};

ConvertedPreset convert_preset(const LegacyPresetSource& source, const std::set<std::string>& source_keys)
{
    const Domain::PrinterTechnology technology{*technology_of(source.kind)};
    LegacyConfigImport imported{import_legacy_config_ini(source.ini, technology)};

    // A value that cannot be read is not stored: the value of the parent is used.
    std::set<std::string> excluded;
    for (LegacyImportIssue& issue : imported.report.issues) {
        if (issue.kind != LegacyImportIssue::Kind::Invalid)
            continue;
        excluded.insert(issue.key);
        if (!issue.new_key.empty())
            excluded.insert(issue.new_key);
        issue.reason = "The value cannot be read, the value of the parent preset is used.";
    }

    ConvertedPreset result;
    if (source.kind == LegacyPresetKind::Print || source.kind == LegacyPresetKind::Filament) {
        const auto* fdm = std::get_if<Domain::ConfigPackFDM>(&imported.config);
        if (fdm == nullptr || fdm->filament.empty())
            throw std::runtime_error("It is not a preset of an FFF printer.");
        if (source.kind == LegacyPresetKind::Print) {
            if (!fdm->macro_overrides.empty()) {
                // The vase mode is a layer of the project in PrusaSlicer 3.0, not a print value.
                excluded.insert("spiral_vase");
                imported.report.issues.push_back(LegacyImportIssue{
                    LegacyImportIssue::Kind::Dropped,
                    "spiral_vase",
                    "1",
                    {},
                    {},
                    "PrusaSlicer 3.0 turns the spiral vase mode on for a project (vase mode layer), "
                    "not in a print preset."
                });
            }
            result.values = preset_values(fdm->print, technology, source_keys, excluded);
        } else {
            result.values = preset_values(fdm->filament.front(), technology, source_keys, excluded);
        }
    } else {
        const auto* sla = std::get_if<Domain::ConfigPackSLA>(&imported.config);
        if (sla == nullptr)
            throw std::runtime_error("It is not a preset of an SLA printer.");
        result.values = source.kind == LegacyPresetKind::SlaPrint
            ? preset_values(sla->sla_print_settings, technology, source_keys, excluded)
            : preset_values(sla->sla_material_settings, technology, source_keys, excluded);
    }
    result.report = std::move(imported.report);
    return result;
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
    // The lines of the current section; none before the first one.
    LegacyPresetSource* section{nullptr};
    std::istringstream input{text};
    bool first_line{true};
    for (std::string line; std::getline(input, line); first_line = false) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const std::string trimmed{boost::trim_copy(line)};
        if (first_line && boost::starts_with(trimmed, "# generated by"))
            generated_by = trimmed + "\n";
        if (trimmed.size() < 2 || trimmed.front() != '[' || trimmed.back() != ']') {
            if (section != nullptr)
                section->ini += line + "\n";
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
        const std::optional<SystemPresetMatch> parent{SystemPresetFinder{bundle, kind, inherits}.find()};
        if (!parent.has_value()) {
            skip("Its parent preset \"" + inherits + "\" has no counterpart in PrusaSlicer 3.0.");
            continue;
        }

        std::set<std::string> source_keys;
        for (const auto& [key, value] : tree)
            source_keys.insert(key);
        ConvertedPreset converted;
        try {
            converted = convert_preset(source, source_keys);
        } catch (const std::exception& e) {
            skip(std::string{"The preset cannot be imported: "} + e.what());
            continue;
        }
        entry.values = std::move(converted.report);

        // The name: of the 2.x preset, numbered when the name is taken.
        std::set<std::string>& planned{planned_names[{parent->vendor_id, kind}]};
        std::set<std::string> taken{planned};
        const auto& vendor_names = bundle.vendor_bundles.at(parent->vendor_id).preset_names;
        if (const auto names = vendor_names.find(kind); names != vendor_names.end())
            for (const Domain::Preset::PresetName& name : names->second)
                taken.insert(lower(name.name));
        const auto is_taken = [&taken](const std::string& name) {
            return taken.count(lower(std::string{Domain::Preset::short_name(name)})) > 0;
        };
        const std::string base{valid_preset_name(source.name, kind)};
        if (base.empty()) {
            skip("Its name cannot be the name of a preset of PrusaSlicer 3.0.");
            continue;
        }
        std::string name{base};
        for (int number{2}; is_taken(name); ++number)
            name = fmt::format("{} ({})", base, number);
        if (name != source.name) {
            entry.outcome = Outcome::Renamed;
            entry.reason  = base != source.name
                ? "A preset name cannot have the characters <>[]:/\\|?*\"@ or control characters."
                : "A preset named \"" + source.name + "\" exists already.";
            if (base != source.name && name != base)
                entry.reason += " A preset named \"" + base + "\" exists already.";
        } else {
            entry.outcome = Outcome::Imported;
        }
        entry.new_name = name;
        planned.insert(lower(std::string{Domain::Preset::short_name(name)}));

        RootPresetNode root;
        root.kind   = kind;
        root.origin = Domain::Preset::PresetOrigin::User;
        root.id     = generate_uuid();
        PresetNode main;
        main.id                                  = generate_uuid();
        main.name                                = name;
        main.unconditional_inherits              = {parent->node->id};
        main.condition                           = conjunction(parent->conditions);
        main.features[IO::FEATURE_BASED_ID]      = parent->node->id;
        main.features[IO::FEATURE_BASED_ROOT_ID] = parent->root->id;
        main.values                              = std::move(converted.values);
        root.variants.push_back(std::move(main));

        plan.presets.push_back(LegacyPresetImportPlan::Preset{
            .entry     = plan.entries.size(),
            .preset    = std::move(root),
            .vendor_id = parent->vendor_id,
            .repo_id   = parent->repo_id,
        });
        plan.entries.push_back(std::move(entry));
    }
    return plan;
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
            // preset is saved.
            const fs::path staged{path.parent_path() / fmt::format(".{}.saving", generate_uuid())};
            try {
                IO::save_transformed_preset_as_user(planned.preset, staged.string());
                IO::PresetLoader loader;
                std::mutex loader_mutex;
                loader.load(staged.string(), loader_mutex, Domain::Preset::PresetOrigin::User);
                const auto loaded = loader.presets().find(planned.preset.kind);
                if (loaded == loader.presets().end() || loaded->second.size() != 1)
                    throw std::runtime_error("Cannot read back " + staged.string());
                if (fs::exists(path))
                    throw std::runtime_error("The preset file " + path.string() + " exists already.");
                fs::rename(staged, path);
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
