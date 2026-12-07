#include "Slic3r/App/Lua/PluginBundle.hpp"

#include "GCodePostProcessorApi.hpp"
#include "Slic3r/Biz/Crypto//Checksum.hpp"
#include "Slic3r/Biz/Crypto/Hash.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"

#include <Slic3r/Assert.hpp>
#include <Slic3r/Log.hpp>

#include <array>
#include <cstdint>
#include <ranges>
#include <string_view>

#include <boost/filesystem/path.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/cstdio.hpp>
#include <nlohmann/json.hpp>
#include <tl/expected.hpp>

#include <fmt/format.h>

namespace fs = boost::filesystem;

namespace Slic3r::App::Lua {

template <typename T>
using Result = tl::expected<T, std::string>;

namespace {
const std::map<PluginApiType, std::string> PLUGIN_API_TYPE_NAMES = {
    {PluginApiType::Project, "project.plugin"},
    {PluginApiType::PrintMode, "print.print_mode"},
    {PluginApiType::GCodePostProcessor, "gcode.post_processor"}
};
}

const Semver& gcode_post_processor_api_version()
{
    static const Semver version{1, 0, 0};
    return version;
}

std::string bundle_content_hash(const Domain::PostProcessBundleFiles& files)
{
    // Each file: its path, a NUL, its size as 8 bytes little endian and its content. The map is
    // sorted by path.
    const std::unique_ptr<Biz::Crypto::IHashBuilder> builder{
        Biz::Crypto::create_hash_builder(HASH_TYPE)
    };
    const auto update = [&builder](const std::string_view bytes)
    { builder->update(Biz::Crypto::as_bytes_view(bytes)); };
    for (const auto& [path, content] : files) {
        update(path);
        update(std::string_view{"\0", 1});
        std::array<char, 8> size{};
        for (size_t i = 0; i < size.size(); ++i) {
            size[i] = static_cast<char>((uint64_t(content.size()) >> (8 * i)) & 0xff);
        }
        update(std::string_view{size.data(), size.size()});
        update(content);
    }
    return builder->finalize().hex_string();
}

std::string to_string(PluginApiType pat)
{
    auto it = PLUGIN_API_TYPE_NAMES.find(pat);
    ASSERT(it != PLUGIN_API_TYPE_NAMES.end());
    return it->second;
}


tl::expected<PluginApiType, std::string> parse_plugin_api_type(std::string_view s)
{
    auto r = PLUGIN_API_TYPE_NAMES | std::views::values;
    auto it = std::ranges::find(r, s);
    if (it == r.end()) {
        return tl::unexpected{fmt::format("Cannot parse Plugin API type from string \"{}\"", s)};
    }
    return it.base()->first;
}

Result<PluginBundleMeta> load_meta_from_text(std::string_view json_str)
{
    try {
        nlohmann::json json = nlohmann::json::parse(json_str);

        auto get = [&json]<typename T>(std::string_view name, T& ret, bool required=true) -> std::optional<std::string>
        {
            auto it = json.find(name);
            if (it == json.end()) {
                return required ? std::make_optional(fmt::format("Missing required field '{}'", name)) :
                                  std::nullopt;
            }

            if constexpr (std::is_same_v<T, Semver> || std::is_same_v<T, std::optional<Semver>>) {
                std::string v = it->get<std::string>();
                auto parsed = Semver::parse(v);
                if (!parsed.has_value()) {
                    return fmt::format("Cannot parse version from string \"{}\"", v);
                }
                ret = parsed.value();
                return std::nullopt;
            } else {
                if constexpr (std::is_same_v<T, std::string>) {
                    if (!it->is_string()) {
                        return fmt::format(
                            "Field '{}' has unexpected type. Expecting string value.",
                            name
                        );
                    }
                }

                ret = it->get<T>();
                return std::nullopt;
            }
        };

        auto parse_api_version_map = [&get]() -> Result<PluginBundleMeta::ApiVersionMap>
        {
            PluginBundleMeta::ApiVersionMap ret;
            std::map<std::string, std::string> raw_data;
            if (auto err = get("required_apis", raw_data, false); err.has_value()) {
                return tl::unexpected(err.value());
            }
            if (raw_data.empty()) {
                // Marketplace manifests declare a single plugin API semver
                // (plugin_api_version) instead of a per-API map. Treat it as the
                // requirement for the only API type we have.
                std::string plugin_api_version;
                if (auto err = get("plugin_api_version", plugin_api_version, false);
                    err.has_value()) {
                    return tl::unexpected(err.value());
                }
                if (plugin_api_version.empty()) {
                    return tl::unexpected(
                        std::string{"Missing required field 'required_apis' "
                                    "(or 'plugin_api_version')"}
                    );
                }
                raw_data.emplace(to_string(PluginApiType::Project), plugin_api_version);
            }
            for (const auto& [raw_api, raw_ver] : raw_data) {
                auto api = parse_plugin_api_type(raw_api);
                if (!api.has_value()) {
                    return tl::unexpected{api.error()};
                }
                auto ver = Semver::parse(raw_ver);
                if (!ver.has_value()) {
                    return tl::unexpected(
                        fmt::format("Cannot parse version from string \"{}\"", raw_ver)
                    );
                }
                ret.emplace(api.value(), ver.value());
            }
            return ret;
        };

        PluginBundleMeta meta;
#define SAFE_GET_(field, req)\
if (auto err = get(#field, meta.field, req); err.has_value()) { \
return tl::unexpected{err.value()}; \
}
#define SAFE_GET(field) SAFE_GET_(field, true)
#define SAFE_GET_OPT(field) SAFE_GET_(field, false)

        SAFE_GET(id)
        if (!is_safe_path_component(meta.id)) {
            return tl::unexpected{fmt::format("Field 'id' is not a valid bundle id: \"{}\"", meta.id)};
        }
        SAFE_GET(name)
        SAFE_GET(version);
        SAFE_GET(author)
        SAFE_GET(license)
        SAFE_GET_OPT(description)
        SAFE_GET_OPT(category)
        SAFE_GET(min_slicer_version)
        SAFE_GET_OPT(max_slicer_version)
        SAFE_GET_OPT(repo)
        SAFE_GET_OPT(web)

        auto req_apis = parse_api_version_map();
        if (!req_apis.has_value()) {
            return tl::unexpected{req_apis.error()};
        }
        meta.required_apis = req_apis.value();

#undef SAFE_GET_
#undef SAFE_GET
#undef SAFE_GET_OPT
#undef SAFE_GET_DEST

        return meta;
    } catch (nlohmann::json::exception& e) {
        return tl::unexpected{fmt::format("Parsing JSON failed: {}", e.what())};
    }
}

PluginInstallResult PluginBundle::load_meta()
{
    auto content_opt = m_content_provider->file_as_text(META_FILENAME);
    if (!content_opt.has_value()) {
        return tl::unexpected{fmt::format("Cannot load {}", META_FILENAME)};
    }
    auto meta_load_result = load_meta_from_text(content_opt.value());
    if (!meta_load_result.has_value()) {
        return tl::unexpected{
            fmt::format("Cannot parse {}: {}", META_FILENAME, meta_load_result.error())
        };
    }
    m_meta = meta_load_result.value();
    return {};
}

bool PluginBundle::verify(const Biz::Crypto::KeyPair& author_pub_key) const
{
    try {
        auto sign_data = m_content_provider->file_as_bytes(SIGN_FILENAME);
        if (!sign_data.has_value()) {
            SPDLOG_ERROR("Cannot load file {}", SIGN_FILENAME);
            return false;
        }
        auto s = Biz::Crypto::Signature{sign_data.value()};

        auto sign_verifier = Biz::Crypto::create_signature_verifier(HASH_TYPE, author_pub_key);
        ASSERT(sign_verifier != nullptr);
        if (!m_content_provider->file_stream(CHECKSUM_FILENAME, *sign_verifier)) {
            SPDLOG_ERROR("Cannot load file {}", CHECKSUM_FILENAME);
            return false;
        }
        auto verified = sign_verifier->finalize(s);
        if (!verified) {
            SPDLOG_ERROR("Invalid signature for given public key");
            return false;
        }

        const auto checksum = Biz::Crypto::DirChecksum::load_from_file(
            *m_content_provider,
            CHECKSUM_FILENAME,
            HASH_TYPE
        );
        Biz::Crypto::ChecksumVerifyOpts opts{
            .strict    = true,
            .whitelist = {CHECKSUM_FILENAME, SIGN_FILENAME}
        };
        if (!checksum.verify(*m_content_provider, opts)) {
            SPDLOG_ERROR("Checksum doesn't match");
            return false;
        }

        return true;
    } catch (Biz::Crypto::CryptoException& e) {
        SPDLOG_ERROR("Error while loading {}: {}", CHECKSUM_FILENAME, e.what());
        return false;
    }
}

PluginInstallResult PluginBundle::install(const std::string& dest_base_dir)
{
    const fs::path dest_path{dest_base_dir};

    struct FileWriter
    {
        FILE* fp{nullptr};
        const char* file_path;

        explicit FileWriter(const char* file_path): file_path(file_path)
        {
            fp = boost::nowide::fopen(file_path, "wb");
        }

        ~FileWriter()
        {
            if (fp) {
                fclose(fp);
                fp = nullptr;
            }
        }

        bool ok() const { return fp != nullptr; }

        void update(Biz::Crypto::BytesView bytes)
        {
            if (fp) {
                const auto n = bytes.size_bytes();
                const auto written = fwrite(bytes.data(), 1, n, fp);
                if (written != n) {
                    throw std::logic_error(fmt::format("Cannot write file {}", file_path));
                }
            }
        }
    };

    const auto files = m_content_provider->list_files();
    for (const auto& file : files) {
        const auto p = dest_path / file;

        if (!is_path_in_sandbox(dest_path, p)) {
            SPDLOG_ERROR("Malformed file path: {}, won't be copied", file);
            continue;
        }
        const auto parent = p.parent_path();

        boost::system::error_code ec;
        const bool create_dir = !fs::is_directory(parent, ec) || ec;

        if (create_dir) {
            ec.clear();
            fs::create_directories(parent, ec);

            if (ec.failed()) {
                return tl::unexpected{ec.message()};
            }
        }

        try
        {
            const auto p_str = p.string();
            FileWriter writer(p_str.c_str());
            if (!writer.ok()) {
                return tl::unexpected{fmt::format("Cannot write file {}", p_str)};
            }
            m_content_provider->file_stream(file, writer);
        }
        catch (std::exception& e) {
            return tl::unexpected{e.what()};
        }
    }

    m_path = dest_base_dir;
    m_protected = false;

    return {};
}

PluginInstallResult PluginBundle::uninstall(const std::string& base_dir)
{
    if (is_protected()) {
        return tl::unexpected{fmt::format(
            // TRN First {} is a plugin bundle identifier, the second {} is version
            fmt::runtime(Biz::_u8L("Plugin uninstall failed: Cannot uninstall app bundled plugin bundle '{}@{}'")),
            m_meta.id,
            m_meta.version.to_string()
        )};

    }

    fs::path p{m_path};

    if (!is_path_in_sandbox({base_dir}, p)) {
        return tl::unexpected{fmt::format(
            // TRN First {} is a plugin bundle identifier, the second {} is version
            fmt::runtime(Biz::_u8L("Plugin uninstall failed: Cannot uninstall app bundled plugin bundle '{}@{}'")),
            m_meta.id,
            m_meta.version.to_string()
        )};
    }

    boost::system::error_code ec;
    fs::remove_all(p, ec);
    if (ec.failed()) {
        return tl::unexpected{fmt::format(
            // TRN First {} is a plugin bundle identifier, the second {} is version, the last {} is an error message
            fmt::runtime(Biz::_u8L("Plugin uninstall failed: Cannot uninstall app bundled plugin bundle '{}@{}': {}")),
            m_meta.id,
            m_meta.version.to_string(),
            ec.message()
        )};
    }

    return {};
}

namespace {

// The most entries (values of fields and of list items) a copy of the metadata of a script may
// have.
constexpr std::size_t max_metadata_entries{4096};
// The most `__index` tables a field of the metadata is looked up in.
constexpr int max_inheritance_depth{8};

// A field of the metadata (`info`) of a script with a wrong type.
struct InvalidMetadata : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

/**
 * @brief Copies the fields of `info` that Plugin::parse_post_processor() reads, without running
 * Lua code.
 *
 * A field is read raw, then, if it is nil, from the `__index` tables of the metatables (a field
 * inherited from a table, at most max_inheritance_depth of them); an `__index` function is never
 * called. The copy has no metatables.
 *
 * Each field is checked against its type, which is never converted: `id`, `type`, `title`,
 * `menu` and `condition` are strings; `params` is a table of tables with the strings `name`,
 * `label`, `type` and `unit`, a string, number or boolean `default` and a table of strings
 * `allowed_values`; `thumbnails` is a table of tables with the numbers `w` and `h`. A field may
 * be nil. A value of another type stops the copy with the path of the field and the expected
 * type (it throws InvalidMetadata).
 *
 * Runs in native mode. It counts the values it copies and the tables it looks fields up in, and
 * polls the limits of the engine for each of them, so a copy over max_metadata_entries or past a
 * limit stops at once (it throws).
 */
class MetadataCopy
{
public:
    explicit MetadataCopy(Biz::Lua::LuaEngine& lua) : m_lua(lua), L(lua.state().lua_state()) {}

    // Pushes the copy of the `info` table at `index`, or nil if it is nil.
    void push_info(const int index)
    {
        if (lua_isnil(L, index)) {
            lua_pushnil(L);
            return;
        }
        check_type(index, LUA_TTABLE, "info", "a table");
        const int source{lua_absindex(L, index)};
        push_table();
        for (const char* name : {"id", "type", "title", "menu", "condition"}) {
            copy_field(source, name, "info", &MetadataCopy::push_string);
        }
        copy_field(source, "params", "info", &MetadataCopy::push_params);
        copy_field(source, "thumbnails", "info", &MetadataCopy::push_thumbnails);
    }

private:
    // Pushes the copy of the value at `index`; `path` names it in an error.
    using Push = void (MetadataCopy::*)(int, const std::string& path);

    // Counts one value, stops the copy over the limits.
    void count()
    {
        if (++m_entries > max_metadata_entries) {
            throw std::runtime_error{
                fmt::format("its metadata (info) have more than {} values", max_metadata_entries)
            };
        }
        if (m_lua.poll() != Biz::Lua::AbortReason::None) {
            throw std::runtime_error{"stopped at the limits of the plugin discovery"};
        }
    }

    void push_table()
    {
        if (lua_checkstack(L, 8) == 0) {
            throw std::runtime_error{"The Lua stack is full"};
        }
        lua_newtable(L);
    }

    void check_type(const int index, const int type, const std::string& path, const char* expected)
    {
        if (lua_type(L, index) != type) {
            throw InvalidMetadata{fmt::format(
                "{} must be {}, not a {}",
                path,
                expected,
                lua_typename(L, lua_type(L, index))
            )};
        }
    }

    void push_string(const int index, const std::string& path)
    {
        check_type(index, LUA_TSTRING, path, "a string");
        lua_pushvalue(L, index);
    }

    void push_number(const int index, const std::string& path)
    {
        check_type(index, LUA_TNUMBER, path, "a number");
        lua_pushvalue(L, index);
    }

    // A string, a number or a boolean.
    void push_value(const int index, const std::string& path)
    {
        const int type{lua_type(L, index)};
        if (type != LUA_TSTRING && type != LUA_TNUMBER && type != LUA_TBOOLEAN) {
            throw InvalidMetadata{fmt::format(
                "{} must be a string, a number or a boolean, not a {}",
                path,
                lua_typename(L, type)
            )};
        }
        lua_pushvalue(L, index);
    }

    // Pushes source[name]: a raw read, then the `__index` tables of the metatables.
    void push_field(const int source, const char* name)
    {
        if (lua_checkstack(L, 8) == 0) {
            throw std::runtime_error{"The Lua stack is full"};
        }
        lua_pushvalue(L, source); // [t]
        for (int depth = 0;; ++depth) {
            lua_pushstring(L, name);
            lua_rawget(L, -2); // [t, v]
            if (!lua_isnil(L, -1) || depth == max_inheritance_depth || lua_getmetatable(L, -2) == 0)
            {
                break;
            }
            // [t, nil, metatable]
            lua_pushliteral(L, "__index");
            lua_rawget(L, -2); // [t, nil, metatable, index]
            if (lua_type(L, -1) != LUA_TTABLE) {
                lua_pop(L, 2); // [t, nil]
                break;
            }
            count();
            lua_replace(L, -4); // [index, nil, metatable]
            lua_pop(L, 2); // [index]
        }
        lua_remove(L, -2); // [v]
    }

    // Copies source[name], if it is not nil, into the table on the top of the stack.
    void copy_field(const int source, const char* name, const std::string& parent, const Push push)
    {
        push_field(source, name);
        if (!lua_isnil(L, -1)) {
            count();
            lua_pushstring(L, name);
            (this->*push)(-2, parent + "." + name);
            lua_rawset(L, -4);
        }
        lua_pop(L, 1);
    }

    // Copies the table at `index` (its string and number keys), each item with `push`.
    void push_list(const int index, const std::string& path, const Push push)
    {
        check_type(index, LUA_TTABLE, path, "a table");
        const int list{lua_absindex(L, index)};
        push_table();
        lua_pushnil(L);
        while (lua_next(L, list) != 0) {
            const int key_type{lua_type(L, -2)};
            if (key_type == LUA_TSTRING || key_type == LUA_TNUMBER) {
                count();
                const std::string item_path{
                    key_type == LUA_TNUMBER ?
                        fmt::format("{}[{}]", path, lua_tonumber(L, -2)) :
                        fmt::format("{}.{}", path, lua_tostring(L, -2))
                };
                lua_pushvalue(L, -2);
                (this->*push)(-2, item_path);
                lua_rawset(L, -5);
            }
            lua_pop(L, 1);
        }
    }

    void push_params(const int index, const std::string& path)
    {
        push_list(index, path, &MetadataCopy::push_param);
    }

    void push_thumbnails(const int index, const std::string& path)
    {
        push_list(index, path, &MetadataCopy::push_thumbnail);
    }

    void push_strings(const int index, const std::string& path)
    {
        push_list(index, path, &MetadataCopy::push_string);
    }

    // An item of `params`.
    void push_param(const int index, const std::string& path)
    {
        check_type(index, LUA_TTABLE, path, "a table");
        const int source{lua_absindex(L, index)};
        push_table();
        for (const char* name : {"name", "label", "type", "unit"}) {
            copy_field(source, name, path, &MetadataCopy::push_string);
        }
        copy_field(source, "default", path, &MetadataCopy::push_value);
        copy_field(source, "allowed_values", path, &MetadataCopy::push_strings);
    }

    // An item of `thumbnails`.
    void push_thumbnail(const int index, const std::string& path)
    {
        check_type(index, LUA_TTABLE, path, "a table");
        const int source{lua_absindex(L, index)};
        push_table();
        copy_field(source, "w", path, &MetadataCopy::push_number);
        copy_field(source, "h", path, &MetadataCopy::push_number);
    }

    Biz::Lua::LuaEngine& m_lua;
    lua_State* L;
    std::size_t m_entries{0};
};

// Makes the globals that Plugin::parse_post_processor() reads plain: `info` becomes a copy of
// the fields it reads without metatables (see MetadataCopy), and the global table loses its
// metatable. Plugin::parse_post_processor() then runs no Lua code.
void make_metadata_plain(Biz::Lua::LuaEngine& lua)
{
    lua_State* L{lua.state().lua_state()};
    lua.globals().push(L);
    const int globals{lua_gettop(L)};
    lua_pushnil(L);
    lua_setmetatable(L, globals);
    lua_pushliteral(L, "info");
    lua_rawget(L, globals);
    lua_pushliteral(L, "info");
    MetadataCopy{lua}.push_info(-2);
    lua_rawset(L, globals);
    lua_pop(L, 2);
}

// The type of the plain `info` table of a script, empty if it has none.
std::string metadata_type(Biz::Lua::LuaEngine& lua)
{
    const sol::object info{lua.globals().raw_get<sol::object>("info")};
    if (info.get_type() != sol::type::table) {
        return {};
    }
    const sol::object type{info.as<sol::table>().raw_get<sol::object>("type")};
    return type.get_type() == sol::type::string ? type.as<std::string>() : std::string{};
}

std::string
discovery_limit_error(const Biz::Lua::AbortReason reason, const PluginDiscoveryLimits& limits)
{
    if (reason == Biz::Lua::AbortReason::MemoryLimit) {
        return fmt::format(
            "exceeded the memory limit of {} MiB of the plugin discovery",
            limits.memory / (1024 * 1024)
        );
    }
    return fmt::format(
        "exceeded the time limit of {} s of the plugin discovery",
        std::chrono::duration<double>(limits.time).count()
    );
}

} // namespace

PluginBundle::Plugins PluginBundle::load_plugins(const PluginDiscoveryLimits& limits)
{
    m_load_error.clear();
    if (m_meta.required_apis.contains(PluginApiType::GCodePostProcessor)) {
        // Its post-processors are discovered from the bytes that run, never from the disk.
        if (!m_snapshot) {
            m_load_error = m_snapshot_error.empty() ?
                "The files of the bundle are not read" :
                m_snapshot_error;
            return {};
        }
        return discover_from_snapshot(limits);
    }

    Plugins plugins;
    for (const auto& f : m_content_provider->list_files()) {
        if (f.ends_with(".lua")) {
            if (auto plugin = discover_file(f)) {
                plugins.emplace_back(std::move(*plugin));
            }
        }
    }
    return plugins;
}

std::optional<Plugin> PluginBundle::discover_file(const std::string& file) const
{
    Biz::Lua::LuaEngine lua;
    auto entry_path = fs::path{m_content_provider->path()} / file;
    sol::protected_function_result ret;
    try {
        ret = lua.run_file(entry_path.string());
    } catch (std::exception& e) {
        SPDLOG_ERROR("Failed loading plugin: {}", e.what());
    }
    if (!ret.valid()) {
        sol::error err = ret;
        SPDLOG_ERROR("Failed loading plugin {}: {}", entry_path.string(), err.what());
    }
    if (auto result = Plugin::parse(lua, m_meta.id, entry_path.string())) {
        return std::move(result.value());
    } else {
        SPDLOG_INFO(
            "Parsing metadata of plugin {} unsuccessful: {}\n"
            "This may not be an error if the .lua file is not a plugin but shared module.",
            entry_path.string(),
            result.error()
        );
    }
    return std::nullopt;
}

PluginBundle::Plugins PluginBundle::discover_from_snapshot(const PluginDiscoveryLimits& limits)
{
    // The entries are the scripts at the top level of the bundle, the modules are in its
    // subdirectories and run only through `require` inside the run of an entry (see
    // load_plugins()). Each entry runs once, from the snapshot in the pipeline profile with the
    // limits of the discovery and the globals of a post-processor run, and its metadata are
    // copied within the same limits (see MetadataCopy). Any failure there (a Lua or syntax
    // error, a limit of the engine, a guard of the profile, an exception, metadata too large),
    // or an entry that is not a valid post-processor, fails the whole bundle. No script runs
    // again in another state.
    Plugins plugins;
    for (const auto& [script, source] : *m_snapshot->files) {
        if (!script.ends_with(".lua") || script.find('/') != std::string::npos) {
            continue;
        }
        const std::string entry_path{(fs::path{m_path} / script).string()};
        Biz::Lua::LuaEngine lua{Biz::Lua::LuaEngine::PipelineOptions{
            .memory_limit = limits.memory,
            .output_limit = limits.memory,
            .deadline     = std::chrono::steady_clock::now() + limits.time,
            .log          = [](std::string_view) {},
        }};
        // Destroyed before the engine.
        PostProcessorDiscoveryApi api{m_snapshot->files, script};
        std::string error;
        std::string invalid;
        try {
            api.register_api(lua);
            const Biz::Lua::LuaEngine::LoadResult loaded{lua.load(source, "@" + script)};
            error =
                loaded.error.empty() ? lua.call(loaded.function, {}).value_or("") : loaded.error;
            if (error.empty() && lua.poll() == Biz::Lua::AbortReason::None) {
                lua.run_native([&lua] { make_metadata_plain(lua); });
            }
        } catch (const InvalidMetadata& e) {
            invalid = e.what();
        } catch (const std::exception& e) {
            error = e.what();
        }
        if (const Biz::Lua::AbortReason reason{lua.poll()}; reason != Biz::Lua::AbortReason::None) {
            m_load_error = fmt::format("{} {}", script, discovery_limit_error(reason, limits));
            return {};
        }
        if (!error.empty()) {
            // The message without its traceback.
            m_load_error = fmt::format(
                "{} failed at the plugin discovery: {}",
                script,
                std::string_view{error}.substr(0, error.find('\n'))
            );
            return {};
        }
        if (!invalid.empty()) {
            m_load_error = fmt::format("{} is not a valid post-processor: {}", script, invalid);
            return {};
        }
        const std::string type{metadata_type(lua)};
        if (type.empty()) {
            m_load_error = fmt::format(
                "{} declares no post-processor; the modules of a bundle with post-processors are "
                "in its subdirectories",
                script
            );
            return {};
        }
        if (const auto declared = parse_plugin_type(type);
            declared && *declared != PluginType::GCodePostProcessor)
        {
            m_load_error = fmt::format(
                "{}: a bundle with post-processors cannot contain {}",
                script,
                *declared == PluginType::PrintMode ? "print modes" : "project plugins"
            );
            return {};
        }
        try {
            if (auto result = Plugin::parse_post_processor(lua, m_meta.id, entry_path)) {
                plugins.emplace_back(std::move(result.value()));
            } else {
                invalid = result.error();
            }
        } catch (const std::exception& e) {
            invalid = e.what();
        }
        if (!invalid.empty()) {
            m_load_error = fmt::format(
                "{} is not a valid post-processor: {}",
                script,
                std::string_view{invalid}.substr(0, invalid.find('\n'))
            );
            return {};
        }
    }
    return plugins;
}

PluginInstallResult PluginBundle::load_snapshot()
{
    m_snapshot.reset();
    try {
        auto files = std::make_shared<Domain::PostProcessBundleFiles>();
        for (const std::string& file : m_content_provider->list_files()) {
            std::optional<std::string> content{m_content_provider->file_as_text(file)};
            if (!content) {
                m_snapshot_error = fmt::format("Cannot read file {}", file);
                return tl::unexpected{m_snapshot_error};
            }
            files->insert_or_assign(fs::path{file}.generic_string(), std::move(*content));
        }
        std::string hash{bundle_content_hash(*files)};
        m_snapshot = PluginBundleSnapshot{std::move(files), std::move(hash)};
    } catch (const std::exception& e) {
        // E.g. a directory of the bundle that cannot be listed.
        m_snapshot.reset();
        m_snapshot_error = fmt::format("Cannot read the files of the bundle: {}", e.what());
        return tl::unexpected{m_snapshot_error};
    }
    m_snapshot_error.clear();
    return {};
}

void PluginBundle::fail(std::string error)
{
    m_load_error = std::move(error);
}

void PluginBundle::set_shadowed_by(std::string path)
{
    m_shadowed_by = std::move(path);
}

bool PluginBundle::is_plugin_bundle_dir(const std::string& path)
{
    return fs::exists(fs::path{path} / META_FILENAME);
}

} // namespace Slic3r::App::Lua
