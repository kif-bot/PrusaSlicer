#pragma once

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/Biz/Slicing/IPostProcessPlanResolver.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Semver.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::App::Lua {

class PluginRegistry;

/**
 * @brief The default of a parameter of a post-processor as an entry stores it: converted to the
 * declared type (an integer default of a float is a float), the empty value of the type when the
 * plugin gives no default; none for a type an entry cannot store (a font).
 */
std::optional<Domain::PostProcessorParamValue> param_default(const PluginParamDef& def);

/**
 * @brief An installed `gcode.post_processor` plugin, as the list editor of the settings shows it.
 */
struct InstalledPostProcessor
{
    // Full id: <bundle id>.<plugin id>.
    std::string id;
    std::string title;
    std::string bundle_version;
    PluginParamDefs params;
    // The condition of the post-processor holds for the printer (see
    // PostProcessPlanResolver::installed()).
    bool compatible{true};
};

/**
 * @brief Resolves the G-code post-processor entries of a plate against the installed
 * `gcode.post_processor` plugins (spec E06, 6.4).
 *
 * The resolver keeps a snapshot of the installed post-processors, taken by update() when the
 * plugins are scanned; resolve() only looks entries up in it, so it is cheap enough for every
 * update of a plate. The plan entries share the in-memory files of their bundle.
 *
 * - An invalid enabled entry is an error of the plan at its position (D20).
 * - An enabled entry whose post-processor is not installed, or whose condition does not match the
 *   printer, is an error.
 * - An entry configured for another major version of the bundle is a warning.
 * - The parameters are completed with the defaults of the plugin; an unknown parameter or one of
 *   the wrong type is a warning (the default is used), an integer is accepted for a float.
 * .
 * Thread-safe.
 */
class PostProcessPlanResolver : public Biz::Slicing::IPostProcessPlanResolver
{
public:
    /**
     * @brief Replaces the snapshot of the installed post-processors by those of the registry.
     */
    void update(const PluginRegistry& registry);

    Domain::PostProcessPlan resolve(
        const Domain::ConfigPackFDM& config,
        const Domain::Preset::HwPrinterConfig& hw_config
    ) const override;

    /**
     * @brief Resolves the entries of the two lists (the values of print_post_processors and
     * printer_post_processors).
     */
    Domain::PostProcessPlan resolve(
        const std::vector<std::string>& print_list,
        const std::vector<std::string>& printer_list,
        const Domain::Preset::HwPrinterConfig& hw_config
    ) const;

    /**
     * @brief The post-processors of the snapshot by id, each with whether it may run with the
     * printer (its condition holds, see resolve()).
     */
    std::vector<InstalledPostProcessor>
    installed(const Domain::Preset::HwPrinterConfig& hw_config) const;

    /**
     * @brief The version of the bundle of the installed post-processor with the full id `id`,
     * nothing if it is not installed.
     */
    std::optional<Semver> installed_version(const std::string& id) const;

    /**
     * @brief The number of the updates so far: a view of the installed post-processors is out of
     * date when it changes.
     */
    std::size_t revision() const;

private:
    struct Installed
    {
        std::string bundle_id;
        Semver bundle_version;
        std::string content_hash;
        std::string title;
        std::string script;
        PluginParamDefs params;
        std::optional<Domain::Expr::ExprAst> condition;
        Domain::Sizes thumbnails;
        std::shared_ptr<const Domain::PostProcessBundleFiles> files;
    };

    mutable std::mutex m_mutex;
    // By the full plugin id. Shared, so that resolve() copies a pointer under the lock only.
    std::shared_ptr<const std::map<std::string, Installed>> m_installed{
        std::make_shared<const std::map<std::string, Installed>>()
    };
    std::size_t m_revision{0};
};

} // namespace Slic3r::App::Lua
