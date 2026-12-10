#include "Slic3r/Biz/ResultExport/PluginStore.hpp"

#include "Slic3r/Biz/Crypto/Hash.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace Slic3r::Biz::ResultExport {

namespace fs = boost::filesystem;

namespace {

// Characters of the bundle id kept in the file name of its store.
constexpr std::size_t MAX_NAME_PREFIX{64};
// Hex digits of the hash of the bundle id in the file name of its store.
constexpr std::size_t HASH_DIGITS{16};
// How long a waiting transaction sleeps between two checks of the cancellation.
constexpr std::chrono::milliseconds LOCK_POLL{50};

/**
 * @brief The locks of the stores in this process, by store file.
 */
class StoreLocks
{
public:
    static StoreLocks& instance()
    {
        static StoreLocks locks;
        return locks;
    }

    std::shared_ptr<std::timed_mutex> lock_of(const std::string& file)
    {
        const std::lock_guard guard{m_mutex};
        std::shared_ptr<std::timed_mutex>& lock{m_locks[file]};
        if (!lock) {
            lock = std::make_shared<std::timed_mutex>();
        }
        return lock;
    }

private:
    std::mutex m_mutex;
    // Never removed: one small object per bundle that ever used a store.
    std::map<std::string, std::shared_ptr<std::timed_mutex>> m_locks;
};

bool is_utf8(const std::string& text)
{
    try {
        // dump() rejects text that is not UTF-8.
        static_cast<void>(nlohmann::json(text).dump());
        return true;
    } catch (const nlohmann::json::exception&) {
        return false;
    }
}

std::size_t serialized_size(const nlohmann::json& values)
{
    return values.dump().size();
}

} // namespace

fs::path plugin_store_path(const fs::path& directory, const std::string& bundle_id)
{
    std::string name;
    for (const char c : bundle_id) {
        const auto byte{static_cast<unsigned char>(c)};
        if (name.size() >= MAX_NAME_PREFIX) {
            break;
        }
        if (std::isalnum(byte) != 0 && byte < 0x80) {
            name += static_cast<char>(std::tolower(byte));
        } else if ((c == '.' && !name.empty()) || c == '+' || c == '_' || c == '-') {
            name += c;
        }
    }
    const Crypto::Hash hash{Crypto::compute_hash(Crypto::as_bytes_view(bundle_id))};
    name += "-" + hash.hex_string().substr(0, HASH_DIGITS) + ".json";
    return directory / name;
}

struct PluginStoreTransaction::Store
{
    fs::path path;
    std::optional<nlohmann::json> values;
    std::string load_error;
    bool loaded{false};
    bool changed{false};

    nlohmann::json& load()
    {
        if (!loaded) {
            loaded = true;
            read();
        }
        if (!values) {
            throw std::runtime_error(load_error);
        }
        return *values;
    }

    void read()
    {
        boost::system::error_code ec;
        const fs::file_status status{fs::status(path, ec)};
        // A store never written, also when its directory does not exist yet.
        if (status.type() == fs::file_not_found
            || ec == boost::system::errc::no_such_file_or_directory
            || ec == boost::system::errc::not_a_directory)
        {
            values = nlohmann::json::object();
            return;
        }
        if (ec) {
            load_error = "The store of the plugin bundle cannot be read: " + ec.message();
            return;
        }
        const auto fail = [this](const std::string& reason)
        { load_error = "The store of the plugin bundle cannot be read: " + reason; };
        const std::uintmax_t size{fs::file_size(path, ec)};
        if (ec) {
            fail(ec.message());
            return;
        }
        // A store written by the application is never larger than the quota.
        if (size > QUOTA) {
            fail("the file is larger than the limit of 64 KiB");
            return;
        }
        boost::nowide::ifstream file{path.string(), std::ios::binary};
        std::ostringstream content;
        content << file.rdbuf();
        if (!file) {
            fail("the file cannot be read");
            return;
        }
        nlohmann::json parsed(nlohmann::json::parse(content.str(), nullptr, false));
        const bool valid{
            parsed.is_object()
            && std::ranges::all_of(
                parsed.items(),
                [](const auto& item)
                {
                    const nlohmann::json& value{item.value()};
                    return value.is_boolean() || value.is_number() || value.is_string();
                }
            )
        };
        if (!valid) {
            fail("the file is not a valid store");
            return;
        }
        values = std::move(parsed);
    }
};

