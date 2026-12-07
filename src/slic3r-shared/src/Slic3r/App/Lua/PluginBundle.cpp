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

// The deepest table of `info` read by Plugin::parse() is two levels below it.
constexpr int plain_copy_depth{8};

// Pushes a copy of the value at `index` read without metamethods: tables (to a depth) with their
// string and integer keys, strings, numbers and booleans. Anything else becomes nil.
void push_plain_copy(lua_State* L, const int index, const int depth)
{
    if (lua_checkstack(L, 4) == 0) {
        throw std::runtime_error{"The Lua stack is full"};
    }
    switch (lua_type(L, index)) {
    case LUA_TSTRING:
    case LUA_TNUMBER:
    case LUA_TBOOLEAN:
        lua_pushvalue(L, index);
        return;
    case LUA_TTABLE:
        break;
    default:
        lua_pushnil(L);
        return;
    }
    if (depth <= 0) {
        lua_pushnil(L);
        return;
    }
    const int source{lua_absindex(L, index)};
    lua_newtable(L);
    const int copy{lua_gettop(L)};
    lua_pushnil(L);
    while (lua_next(L, source) != 0) {
        const int key_type{lua_type(L, -2)};
        if (key_type == LUA_TSTRING || key_type == LUA_TNUMBER) {
            lua_pushvalue(L, -2);
            push_plain_copy(L, -2, depth - 1);
            lua_rawset(L, copy);
        }
        lua_pop(L, 1);
    }
}

// Makes the globals that Plugin::parse() reads plain: `info` becomes a copy without metatables,
// and the global table loses its metatable. Plugin::parse() then runs no Lua code.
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
    push_plain_copy(L, -2, plain_copy_depth);
    lua_rawset(L, globals);
    lua_pop(L, 2);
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
    if (m_snapshot) {
        return discover_from_snapshot(limits);
    }

    Plugins plugins;
    const auto files = m_content_provider->list_files();
    for (const auto& f : files) {
        if (f.ends_with(".lua")) {
            Biz::Lua::LuaEngine lua;
            auto entry_path = fs::path{m_content_provider->path()} / f;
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
                auto&& plugin = result.value();

                plugins.emplace_back(std::move(plugin));
            } else {
                SPDLOG_INFO(
                    "Parsing metadata of plugin {} unsuccessful: {}\n"
                    "This may not be an error if the .lua file is not a plugin but shared module.",
                    entry_path.string(),
                    result.error()
                );
            }

        }
    }
    return plugins;
}

PluginBundle::Plugins PluginBundle::discover_from_snapshot(const PluginDiscoveryLimits& limits)
{
    // A bundle with post-processors: the metadata come from the bytes that run, `require` works
    // as when the post-processor runs, and each script runs with the limits of the discovery.
    Plugins plugins;
    for (const auto& [script, source] : *m_snapshot->files) {
        if (!script.ends_with(".lua")) {
            continue;
        }
        const std::string entry_path{(fs::path{m_path} / script).string()};
        Biz::Lua::LuaEngine lua{Biz::Lua::LuaEngine::PipelineOptions{
            .memory_limit = limits.memory,
            .output_limit = limits.memory,
            .deadline     = std::chrono::steady_clock::now() + limits.time,
            .log          = [](std::string_view) {},
        }};
        std::string error;
        try {
            lua.run_native([&] { register_bundle_require(lua, m_snapshot->files, script); });
            const Biz::Lua::LuaEngine::LoadResult loaded{lua.load(source, "@" + script)};
            error =
                loaded.error.empty() ? lua.call(loaded.function, {}).value_or("") : loaded.error;
            if (lua.poll() == Biz::Lua::AbortReason::None) {
                lua.run_native([&lua] { make_metadata_plain(lua); });
            }
        } catch (const std::exception& e) {
            error = e.what();
        }
        if (const Biz::Lua::AbortReason reason{lua.poll()}; reason != Biz::Lua::AbortReason::None) {
            m_load_error = fmt::format("{} {}", script, discovery_limit_error(reason, limits));
            return {};
        }
        if (!error.empty()) {
            SPDLOG_ERROR("Failed loading plugin {}: {}", entry_path, error);
        }
        if (auto result = Plugin::parse(lua, m_meta.id, entry_path)) {
            plugins.emplace_back(std::move(result.value()));
        } else {
            SPDLOG_INFO(
                "Parsing metadata of plugin {} unsuccessful: {}\n"
                "This may not be an error if the .lua file is not a plugin but shared module.",
                entry_path,
                result.error()
            );
        }
    }
    return plugins;
}

PluginInstallResult PluginBundle::load_snapshot()
{
    auto files = std::make_shared<Domain::PostProcessBundleFiles>();
    for (const std::string& file : m_content_provider->list_files()) {
        std::optional<std::string> content{m_content_provider->file_as_text(file)};
        if (!content) {
            m_snapshot.reset();
            m_snapshot_error = fmt::format("Cannot read file {}", file);
            return tl::unexpected{m_snapshot_error};
        }
        files->insert_or_assign(fs::path{file}.generic_string(), std::move(*content));
    }
    std::string hash{bundle_content_hash(*files)};
    m_snapshot = PluginBundleSnapshot{std::move(files), std::move(hash)};
    m_snapshot_error.clear();
    return {};
}

bool PluginBundle::is_plugin_bundle_dir(const std::string& path)
{
    return fs::exists(fs::path{path} / META_FILENAME);
}

} // namespace Slic3r::App::Lua
