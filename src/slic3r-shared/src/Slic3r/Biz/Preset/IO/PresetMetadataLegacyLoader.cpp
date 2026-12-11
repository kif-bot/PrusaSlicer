#include "Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Domain/Constants.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Uuid.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include <fmt/format.h>

namespace Slic3r::Biz::Preset::IO {

Domain::Preset::EvaluatedPresetMetadata create_preset_metadata(const std::string& name)
{
    return Domain::Preset::EvaluatedPresetMetadata{
        .root_id    = generate_uuid(),
        .id         = generate_uuid(),
        .name       = name,
        .conditions = {}
    };
}

Domain::Preset::EvaluatedPresetMetadatas create_preset_metadatas(const std::string& name, size_t n)
{
    return Domain::Preset::EvaluatedPresetMetadatas{n, create_preset_metadata(name)};
}

Domain::Preset::EvaluatedPresetMetadatas create_preset_metadatas(const std::vector<std::string>& names)
{
    const size_t n = names.size();
    Domain::Preset::EvaluatedPresetMetadatas ret{n};
    for (size_t i = 0; i < n; ++i) {
        ret[i] = create_preset_metadata(names[i]);
    }
    return ret;
}

bool match_tool(
    const Domain::Preset::HwToolConfig& tool,
    const LegacyHwToolConfig& legacy_tool
)
{
    return (!legacy_tool.nozzle_diameter.has_value()
            || legacy_tool.nozzle_diameter.value()
                == std::get<double>(tool.features.at("nozzle_diameter")))
        && (!legacy_tool.nozzle_high_flow.has_value()
            || legacy_tool.nozzle_high_flow.value()
                == std::get<bool>(tool.features.at("nozzle_high_flow")));
}

// The nozzle of a tool of a 2.x printer, for a message: "0.2 mm", "0.4 mm high flow", ...
static std::string describe_nozzle(const LegacyHwToolConfig& legacy_tool)
{
    const std::optional<bool> high_flow = legacy_tool.nozzle_high_flow;
    if (legacy_tool.nozzle_diameter.has_value()) {
        const double diameter = legacy_tool.nozzle_diameter.value();
        if (!high_flow.has_value())
            // TRN {} is the diameter of a nozzle.
            return fmt::format(fmt::runtime(_u8L("{} mm")), diameter);
        return fmt::format(
            // TRN {} is the diameter of a nozzle.
            fmt::runtime(*high_flow ? _u8L("{} mm high flow") : _u8L("{} mm standard flow")),
            diameter
        );
    }
    return high_flow.value_or(false) ? _u8L("high flow") : _u8L("standard flow");
}

// The vendor a 2.x printer preset names in its printer notes (PRINTER_VENDOR_CREALITY: CREALITY),
// empty when it names none.
static std::string legacy_printer_vendor(const std::string& printer_notes)
{
    constexpr std::string_view keyword{"PRINTER_VENDOR_"};
    const size_t start = printer_notes.find(keyword);
    if (start == std::string::npos)
        return {};
    const auto first = printer_notes.begin() + static_cast<std::ptrdiff_t>(start + keyword.size());
    const auto last  = std::find_if(
        first,
        printer_notes.end(),
        [](const unsigned char c) { return std::isalnum(c) == 0 && c != '_'; }
    );
    return std::string{first, last};
}

// Why a 2.x configuration whose printer has no printer profile in PrusaSlicer 3.0 is not loaded
// (#658): it names the printer preset and the printer model or the vendor of the 2.x printer.
static LegacyPresetError no_printer_profile(const LegacyPresetMetadata& legacy_preset)
{
    const std::string& name  = legacy_preset.printer_settings_id;
    const std::string& model = legacy_preset.printer_model;
    const std::string vendor = legacy_printer_vendor(legacy_preset.printer_notes);
    std::string message;
    if (!model.empty()) {
        const std::string printer = vendor.empty() ?
            "\"" + model + "\"" :
            fmt::format(
                // TRN {0} is a printer model of PrusaSlicer 2.x (ENDER3V2), {1} its vendor (CREALITY).
                fmt::runtime(_u8L("\"{0}\" by {1}")),
                model,
                vendor
            );
        message = name.empty() ?
            fmt::format(
                // TRN {0} is a printer model of PrusaSlicer 2.x, e.g. "ENDER3V2" by CREALITY.
                fmt::runtime(_u8L("The configuration of PrusaSlicer 2.x is for the printer model "
                    "{0}, for which PrusaSlicer 3.0 has no printer profile.")),
                printer
            ) :
            fmt::format(
                // TRN {0} is the name of a printer preset of PrusaSlicer 2.x, {1} its printer model,
                // e.g. "ENDER3V2" by CREALITY.
                fmt::runtime(_u8L("The printer preset \"{0}\" of PrusaSlicer 2.x is for the "
                    "printer model {1}, for which PrusaSlicer 3.0 has no printer "
                    "profile.")),
                name,
                printer
            );
    } else if (!vendor.empty()) {
        message = name.empty() ?
            fmt::format(
                // TRN {0} is the vendor of a printer of PrusaSlicer 2.x (CREALITY).
                fmt::runtime(_u8L("The configuration of PrusaSlicer 2.x names no printer model, "
                    "only the vendor {0}, so PrusaSlicer 3.0 has no printer profile "
                    "for it.")),
                vendor
            ) :
            fmt::format(
                // TRN {0} is the name of a printer preset of PrusaSlicer 2.x, {1} the vendor of its
                // printer (CREALITY).
                fmt::runtime(_u8L("The printer preset \"{0}\" of PrusaSlicer 2.x names no printer "
                    "model, only the vendor {1}, so PrusaSlicer 3.0 has no printer "
                    "profile for it.")),
                name,
                vendor
            );
    } else {
        message = name.empty() ?
            _u8L("The configuration of PrusaSlicer 2.x names no printer model (a "
                "custom printer), so PrusaSlicer 3.0 has no printer profile for it.") :
            fmt::format(
                // TRN {0} is the name of a printer preset of PrusaSlicer 2.x.
                fmt::runtime(_u8L("The printer preset \"{0}\" of PrusaSlicer 2.x names no printer "
                    "model (a custom printer), so PrusaSlicer 3.0 has no printer "
                    "profile for it.")),
                name
            );
    }
    return LegacyPresetError{
        .kind    = LegacyPresetError::Kind::NoPrinterProfile,
        .message = std::move(message)
    };
}

std::string legacy_printer_way_out(const LegacyConfigSource source)
{
    switch (source) {
    case LegacyConfigSource::Project:
        // TRN "File > Import > Import STL/3MF" is a menu path of the application;
        // --printer-profile, --print-profile and --material-profile are command line options.
        return _u8L("To slice its objects with a printer of PrusaSlicer 3.0, load only its "
            "geometry: with File > Import > Import STL/3MF in the application, or "
            "in the command line by giving a printer, a print and a material "
            "profile (--printer-profile, --print-profile, --material-profile).");
    case LegacyConfigSource::CommandLineConfiguration:
        // TRN --printer-profile, --print-profile and --material-profile are command line options.
        return _u8L("To slice with a printer of PrusaSlicer 3.0, give a printer, a print "
            "and a material profile (--printer-profile, --print-profile, "
            "--material-profile) instead of this configuration.");
    }
    return {};
}

// Fits the tools of a printer configuration to the nozzles of the extruders of a 2.x printer: a
// tool whose nozzle differs is replaced by a tool of the vendor with that nozzle. Why it cannot be
// fitted otherwise. `renamed` is set when a tool was replaced (the name of the configuration names
// its tools).
static std::optional<std::string> fit_legacy_tools(
    Domain::Preset::HwPrinterConfig& hw_config,
    const Domain::Preset::VendorBundle& vendor_bundle,
    const LegacyHwToolConfigs& legacy_tools,
    bool& renamed
)
{
    const HwConfigEvaluator hw_config_evaluator;
    for (size_t i = 0; i < hw_config.tools.size(); ++i) {
        auto& tool              = hw_config.tools.at(i);
        const auto& legacy_tool = legacy_tools.at(i);

        if (match_tool(tool, legacy_tool))
            continue;

        auto tools_it = hw_config_evaluator.iterate_tools(
            hw_config,
            vendor_bundle.vendor_data.defs.at(Domain::PrinterTechnology::FFF).tools
        );

        bool tool_found = false;
        for (const auto& tool_def : tools_it) {
            auto loc_tool = from_def(vendor_bundle.vendor_data, tool_def);

            if (match_tool(loc_tool, legacy_tool)) {
                tool       = loc_tool;
                tool_found = true;
                break;
            }
        }

        if (!tool_found) {
            // PrusaSlicer 3.0 has the tools of the vendor profiles only: a tool made for this
            // nozzle would have no definition, and a printer configuration with it cannot be
            // used (#705).
            return fmt::format(
                // TRN 1st {} is a nozzle, e.g. "0.2 mm high flow"; 2nd {} is the number of the
                // extruder of the printer.
                fmt::runtime(_u8L("The printer model has no {} nozzle (extruder {}).")),
                describe_nozzle(legacy_tool),
                i + 1
            );
        }

        renamed = true;
    }
    return std::nullopt;
}

bool legacy_gcode_issues_m600(std::string_view gcode)
{
    // The G-code without its comments and the text of the macro language (blanked, so that the
    // G-code around it stays in place). In the macro language `;` ends a statement and a string
    // may hold any text: neither is G-code.
    std::string code;
    code.reserve(gcode.size());
    int depth      = 0;
    bool in_string = false;
    bool escaped   = false;
    bool comment   = false;
    for (const char c : gcode) {
        if (c == '\n' || c == '\r') {
            comment = false;
            code.push_back('\n');
            continue;
        }
        if (comment)
            continue;
        if (depth > 0) {
            if (in_string) {
                if (escaped)
                    escaped = false;
                else if (c == '\\')
                    escaped = true;
                else if (c == '"')
                    in_string = false;
            } else if (c == '"') {
                in_string = true;
            } else if (c == '{' || c == '[') {
                ++depth;
            } else if (c == '}' || c == ']') {
                --depth;
            }
            code.push_back(' ');
        } else if (c == ';') {
            comment = true;
        } else if (c == '{' || c == '[') {
            depth = 1;
            code.push_back(' ');
        } else {
            code.push_back(c);
        }
    }

    const auto is_space = [](char c) { return c == ' ' || c == '\t'; };
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    size_t line_begin = 0;
    while (line_begin < code.size()) {
        size_t line_end = code.find('\n', line_begin);
        if (line_end == std::string::npos)
            line_end = code.size();
        const std::string_view line{std::string_view{code}.substr(line_begin, line_end - line_begin)};
        line_begin = line_end + 1;

        size_t i = 0;
        const auto skip_spaces = [&]() {
            while (i < line.size() && is_space(line[i]))
                ++i;
        };
        skip_spaces();
        // A line number.
        if (i + 1 < line.size() && (line[i] == 'N' || line[i] == 'n') && is_digit(line[i + 1])) {
            for (++i; i < line.size() && is_digit(line[i]); ++i)
                ;
            skip_spaces();
        }
        if (i + 1 >= line.size() || (line[i] != 'M' && line[i] != 'm'))
            continue;
        const size_t number_begin = ++i;
        while (i < line.size() && is_digit(line[i]))
            ++i;
        std::string_view number{line.substr(number_begin, i - number_begin)};
        while (number.size() > 1 && number.front() == '0')
            number.remove_prefix(1);
        if (number == "600" && (i == line.size() || is_space(line[i])))
            return true;
    }
    return false;
}

// The words of a text, upper case: "Original Prusa i3 MK3S MMU2S" -> ORIGINAL, PRUSA, I3, MK3S,
// MMU2S; "PRINTER_MODEL_MK3SMMU3" -> PRINTER, MODEL, MK3SMMU3. A dot belongs to a word (MK3.5)
// unless it ends or starts it. MMU followed by 2, 2S or 3 is also a word: "MMU 2S", "MMU-2S" ->
// MMU, 2S, MMU2S.
static std::set<std::string> upper_words(const std::string& text)
{
    std::set<std::string> words;
    std::string word;
    std::string previous;
    const auto add = [&words, &word, &previous]
    {
        while (!word.empty() && word.back() == '.')
            word.pop_back();
        const size_t start = word.find_first_not_of('.');
        if (start != std::string::npos) {
            std::string added = word.substr(start);
            if (previous == "MMU" && (added == "2" || added == "2S" || added == "3"))
                words.insert(previous + added);
            words.insert(added);
            previous = std::move(added);
        }
        word.clear();
    };
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '.')
            word.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        else
            add();
    }
    add();
    return words;
}

