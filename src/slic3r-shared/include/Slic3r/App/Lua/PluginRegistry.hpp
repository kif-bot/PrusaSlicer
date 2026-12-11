#pragma once

#include <map>
#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/App/Lua/PluginBundle.hpp"
#include "Slic3r/App/Lua/PublicKeyRegistry.hpp"

namespace Slic3r::App::Lua {

enum class PublicKeyLookupStrategy
{
    Author,
    VersionedBundle
};


class PluginRegistry
{
public:
    using Plugins = std::map<std::string, Plugin>;
    using PluginBundles = std::vector<PluginBundle>;

    PluginRegistry();

    void clear();
    /// Scans the bundles in the subdirectories of `path`.
    void scan(const std::string& path, bool is_protected);
    /// Scans the one bundle in the directory `bundle_path`, as scan() scans each of its bundles.
    void scan_bundle(const std::string& bundle_path, bool is_protected);

    PluginInstallResult install(PluginBundle& bundle, PublicKeyLookupStrategy lookup_strategy);
    /**
     * @brief Removes the copy of a bundle with the id and version that is_removable(), whatever
     * its directory is called. Without one, it fails (e.g. for a bundle shipped in resources).
     */
    PluginInstallResult uninstall(const std::string& bundle_id, const std::string& version);

    /**
     * @brief Whether uninstall() removes this copy: it is not protected and its directory is
     * inside the user installation root (`<data_dir>/lua`), not the root itself. The only rule
     * of what can be uninstalled, also for the installed list (InstalledBundle::removable).
     */
    static bool is_removable(const PluginBundle& bundle);

    const Plugins& plugins() const { return m_plugins; }
    const PluginBundles& plugin_bundles() const { return m_bundles; }
    PublicKeyRegistry& public_key_registry() { return m_key_registry; }
    const PublicKeyRegistry& public_key_registry() const { return m_key_registry; }

    /// The bundles that the scans since clear() did not load, by path, with the reason. A bundle
    /// that failed to discover its plugins is still in plugin_bundles(), without plugins and with
    /// its PluginBundle::load_error(), so that it can be uninstalled. So is a copy of a bundle
    /// that is not loaded because a copy with the same or a newer version is
    /// (PluginBundle::shadowed_by()).
    const std::map<std::string, std::string>& load_errors() const
    {
        return m_load_errors;
    }

    /// The limits of the discovery of the bundles with G-code post-processors.
    void set_discovery_limits(const PluginDiscoveryLimits& limits)
    {
        m_discovery_limits = limits;
    }

private:
    void scan_entries(const std::vector<boost::filesystem::path>& entries, bool is_protected);

    Plugins m_plugins;
    PluginBundles m_bundles;
    PublicKeyRegistry m_key_registry;
    std::map<std::string, std::string> m_load_errors;
    PluginDiscoveryLimits m_discovery_limits;
};

}