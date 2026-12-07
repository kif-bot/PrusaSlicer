#pragma once

#include <map>
#include <string>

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
    void scan(const std::string& path, bool is_protected);

    PluginInstallResult install(PluginBundle& bundle, PublicKeyLookupStrategy lookup_strategy);
    PluginInstallResult uninstall(const std::string& bundle_id, const std::string& version);;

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
    Plugins m_plugins;
    PluginBundles m_bundles;
    PublicKeyRegistry m_key_registry;
    std::map<std::string, std::string> m_load_errors;
    PluginDiscoveryLimits m_discovery_limits;
};

}