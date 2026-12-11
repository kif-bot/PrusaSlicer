#pragma once

#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/App/AppSettingsAdvanced.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"

#include <nlohmann/json.hpp>

#include <chrono>

#include <optional>
#include <string>
#include <vector>

namespace Slic3r::Biz::Network {
enum class ServiceMode;
struct ServerTrust;
} // namespace Slic3r::Biz::Network

namespace Slic3r::App {

/**
 * @brief Which account the app signs in to and whose printers the Connect tab shows.
 */
enum class AccountService
{
    None,
    PrusaAccount,
    ConnectLocal
};

enum class GraphicsQuality
{
    Legacy,
    Low,
    Medium,
    High
};

enum class MouseNavigationScheme
{
    PrusaSlicer,
    Tinkercad,
    Blender,
    SolidWorks,
    Fusion
};

enum class HyperlinkPolicy
{
    Ask,
    AlwaysOpen,
    NeverOpen
};

class AppSettings : public Domain::ConfigBox
{
public:
    AppSettings(const Domain::ConfigDefinitions& defs_appconfig);
};

/**
 * @brief What AppConfig::create_app_config() could not load from the settings file. Empty when
 * everything was loaded, or when there was no file yet.
 */
struct AppConfigLoadReport
{
    enum class FileState
    {
        /** @brief The settings file was read, possibly with unreadable_keys. */
        Loaded,
        /** @brief The settings file was missing or unreadable, its backup copy was read. */
        RestoredFromBackup,
        /** @brief Neither the settings file nor its backup copy could be read: default settings. */
        Unreadable
    };

    FileState file_state{FileState::Loaded};
    /**
     * @brief Settings whose stored value could not be read, they have their default value. A member
     * of app_settings_advanced is named "app_settings_advanced.<member>", the whole section
     * "app_settings_advanced".
     */
    std::vector<std::string> unreadable_keys;
    /**
     * @brief File names (without directory) of the copies kept beside the settings file, of the
     * settings file or its backup, because they hold something that was not loaded.
     */
    std::vector<std::string> kept_copies;
    /**
     * @brief The settings are not saved in this run: the settings path is not a file, or a copy of
     * a file which was not fully loaded could not be made, and saving would overwrite it.
     */
    bool saving_disabled{false};

    bool empty() const
    {
        return file_state == FileState::Loaded
            && unreadable_keys.empty()
            && kept_copies.empty()
            && !saving_disabled;
    }
};

class AppConfig {
public:
    AppConfig();

    /**
     * @brief Does not save the settings: the owner saves them before it destroys them (see
     * AppServices::save_before_exit()). An instance owned by a static object is destroyed during static
     * destruction, after the definitions which serialize() reads may be destroyed already.
     */
    ~AppConfig() = default;

    /**
     * @brief Loads the settings of the data directory, see create_app_config(const std::string&).
     */
    static std::unique_ptr<AppConfig> create_app_config();

    /**
     * @brief Loads the settings from @p filename, or from its backup copy (@p filename + ".bak")
     * when the file is missing or unreadable, and sets the file name to save to.
     *
     * Nothing the user stored is discarded silently: a setting with an unreadable value gets its
     * default and is listed in load_report(), and the settings file and the backup are kept beside
     * the settings as copies (see AppConfigLoadReport::kept_copies) before they can be overwritten,
     * unless everything they hold was loaded. When a copy cannot be made, the settings are not saved
     * at all. Settings this version does not know (stored by a newer or an older version, in any
     * section) are kept and saved back unchanged.
     *
     * Another instance may save the same settings meanwhile, see save(). The files are read, and
     * a settings file which could not be loaded is moved aside, under the lock which save() takes
     * (on the file a link points to, + ".lock"), so that the file which is moved is the one which
     * was read. It waits for another instance which holds the lock up to
     * Biz::Utils::lock_budget() of a periodic save (0.5 s), and releases the lock before it
     * returns. Without the lock (another instance keeps it, the lock file cannot be opened, the
     * link cannot be followed, or the file system has no locks), such a file is copied instead
     * of moved, and stays until the first save writes the settings over it.
     */
    static std::unique_ptr<AppConfig> create_app_config(const std::string& filename);

