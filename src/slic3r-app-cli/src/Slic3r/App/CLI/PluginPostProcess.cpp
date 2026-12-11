#include "Slic3r/App/CLI/PluginPostProcess.hpp"

#include "Slic3r/App/CLI/CLIPostProcessing.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp"
#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"
#include "Slic3r/Biz/libpgcode/Sections.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Log.hpp"
#include "libslic3r/GCode.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"
#include "libslic3r/SlicingInput.hpp"
#include "libslic3r/SlicingStatus.hpp"

#include <LibBGCode/convert/convert.hpp>
#include <fast_float.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iterator>
#include <optional>
#include <set>
#include <sstream>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>
#include <fmt/format.h>
#include <fmt/ranges.h>

namespace Slic3r::App::CLI {

namespace fs     = boost::filesystem;
namespace pgcode = Biz::libpgcode;

namespace {

// The magic of a binary G-code file.
constexpr std::string_view BINARY_GCODE_MAGIC{"GCDE"};

struct FileGuard
{
    FILE* file{nullptr};

    ~FileGuard()
    {
        if (file != nullptr) {
            std::fclose(file);
        }
    }
};

std::string read_stream(FILE* file)
{
    std::string text;
    std::array<char, 1 << 16> buffer{};
    size_t read{0};
    while ((read = std::fread(buffer.data(), 1, buffer.size(), file)) > 0) {
        text.append(buffer.data(), read);
    }
    if (std::ferror(file) != 0) {
        throw std::runtime_error("The file cannot be read.");
    }
    return text;
}

tl::expected<Domain::PostProcessorParamValue, std::string>
parse_param_value(const Lua::PluginParamDef& def, const std::string& value)
{
    const auto invalid = [&def, &value](const std::string_view expected)
    {
        return tl::unexpected{
            fmt::format("The parameter {} takes {}, got '{}'.", def.name, expected, value)
        };
    };
    if (def.type == "bool") {
        if (value == "true" || value == "1") {
            return true;
        }
        if (value == "false" || value == "0") {
            return false;
        }
        return invalid("true, false, 1 or 0");
    }
    if (def.type == "int") {
        int result{0};
        const auto [end, error] =
            std::from_chars(value.data(), value.data() + value.size(), result);
        if (value.empty() || error != std::errc{} || end != value.data() + value.size()) {
            return invalid("an integer");
        }
        return result;
    }
    if (def.type == "float" || def.type == "double") {
        double result{0.};
        // fast_float: std::from_chars of a floating point number is not available everywhere.
        const auto [end, error] =
            fast_float::from_chars(value.data(), value.data() + value.size(), result);
        if (value.empty()
            || error != std::errc{}
            || end != value.data() + value.size()
            || !std::isfinite(result))
        {
            return invalid("a number");
        }
        return result;
    }
    if (def.type == "font") {
        return tl::unexpected{
            fmt::format("The parameter {} is a font, which a post-processor cannot take.", def.name)
        };
    }
    if (!def.allowed_values.empty()
        && std::ranges::find(def.allowed_values, value) == def.allowed_values.end())
    {
        return invalid(fmt::format("one of {}", fmt::join(def.allowed_values, ", ")));
    }
    return value;
}

/**
 * @brief The configuration of a G-code file, or the default one.
 */
struct FileConfig
{
    Domain::FullConfigFDMPtr full_config;
    // Why the configuration of the file is not used, nothing if it is.
    std::optional<std::string> fallback_reason;
};

FileConfig read_file_config(const std::string& path, const Domain::Preset::Bundle& preset_bundle)
{
    std::string reason;
    try {
        const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(path)};
        const tl::expected<Biz::Config::PresetAndConfig, Biz::Preset::IO::LegacyPresetError>
            preset_and_config{
                Biz::Preset::IO::
                    make_legacy_preset_and_config(imported.metadata, imported.config, preset_bundle)
            };
        if (!preset_and_config.has_value()) {
            reason = preset_and_config.error().message;
        } else if (const auto* config_pack =
                       std::get_if<Domain::ConfigPackFDM>(&preset_and_config->config_pack()))
        {
            const auto full_config = prepare_slicing_input(
                *config_pack,
                {0},
                preset_and_config->preset_metadata().hw_config
            );
            if (full_config.has_value()) {
                return FileConfig{full_config.value(), std::nullopt};
            }
            reason = "the configuration is not complete";
        } else {
            reason = "it is not a configuration of an FDM printer";
        }
    } catch (const std::exception& e) {
        reason = e.what();
    }
    return FileConfig{
        std::make_shared<const Domain::FullConfigFDM>(Domain::FullConfigFDM::defaults()),
        reason
    };
}

std::vector<float> layer_times(const pgcode::ProcessorResult& result)
{
    std::vector<float> times;
    if (const auto moves = result.const_moves()) {
        for (const pgcode::MoveVertex& move : *moves) {
            if (times.size() <= move.layer_id) {
                times.resize(size_t(move.layer_id) + 1, 0.f);
            }
            times[move.layer_id] += move.time[size_t(pgcode::TimeMode::Normal)];
        }
    }
    return times;
}

/**
 * @brief The header lines of the post-processors: a text may have several lines, which end at
 * "\n", "\r\n" or "\r"; a line end at the end of a text adds no empty line.
 */
pgcode::LineView header_lines(const std::vector<std::string>& texts)
{
    std::string text;
    for (const std::string& header : texts) {
        for (size_t i = 0; i < header.size(); ++i) {
            if (header[i] == '\r' && i + 1 < header.size() && header[i + 1] == '\n') {
                ++i;
            }
            text += header[i] == '\r' ? '\n' : header[i];
        }
        if (header.empty() || text.back() != '\n') {
            text += '\n';
        }
    }
    return text.empty() ? pgcode::LineView{} : pgcode::LineView{std::move(text)};
}

std::string error_text(const Biz::Slicing::Error& error)
{
    if (const auto* payload = std::get_if<Biz::Slicing::PostProcessorErrorPayload>(&error.payload))
    {
        std::string text;
        if (!payload->plugin_id.empty()) {
            text += "Post-processor " + payload->plugin_id;
            if (!payload->location.empty()) {
                text += " (" + payload->location + ")";
            }
            text += ": ";
        }
        return text + payload->message;
    }
    std::ostringstream stream;
    stream << "The post-processing failed " << error;
    return stream.str();
}

void print_warning(const Biz::Slicing::Warning& warning)
{
    const auto* payload = std::get_if<Biz::Slicing::PostProcessorWarningPayload>(&warning.payload);
    if (payload == nullptr) {
        return;
    }
    boost::nowide::cerr << "Warning: ";
    if (!payload->plugin_id.empty()) {
        boost::nowide::cerr << "Post-processor " << payload->plugin_id << ": ";
    }
    boost::nowide::cerr << payload->message << std::endl;
}

int fail(const std::string& message)
{
    boost::nowide::cerr << "Error: " << message << std::endl;
    return EXIT_FAILURE;
}

int run_post_process(
    const PluginPostProcessActionParams& params,
    const MiscParams& misc,
    const Domain::Preset::Bundle& preset_bundle
)
{
    if (boost::iequals(fs::path{params.output_path}.extension().string(), ".bgcode")) {
        return fail(
            "The output of plugin post-process is ASCII G-code, give a file name with another "
            "extension than .bgcode."
        );
    }

    const ScannedPostProcessors scanned{scan_post_processors(misc.plugin_dirs)};
    for (const std::string& warning : scanned.warnings) {
        boost::nowide::cerr << "Warning: " << warning << std::endl;
    }

    // The configuration of the file decides the printer the condition of the post-processor is
    // checked with.
    const FileConfig file_config{read_file_config(params.input_path, preset_bundle)};
    if (file_config.fallback_reason.has_value()) {
        boost::nowide::cerr
            << "Warning: The configuration of the G-code cannot be used ("
            << *file_config.fallback_reason
            << "), the default configuration is used."
            << std::endl;
    }
    Domain::ConfigView config{file_config.full_config, {}};
    config.finalize();
    const Domain::Preset::HwPrinterConfig& hw_config{config.hw_config()};

    const std::vector<Lua::InstalledPostProcessor> installed{
        scanned.resolver->installed(hw_config)
    };
    const auto post_processor =
        std::ranges::find(installed, params.plugin, &Lua::InstalledPostProcessor::id);
    if (post_processor == installed.end()) {
        std::vector<std::string> ids;
        std::ranges::
            transform(installed, std::back_inserter(ids), &Lua::InstalledPostProcessor::id);
        return fail(
            fmt::format(
                "The post-processor {} is not installed. Installed post-processors: {}.",
                params.plugin,
                ids.empty() ? std::string{"none"} : fmt::format("{}", fmt::join(ids, ", "))
            )
        );
    }
    const tl::expected<Domain::PostProcessorParams, std::string> entry_params{
        parse_post_processor_params(post_processor->params, params.params)
    };
    if (!entry_params.has_value()) {
        return fail(entry_params.error());
    }
    const Domain::PostProcessorEntry entry{
        .plugin  = post_processor->id,
        .version = post_processor->bundle_version,
        .enabled = true,
        .params  = entry_params.value(),
    };
    const Domain::PostProcessPlan plan{
        scanned.resolver->resolve({entry.serialize()}, {}, hw_config)
    };
    for (const Domain::PostProcessPlanIssue& warning : plan.warnings) {
        boost::nowide::cerr << "Warning: " << warning.message << std::endl;
    }
    if (!plan.errors.empty()) {
        return fail(plan.errors.front().message);
    }

    // A new analysis of the whole file: the move kinds of the lines and the statistics.
    std::string text{read_gcode_text(params.input_path)};
    if (text.empty()) {
        return fail("The G-code file " + params.input_path + " is empty.");
    }
    if (text.back() != '\n') {
        text += '\n';
    }
    // Analysed as the export of the G-code analyses it, with the configuration of the file.
    pgcode::ProcessorConfig processor_config{GCode::make_processor_config(config)};
    processor_config.line_kinds_enabled = true;
    pgcode::ProcessorResult analysis{
        [&processor_config, &text]
        {
            pgcode::Processor processor{std::move(processor_config)};
            processor.process_buffer(std::string{text});
            return processor.finalize();
        }()
    };

    pgcode::LineView gcode{std::move(text)};
    // Found by the text before the contexts are set, which would make the whole file the body.
    const pgcode::SectionBounds bounds{pgcode::find_file_sections(gcode)};
    std::vector<pgcode::MoveKind> kinds{std::move(analysis.line_kinds)};
    if (kinds.size() != gcode.size()) {
        SPDLOG_WARN(
            "The analysis gives {} move kinds for {} lines, the kinds are not known.",
            kinds.size(),
            gcode.size()
        );
        kinds.clear();
    }
    pgcode::set_tag_contexts(gcode, kinds);
    const pgcode::LineView prologue{gcode.slice(0, bounds.body_begin)};
    const pgcode::LineView body{gcode.slice(bounds.body_begin, bounds.body_end)};
    const pgcode::LineView epilogue{gcode.slice(bounds.body_end, gcode.size())};

    const std::vector<GCode::PostProcessThumbnail> thumbnails;
    const GCode::PostProcessInput input{
        .body         = body,
        .config       = config,
        .stats        = analysis.print_statistics,
        .layer_times  = layer_times(analysis),
        .thumbnails   = thumbnails,
        .slicing_id   = {},
        .plate_name   = fs::path{params.input_path}.stem().string(),
        .slicing_time = std::time(nullptr),
    };
    const Lua::GCodePostProcessorRunner
        runner{post_processor_limits(misc), fs::path{data_dir()} / "lua_store"};
    GCode::PostProcessOutput output;
    try {
        output = runner.run(plan, input, [] { return false; }, [](float, const std::string&) {});
    } catch (const Biz::Slicing::Exception& e) {
        return fail(error_text(e.error()));
    }
    for (const Biz::Slicing::Warning& warning : output.warnings) {
        print_warning(warning);
    }
    if (output.body.empty()) {
        return fail("The post-processor " + params.plugin + " produced empty G-code.");
    }

    const pgcode::LineView result{pgcode::assemble_sections(
        prologue,
        header_lines(output.header_prepend),
        header_lines(output.header_append),
        output.body,
        epilogue
    )};
    // Written next to the output and renamed, so that a failed write leaves no partial output
    // (and the input, which may be the output, is kept).
    const fs::path output_path{params.output_path};
    const fs::path temp_path{
        output_path.parent_path()
        / fs::unique_path(output_path.filename().string() + ".%%%%-%%%%.tmp")
    };
    boost::nowide::ofstream file{temp_path.string(), std::ios::binary | std::ios::trunc};
    file.write(result.str().data(), static_cast<std::streamsize>(result.str().size()));
    file.close();
    boost::system::error_code ec;
    if (file) {
        fs::rename(temp_path, output_path, ec);
    }
    if (!file || ec) {
        fs::remove(temp_path, ec);
        return fail("Cannot write the output file " + params.output_path + ".");
    }
    boost::nowide::cout << "Post-processed G-code written to " << params.output_path << std::endl;
    return EXIT_SUCCESS;
}

} // namespace

