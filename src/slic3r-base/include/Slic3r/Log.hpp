#pragma once

#include "LogIncludeSPD.hpp"

#include <cstdint>

namespace Slic3r {

enum class LogLevel : std::uint8_t
{
    Critical = 0,
    Error    = 1,
    Warning  = 2,
    Info     = 3,
    Debug    = 4,
    Trace    = 5,
};

struct FileLogConfig
{
    std::string log_file;
    size_t log_file_size;
};

/**
 * @brief Directs log lines to stderr (and to the debugger output on Windows).
 *
 * Call it before anything is logged: until then, spdlog writes to stdout.
 */
void init_logging();

/**
 * @brief Adds the log file set by set_file_log_config() to the log sinks.
 *
 * A failure to open the file is logged.
 */
void start_file_logging();

void set_log_level(LogLevel level);
const FileLogConfig& get_file_log_config();
void set_file_log_config(const FileLogConfig& config);

void flush_logs();

class LogScopeTimer
{
public:
    explicit LogScopeTimer(std::string_view name);
    ~LogScopeTimer();

private:
    std::string_view m_name;
    spdlog::stopwatch m_stopwatch;
};

}
