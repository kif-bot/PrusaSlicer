#include "libslic3r/GCode/PostProcessChain.hpp"

#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"
#include "Slic3r/Biz/libpgcode/Sections.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Log.hpp"
#include "libslic3r/CanceledException.hpp"
#include "libslic3r/GCode/PostProcessor.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <variant>

namespace Slic3r::GCode {

Biz::Slicing::Exception post_processor_error(
    std::string message,
    std::string plugin_id,
    std::optional<Domain::PostProcessorEntryRef> entry,
    std::string location,
    Domain::PostProcessorIssueKind kind,
    std::string entry_value
)
{
    std::vector<std::string> item_keys;
    if (entry) {
        item_keys.emplace_back(Domain::config_key(entry->list));
    }
    return Biz::Slicing::Exception{Biz::Slicing::Error{
        .code      = Biz::Slicing::ErrorCode::PostProcessor,
        .item_keys = std::move(item_keys),
        .payload   = Biz::Slicing::PostProcessorErrorPayload{
              .plugin_id   = std::move(plugin_id),
              .entry       = entry,
              .message     = std::move(message),
              .location    = std::move(location),
              .kind        = kind,
              .entry_value = std::move(entry_value),
        },
    }};
}

Biz::Slicing::Warning post_processor_warning(
    std::string message,
    std::string plugin_id,
    std::optional<Domain::PostProcessorEntryRef> entry
)
{
    std::vector<std::string> item_keys;
    if (entry) {
        item_keys.emplace_back(Domain::config_key(entry->list));
    }
    return Biz::Slicing::Warning{
        .code      = Biz::Slicing::WarningCode::PostProcessor,
        .item_keys = std::move(item_keys),
        .payload   = Biz::Slicing::PostProcessorWarningPayload{
              .plugin_id = std::move(plugin_id),
              .entry     = entry,
              .message   = std::move(message),
        },
    };
}

namespace {

using Biz::libpgcode::EditingItem;
using Biz::libpgcode::EditingType;
using Biz::libpgcode::LineView;
using Biz::libpgcode::ProcessorResult;

// The entry a failure of the output belongs to: the only entry of the plan. The hook output does
// not tell which post-processor of a longer chain wrote a line.
const Domain::PostProcessPlanEntry* output_entry(const Domain::PostProcessPlan& plan)
{
    return plan.entries.size() == 1 ? &plan.entries.front() : nullptr;
}

Biz::Slicing::Exception output_error(const Domain::PostProcessPlan& plan, std::string message)
{
    const Domain::PostProcessPlanEntry* entry{output_entry(plan)};
    return entry ?
        post_processor_error(std::move(message), entry->plugin_id, entry->source) :
        post_processor_error(std::move(message));
}

std::string_view without_line_end(std::string_view line)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
        line.remove_suffix(1);
    }
    return line;
}

// The position of the first carriage return not followed by a line feed, npos if none. The
// G-code processor and the binary G-code converter end a line at it, the line views do not.
size_t find_lone_cr(const std::string_view text)
{
    for (size_t pos{text.find('\r')}; pos != std::string_view::npos; pos = text.find('\r', pos + 1))
    {
        if (pos + 1 < text.size() && text[pos + 1] != '\n') {
            return pos;
        }
    }
    return std::string_view::npos;
}

// One line per element, an element with line breaks becomes several lines. Like for the binary
// G-code converter, a line ends at a line feed, a carriage return and line feed, or a lone
// carriage return.
std::vector<std::string> split_lines(const std::vector<std::string>& texts)
{
    std::vector<std::string> lines;
    for (const std::string& text : texts) {
        std::string_view rest{text};
        while (true) {
            const size_t end{rest.find_first_of("\r\n")};
            lines.emplace_back(rest.substr(0, end));
            if (end == std::string_view::npos) {
                break;
            }
            if (rest[end] == '\r' && end + 1 == rest.size()) {
                // A carriage return at the end of the text ends the last line.
                break;
            }
            const bool crlf{rest[end] == '\r' && rest[end + 1] == '\n'};
            rest.remove_prefix(end + (crlf ? 2 : 1));
        }
    }
    return lines;
}

