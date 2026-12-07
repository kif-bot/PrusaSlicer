#pragma once

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/Biz/Slicing/IPostProcessPlanResolver.hpp"
#include "Slic3r/Semver.hpp"

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace Slic3r::App::Lua {

class PluginRegistry;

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
};

} // namespace Slic3r::App::Lua
