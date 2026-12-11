#pragma once

#include "Slic3r/App/IAppConfigChangedListener.hpp"
#include "Slic3r/App/Lua/IPluginRescanListener.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"

#include <memory>

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {
class AppConfigInteractor;
} // namespace Slic3r::App

namespace Slic3r::App::Lua {

class PluginSystem;
class PostProcessPlanResolver;
class GCodePostProcessorRunner;

/**
 * @brief Connects the installed `gcode.post_processor` plugins to the slicing (spec E06, 6.4).
 *
 * Gives the slicing interactor the plan resolver and the runner. When the plugins are scanned
 * again (installed, updated or removed), it updates the resolver and re-resolves the plans of the
 * existing processes, so a plate whose plan changed is sliced again. The limits of the runs follow
 * the preferences (spec E06, 8.2).
 */
class PostProcessPlugins : public IPluginRescanListener, public IAppConfigChangedListener
{
public:
    PostProcessPlugins(PluginSystem& plugin_system, Biz::ProjectInteractor& project_interactor);
    ~PostProcessPlugins() override;

    void on_plugins_scanned(const PluginRegistry& registry) override;
    void on_app_config_changed(const std::string& key) override;

    /**
     * @brief The installed post-processors, as the slicing resolves the entries with them.
     */
    std::shared_ptr<const PostProcessPlanResolver> resolver() const;

private:
    Biz::ProjectInteractor& m_project_interactor;
    std::shared_ptr<PostProcessPlanResolver> m_resolver;
    std::shared_ptr<GCodePostProcessorRunner> m_runner;
    Biz::ListenerScope<IPluginRescanListener, PluginSystem, PostProcessPlugins> m_rescan_scope;
    Biz::ListenerScope<IAppConfigChangedListener, AppConfigInteractor, PostProcessPlugins>
        m_app_config_scope;
};

} // namespace Slic3r::App::Lua
