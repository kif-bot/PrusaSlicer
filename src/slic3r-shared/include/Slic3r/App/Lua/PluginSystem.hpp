#pragma once
#include <optional>
#include <string>
#include <vector>

#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/App/Lua/IPluginRescanListener.hpp"
#include "Slic3r/App/Lua/IPluginInstallationListener.hpp"
#include "Slic3r/App/Lua/MarketplaceClient.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Emboss/IFontManager.hpp"
#include "Slic3r/Biz/Platform//WithListeners.hpp"
#include "Slic3r/App/Yoga/Item.hpp"

namespace Slic3r::App::Lua {

class PluginDialog;

/**
 * One installed plugin bundle, as the marketplace webview needs to see it.
 * `id` is the bundle id from manifest.json, i.e. the marketplace asset id - not
 * the per-.lua plugin id the registry derives from it.
 */
struct InstalledBundle
{
    std::string id;
    std::string version;
    // The copy the record describes (see installed_bundles()) is shipped in resources.
    bool is_protected;
    // Why that copy failed to load (it has no plugins), empty if it loaded.
    std::string load_error;
    // A copy of this id and version can be uninstalled (PluginRegistry::is_removable(), the rule
    // of PluginRegistry::uninstall()); uninstalling removes it, the shipped copy, if any, stays.
    bool removable{false};
};

/**
 * The bundles of a registry as the marketplace webview sees them, see
 * PluginSystem::installed_bundles(): one record per bundle id and version, in the order of the
 * scan. When several copies have the same id and version (a shipped copy and a user copy, one
 * of them failed or shadowed), the record describes the copy that loaded, or else the user copy,
 * or else the first one, and is removable if any copy is PluginRegistry::is_removable().
 */
std::vector<InstalledBundle> installed_bundles(const PluginRegistry& registry);

class PluginSystem : public WithListeners<IPluginRescanListener, IPluginInstallationListener>, IMarketplaceClientListener
{
public:
    struct PluginPath
    {
        std::string path;
        bool is_protected{false};
    };

    PluginSystem(
        std::initializer_list<PluginPath> plugin_paths,
        Biz::ProjectInteractor& project_interactor,
        Biz::Emboss::IFontManager& font_manager
    );
    void execute_plugin(const std::string& id);
    void rescan();
    const auto& plugins() const { return m_registry.plugins(); }

    /**
     * Every installed bundle with its version, including the ones shipped in
     * resources. The same id can appear twice with different versions (shipped plus
     * user-installed); consumers are expected to keep the highest version. Copies with the same
     * id and version are one record (see Lua::installed_bundles()). A bundle that failed to load
     * is listed with its InstalledBundle::load_error, so that it can be uninstalled.
     */
    std::vector<InstalledBundle> installed_bundles() const;

    void install_file(
        const std::string& zip_file_path,
        PublicKeyLookupStrategy key_lookup_strategy = PublicKeyLookupStrategy::Author
    );
    void download_file(
        const std::string& plugin_id,
        const std::string& version,
        const std::string& url
    );
    void install_marketplace_bundle(const BundleRequestConfig& config);
    void uninstall_bundle(const std::string& bundle_id, const std::string& version);

    Yoga::Passthrough<PluginDialog>& init_dialog();

    void on_download_error(const std::string& plugin_id, const std::string& message) override;
    bool on_bundle_verified(const VerifiedBundleData& data) override;
    void on_bundle_downloaded(
        const std::string& plugin_id,
        const std::string& version,
        const std::string& zip_path
    ) override;
private:
    void clear();
    void scan(const std::string& path, bool is_protected);
    void finalize_run();
    // Listing the installed fonts can be slow, so they are not listed before the first use.
    const Domain::FontList& fav_fonts();

private:
    struct PluginData
    {
        PluginMeta meta;
        PluginParamValueMap param_values;
    };

    PluginRegistry m_registry;
    std::vector<PluginPath> m_plugin_paths;
    Biz::ProjectInteractor& m_project_interactor;
    Biz::Emboss::IFontManager& m_font_manager;
    std::optional<Domain::FontList> m_fav_fonts;
    std::optional<PluginData> m_current_plugin_data, m_last_plugin_data;
    Yoga::Passthrough<PluginDialog> m_dialog;
    MarketplaceClient m_marketplace_client;
};

} // namespace Slic3r::App::Lua
