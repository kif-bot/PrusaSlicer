#pragma once

#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/Parser/PlaceholderParser.hpp"
#include "Slic3r/Biz/ResultExport/PluginStore.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/ModalState.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Slic3r::App::Lua {

/**
 * @brief What a run of the `on_export` entry point (spec E06, 7.6) of a post-processor adds to
 * its setup.
 */
struct PostProcessorExportSetup
{
    // `info.target`: "file", "removable_media" or the type of the print host.
    std::string target;
    // The extension of the output format, forced on renamed outputs.
    std::string output_extension;
    bool binary{false};
    // ISO 8601 local time.
    std::string timestamp;
    // `info.output_name`, changed by `info:set_output_name()`; shared by the chain.
    std::string& output_name;
    // The stores of the bundles of the plan.
    Biz::ResultExport::PluginStoreTransaction& store;
};

/**
 * @brief What one run of a G-code post-processor works on.
 */
struct PostProcessorRunSetup
{
    const Domain::PostProcessPlan& plan;
    // The entry of the plan which runs.
    std::size_t entry_index{0};
    // The input of this post-processor: the body of the plate or the output of the previous one.
    const Biz::libpgcode::LineView& body;
    const GCode::PostProcessInput& input;
    // Maximum size of the output in bytes, 0: unlimited.
    std::size_t output_limit{0};
    // Fraction [0, 1] of the input read so far.
    std::function<void(float)> progress;
    // Set for a run of `on_export`: `body` is then the whole exported G-code, and `ctx` has no
    // `output` and `header` but a `store`.
    const PostProcessorExportSetup* export_setup{nullptr};
};

/**
 * @brief The `gcode.post_processor` Lua API (spec E06, 7) of one run, and what the run produced.
 *
 * The `ctx` argument of process() and its `ctx.objects` list are tables. The line contexts
 * (`line.ctx`), the objects, their bounding boxes and vectors are read-only userdata views
 * (spec E06 7.3, D24): indexing, `pairs` and `#` work like on a table, `type()` is "userdata"
 * and an assignment raises.
 *
 * Owns the Lua references it creates, so it must be destroyed before the engine.
 */
class PostProcessorRun
{
public:
    explicit PostProcessorRun(PostProcessorRunSetup setup);
    ~PostProcessorRun();

    PostProcessorRun(const PostProcessorRun&)            = delete;
    PostProcessorRun& operator=(const PostProcessorRun&) = delete;

    /**
     * @brief Registers the global `gcode` module and `require` (served from the bundle files of
     * the plan) in an engine with the pipeline profile, inside a protected call.
     *
     * Every function of the API is guarded (LuaEngine::guard()): its C++ code runs in native mode
     * and reads the tables of the plugin with raw access only.
     */
    void register_api(Biz::Lua::LuaEngine& engine);

    /**
     * @brief Calls `process(gcode, ctx)` of the loaded plugin (LuaEngine::call()), then polls
     * cancellation and deadline.
     *
     * @return The error message of the call (with the Lua traceback) if it failed.
     */
    std::optional<std::string> call_process(Biz::Lua::LuaEngine& engine);

    /**
     * @brief Calls `on_export(info, ctx)` of the loaded plugin if it has one, like
     * call_process(). Only for a run with PostProcessorRunSetup::export_setup.
     *
     * @return The error message of the call (with the Lua traceback) if it failed.
     */
    std::optional<std::string> call_on_export(Biz::Lua::LuaEngine& engine);

    /**
     * @brief The output, with the move kinds of the written lines derived from their text.
     */
    Biz::libpgcode::LineView take_output();

    // An abort the plugin cannot catch: ctx.fail() or the output limit.
    struct Failure
    {
        std::string message;
        // "file.lua:12" if known.
        std::string location;
    };

    const std::optional<Failure>& failure() const
    {
        return m_failure;
    }

    std::vector<std::string>& header_prepend()
    {
        return m_header_prepend;
    }

    std::vector<std::string>& header_append()
    {
        return m_header_append;
    }

