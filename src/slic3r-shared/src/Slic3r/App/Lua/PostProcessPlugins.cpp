#include "Slic3r/App/Lua/PostProcessPlugins.hpp"

#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"
#include "Slic3r/App/Lua/PluginSystem.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"

#include <boost/filesystem/path.hpp>

namespace Slic3r::App::Lua {

namespace {

GCodePostProcessorLimits limits_from_app_config()
{
    const auto& config{AppServices::instance().app_config()};
    return limits_from_preferences(
        config.get<int>(std::string{PROCESS_TIMEOUT_PREFERENCE}),
        config.get<int>(std::string{MEMORY_LIMIT_PREFERENCE}),
        config.get<int>(std::string{OUTPUT_LIMIT_PREFERENCE}),
        config.get<int>(std::string{EXPORT_TIMEOUT_PREFERENCE})
    );
}

} // namespace

PostProcessPlugins::
    PostProcessPlugins(PluginSystem& plugin_system, Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor),
    m_resolver(std::make_shared<PostProcessPlanResolver>()),
    m_runner(
        std::make_shared<GCodePostProcessorRunner>(
            limits_from_app_config(),
            boost::filesystem::path{data_dir()} / "lua_store"
        )
    ),
    m_rescan_scope(plugin_system, *this),
    m_app_config_scope(AppServices::instance().app_config_interactor(), *this)
{
    m_project_interactor.slicing_interactor().set_post_processing(m_runner, m_resolver);
    m_project_interactor.set_gcode_export_hook(m_runner);
}

PostProcessPlugins::~PostProcessPlugins()
{
    m_project_interactor.set_gcode_export_hook(nullptr);
    m_project_interactor.slicing_interactor().set_post_processing(nullptr, nullptr);
}

std::shared_ptr<const PostProcessPlanResolver> PostProcessPlugins::resolver() const
{
    return m_resolver;
}

void PostProcessPlugins::on_app_config_changed(const std::string& key)
{
    // The next run uses the new limits; a plate which failed on a limit is not sliced again until
    // it changes.
    if (key == PROCESS_TIMEOUT_PREFERENCE
        || key == MEMORY_LIMIT_PREFERENCE
        || key == OUTPUT_LIMIT_PREFERENCE
        || key == EXPORT_TIMEOUT_PREFERENCE)
    {
        m_runner->set_limits(limits_from_app_config());
    }
}

void PostProcessPlugins::on_plugins_scanned(const PluginRegistry& registry)
{
    m_runner->set_limits(limits_from_app_config());
    m_resolver->update(registry);
    m_project_interactor.on_post_process_plans_changed();
}

} // namespace Slic3r::App::Lua