tl::expected<Domain::PostProcessorParams, std::string> parse_post_processor_params(
    const Lua::PluginParamDefs& defs,
    const std::vector<std::pair<std::string, std::string>>& given
)
{
    Domain::PostProcessorParams result;
    for (const auto& [name, value] : given) {
        const auto def = std::ranges::find(defs, name, &Lua::PluginParamDef::name);
        if (def == defs.end()) {
            std::vector<std::string> names;
            std::ranges::transform(defs, std::back_inserter(names), &Lua::PluginParamDef::name);
            return tl::unexpected{fmt::format(
                "The post-processor has no parameter {}. Its parameters: {}.",
                name,
                names.empty() ? std::string{"none"} : fmt::format("{}", fmt::join(names, ", "))
            )};
        }
        if (result.contains(name)) {
            return tl::unexpected{fmt::format("The parameter {} is given twice.", name)};
        }
        tl::expected<Domain::PostProcessorParamValue, std::string> parsed{
            parse_param_value(*def, value)
        };
        if (!parsed.has_value()) {
            return tl::unexpected{parsed.error()};
        }
        result.emplace(name, std::move(parsed.value()));
    }
    return result;
}

std::string read_gcode_text(const std::string& path)
{
    FileGuard input{boost::nowide::fopen(path.c_str(), "rb")};
    if (input.file == nullptr) {
        throw std::runtime_error("Cannot open the file " + path + ".");
    }
    std::array<char, BINARY_GCODE_MAGIC.size()> magic{};
    const size_t magic_size = std::fread(magic.data(), 1, magic.size(), input.file);
    std::rewind(input.file);
    if (magic_size != magic.size()
        || std::string_view{magic.data(), magic.size()} != BINARY_GCODE_MAGIC)
    {
        return read_stream(input.file);
    }

    // A binary G-code: converted to ASCII through a temporary file.
    FileGuard output{std::tmpfile()};
    if (output.file == nullptr) {
        throw std::runtime_error("Cannot create a temporary file to convert the binary G-code.");
    }
    const bgcode::core::EResult result =
        bgcode::convert::from_binary_to_ascii(*input.file, *output.file, true);
    if (result != bgcode::core::EResult::Success) {
        throw std::runtime_error(
            "The binary G-code "
            + path
            + " cannot be converted: "
            + std::string{bgcode::core::translate_result(result)}
        );
    }
    if (std::fflush(output.file) != 0) {
        throw std::runtime_error("Cannot write the temporary file to convert the binary G-code.");
    }
    std::rewind(output.file);
    return read_stream(output.file);
}

int plugin_post_process(
    const PluginPostProcessActionParams& params,
    const MiscParams& misc,
    const Domain::Preset::Bundle& preset_bundle
)
{
    try {
        return run_post_process(params, misc, preset_bundle);
    } catch (const std::exception& e) {
        return fail(e.what());
    }
}

} // namespace Slic3r::App::CLI