namespace {

// A printer configuration of the vendor with a multi-material unit (a feeder) for the printer
// model of a 2.x printer.
struct MmuCandidate
{
    Domain::Preset::HwPrinterConfig hw_config;
    // The words that name it: its multi-material unit (MMU3; MMU2S and MMU2), and its printer model
    // of PrusaSlicer 2.x (MK3SMMU3).
    std::set<std::string> names;
};

// The candidate a text names: the one candidate one of whose names is a word of the text. None
// when it names none of them, or more than one.
std::optional<std::pair<size_t, std::string>> named_candidate(
    const std::string& text,
    const std::vector<MmuCandidate>& candidates,
    const std::vector<size_t>& among
)
{
    const std::set<std::string> words = upper_words(text);
    std::optional<std::pair<size_t, std::string>> named;
    for (const size_t i : among) {
        const auto name = std::ranges::find_if(
            candidates[i].names,
            [&words](const std::string& n) { return words.contains(n); }
        );
        if (name == candidates[i].names.end())
            continue;
        if (named.has_value())
            return std::nullopt;
        named = std::make_pair(i, *name);
    }
    return named;
}

// A printer configuration fitted to the extruders of a 2.x printer (see fit_legacy_tools()).
// Why it cannot be fitted otherwise.
std::optional<std::string> fit_printer_config(
    Domain::Preset::HwPrinterConfig& hw_config,
    const Domain::Preset::VendorBundle& vendor_bundle,
    const LegacyHwToolConfigs& legacy_tools
)
{
    while (!hw_config.tools.empty() && hw_config.tool_count > hw_config.tools.size())
        hw_config.tools.emplace_back(hw_config.tools.front());
    if (legacy_tools.size() < hw_config.tools.size())
        return "The configuration has "
            + std::to_string(legacy_tools.size())
            + " extruder(s), the printer model has "
            + std::to_string(hw_config.tools.size())
            + ".";
    bool renamed = false;
    if (std::optional<std::string> issue =
            fit_legacy_tools(hw_config, vendor_bundle, legacy_tools, renamed))
        return issue;
    if (renamed) {
        hw_config.name = Domain::Preset::suggest_name(hw_config, vendor_bundle.vendor_data, false);
        hw_config.short_name =
            Domain::Preset::suggest_name(hw_config, vendor_bundle.vendor_data, true);
    }
    return std::nullopt;
}

// The printer configuration with a multi-material unit a 2.x printer is loaded as (#695): a single
// extruder multi-material printer (single_extruder_multi_material = 1, more than one extruder) of
// a printer model without a multi-material unit in PrusaSlicer 2.x (a printer preset of the MK3S
// with single_extruder_multi_material switched on), with more filaments than `matched` (the
// printer configuration of its printer model) has slots:
//
// The candidates are the printer configurations of the vendor for the same printer with a
// multi-material unit (MK3S: MMU2S, MMU3) whose tool has the nozzle of the 2.x printer (its
// extruders share one nozzle: that of the first one).
//
// The first of the parent preset (`inherits`), the name and the printer notes of the 2.x printer
// that names exactly one candidate (a word of it is the multi-material unit of the candidate,
// "MMU2S", or its 2.x printer model, "MK3SMMU2S") decides. Without one, the candidate listed last
// by the vendor (the newest multi-material unit, MK3S: MMU3) is used.
//
// It is used when it has a slot for each filament. Otherwise the 2.x printer is loaded as without
// this rule (it is refused, see load_legacy_preset_metadata()): filaments are never dropped.
//
// None when the rule does not apply, no candidate has the nozzle, or the candidate has too few
// slots: the 2.x printer is then loaded as without this rule.
std::optional<std::pair<Domain::Preset::HwPrinterConfig, LegacyMmuVariant>> mmu_variant_of(
    const LegacyPresetMetadata& legacy_preset,
    const Domain::Preset::HwPrinterConfigTemplate& matched,
    const Domain::Preset::HwPrinterConfig& matched_config,
    const Domain::Preset::VendorBundle& vendor_bundle
)
{
    // In a 2.x printer of this kind each extruder is a filament; a project or a configuration
    // names a filament preset for each of them.
    const size_t filaments =
        std::max(legacy_preset.material_settings_id.size(), legacy_preset.tools.size());
    if (matched_config.technology != Domain::PrinterTechnology::FFF
        || !legacy_preset.single_extruder_multi_material
        || legacy_preset.tools.size() < 2
        || !matched.feeders.empty()
        || filaments <= matched_config.material_slot_count())
        return std::nullopt;
    // A printer that changes the filament by hand at a tool change has no multi-material unit:
    // it is refused with the advice to use color changes.
    if (legacy_gcode_issues_m600(legacy_preset.toolchange_gcode))
        return std::nullopt;

    const Domain::Preset::VendorData& vendor_data = vendor_bundle.vendor_data;
    const HwConfigEvaluator hw_config_evaluator;
    std::vector<MmuCandidate> candidates;
    for (const Domain::Preset::HwPrinterConfigTemplate& templ : vendor_data.printer_configs) {
        if (&templ == &matched || templ.printer != matched.printer || templ.feeders.empty())
            continue;
        MmuCandidate candidate{
            .hw_config = hw_config_evaluator.create_printer_config(templ, vendor_data)
        };
        if (candidate.hw_config.technology != Domain::PrinterTechnology::FFF)
            continue;
        for (const Domain::Preset::HwFeederConfigTemplate& feeder : templ.feeders)
            if (const Domain::Preset::HwFeederConfigDef* def =
                    vendor_data.find_feeder_config_def_by_id(feeder.id))
            {
                for (const std::string& name : {def->name, def->model.model, def->model.base_model})
                    if (!name.empty())
                        candidate.names.insert(name);
            }
        for (const std::string& model : templ.legacy_printer_model)
            candidate.names.insert(model);
        // Compared as words of a text are.
        std::set<std::string> names;
        for (const std::string& name : candidate.names)
            for (const std::string& word : upper_words(name))
                names.insert(word);
        candidate.names = std::move(names);
        // The extruders of the 2.x printer share the nozzle of the first one; a unit without it is
        // no candidate.
        if (fit_printer_config(candidate.hw_config, vendor_bundle, {legacy_preset.tools.front()}))
            continue;
        candidates.push_back(std::move(candidate));
    }
    if (candidates.empty())
        return std::nullopt;

    std::vector<size_t> among(candidates.size());
    for (size_t i = 0; i < candidates.size(); ++i)
        among[i] = i;

    LegacyMmuVariant variant{.filament_count = filaments};
    std::optional<size_t> picked;
    const std::array<std::pair<const std::string*, LegacyMmuVariant::Source>, 3> sources{{
        {&legacy_preset.printer_inherits, LegacyMmuVariant::Source::Inherits},
        {&legacy_preset.printer_settings_id, LegacyMmuVariant::Source::Name},
        {&legacy_preset.printer_notes, LegacyMmuVariant::Source::Notes},
    }};
    for (const auto& [text, source] : sources) {
        if (const auto named = named_candidate(*text, candidates, among)) {
            picked         = named->first;
            variant.source = source;
            variant.named  = named->second;
            break;
        }
    }
    if (!picked.has_value()) {
        picked         = among.back();
        variant.source = LegacyMmuVariant::Source::Default;
    }

    MmuCandidate& candidate = candidates[*picked];
    if (filaments > candidate.hw_config.material_slot_count())
        return std::nullopt;
    variant.printer_name = candidate.hw_config.name;
    for (const size_t i : among)
        if (i != *picked && filaments <= candidates[i].hw_config.material_slot_count())
            variant.other_printer_names.push_back(candidates[i].hw_config.name);
    return std::make_pair(std::move(candidate.hw_config), std::move(variant));
}

} // namespace