std::unique_ptr<PluginStoreTransaction> PluginStoreTransaction::begin(
    fs::path directory,
    std::vector<std::string> bundle_ids,
    const std::function<bool()>& is_canceled
)
{
    std::unique_ptr<PluginStoreTransaction> transaction{new PluginStoreTransaction{}};
    // The locks in the order of the files, each once.
    std::map<std::string, std::string> files;
    for (const std::string& bundle_id : bundle_ids) {
        auto store  = std::make_unique<Store>();
        store->path = plugin_store_path(directory, bundle_id);
        files.emplace(store->path.string(), bundle_id);
        transaction->m_stores.emplace(bundle_id, std::move(store));
    }
    for (const auto& [file, bundle_id] : files) {
        std::unique_lock lock{*StoreLocks::instance().lock_of(file), std::defer_lock};
        while (!lock.try_lock_for(LOCK_POLL)) {
            if (is_canceled && is_canceled()) {
                return nullptr;
            }
        }
        transaction->m_locks.push_back(std::move(lock));
    }
    return transaction;
}

PluginStoreTransaction::~PluginStoreTransaction() = default;

PluginStoreTransaction::Store& PluginStoreTransaction::store(const std::string& bundle_id)
{
    const auto it{m_stores.find(bundle_id)};
    if (it == m_stores.end()) {
        throw std::runtime_error("The store of the plugin bundle is not available.");
    }
    return *it->second;
}

std::optional<PluginStoreValue>
PluginStoreTransaction::get(const std::string& bundle_id, const std::string& key)
{
    const nlohmann::json& values{store(bundle_id).load()};
    const auto it{values.find(key)};
    if (it == values.end()) {
        return std::nullopt;
    }
    if (it->is_boolean()) {
        return PluginStoreValue{it->get<bool>()};
    }
    if (it->is_number_integer()) {
        return PluginStoreValue{it->get<std::int64_t>()};
    }
    if (it->is_number()) {
        return PluginStoreValue{it->get<double>()};
    }
    return PluginStoreValue{it->get<std::string>()};
}

void PluginStoreTransaction::set(
    const std::string& bundle_id,
    const std::string& key,
    const std::optional<PluginStoreValue>& value
)
{
    if (key.empty() || key.size() > MAX_KEY_SIZE) {
        throw std::invalid_argument(
            "A store key must be a non-empty string of at most "
            + std::to_string(MAX_KEY_SIZE)
            + " bytes."
        );
    }
    if (!is_utf8(key)) {
        throw std::invalid_argument("A store key must be UTF-8 text.");
    }
    Store& target{store(bundle_id)};
    nlohmann::json& values{target.load()};
    // Not brace-initialized: that would make an array of the values.
    nlohmann::json updated(values);
    if (!value) {
        updated.erase(key);
    } else {
        std::visit(
            [&updated, &key]<typename T>(const T& v)
            {
                if constexpr (std::is_same_v<T, double>) {
                    if (!std::isfinite(v)) {
                        throw std::invalid_argument("A store number must be finite.");
                    }
                } else if constexpr (std::is_same_v<T, std::string>) {
                    if (!is_utf8(v)) {
                        throw std::invalid_argument("A store string must be UTF-8 text.");
                    }
                }
                updated[key] = v;
            },
            *value
        );
    }
    if (serialized_size(updated) > QUOTA) {
        throw std::length_error("The store of the plugin bundle would exceed its limit of 64 KiB.");
    }
    values         = std::move(updated);
    target.changed = true;
}

std::vector<std::string> PluginStoreTransaction::commit()
{
    std::vector<std::string> errors;
    for (const auto& [bundle_id, store] : m_stores) {
        if (!store->changed || !store->values) {
            continue;
        }
        boost::system::error_code ec;
        fs::create_directories(store->path.parent_path(), ec);
        std::error_code error;
        if (ec) {
            error = std::error_code{ec.value(), std::generic_category()};
        } else {
            error = Utils::write_file_atomically(store->path, store->values->dump());
        }
        if (error) {
            errors.push_back(
                "The store of the plugin bundle "
                + bundle_id
                + " cannot be written: "
                + error.message()
            );
        } else {
            store->changed = false;
        }
    }
    return errors;
}

} // namespace Slic3r::Biz::ResultExport
