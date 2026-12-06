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
 * @brief Value of the "format" field of every message composed by compose_message_json().
 *
 * Messages without the field come from older senders, which forwarded their whole command line
 * unresolved.
 */
constexpr int MESSAGE_FORMAT = 2;

/**
 * @brief Text of a message to another instance, see AbstractAppInstanceMessageHandler::handle_message().
 *
 * Valid JSON in ASCII only, so that any data passes every transport (D-Bus, WM_COPYDATA,
 * distributed notifications) unchanged. Older instances read the type and the data and ignore the
 * format.
 */
std::string compose_message_json(const std::string& type, const std::string& data);

struct Message
{
    std::string type;
    std::string data;
    int format = 0; ///< 0 for a message of an older sender, otherwise MESSAGE_FORMAT
};

/**
 * @return std::nullopt when the text is not a message composed by compose_message_json().
 */
std::optional<Message> parse_message_json(const std::string& text);

/**
 * @return The current working directory, std::nullopt when it can't be determined, for example
 * because it was deleted.
 */
std::optional<boost::filesystem::path> current_directory();

/**
 * @brief The absolute path which a file given on the command line of this process names: how the
 * application resolves its own inputs and those it hands over to another instance.
 *
 * A relative path is appended to working_directory. When the absolute path is not valid UTF-8
 * (names are kept in UTF-8, see FileOpen::split_openable_files()), it is resolved through the
 * file system instead, symbolic links included, as opening the file does: "../part.stl" given in a
 * directory with such a name still names its file in UTF-8. Only a path to a file which really has
 * such a name, or one which does not resolve as a whole, stays invalid. On Windows, a path relative to a drive
 * ("D:part.stl") or to the root of the current drive ("\part.stl") depends on the current
 * directory of that drive, which only the process knows. Such a path is resolved by
 * GetFullPathNameW(), as Windows resolves it when the file is opened; working_directory does not
 * apply to it.
 *
 * @param working_directory The working directory of this process, see current_directory().
 * @return std::nullopt for a relative path when the working directory is not known or the path
 * can't be resolved.
 */
std::optional<boost::filesystem::path> absolute_input_path(
    const std::string& input,
    const std::optional<boost::filesystem::path>& working_directory
);

struct ResolvedInputs
{
    /// prusaslicer:// URLs as they are and absolute paths, each one exactly as the sender knows it.
    std::vector<std::string> inputs;
    /// Inputs which can't be forwarded exactly, as given on the command line.
    std::vector<std::string> rejected;
};

/**
 * @brief What the command line of a second instance gives to the first one: its positional
 * inputs, prusaslicer:// URLs as they are and files made absolute against its working directory,
 * which the first instance does not know. Option values are not inputs.
 *
 * An input is rejected when it can't be forwarded exactly: a relative path when the working
 * directory is not known, or a path which is not valid UTF-8 (messages are JSON text). The other
 * instance must never get a substitute of the path or a path to resolve in its own directory.
 */
ResolvedInputs resolve_forwarded_inputs(
    const std::vector<std::string>& input_files,
    const std::optional<boost::filesystem::path>& working_directory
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
 * @brief Sorts decoded inputs of a "CLI" message.
 *
 * A sender of the current format (message_format == MESSAGE_FORMAT) forwards only absolute paths:
 * any other path is left out and never looked up in the current directory. An older sender
 * forwarded its whole command line unresolved: an absolute path is a file as it is, a relative
 * one only when it exists in the current directory.
 */
ForwardedInputs sort_forwarded_inputs(const std::vector<std::string>& inputs, int message_format);
} // namespace Slic3r::Biz::AppInstance