tl::expected<Domain::Preset::SelectedPresetMetadata, LegacyPresetError> load_legacy_preset_metadata(
    const LegacyPresetMetadata& legacy_preset,
    const Domain::ConfigPack& config,
    const Domain::Preset::Bundle& preset_bundle,
    std::optional<LegacyMmuVariant>* mmu_variant
)
{
    if (mmu_variant != nullptr)
        mmu_variant->reset();
    Domain::Preset::HwPrinterConfig hw_config{.id = generate_uuid(), .name = legacy_preset.printer_settings_id};
    const auto printer_model = legacy_preset.printer_model;

    if (printer_model.empty())
        return tl::unexpected{no_printer_profile(legacy_preset)};

    // Try to find template with given printer model name
    std::optional<std::tuple<
        std::reference_wrapper<const Domain::Preset::VendorBundle>,
        std::reference_wrapper<const Domain::Preset::HwPrinterConfigTemplate>>>
        printer_config;

    for (const auto& vendor_bundle : preset_bundle.vendor_bundles | std::views::values) {
        const auto* printer_config_template =
            vendor_bundle.vendor_data.find_printer_config_template_by_legacy_printer_model(
                printer_model
            );
        if (printer_config_template == nullptr)
            continue;

        printer_config = {std::cref(vendor_bundle), std::cref(*printer_config_template)};
        break;
    }

    std::optional<std::tuple<
        std::reference_wrapper<const Domain::Preset::VendorBundle>,
        std::reference_wrapper<const Domain::Preset::HwPrinterConfigDef>>>
        printer_def;

    HwConfigEvaluator hw_config_evaluator;
    if (printer_config.has_value()) {
        hw_config = hw_config_evaluator.create_printer_config(
            std::get<1>(printer_config.value()).get(),
            std::get<0>(printer_config.value()).get().vendor_data
        );
    } else {
        // Try to find bundle with printer config def

        for (const auto& vendor_bundle : preset_bundle.vendor_bundles | std::views::values) {
            const auto* p = vendor_bundle.vendor_data.find_printer_config_def_by_legacy_printer_model(printer_model);
            if (p != nullptr) {
                printer_def = std::make_tuple(std::cref(vendor_bundle), std::cref(*p));
                break;
            }
        }
        if (printer_def.has_value()) {
            hw_config = from_def(
                std::get<0>(printer_def.value()).get().vendor_data,
                std::get<1>(printer_def.value()).get()
            );
        } else {
            // TODO: if no def found, build it from scratch
            // this snippet will create configuration, but it has no vendor_id
            // which leads to issues down the stream (we don't have list of tool items to present, for instance)
            // we need to fix these issues before enabling it here
            
            // hw_config = new_scratch_config(
            //     legacy_preset.technology,
            //     legacy_preset.printer_settings_id,
            //     legacy_preset.tools.size()
            // );

            return tl::unexpected{no_printer_profile(legacy_preset)};
        }

    }

    // update tools if needed
    if (hw_config.technology == Domain::PrinterTechnology::FFF && (printer_config.has_value() || printer_def.has_value())) {
        const auto& vendor_bundle =
            (printer_config.has_value() ? std::get<0>(printer_config.value()) :
                                          std::get<0>(printer_def.value()))
                .get();
        // The configuration may describe fewer extruders than the printer has (e.g. a nozzle
        // diameter of one extruder for a printer with two), or a nozzle the printer model has no
        // tool for.
        if (std::optional<std::string> issue =
                fit_printer_config(hw_config, vendor_bundle, legacy_preset.tools))
            return tl::unexpected{LegacyPresetError{.message = std::move(*issue)}};

        // A single extruder multi-material printer of a printer model without a multi-material
        // unit is loaded with the multi-material unit of its printer model (#695).
        if (printer_config.has_value()) {
            auto variant = mmu_variant_of(
                legacy_preset,
                std::get<1>(printer_config.value()).get(),
                hw_config,
                vendor_bundle
            );
            if (variant.has_value()) {
                hw_config = std::move(variant->first);
                if (mmu_variant != nullptr)
                    *mmu_variant = std::move(variant->second);
            }
        }
    }
    Domain::Preset::SelectedPresetMetadata ret {.hw_config = hw_config};
    ret.printer = create_preset_metadata(legacy_preset.printer_settings_id);
    ret.print = create_preset_metadata(legacy_preset.print_settings_id);
    ret.tools = create_preset_metadatas(legacy_preset.print_settings_id, hw_config.tools.size());
    ret.materials = create_preset_metadatas(legacy_preset.material_settings_id);
    // More materials than the printer has slots for (e.g. the filament names of a multi-material
    // configuration with a single-material printer).
    if (hw_config.technology == Domain::PrinterTechnology::FFF
        && ret.materials.size() > hw_config.material_slot_count()) {
        // PrusaSlicer 3.0 has the filament slots of the printer model only (#695).
        const int filaments = static_cast<int>(ret.materials.size());
        const int slots     = static_cast<int>(hw_config.material_slot_count());
        const int extruders = static_cast<int>(legacy_preset.tools.size());
        const std::string lists_filaments = legacy_preset.printer_settings_id.empty() ?
            fmt::format(
                fmt::runtime(
                    // TRN {0} is the number of filaments of a configuration of PrusaSlicer 2.x.
                    _L_PLURAL_u8("The configuration lists {0} filament.",
                        "The configuration lists {0} filaments.",
                        filaments
                    )
                ),
                filaments
            ) :
            fmt::format(
                fmt::runtime(
                    // TRN {0} is the name of the printer preset of a configuration of PrusaSlicer
                    // 2.x, {1} is the number of filaments the configuration lists.
                    _L_PLURAL_u8("The configuration of the printer preset \"{0}\" lists {1} filament.",
                        "The configuration of the printer preset \"{0}\" lists {1} filaments.",
                        filaments
                    )
                ),
                legacy_preset.printer_settings_id,
                filaments
            );
        const std::string cannot_load = fmt::format(
            fmt::runtime(
                // TRN {0} is the name of a printer (its model and nozzle), {1} is the number of
                // its filament slots.
                _L_PLURAL_u8("PrusaSlicer 3.0 loads it as {0}, which has {1} filament slot, so it cannot be loaded.",
                    "PrusaSlicer 3.0 loads it as {0}, which has {1} filament slots, so it cannot be loaded.",
                    slots
                )
            ),
            hw_config.name,
            slots
        );
        // The advice depends on where the extra filaments come from: a filament change by hand
        // at each tool change, more extruders than slots (a multi-material printer), or more
        // filament selections than extruders.
        // Only a printer without a multi-material unit (one slot): with one, the user can keep
        // several filaments.
        const bool m600_tool_change = legacy_preset.single_extruder_multi_material && extruders > slots
            && slots == 1 && legacy_gcode_issues_m600(legacy_preset.toolchange_gcode);
        const std::string advice = m600_tool_change ?
            fmt::format(
                fmt::runtime(
                    // TRN {0} is a number of extruders. M600 is a G-code command, Extruders the
                    // name of a setting of PrusaSlicer 2.x.
                    _u8L("Its tool change G-code changes the filament by hand (M600). In "
                         "PrusaSlicer 3.0, print with one filament and use color changes instead: "
                         "set Extruders to {0} in PrusaSlicer 2.x (Printer Settings > General > "
                         "Capabilities, in Expert mode) and save a copy of the project or export the "
                         "configuration again.")
                ),
                slots
            ) :
            extruders > slots ?
            fmt::format(
                fmt::runtime(
                    // TRN {0} is a number of extruders.
                    _u8L("If the printer has fewer extruders, set Extruders to {0} or fewer in "
                         "PrusaSlicer 2.x (Printer Settings > General > Capabilities, in Expert "
                         "mode), reassign any objects that use the removed extruders to the "
                         "remaining ones, and save a copy of the project or export the "
                         "configuration again.")
                ),
                slots
            ) :
            fmt::format(
                fmt::runtime(
                    // TRN {0} is a number of filaments.
                    _u8L("Select {0} or fewer filaments in PrusaSlicer 2.x and save a copy of the "
                         "project or export the configuration again.")
                ),
                slots
            );
        return tl::unexpected{
            LegacyPresetError{.message = lists_filaments + " " + cannot_load + " " + advice}
        };
    }

    // Now we need to synthesize conditions for all presets
    // We can't use compatibility conditions as the variable names and values changed between
    // Slicer 2.x and 3.x.
    // But we have valid hw config, so we can pin individual preset types to hw components
    auto pin_printer = [&hw_config](std::vector<std::string>& dest)
    {
        dest.push_back(
            fmt::format(
                R"(printer.model == "{}" and printer.base_model == "{}")",
                hw_config.model.model,
                hw_config.model.base_model
            )
        );

        // pin feeder
        if (hw_config.feeders.empty()) {
            return;
        }

        ASSERT(hw_config.feeders.size() == 1);
        const auto& feeder_model = hw_config.feeders.begin()->second.model;
        dest.push_back(
            fmt::format(
                R"(feeder.model == "{}" and feeder.base_model == "{}")",
                feeder_model.model,
                feeder_model.base_model
            )
        );

    };

    auto pin_tool = [&hw_config](size_t idx, std::vector<std::string>& dest)
    {
        const auto& tool = hw_config.tools.at(idx);
        if (auto it = tool.features.find("nozzle_diameter"); it != tool.features.end()) {
            dest.push_back(fmt::format("tool.nozzle_diameter == {}", std::get<double>(it->second)));
        }
        if (auto it = tool.features.find("nozzle_high_flow"); it != tool.features.end()) {
            bool val;
            val = std::get<bool>(it->second);
            if (val) {
                dest.emplace_back("tool.nozzle_high_flow");
            }
        }
    };

    auto pin_layer_height = [&config](std::vector<std::string>& dest)
    {
         auto it = std::visit(
            Domain::overloaded{
                [](const Domain::ConfigPackFDM& config)
                { return config.get_print().find("layer_height"); },
                [](const Domain::ConfigPackSLA& config)
                { return config.sla_print_settings.find("layer_height"); }
            },
            config
        );
        ASSERT(it.item);
        auto layer_height = it.item->get<double>();
        dest.push_back(fmt::format("print.layer_height == {}", layer_height));
    };

    const auto is_fdm = hw_config.technology == Domain::PrinterTechnology::FFF;
    pin_printer(ret.printer.conditions);
    pin_printer(ret.print.conditions);

    for (size_t i = 0; i < ret.tools.size(); i++) {
        auto& tool = ret.tools.at(i);
        pin_printer(tool.conditions);
        if (is_fdm) {
            pin_tool(i, tool.conditions);
        } else {
            pin_layer_height(tool.conditions);
        }
    }

    for (size_t i = 0; i < ret.materials.size(); i++) {
        auto& mat = ret.materials.at(i);
        pin_printer(mat.conditions);
        if (is_fdm) {
            auto tool_idx =
                Domain::Preset::MaterialIterator::from_slot_index(hw_config, i).tool_index();
            pin_tool(tool_idx, mat.conditions);
        } else {
            pin_layer_height(mat.conditions);
        }
    }

    return ret;
}

