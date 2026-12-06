#pragma once

#include <boost/filesystem/path.hpp>

#include <optional>
#include <string>
#include <vector>

namespace Slic3r::Biz::AppInstance {
unsigned get_current_pid();

/**
 * @brief Replaces the query string of every prusaslicer:// URL in the text with a placeholder.
 *
 * Login callbacks carry a single-use OAuth authorization code and download callbacks carry
 * user specific model URLs, so no query string may reach a log file. The scheme and path are
 * kept, which is enough to tell which callback arrived.
 */
std::string redact_app_urls(const std::string& text);

/**
 * @brief Text of a message to another instance, see AbstractAppInstanceMessageHandler::handle_message().
 *
 * Valid JSON in ASCII only, so that any data passes every transport (D-Bus, WM_COPYDATA,
 * distributed notifications) unchanged.
 */
std::string compose_message_json(const std::string& type, const std::string& data);

struct Message
{
    std::string type;
    std::string data;
};

/**
 * @return std::nullopt when the text is not a message composed by compose_message_json().
 */
std::optional<Message> parse_message_json(const std::string& text);

/**
 * @brief What the command line of a second instance gives to the first one: its positional
 * inputs, prusaslicer:// URLs as they are and files made absolute against its working directory,
 * which the first instance does not know. Option values are not inputs.
 */
std::vector<std::string> forwarded_inputs(
    const std::vector<std::string>& input_files,
    const boost::filesystem::path& working_directory
);

/**
 * @brief Data of the "CLI" message: the inputs separated by semicolons, each one quoted and
 * escaped when needed, so that any path round-trips: separators, quotes, backslashes and new lines
 * included.
 *
 * Instances older than this format read it too: they split the data the same way.
 */
std::string encode_forwarded_inputs(const std::vector<std::string>& inputs);

/**
 * @return std::nullopt when the data is malformed.
 */
std::optional<std::vector<std::string>> decode_forwarded_inputs(const std::string& data);

struct ForwardedInputs
{
    std::vector<boost::filesystem::path> files; ///< Also those which do not exist.
    std::vector<std::string> login_urls;
    std::vector<std::string> open_urls;
};

/**
 * @brief Sorts decoded inputs. An absolute path is a file as it is. A relative path can only
 * come from an older sender, which forwarded its whole command line unresolved: it is a file
 * only when it exists in the current directory.
 */
ForwardedInputs sort_forwarded_inputs(const std::vector<std::string>& inputs);
} // namespace Slic3r::Biz::AppInstance