LineView lines_view(const std::vector<std::string>& lines)
{
    std::string text;
    for (const std::string& line : lines) {
        text.append(line);
        text += '\n';
    }
    return text.empty() ? LineView{} : LineView{std::move(text)};
}

// Sum of the times (normal mode) of the moves of each layer.
std::vector<float> layer_times(const ProcessorResult& result)
{
    std::vector<float> times;
    for (const Biz::libpgcode::MoveVertex& move : *result.const_moves()) {
        if (times.size() <= move.layer_id) {
            times.resize(size_t(move.layer_id) + 1, 0.f);
        }
        times[move.layer_id] += move.time[size_t(Biz::libpgcode::TimeMode::Normal)];
    }
    return times;
}

// Metadata the binary G-code converter reads from the text (LibBGCode from_ascii_to_binary()).
// A line, trimmed and without one leading ';', starting with one of the keys and followed by a
// value after '=' is metadata; the converter keeps the first value of a key. The built-in
// statistics and the config come after the body, so a post-processor line would win.
constexpr std::array<std::string_view, 27> CONVERTER_METADATA_KEYS{
    "printer_model",
    "filament_type",
    "filament_abrasive",
    "nozzle_diameter",
    "nozzle_high_flow",
    "bed_temperature",
    "brim_width",
    "fill_density",
    "layer_height",
    "temperature",
    "ironing",
    "support_material",
    "max_layer_z",
    "extruder_colour",
    "filament used [mm]",
    "filament used [g]",
    "estimated printing time (normal mode)",
    "filament used [cm3]",
    "filament cost",
    "total filament used [g]",
    "total filament cost",
    "total filament used for wipe tower [g]",
    "estimated printing time (silent mode)",
    "estimated first layer printing time (normal mode)",
    "estimated first layer printing time (silent mode)",
    "objects_info",
    "total toolchanges",
};
// Lines starting with these open or close thumbnails and config blocks for the converter.
constexpr std::array<std::string_view, 8> CONVERTER_BLOCK_MARKERS{
    "thumbnail begin",
    "thumbnail end",
    "thumbnail_JPG begin",
    "thumbnail_JPG end",
    "thumbnail_QOI begin",
    "thumbnail_QOI end",
    "prusaslicer_config",
    "prusaslicer_json_config",
};
// The converter takes the producer from any line containing this, and the "prepared by" file
// metadata from any of the first lines containing the other one.
constexpr std::string_view CONVERTER_PRODUCER{"generated by PrusaSlicer"};
constexpr std::string_view CONVERTER_PREPARED_BY{"prepared by"};
constexpr size_t CONVERTER_PREPARED_BY_LINES{5};