void fit_legacy_project_to_slots(Domain::ConfigPackFDM& config, std::size_t slot_count)
{
    Domain::ConfigItems& project = config.project.items;

    // A color per slot: the slots added get the color of the first one, as they get its filament.
    std::vector<std::string> colors = project.opt("extruder_colour").get<std::vector<std::string>>();
    if (!colors.empty() && colors.size() < slot_count) {
        colors.resize(slot_count, colors.front());
        project.opt("extruder_colour").set(std::move(colors));
    }

    // The purge volumes [from][to] of 2.x are for its extruders; the wipe tower reads a row per
    // slot. The values of the extruders stay, the new ones are what PrusaSlicer 3.0 computes for a
    // resized matrix (ProjectSettingsInteractor::get_wiping_volumes_data()).
    const std::vector<double> old_matrix =
        project.opt("wiping_volumes_matrix").get<std::vector<double>>();
    const std::size_t old_count = std::size_t(std::sqrt(double(old_matrix.size())) + Domain::EPSILON);
    if (old_count * old_count != old_matrix.size() || old_count >= slot_count)
        return;
    const double printer_purging = config.printer.items.opt("multimaterial_purging").get<double>();
    std::vector<double> matrix;
    matrix.reserve(slot_count * slot_count);
    for (std::size_t from = 0; from < slot_count; ++from) {
        for (std::size_t to = 0; to < slot_count; ++to) {
            if (from < old_count && to < old_count) {
                matrix.push_back(old_matrix[from * old_count + to]);
            } else if (from == to || to >= config.filament.size()) {
                matrix.push_back(0.);
            } else {
                const double multiplier =
                    config.filament[to].items.opt("filament_purge_multiplier").get<Domain::Percentage>().value;
                matrix.push_back(printer_purging * multiplier / 100.);
            }
        }
    }
    project.opt("wiping_volumes_matrix").set(std::move(matrix));
}

