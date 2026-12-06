#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"

#include "Slic3r/Biz/Algorithms/StringUtils.hpp"
#include "Slic3r/Log.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/operations.hpp>
#include <nlohmann/json.hpp>

#include <string_view>

#ifdef WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <atomic>
#include <random>
#endif

namespace Slic3r::Biz::AppInstance {
unsigned get_current_pid()
{
#ifdef WIN32
    return GetCurrentProcessId();
#elif __APPLE__
    return ::getpid();
#else
    // On flatpak getpid() might return same number for each concurent instances.
    static std::atomic<unsigned> instance_uuid{0};
    if (instance_uuid == 0) {
        unsigned generated_value;
        {
            // Use a thread-local random engine
            thread_local std::random_device rd;
            thread_local std::mt19937 generator(rd());
            std::uniform_int_distribution<unsigned> distribution;
            generated_value = distribution(generator);
        }
        unsigned expected = 0;
        // Atomically initialize the instance_uuid if it has not been set
        instance_uuid.compare_exchange_strong(expected, generated_value);
    }
    return instance_uuid.load();
#endif
}

std::string redact_app_urls(const std::string& text)
{
    static constexpr std::string_view scheme     = "prusaslicer://";
    static constexpr std::string_view terminator = "\"\\ \t\r\n";

    std::string result;
    size_t      pos = 0;
    while (true) {
        const size_t url_start = text.find(scheme, pos);
        if (url_start == std::string::npos) {
            result.append(text, pos);
            return result;
        }
        size_t url_end = text.find_first_of(terminator, url_start);
        if (url_end == std::string::npos) {
            url_end = text.size();
        }
        const size_t query = text.find('?', url_start);
        if (query == std::string::npos || query >= url_end) {
            result.append(text, pos, url_end - pos);
        } else {
            result.append(text, pos, query + 1 - pos);
            result.append("<redacted>");
        }
        pos = url_end;
    }
}

std::string compose_message_json(const std::string& type, const std::string& data)
{
    const nlohmann::json message{{"type", type}, {"data", data}, {"format", MESSAGE_FORMAT}};
    return message.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
}

std::optional<Message> parse_message_json(const std::string& text)
{
    try {
        const nlohmann::json message = nlohmann::json::parse(text);
        Message result;
        if (message.contains("type")) {
            result.type = message["type"].get<std::string>();
        }
        if (message.contains("data")) {
            result.data = message["data"].get<std::string>();
        }
        if (message.contains("format")) {
            result.format = message["format"].get<int>();
        }
        return result;
    } catch (const nlohmann::json::exception&) {
        return std::nullopt;
    }
}

std::optional<boost::filesystem::path> current_directory()
{
    boost::system::error_code ec;
    boost::filesystem::path directory = boost::filesystem::current_path(ec);
    if (ec || !directory.is_absolute()) {
        return std::nullopt;
    }
    return directory;
}

namespace {
bool is_app_url(const std::string& input)
{
    return boost::algorithm::istarts_with(input, "prusaslicer://");
}

/**
 * @brief Whether the text passes a message unchanged: JSON strings are Unicode, so a file name
 * which is not valid UTF-8 would be replaced by another one.
 */
bool is_utf8(const std::string& text)
{
    try {
        (void) nlohmann::json(text).dump(-1, ' ', true, nlohmann::json::error_handler_t::strict);
        return true;
    } catch (const nlohmann::json::type_error&) {
        return false;
    }
}

/**
 * @brief The absolute path itself, or the file system's equivalent of it when only that one is
 * valid UTF-8: an invalid name may be one the path leaves with "..", as "../part.stl" does when
 * given in such a directory. The file system resolves "..", a symbolic link followed by it leads
 * elsewhere than the lexical parent. Only a path which resolves as a whole has an equivalent:
 * "missing/../../part.stl" names no file when "missing" does not exist, dropping it lexically
 * would name another one.
 */
boost::filesystem::path representable_path(const boost::filesystem::path& absolute)
{
    if (is_utf8(absolute.string())) {
        return absolute;
    }
    boost::system::error_code ec;
    const boost::filesystem::path resolved = boost::filesystem::canonical(absolute, ec);
    return !ec && is_utf8(resolved.string()) ? resolved : absolute;
}

/**
 * @brief How senders before the current format were understood: the argument as it is or
 * without quotes, in the current directory.
 */
boost::filesystem::path legacy_path(const std::string& input)
{
    boost::system::error_code ec;
    if (input.size() >= 3 && boost::filesystem::exists(input, ec)) {
        return input;
    }
    if (input.size() > 2 && input.front() == '"' && input.back() == '"') {
        const std::string unquoted = input.substr(1, input.size() - 2);
        if (boost::filesystem::exists(unquoted, ec)) {
            return unquoted;
        }
    }
    return {};
}
} // namespace

std::optional<boost::filesystem::path> absolute_input_path(
    const std::string& input,
    const std::optional<boost::filesystem::path>& working_directory
)
{
    const boost::filesystem::path path(input);
    if (path.is_absolute()) {
        return representable_path(path);
    }
#ifdef WIN32
    if (path.has_root_name() || path.has_root_directory()) {
        const std::wstring wide = path.wstring();
        std::wstring full(MAX_PATH, L'\0');
        DWORD length =
            GetFullPathNameW(wide.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
        if (length >= full.size()) {
            // Too short, the length includes the terminating null character then.
            full.resize(length);
            length = GetFullPathNameW(
                wide.c_str(),
                static_cast<DWORD>(full.size()),
                full.data(),
                nullptr
            );
        }
        if (length == 0 || length >= full.size()) {
            return std::nullopt;
        }
        full.resize(length);
        const boost::filesystem::path resolved(full);
        return resolved.is_absolute() ? std::make_optional(resolved) : std::nullopt;
    }
#endif
    if (!working_directory || !working_directory->is_absolute()) {
        return std::nullopt;
    }
    return representable_path(*working_directory / path);
}

ResolvedInputs resolve_forwarded_inputs(
    const std::vector<std::string>& input_files,
    const std::optional<boost::filesystem::path>& working_directory
)
{
    ResolvedInputs result;
    for (const std::string& input : input_files) {
        if (input.empty()) {
            continue;
        }
        if (is_app_url(input)) {
            result.inputs.push_back(input);
            continue;
        }
        const std::optional<boost::filesystem::path> absolute =
            absolute_input_path(input, working_directory);
        if (!absolute || !is_utf8(absolute->string())) {
            result.rejected.push_back(input);
            continue;
        }
        result.inputs.push_back(absolute->string());
    }
    return result;
}

std::string encode_forwarded_inputs(const std::vector<std::string>& inputs)
{
    // Strings with separators, spaces, quotes, backslashes or new lines are quoted and escaped.
    return Algorithms::escape_strings_cstyle(inputs);
}

std::optional<std::vector<std::string>> decode_forwarded_inputs(const std::string& data)
{
    std::vector<std::string> inputs;
    if (!Algorithms::unescape_strings_cstyle(data, inputs)) {
        return std::nullopt;
    }
    return inputs;
}

ForwardedInputs sort_forwarded_inputs(const std::vector<std::string>& inputs, int message_format)
{
    ForwardedInputs result;
    for (const std::string& input : inputs) {
        if (input.rfind("prusaslicer://login", 0) == 0) {
            result.login_urls.push_back(input);
        } else if (input.rfind("prusaslicer://open", 0) == 0) {
            result.open_urls.push_back(input);
        } else if (is_app_url(input) || input.empty()) {
            continue;
        } else if (boost::filesystem::path(input).is_absolute()) {
            result.files.emplace_back(input);
        } else if (message_format >= MESSAGE_FORMAT) {
            SPDLOG_ERROR("Another instance forwarded a relative path, not opening it: {}", input);
        } else if (boost::filesystem::path path = legacy_path(input); !path.empty()) {
            result.files.push_back(std::move(path));
        }
    }
    return result;
}
} // namespace Slic3r::Biz::AppInstance
