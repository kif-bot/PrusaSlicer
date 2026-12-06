#include "Slic3r/Biz/libpgcode/ToolSelection.hpp"

#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"

#include <charconv>
#include <string>

namespace Slic3r::Biz::libpgcode {

std::optional<int> tool_number(const std::string_view command)
{
    if (command.size() < 2)
        return std::nullopt;
    const char* const begin = command.data() + 1;
    const char* const end   = command.data() + command.size();
    int number              = 0;
    const auto [ptr, ec]    = std::from_chars(begin, end, number);
    if (ec != std::errc{} || ptr != end)
        return std::nullopt;
    return number;
}

std::optional<std::string_view> legacy_tool_command(const std::string_view line)
{
    const size_t pos = line.find('T');
    if (pos == std::string_view::npos)
        return std::nullopt;
    return line.substr(pos);
}

std::optional<int>
tool_selection(std::string_view line, const Domain::GCodeFlavor flavor, const size_t tool_count)
{
    using Domain::GCodeFlavor;
    // The raw line of the G-code reader ends before the first line terminator.
    line                  = line.substr(0, line.find_first_of(std::string_view{"\r\n\0", 3}));
    const std::string cmd = GCodeReader::GCodeReader::GCodeLine::extract_cmd(std::string{line});
    if (cmd.size() < 2)
        return std::nullopt;

    std::optional<std::string_view> command;
    if (cmd[0] == 'T' || cmd[0] == 't')
        command = cmd;
    else if (cmd.size() == 4
             && (cmd[0] == 'M' || cmd[0] == 'm')
             && ((flavor == GCodeFlavor::gcfSailfish && cmd.substr(1) == "108")
                 || (flavor == GCodeFlavor::gcfMakerWare && cmd.substr(1) == "135")))
        command = legacy_tool_command(line);
    if (!command)
        return std::nullopt;

    const std::optional<int> number = tool_number(*command);
    if (!number)
        return std::nullopt;
    if (*number >= 0 && *number <= 255 && size_t(*number) < tool_count)
        return number;
    if (*number == -1
        && (flavor == GCodeFlavor::gcfRepRapFirmware || flavor == GCodeFlavor::gcfRepRapSprinter))
        return -1;
    return std::nullopt;
}

} // namespace Slic3r::Biz::libpgcode