tl::expected<Biz::Config::PresetAndConfig, LegacyPresetError> make_legacy_preset_and_config(
    const LegacyPresetMetadata& legacy_preset,
    Domain::ConfigPack config_pack,
    const Domain::Preset::Bundle& preset_bundle,
    std::optional<LegacyMmuVariant>* mmu_variant
)
{
    if (mmu_variant != nullptr)
        mmu_variant->reset();
    std::optional<LegacyMmuVariant> variant;
    tl::expected<Domain::Preset::SelectedPresetMetadata, LegacyPresetError> result{
        load_legacy_preset_metadata(legacy_preset, config_pack, preset_bundle, &variant)
    };
    if (!result.has_value()) {
        return tl::unexpected{result.error()};
    }
    Domain::Preset::SelectedPresetMetadata& preset_metadata = result.value();

    const size_t n_tools = preset_metadata.hw_config.tool_count;
    if (auto* fdm_config = std::get_if<Domain::ConfigPackFDM>(&config_pack)) {
        if (fdm_config->tool.size() > n_tools) {
            fdm_config->tool.resize(n_tools);
            fdm_config->resize_tool_parity_items(n_tools, true);
        }
    }

    const std::size_t slot_count{preset_metadata.hw_config.material_slot_count()};
    // Loaded with a multi-material unit (#695): its filaments are in the first slots, the slots
    // its objects do not use get the first filament.
    if (variant.has_value() && !preset_metadata.materials.empty()) {
        while (preset_metadata.materials.size() < slot_count)
            preset_metadata.materials.push_back(preset_metadata.materials.front());
        if (auto* fdm_config = std::get_if<Domain::ConfigPackFDM>(&config_pack);
            fdm_config != nullptr && !fdm_config->filament.empty())
        {
            while (fdm_config->filament.size() < slot_count)
                fdm_config->filament.push_back(fdm_config->filament.front());
        }
        if (auto* fdm_config = std::get_if<Domain::ConfigPackFDM>(&config_pack))
            fit_legacy_project_to_slots(*fdm_config, slot_count);
    }
    // If there is a single material for a multi slot printer,
    // copy the first material to all the slots.
    if (preset_metadata.materials.size() == 1 && slot_count > 1) {
        Domain::ConfigPackFDM* config_pack_fdm{std::get_if<Domain::ConfigPackFDM>(&config_pack)};
        while (preset_metadata.materials.size() < slot_count) {
            preset_metadata.materials.push_back(preset_metadata.materials.front());
            if (config_pack_fdm) {
                config_pack_fdm->filament.push_back(config_pack_fdm->filament.front());
            }
        }
    }

    // The configuration may describe a printer differently from the matched one, e.g. with fewer
    // extruders: such a configuration is reported instead of being used.
    tl::expected<Biz::Config::PresetAndConfig, std::string> checked{
        Biz::Config::PresetAndConfig::check(std::move(preset_metadata), std::move(config_pack))
    };
    if (!checked.has_value())
        return tl::unexpected{LegacyPresetError{.message = std::move(checked.error())}};
    if (mmu_variant != nullptr)
        *mmu_variant = std::move(variant);
    return std::move(checked.value());
}