    // The warnings of ctx.log.warn / error, deduplicated, at most 20 then the number of the
    // other calls.
    std::vector<std::string> warnings() const;

    // Implementation details, public for the bindings.
    struct Impl;

private:
    void register_api_native(Biz::Lua::LuaEngine& engine);

    std::unique_ptr<Impl> m_impl;
    std::optional<Failure> m_failure;
    std::vector<std::string> m_header_prepend;
    std::vector<std::string> m_header_append;
};

/**
 * @brief Sets the global `require` of an engine to load the modules of a plugin bundle from its
 * files, the same way at discovery and when a post-processor runs.
 *
 * A module name `a.b` (or `a/b.lua`) is the file `a/b.lua` relative to the directory of
 * `script`; it must stay inside the bundle and be in a subdirectory of it: a file at the top
 * level is an entry (a post-processor), never a module (see PluginBundle::load_plugins()). A
 * module runs at most once per engine (LuaEngine::call() with its name as the argument, with
 * the limits of the engine); its result, or true, is cached by its file, whatever name loads
 * it. A module that failed raises its error again, and a module required while it is loading
 * raises "circular require of '<name>'"; neither runs again. In the pipeline profile the
 * function is guarded.
 */
void register_bundle_require(
    Biz::Lua::LuaEngine& engine,
    std::shared_ptr<const Domain::PostProcessBundleFiles> files,
    const std::string& script
);

/**
 * @brief The globals of a post-processor run, for the discovery of a script.
 *
 * Registers the global `gcode` module and `require` the same way as
 * PostProcessorRun::register_api(), so the top level of a script and of the modules it requires
 * sees the same globals at discovery and when it runs. There is no input at discovery: the
 * functions of the module work on an empty G-code and the default configuration of a plate.
 *
 * Owns the Lua references it creates, so it must be destroyed before the engine.
 */
class PostProcessorDiscoveryApi
{
public:
    PostProcessorDiscoveryApi(
        std::shared_ptr<const Domain::PostProcessBundleFiles> files,
        const std::string& script
    );
    ~PostProcessorDiscoveryApi();

    PostProcessorDiscoveryApi(const PostProcessorDiscoveryApi&)            = delete;
    PostProcessorDiscoveryApi& operator=(const PostProcessorDiscoveryApi&) = delete;

    /// Registers the globals in an engine with the pipeline profile, inside a protected call.
    void register_api(Biz::Lua::LuaEngine& engine);

private:
    struct Data;
    std::unique_ptr<Data> m_data;
};

/**
 * @brief The output name `info:set_output_name()` sets (spec E06, 7.6).
 *
 * `name` must be valid UTF-8 of 1 to 255 bytes, a plain file name: no path separators, no `..`,
 * no control characters, none of `<>:"|?*`, no leading or trailing space, no trailing dot and no
 * device name reserved on Windows (`CON`, `NUL`, `COM1`, ...). It keeps a name that ends with
 * `extension` (in any case) and appends `extension` to any other.
 *
 * @throw std::invalid_argument with the reason if the name is rejected.
 */
std::string post_processor_output_name(std::string_view name, std::string_view extension);

/**
 * @brief Formats a number like the G-code writer: rounded to `decimals` decimal places, without
 * trailing zeros and without a trailing decimal point.
 */
std::string format_gcode_number(double value, int decimals);

/**
 * @brief The number of decimal places of a G-code parameter: 5 for E, 3 for the others.
 */
int gcode_parameter_decimals(char letter);

/**
 * @brief A deterministic 64-bit hash (FNV-1a) of a plugin id and its parameters.
 */
std::uint64_t post_processor_seed(
    const std::string& plugin_id,
    const Domain::PostProcessorParams& params,
    std::uint64_t basis = 0xcbf29ce484222325ull
);

/**
 * @brief A deterministic 64-bit hash of a plan: its entries, their content hashes and parameters.
 */
std::uint64_t post_process_plan_seed(const Domain::PostProcessPlan& plan);

} // namespace Slic3r::App::Lua