// Trimmed like the converter trims: spaces and tabs.
std::string_view trimmed(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

// The text of a line the converter matches the metadata against.
std::string_view converter_text(std::string_view line)
{
    std::string_view text{trimmed(without_line_end(line))};
    if (!text.empty() && text.front() == ';') {
        text = trimmed(text.substr(1));
    }
    return text;
}

bool is_converter_metadata(std::string_view line)
{
    const std::string_view text{converter_text(line)};
    for (const std::string_view key : CONVERTER_METADATA_KEYS) {
        if (text.starts_with(key) && text.find('=') != std::string_view::npos) {
            return true;
        }
    }
    return std::any_of(
        CONVERTER_BLOCK_MARKERS.begin(),
        CONVERTER_BLOCK_MARKERS.end(),
        [text](const std::string_view marker) { return text.starts_with(marker); }
    );
}

bool imitates_producer(std::string_view line)
{
    return line.find(CONVERTER_PRODUCER) != std::string_view::npos;
}

// The line as a comment the converter does not read as metadata.
std::string neutralised(std::string_view line)
{
    const std::string_view text{without_line_end(line)};
    const std::string_view start{trimmed(text)};
    return (!start.empty() && start.front() == ';' ? ";" : ";; ") + std::string{text};
}

bool is_tag_line(std::string_view line, const std::string_view tag)
{
    line = trimmed(without_line_end(line));
    return line.size() == tag.size() + 1 && line.front() == ';' && line.substr(1) == tag;
}

size_t count_progress_placeholders(const LineView& gcode)
{
    size_t count{0};
    for (const std::string_view line : gcode) {
        if (is_tag_line(line, LAYER_PROGRESS_PLACEHOLDER)) {
            ++count;
        }
    }
    return count;
}

// What the generated body contains of the lines the output checks treat specially. Lines the
// post-processors keep from it are left as they are.
struct BodySummary
{
    std::set<std::string, std::less<>> metadata_lines;
    // Lines with a lone carriage return (e.g. of a custom G-code).
    std::set<std::string, std::less<>> lone_cr_lines;
    size_t layer_progress_placeholders{0};
    size_t layer_changes{0};
};

BodySummary summarize_body(const LineView& body)
{
    BodySummary summary;
    for (const std::string_view line : body) {
        if (is_converter_metadata(line) || imitates_producer(line)) {
            summary.metadata_lines.emplace(without_line_end(line));
        }
        if (find_lone_cr(line) != std::string_view::npos) {
            summary.lone_cr_lines.emplace(without_line_end(line));
        }
    }
    summary.layer_progress_placeholders = count_progress_placeholders(body);
    summary.layer_changes               = Biz::libpgcode::count_layer_changes(body);
    return summary;
}

// Rejects a null character (the G-code processor stops reading at it) and lines imitating the
// producer or the "prepared by" information. Turns the other metadata lines of the
// post-processors into comments. Returns the number of neutralised lines and the first one.
std::pair<size_t, std::string> check_header_lines(
    std::vector<std::string>& lines,
    const bool at_top,
    const Domain::PostProcessPlan& plan
)
{
    size_t count{0};
    std::string first;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string& line{lines[i]};
        if (line.find('\0') != std::string::npos) {
            throw output_error(
                plan,
                "The post-processed G-code contains a null character in the header line \""
                    + std::string{line.c_str()}
                    + "\"."
            );
        }
        if (imitates_producer(line)
            || (at_top
                && i < CONVERTER_PREPARED_BY_LINES
                && line.find(CONVERTER_PREPARED_BY) != std::string::npos))
        {
            throw output_error(
                plan,
                "The header line \""
                    + line
                    + "\" of the post-processed G-code would replace the "
                    + "information of the slicer in a binary G-code."
            );
        }
        if (is_converter_metadata(line)) {
            if (count++ == 0) {
                first = line;
            }
            line = neutralised(line);
        }
    }
    return {count, std::move(first)};
}

// The edits replacing the progress placeholders by the progress commands of the flavor, computed
// for the given number of layers. A flavor without progress commands removes them.
std::vector<EditingItem>
progress_edits(const LineView& gcode, const unsigned int layers, const PostProcessChainSetup& setup)
{
    std::vector<EditingItem> edits;
    unsigned int layer{0};
    // Without layer placeholders left, the end placeholder still gives 100 %.
    const unsigned int end_count{std::max(layers, 1u)};
    const auto edit = [&](const size_t index, const std::string& command)
    {
        if (command.empty()) {
            edits.push_back({EditingType::Deletion, index, {}});
        } else {
            edits.push_back({EditingType::Replacement, index, {command}});
        }
    };
    for (size_t i = 0; i < gcode.size(); ++i) {
        const std::string_view line{gcode[i]};
        if (is_tag_line(line, LAYER_PROGRESS_PLACEHOLDER)) {
            // The generator counts the layers from 0, see GCodeGenerator::change_layer().
            edit(i, setup.flavor_progress ? setup.flavor_progress(layer++, layers, false) : "");
        } else if (is_tag_line(line, END_PROGRESS_PLACEHOLDER)) {
            edit(i, setup.flavor_progress ? setup.flavor_progress(end_count, end_count, true) : "");
        }
    }
    return edits;
}