std::string describe_legacy_mmu_variant(
    const LegacyPresetMetadata& legacy_preset,
    const LegacyMmuVariant& variant
)
{
    const int filaments         = static_cast<int>(variant.filament_count);
    const std::string loaded_as = legacy_preset.printer_settings_id.empty() ?
        fmt::format(
            fmt::runtime(
                // TRN {0} is a printer model of PrusaSlicer 2.x (e.g. MK3S), {1} is the number of
                // filaments of its single extruder multi-material printer, {2} is the name of a
                // printer of PrusaSlicer 3.0 with a multi-material unit.
                _L_PLURAL_u8("PrusaSlicer 3.0 loads the printer of the configuration (printer model {0}, "
                    "single extruder multi material with {1} filament) as {2}.",
                    "PrusaSlicer 3.0 loads the printer of the configuration (printer model {0}, "
                    "single extruder multi material with {1} filaments) as {2}.",
                    filaments
                )
            ),
            legacy_preset.printer_model,
            filaments,
            variant.printer_name
        ) :
        fmt::format(
            fmt::runtime(
                // TRN {0} is the name of a printer preset of PrusaSlicer 2.x, {1} is its printer
                // model (e.g. MK3S), {2} is the number of filaments of its single extruder
                // multi-material printer, {3} is the name of a printer of PrusaSlicer 3.0 with a
                // multi-material unit.
                _L_PLURAL_u8("PrusaSlicer 3.0 loads the printer preset \"{0}\" (printer model {1}, single "
                    "extruder multi material with {2} filament) as {3}.",
                    "PrusaSlicer 3.0 loads the printer preset \"{0}\" (printer model {1}, single "
                    "extruder multi material with {2} filaments) as {3}.",
                    filaments
                )
            ),
            legacy_preset.printer_settings_id,
            legacy_preset.printer_model,
            filaments,
            variant.printer_name
        );
    std::string why;
    switch (variant.source) {
    case LegacyMmuVariant::Source::Inherits:
        why = fmt::format(
            fmt::runtime(
                // TRN {0} is the name of a printer preset of PrusaSlicer 2.x, {1} names a
                // multi-material unit (e.g. MMU2S).
                _u8L("Its parent preset \"{0}\" names {1}.")
            ),
            legacy_preset.printer_inherits,
            variant.named
        );
        break;
    case LegacyMmuVariant::Source::Name:
        why = fmt::format(
            fmt::runtime(
                // TRN {0} names a multi-material unit (e.g. MMU2S).
                _u8L("The name of the printer preset names {0}.")
            ),
            variant.named
        );
        break;
    case LegacyMmuVariant::Source::Notes:
        why = fmt::format(
            fmt::runtime(
                // TRN {0} names a multi-material unit (e.g. MMU3).
                _u8L("Its printer notes name {0}.")
            ),
            variant.named
        );
        break;
    case LegacyMmuVariant::Source::Default:
        why = _u8L("It names no multi-material unit, so the newest one for its printer model is used.");
        if (!variant.other_printer_names.empty()) {
            std::string others;
            for (const std::string& name : variant.other_printer_names)
                others += (others.empty() ? "" : ", ") + name;
            const std::string switch_to = fmt::format(
                fmt::runtime(
                    // TRN {0} is the name of a printer of PrusaSlicer 3.0 with another multi-material
                    // unit (e.g. Prusa MK3S & MK3S+ MMU2S 0.4), or a comma-separated list of such names.
                    _L_PLURAL_u8("If the printer has another multi-material unit, switch the printer to {0}.",
                        "If the printer has another multi-material unit, switch the printer to one of {0}.",
                        static_cast<int>(variant.other_printer_names.size())
                    )
                ),
                others
            );
            why += " " + switch_to;
        }
        break;
    }
    return loaded_as + " " + why;
}

} // namespace Slic3r::Biz::Preset::IO