    void set_filename(const std::string& filename) { m_filename = filename; }

    /**
     * @brief Writes the settings to the file name and to its backup copy. Each file is replaced
     * atomically (see Biz::Utils::write_file_atomically()), so an interrupted save leaves at least
     * one of them complete.
     *
     * When another instance saved the file since this one loaded or saved it, only the settings
     * this instance changed since then are written over the file; the other instance's changes
     * stay. Reading the file, merging and writing both files is done under a lock on the file
     * + ".lock" (see Biz::Utils::FileLock), so that two instances which save at the same time do
     * not lose each other's changes. When the settings file is a link (to a file which several
     * profiles share, say), the file it points to is locked, read and replaced; the backup stays
     * beside the link. The link is assumed not to change during the save, see
     * Biz::Utils::resolve_link(). When another instance holds the lock for longer than
     * Biz::Utils::lock_budget() of @p attempt, or the lock cannot be taken, nothing is written and
     * the settings stay unsaved for the next save. Only when locking the open lock file reports a
     * file system without locks (see Biz::Utils::FileLock::is_unsupported()) the files are written
     * without the lock.
     * @return false when the settings file could not be written (it keeps its previous content then)
     * or saving is disabled, see AppConfigLoadReport::saving_disabled.
     */
    bool save(Biz::Utils::SaveAttempt attempt = Biz::Utils::SaveAttempt::Periodic) const;

    /**
     * @brief save() when the settings differ from the ones last loaded or saved. Called whenever
     * the settings may have changed, so that a change does not depend on the application being
     * closed normally; an instance which changed nothing does not overwrite the file.
     * @return false when the settings changed and could not be written.
     */
    bool save_if_changed(Biz::Utils::SaveAttempt attempt = Biz::Utils::SaveAttempt::Periodic) const;

    /**
     * @brief save_if_changed() which waits at most @p lock_budget for another instance which
     * saves the same file, instead of Biz::Utils::lock_budget() of an attempt: the saves before
     * the exit share one budget, see AppServices::save_before_exit().
     */
    bool save_if_changed(std::chrono::milliseconds lock_budget) const;

    const AppConfigLoadReport& load_report() const
    {
        return m_load_report;
    }

    template<typename T>
    T get(const std::string_view key) const {
        return m_app_settings.items.opt(key).get<T>();
    }

    template<typename T>
    void set(const std::string_view key, T value) {
        m_app_settings.items.opt(key).set(value);
    }

    const AppSettings& get_config_box() const { return m_app_settings; }
    AppSettings* get_config_box_ptr() { return &m_app_settings; }

    const AppSettingsAdvanced& app_settings_advanced() const;
    AppSettingsAdvanced& app_settings_advanced();

    bool is_webkit_available() const;
    bool is_printables_enabled() const;
    /**
     * @brief Updates app_config item values to current version
     *
     * This is the place where to put all handling of outdated
     * AppConfig values. If you need to update new default
     * value without user, this is the place to put it.
     */
    static void handle_legacy_config(AppConfig& app_config);

    /**
     * @brief The active account service: none when neither "enable_prusa_account" nor
     * "enable_connect_local" is on, the enabled one when only one is, and the
     * "account_service" setting when both are.
     */
    AccountService account_service() const;

    bool are_both_account_services_enabled() const;

    /**
     * @brief An account service is enabled (and WebKit is available), whatever its server. The
     * Connect tab and the account button exist exactly then; on-premise without a valid server
     * the tab shows its setup page.
     */
    bool is_account_service_enabled() const;

    /**
     * @brief is_account_service_enabled() and the account has somewhere to sign in: online, or a
     * valid Connect Local server. Only then the account communication runs.
     */
    bool is_account_usable() const;

    /**
     * @brief Connect Local (a Prusa Connect on-premise server) when account_service() is ConnectLocal,
     * else Online.
     */
    Biz::Network::ServiceMode service_mode() const;

    /**
     * @brief Connect Local server URL as entered by the user, the "connect_local_url" setting.
     */
    std::string connect_local_url() const;

    /**
     * @brief The configured Prusa Connect on-premise server, normalized, whatever service is
     * active. nullopt when "connect_local_url" is empty or not a usable URL.
     */
    std::optional<std::string> connect_local_server() const;