// Checks the body like the header lines and replaces the progress placeholders of the flavor.
void check_body(
    LineView& body,
    const BodySummary& generated,
    const PostProcessChainSetup& setup,
    size_t& neutralised_count,
    std::string& first_neutralised
)
{
    if (const size_t nul{body.str().find('\0')}; nul != std::string::npos) {
        const size_t line{size_t(std::count(body.str().begin(), body.str().begin() + nul, '\n'))};
        throw output_error(
            setup.plan,
            "The post-processed G-code contains a null character in line "
                + std::to_string(line + 1)
                + " of the body."
        );
    }
    // The G-code processor and the binary G-code converter would read the text after a lone
    // carriage return as a line of its own, the checks below and the line contexts would not.
    for (size_t i = 0; i < body.size(); ++i) {
        const std::string_view line{body[i]};
        if (find_lone_cr(line) != std::string_view::npos
            && !generated.lone_cr_lines.contains(without_line_end(line)))
        {
            throw output_error(
                setup.plan,
                "The post-processed G-code contains a carriage return without a line feed in line "
                    + std::to_string(i + 1)
                    + " of the body."
            );
        }
    }

    // The count of the generator if the post-processors kept the layers, else the new count.
    const size_t layer_placeholders{count_progress_placeholders(body)};
    const unsigned int progress_layers{
        layer_placeholders == generated.layer_progress_placeholders ?
            setup.flavor_progress_layers :
            unsigned(layer_placeholders)
    };

    std::vector<EditingItem> edits{progress_edits(body, progress_layers, setup)};
    for (size_t i = 0; i < body.size(); ++i) {
        const std::string_view line{body[i]};
        if (!is_converter_metadata(line) && !imitates_producer(line)) {
            continue;
        }
        if (generated.metadata_lines.contains(without_line_end(line))) {
            // A line of the generated G-code (e.g. of a custom G-code), as without a plan.
            continue;
        }
        if (imitates_producer(line)) {
            throw output_error(
                setup.plan,
                "The line \""
                    + std::string{without_line_end(line)}
                    + "\" of the post-processed G-code would replace the producer of a binary "
                    + "G-code."
            );
        }
        if (neutralised_count++ == 0) {
            first_neutralised = without_line_end(line);
        }
        edits.push_back({EditingType::Replacement, i, {neutralised(line) + "\n"}});
    }
    if (!edits.empty()) {
        // apply_edits() expects the edits ordered by line, a line has one edit.
        std::ranges::sort(edits, {}, &EditingItem::gcode_line_id);
        body.apply_edits(edits);
    }
}

// What the statistics of the generator depend on in an analysis of the G-code.
struct AnalysisFacts
{
    int toolchanges{0};
    std::set<unsigned int> extruders;
    std::optional<unsigned int> first_extruder;
    std::map<uint8_t, float> wipe_tower_volumes;
};

AnalysisFacts analysis_facts(const ProcessorResult& result)
{
    AnalysisFacts facts;
    for (const Biz::libpgcode::MoveVertex& move : *result.const_moves()) {
        if (move.type == Biz::libpgcode::MoveType::ToolChange) {
            ++facts.toolchanges;
        }
        if (move.is_extrusion()) {
            facts.extruders.insert(move.extruder_id);
            if (!facts.first_extruder) {
                facts.first_extruder = move.extruder_id;
            }
        }
    }
    if (const auto* statistics{std::get_if<Domain::BasicPrintStatistics>(&result.print_statistics)})
    {
        facts.wipe_tower_volumes = statistics->wipe_tower_volumes_per_extruder;
    }
    return facts;
}

float volume_of(const std::map<uint8_t, float>& volumes, const unsigned int extruder_id)
{
    const auto it{volumes.find(uint8_t(extruder_id))};
    return it == volumes.end() ? 0.f : it->second;
}

