#pragma once

#include <boost/filesystem/path.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace Slic3r::Biz::ResultExport {

/**
 * @brief A value of the key/value store of a plugin bundle.
 */
using PluginStoreValue = std::variant<bool, std::int64_t, double, std::string>;

/**
 * @brief The file of the store of a bundle in a directory.
 *
 * The name is the bundle id lower-cased and reduced to letters, digits and `.+_-` (no leading
 * dot), then a SHA-256 prefix of the exact id: whatever the id, the file is in the directory, and
 * ids differing only in case have different files also on file systems that ignore the case.
 */
boost::filesystem::path
plugin_store_path(const boost::filesystem::path& directory, const std::string& bundle_id);

/**
 * @brief The key/value stores of the plugin bundles (spec E06, 7.6) used by one chain of
 * `on_export` entry points.
 *
 * A store is a JSON object in its own file, at most QUOTA bytes. The transaction holds the lock
 * of the store of each of its bundles (one lock per bundle in this process) from begin() until
 * it is destroyed, so concurrent exports use a store one after the other. A store is read on its
 * first use. Changes stay in memory until commit() writes the changed stores, each atomically:
 * a chain that fails changes nothing. A store file that cannot be read is never overwritten.
 */
class PluginStoreTransaction
{
public:
    static constexpr std::size_t QUOTA{64 * 1024};
    // Longest key in bytes.
    static constexpr std::size_t MAX_KEY_SIZE{1024};

    /**
     * @brief Locks the stores of the bundles, waiting while other transactions hold them.
     *
     * The locks are taken in a fixed order, so concurrent transactions never wait for each other
     * in a cycle.
     *
     * @return Nothing if `is_canceled` returned true while waiting.
     */
    static std::unique_ptr<PluginStoreTransaction> begin(
        boost::filesystem::path directory,
        std::vector<std::string> bundle_ids,
        const std::function<bool()>& is_canceled
    );

    ~PluginStoreTransaction();

    PluginStoreTransaction(const PluginStoreTransaction&)            = delete;
    PluginStoreTransaction& operator=(const PluginStoreTransaction&) = delete;

    /**
     * @brief The value of a key, nothing if the store has none.
     * @throw std::runtime_error if the store cannot be read or the bundle is not part of the
     * transaction.
     */
    std::optional<PluginStoreValue> get(const std::string& bundle_id, const std::string& key);

    /**
     * @brief Sets the value of a key, or removes the key without a value.
     * @throw std::invalid_argument for an invalid key or value (empty key, a key longer than
     * MAX_KEY_SIZE, text that is not UTF-8, a number that is not finite); std::length_error if
     * the store would exceed QUOTA; std::runtime_error if the store cannot be read.
     */
    void set(
        const std::string& bundle_id,
        const std::string& key,
        const std::optional<PluginStoreValue>& value
    );

    /**
     * @brief Writes the changed stores.
     * @return The errors of the stores that could not be written.
     */
    std::vector<std::string> commit();

private:
    struct Store;

    PluginStoreTransaction() = default;

    Store& store(const std::string& bundle_id);

    std::map<std::string, std::unique_ptr<Store>> m_stores;
    // The locks, held until the transaction is destroyed.
    std::vector<std::unique_lock<std::timed_mutex>> m_locks;
};

} // namespace Slic3r::Biz::ResultExport
