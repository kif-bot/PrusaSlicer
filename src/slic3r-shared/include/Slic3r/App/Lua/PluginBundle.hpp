#pragma once

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/Domain/PostProcessPlan.hpp"

#include <chrono>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include <tl/expected.hpp>

#include "Slic3r/Semver.hpp"
#include "Slic3r/Biz/Crypto/ContentProvider.hpp"
#include "Slic3r/Biz/Crypto/Sign.hpp"

namespace Slic3r::App::Lua {

constexpr auto HASH_TYPE = Biz::Crypto::HashType::SHA_256;
constexpr auto CHECKSUM_FILENAME = "manifest.txt";
constexpr auto SIGN_FILENAME = "manifest.sig";
constexpr auto META_FILENAME = "manifest.json";

enum class PluginApiType
{
    Project,
    PrintMode,
    GCodePostProcessor,
};

/// The version of the `gcode.post_processor` API the slicer provides (spec E06, 7).
const Semver& gcode_post_processor_api_version();

/**
 * @brief The files of a bundle as they were when it was scanned, and their hash.
 *
 * G-code post-processors run from this snapshot, so that changing a bundle on disk does not
 * change the code of a running post-processor.
 */
struct PluginBundleSnapshot
{
    std::shared_ptr<const Domain::PostProcessBundleFiles> files;
    /// SHA-256 (hex) over the relative paths and the contents of all files, sorted by path.
    std::string content_hash;
};

/**
 * @brief The hash of PluginBundleSnapshot::content_hash.
 */
std::string bundle_content_hash(const Domain::PostProcessBundleFiles& files);

std::string to_string(PluginApiType pat);
tl::expected<PluginApiType, std::string> parse_plugin_api_type(std::string_view s);

struct PluginBundleMeta
{
    using OptString = std::optional<std::string>;
    using ApiVersionMap = std::map<PluginApiType, Semver>;

    std::string id;
    std::string name;
    Semver version;
    Semver min_slicer_version;
    std::optional<Semver> max_slicer_version;
    std::string author;
    std::string license;
    OptString description;
    OptString category;
    OptString web;
    OptString repo;
    ApiVersionMap required_apis;
};


using PluginInstallResult = tl::expected<void, std::string>;

/**
 * @brief The limits of the discovery of the plugins of a bundle with G-code post-processors.
 *
 * Each script of such a bundle runs first at the plugin scan, in the pipeline profile with these
 * limits. A script that fails there in any way (over a limit, an error, metadata (`info`) too
 * large to copy) fails the whole bundle (see PluginBundle::load_error()).
 */
struct PluginDiscoveryLimits
{
    /// The time a script may run.
    std::chrono::milliseconds time{std::chrono::seconds{5}};
    /// The size of the Lua heap of a script in bytes.
    std::size_t memory{64 * 1024 * 1024};
};

class PluginBundle
{
public:
    using Plugins = std::vector<Plugin>;

    PluginBundle(
        Biz::Crypto::IContentProviderPtr&& content_provider,
        const std::string& path,
        bool is_protected
    ) :
        m_content_provider(std::move(content_provider)),
        m_path(path),
        m_protected(is_protected)
    {}

    PluginInstallResult load_meta();

    const PluginBundleMeta& meta() const { return m_meta; }
    bool is_protected() const { return m_protected; }
    const std::string& path() const { return m_path; }

    bool verify(const Biz::Crypto::KeyPair& author_pub_key) const;
    PluginInstallResult install(const std::string& dest_base_dir);
    PluginInstallResult uninstall(const std::string& base_dir);

    /**
     * @brief Discovers the plugins of the bundle by running its scripts.
     *
     * A bundle that requires the G-code post-processor API is discovered from its snapshot (see
     * load_snapshot()), it fails without one. Each script runs from the snapshot in the pipeline
     * profile with `limits` and the globals of a post-processor run, and its metadata are copied
     * as plain fields within the limits. Any failure there fails the whole bundle, no script runs
     * again without the limits. A post-processor is discovered from that run. A script that ran
     * successfully and declared no post-processor (a plugin of another type, also one whose
     * `info` inherits its fields, or a module) is then discovered from the disk like in a bundle
     * without post-processors; a post-processor found that way is not loaded.
     *
     * If the bundle fails, no plugin of the bundle is returned and load_error() tells why.
     */
    Plugins load_plugins(const PluginDiscoveryLimits& limits = {});

    /// Why the last load_plugins() loaded no plugin of the bundle, empty if it did not fail.
    const std::string& load_error() const
    {
        return m_load_error;
    }

    /// Marks the bundle as failed to load, e.g. when its scan threw.
    void fail(std::string error);

    /**
     * @brief Reads all files of the bundle into memory, see snapshot().
     *
     * @return An error if a file or a directory of the bundle cannot be read (never throws).
     */
    PluginInstallResult load_snapshot();

    /// The files read by load_snapshot(), none before (or after a failure). load_plugins()
    /// discovers the post-processors of a bundle from it.
    const std::optional<PluginBundleSnapshot>& snapshot() const
    {
        return m_snapshot;
    }

    /// Why the last load_snapshot() failed.
    const std::string& snapshot_error() const
    {
        return m_snapshot_error;
    }

    static bool is_plugin_bundle_dir(const std::string& path);

private:
    PluginBundleMeta m_meta;
    Biz::Crypto::IContentProviderPtr m_content_provider;
    std::string m_path;
    bool m_protected;
    std::optional<PluginBundleSnapshot> m_snapshot;
    std::string m_snapshot_error;
    std::string m_load_error;

    Plugins discover_from_snapshot(const PluginDiscoveryLimits& limits);
    // Discovers a script of the bundle from the disk with the engine of the project plugins.
    std::optional<Plugin> discover_file(const std::string& file) const;
};

}
