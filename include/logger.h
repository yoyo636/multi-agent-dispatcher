#pragma once

#include <string>
#include <string_view>

namespace mad {

enum class LogLevel {
    Trace = 0,
    Debug = 1,
    Info  = 2,
    Warn  = 3,
    Error = 4,
    Off   = 5,
};

const char* log_level_name(LogLevel lvl);

class Logger {
public:
    static Logger& instance();

    /// Threshold (messages below this are dropped). Default = Info.
    void set_level(LogLevel lvl);
    LogLevel level() const { return level_; }

    /// Log to stderr; format: "[ISO8601] [LEVEL] message".
    void log(LogLevel lvl, std::string_view msg);

    /// Convenience helpers.
    void trace(std::string_view m) { log(LogLevel::Trace, m); }
    void debug(std::string_view m) { log(LogLevel::Debug, m); }
    void info (std::string_view m) { log(LogLevel::Info,  m); }
    void warn (std::string_view m) { log(LogLevel::Warn,  m); }
    void error(std::string_view m) { log(LogLevel::Error, m); }

private:
    Logger() = default;
    LogLevel level_ = LogLevel::Info;
};

} // namespace mad