// The statistics of the generator (wipe tower totals from the wipe tower generator, tool changes
// and printing extruders from the tool ordering) changed by what the analysis of the
// post-processed G-code changed. Unchanged when the analyses agree.
Domain::ExtraPrintStatistics final_extra_statistics(
    const Domain::ExtraPrintStatistics& generated,
    const AnalysisFacts& before,
    const AnalysisFacts& after,
    const std::vector<Extruder>& extruders,
    const Domain::ConfigView& config
)
{
    Domain::ExtraPrintStatistics result{generated};
    result.total_toolchanges =
        std::max(0, generated.total_toolchanges + after.toolchanges - before.toolchanges);

    for (const Extruder& extruder : extruders) {
        // The analysis applies the used filament compensation to the volumes.
        const double volume{
            double(volume_of(after.wipe_tower_volumes, extruder.id()))
            - double(volume_of(before.wipe_tower_volumes, extruder.id()))
        };
        if (volume == 0.) {
            continue;
        }
        const double crossection{extruder.filament_crossection()};
        const double weight{volume * extruder.filament_density() * 0.001};
        result.total_wipe_tower_filament += crossection > 0. ? volume / crossection : 0.;
        result.total_wipe_tower_filament_volume += volume * 0.001;
        result.total_wipe_tower_filament_weight += weight;
        result.total_wipe_tower_cost += weight * extruder.filament_cost() * 0.001;
    }
    // The generator and the analysis measure the wipe tower slightly differently: when the
    // post-processors removed all wipe tower extrusions the totals are 0, and they never go
    // below 0.
    const auto has_wipe_tower = [](const AnalysisFacts& facts)
    {
        return std::ranges::any_of(
            facts.wipe_tower_volumes,
            [](const auto& volume) { return volume.second > 0.f; }
        );
    };
    const bool wipe_tower_removed{has_wipe_tower(before) && !has_wipe_tower(after)};
    for (double* total :
         {&result.total_wipe_tower_filament,
          &result.total_wipe_tower_filament_volume,
          &result.total_wipe_tower_filament_weight,
          &result.total_wipe_tower_cost})
    {
        *total = wipe_tower_removed ? 0. : std::max(0., *total);
    }

    const auto filament_types{config.get<std::vector<std::string>>("filament_type")};
    if (after.extruders != before.extruders) {
        std::set<unsigned int>
            printing{generated.printing_extruders.begin(), generated.printing_extruders.end()};
        for (const unsigned int id : before.extruders) {
            if (!after.extruders.contains(id)) {
                printing.erase(id);
            }
        }
        for (const unsigned int id : after.extruders) {
            if (!before.extruders.contains(id) && id < filament_types.size()) {
                printing.insert(id);
            }
        }
        result.printing_extruders.assign(printing.begin(), printing.end());
        result.printing_filament_types.clear();
        for (const unsigned int id : printing) {
            result.printing_filament_types.push_back(filament_types[id]);
        }
        std::ranges::sort(result.printing_filament_types);
    }
    if (after.first_extruder
        && after.first_extruder != before.first_extruder
        && *after.first_extruder < filament_types.size())
    {
        result.initial_extruder_id   = *after.first_extruder;
        result.initial_filament_type = filament_types[*after.first_extruder];
    }
    return result;
}

// Runs the hook, every failure of it becomes an error of the post-processing.
PostProcessOutput run_hook(const PostProcessChainSetup& setup, const PostProcessInput& input)
{
    const auto progress = [&setup](const float fraction, const std::string& title)
    { setup.progress(fraction, Biz::Slicing::ProgressInfo::PostProcessingGCode, title); };
    try {
        return setup.hook.run(setup.plan, input, setup.is_canceled, progress);
    } catch (const Biz::Slicing::Exception&) {
        throw;
    } catch (const Biz::Slicing::CanceledException&) {
        throw;
    } catch (const std::exception& error) {
        throw post_processor_error(error.what());
    } catch (...) {
        throw post_processor_error("Unknown error.");
    }
}

} // namespace

void check_post_process_plan(const Domain::PostProcessPlan& plan, const IPostProcessHook* hook)
{
    if (!plan.errors.empty()) {
        const Domain::PostProcessPlanIssue& error{plan.errors.front()};
        throw post_processor_error(
            error.message,
            error.plugin_id,
            error.source,
            {},
            error.kind,
            error.source_value
        );
    }
    if (!plan.entries.empty() && hook == nullptr) {
        throw post_processor_error("G-code post-processing is not available.");
    }
}