    /**
     * @brief Pushes the service mode settings, Connect Local certificate trust included, to
     * Biz::Network::ServiceConfig.
     * The user account must be logged out (disabled) when the mode changes at runtime.
     */
    void apply_service_mode() const;

    /**
     * @brief Trust of the Connect Local server certificate (connect_local_trust*), System when none
     * is stored. Applies to its server_url only, see Biz::Network::ServerTrustStore::apply().
     */
    Biz::Network::ServerTrust connect_local_trust() const;

    /**
     * @brief The PEM file of connect_local_trust() in the data directory.
     */
    static std::string connect_local_trust_pem_path();

    bool is_sentry_enabled() const;
    bool is_sentry_available() const;

    /**
     * @brief Records a crash and disables a related configuration option.
     *
     * @param crash_reason Identifier of the detected crash cause.
     * @param disabled_option_key Configuration option to disable to prevent repeated crashes.
     */
    void record_crash(const std::string& crash_reason, const std::string& disabled_option_key);

    /**
     * @brief Resolves a previously recorded crash.
     *
     * Clears or updates the stored crash reason and optionally restores
     * a previously disabled configuration option.
     *
     * @param resolved_crash_reason New crash reason to store.
     *                              If empty, the crash state is cleared.
     * @param restored_option_key   Configuration option to re-enable.
     *                              If empty, no option is restored.
     */
    void resolve_crash(const std::string& resolved_crash_reason = std::string(),
        const std::string& restored_option_key = std::string());


private:
    const Domain::ConfigDefinitions m_defs_appconfig;
    AppSettings m_app_settings;
    AppSettingsAdvanced m_app_settings_advanced;
    std::string m_filename;
    /**
     * @brief The settings file as loaded. What this version does not read from it (settings of
     * another version, sections it does not know) is saved back from here unchanged.
     */
    nlohmann::ordered_json m_loaded = nlohmann::ordered_json::object();
    /**
     * @brief The settings as last loaded or saved (serialize()), see save_if_changed(). Empty when
     * all settings are to be written. Also the base to tell what this instance changed from what
     * another instance changed in the file meanwhile.
     */
    mutable std::string m_saved_content;
    /**
     * @brief The settings file as this instance last read or wrote it, null when it read none. When
     * the file differs from it, another instance saved meanwhile, see merge_with_file().
     */
    mutable nlohmann::ordered_json m_file_json;
    /**
     * @brief This instance has all settings of m_file_json, apart from its own changes, so it may
     * write all its settings. False after a save merged the changes of another instance: this
     * instance still has their old values, and every later save merges too.
     */
    mutable bool m_file_matches_memory{true};
    /**
     * @brief save_if_changed() writes the file also without a change: it was restored from the
     * backup, or holds values which could not be read.
     */
    mutable bool m_rewrite_pending{false};
    /** @brief save_if_changed() does not try again before this time after a failed save. */
    mutable std::chrono::steady_clock::time_point m_retry_after{};
    /** @brief The backup is not written before this time after writing it failed. */
    mutable std::chrono::steady_clock::time_point m_backup_retry_after{};
    /** @brief Why the last save could not lock the settings, logged once; empty after a lock. */
    mutable std::string m_lock_error;
    AppConfigLoadReport m_load_report;

    std::string serialize() const;
    /**
     * @brief @p content with the changes another instance saved to the file since this instance
     * read or wrote it (m_file_json): a setting (or a member of a section) not changed by this
     * instance since m_saved_content keeps the value in the file. @p content when nobody else
     * saved since this instance read or wrote all its settings.
     * @param all_written Set to whether the result is @p content, all settings of this instance.
     */
    std::string merge_with_file(
        const boost::filesystem::path& path,
        const std::string& content,
        bool& all_written
    ) const;
    bool write(const std::string& content, std::chrono::milliseconds lock_budget) const;

    /**
     * @brief Loads the settings from the parsed content of a settings file.
     * @return false when @p json is not a settings file, nothing is loaded then.
     */
    bool load(const nlohmann::ordered_json& json);
};

} // namespace Slic3r::App
