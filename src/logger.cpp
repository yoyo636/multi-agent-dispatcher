#include "logger.h"
#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>

namespace mad {

const char* log_level_name(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::Trace: return "TRACE";
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info:  return "INFO";
        case LogLevel::Warn:  return "WARN";
        case LogLevel::Error: return "ERROR";
        case LogLevel::Off:   return "OFF";
    }
    return "?";
}

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

void Logger::set_level(LogLevel lvl) {
    level_ = lvl;
}

namespace {
std::mutex& log_mutex() {
    static std::mutex m;
    return m;
}

std::string now_iso8601() {
    using namespace std::chrono;
    auto now = system_clock::now();
    auto t   = system_clock::to_time_t(now);
    auto ms  = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    std::tm tm{};
    localtime_r(&t, &tm);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S")
        << '.' << std::setfill('0') << std::setw(3) << ms << "+08:00";
    return oss.str();
}
} // namespace

void Logger::log(LogLevel lvl, std::string_view msg) {
    if (lvl < level_) return;
    std::lock_guard<std::mutex> g(log_mutex());
    std::cerr << '[' << now_iso8601() << "] "
              << '[' << log_level_name(lvl) << "] "
              << msg << '\n';
    std::cerr.flush();
}

} // namespace mad