std::vector<Biz::Slicing::Warning> post_process_plan_warnings(const Domain::PostProcessPlan& plan)
{
    std::vector<Biz::Slicing::Warning> warnings;
    for (const Domain::PostProcessPlanIssue& warning : plan.warnings) {
        warnings.push_back(
            post_processor_warning(warning.message, warning.plugin_id, warning.source)
        );
    }
    return warnings;
}

Biz::Slicing::FDMResultPayload
run_post_process_chain(ProcessorResult&& generated, const PostProcessChainSetup& setup)
{
    using namespace Biz::libpgcode;
    ASSERT(!setup.plan.entries.empty());

    // The sections of the generated G-code, before the built-in post-process adds the M73 lines.
    Sections sections{split_sections(generated.gcode())};
    const BodySummary generated_body{summarize_body(sections.body)};
    const AnalysisFacts generated_facts{analysis_facts(generated)};
    const uint32_t generated_layer_changes{generated.layer_changes};

    // The post-processors get the progress placeholders of the body, the "before" G-code has the
    // progress commands of the export without post-processors. The G-code processor ignores both.
    generated.gcode().apply_edits(
        progress_edits(generated.gcode(), setup.flavor_progress_layers, setup)
    );

    // The "before" result, its warnings come again with the final result.
    ProcessorResult before{GCode::post_process(
        setup.post_processor_config,
        std::move(generated),
        setup.extruders,
        setup.extra_print_statistics,
        [](Biz::Slicing::Warning) {}
    )};
    setup.throw_if_canceled();

    // Kept with the result for the `on_export` entry points.
    auto export_context = std::make_shared<PostProcessExportContext>(PostProcessExportContext{
        .plan               = setup.plan,
        .config             = setup.config,
        .stats              = before.print_statistics,
        .layer_times        = layer_times(before),
        .input              = before.const_gcode(),
        .thumbnails         = setup.thumbnails,
        .slicing_id         = setup.slicing_id,
        .plate_name         = setup.plate_name,
        .slicing_time       = setup.slicing_time,
        .placeholder_parser = setup.placeholder_parser != nullptr ?
            std::make_shared<const Biz::Parser::PlaceholderParser>(*setup.placeholder_parser) :
            nullptr,
    });

    PostProcessOutput output;
    {
        const PostProcessInput input{
            .body               = sections.body,
            .config             = setup.config,
            .stats              = before.print_statistics,
            .layer_times        = export_context->layer_times,
            .thumbnails         = setup.thumbnails,
            .slicing_id         = setup.slicing_id,
            .plate_name         = setup.plate_name,
            .slicing_time       = setup.slicing_time,
            .placeholder_parser = setup.placeholder_parser,
        };
        setup.progress(0.f, Biz::Slicing::ProgressInfo::PostProcessingGCode, {});
        output = run_hook(setup, input);
    }
    setup.throw_if_canceled();
    sections.body = LineView{};

    for (Biz::Slicing::Warning& warning : output.warnings) {
        setup.warning_callback(std::move(warning));
    }

    const Domain::PostProcessPlanEntry& last_entry{setup.plan.entries.back()};
    if (output.body.empty()) {
        throw post_processor_error(
            "Post-processor " + last_entry.plugin_id + " produced empty G-code.",
            last_entry.plugin_id,
            last_entry.source
        );
    }

    std::vector<std::string> header_prepend{split_lines(output.header_prepend)};
    std::vector<std::string> header_append{split_lines(output.header_append)};
    output.header_prepend.clear();
    output.header_append.clear();
    auto [neutralised_count, first_neutralised] =
        check_header_lines(header_prepend, true, setup.plan);
    if (auto [count, first] = check_header_lines(header_append, false, setup.plan); count > 0) {
        if (neutralised_count == 0) {
            first_neutralised = std::move(first);
        }
        neutralised_count += count;
    }
    check_body(output.body, generated_body, setup, neutralised_count, first_neutralised);
    if (neutralised_count > 0) {
        const Domain::PostProcessPlanEntry* entry{output_entry(setup.plan)};
        setup.warning_callback(post_processor_warning(
            std::to_string(neutralised_count)
                + " line(s) of the post-processed G-code looked like G-code metadata of the "
                + "slicer and were turned into comments, the first one: \""
                + first_neutralised
                + "\".",
            entry ? entry->plugin_id : std::string{},
            entry ? std::optional{entry->source} : std::nullopt
        ));
    }

    // Analyse the post-processed G-code from scratch. The assembled text, its move kinds and the
    // sections are released before the built-in post-process.
    ProcessorResult after;
    PostProcessorConfig post_processor_config;
    {
        const LineView assembled{assemble_sections(
            sections.prologue,
            lines_view(header_prepend),
            lines_view(header_append),
            output.body,
            sections.epilogue
        )};
        sections.prologue = LineView{};
        sections.epilogue = LineView{};
        output.body       = LineView{};
        header_prepend.clear();
        header_append.clear();

        setup.progress(0.f, Biz::Slicing::ProgressInfo::AnalysingPostProcessedGCode, {});
        Processor processor{ProcessorConfig{setup.processor_config}};
        processor.process_buffer(
            std::string{assembled.str()},
            [&setup](const float fraction)
            {
                setup.throw_if_canceled();
                setup.progress(
                    fraction,
                    Biz::Slicing::ProgressInfo::AnalysingPostProcessedGCode,
                    {}
                );
            }
        );
        after                 = processor.finalize();
        post_processor_config = processor.post_processor_config();
        const std::vector<MoveKind> kinds{std::move(after.line_kinds)};
        after.line_kinds = {};
        // A hook may drop the contexts of the body, then the final G-code has none.
        if (!attach_contexts(after.gcode(), assembled, kinds) && assembled.has_contexts()) {
            SPDLOG_ERROR(
                "The line contexts do not match the post-processed G-code, they are dropped."
            );
        }
    }
    setup.throw_if_canceled();

    if (std::none_of(
            after.const_moves()->begin(),
            after.const_moves()->end(),
            [](const MoveVertex& move) { return move.is_extrusion(); }
        ))
    {
        throw post_processor_error(
            "The post-processed G-code contains no extrusion.",
            last_entry.plugin_id,
            last_entry.source
        );
    }

    if (after.layer_changes != generated_layer_changes) {
        // The first post-processor whose output has another number of layer changes than the
        // generated body. The run info has one element per entry of the plan, in its order.
        std::optional<size_t> index;
        for (size_t i = 0; i < output.run_info.size(); ++i) {
            const std::optional<size_t>& layer_changes{output.run_info[i].layer_changes};
            if (layer_changes && *layer_changes != generated_body.layer_changes) {
                index = i;
                break;
            }
        }
        const Domain::PostProcessPlanEntry* entry{
            index && *index < setup.plan.entries.size() ?
                &setup.plan.entries[*index] :
                output_entry(setup.plan)
        };
        setup.warning_callback(post_processor_warning(
            "The number of layers changed from "
                + std::to_string(generated_layer_changes)
                + " to "
                + std::to_string(after.layer_changes)
                + ".",
            entry ? entry->plugin_id : (index ? output.run_info[*index].plugin_id : std::string{}),
            entry ? std::optional{entry->source} : std::nullopt
        ));
    }

    const Domain::ExtraPrintStatistics extra_print_statistics{final_extra_statistics(
        setup.extra_print_statistics,
        generated_facts,
        analysis_facts(after),
        setup.extruders,
        setup.config
    )};
    after = GCode::post_process(
        post_processor_config,
        std::move(after),
        setup.extruders,
        extra_print_statistics,
        setup.warning_callback
    );

    return Biz::Slicing::FDMResultPayload{
        .result          = std::move(after),
        .before          = std::move(before),
        .post_processors = std::move(output.run_info),
        .export_context  = std::move(export_context),
    };
}

} // namespace Slic3r::GCode
