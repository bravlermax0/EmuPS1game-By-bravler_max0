#include "log.hpp"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace emups1 {
namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;
LogLevel g_level = LogLevel::Debug;

const char* level_name(LogLevel lv) {
    switch (lv) {
        case LogLevel::Trace: return "TRACE";
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO ";
        case LogLevel::Warn: return "WARN ";
        case LogLevel::Error: return "ERROR";
        default: return "?????";
    }
}

}  // namespace

void Log::open(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file != nullptr) {
        std::fclose(g_file);
    }
    g_file = std::fopen(path.c_str(), "w");
}

void Log::close() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file != nullptr) {
        std::fclose(g_file);
        g_file = nullptr;
    }
}

void Log::set_level(LogLevel lv) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_level = lv;
}

LogLevel Log::level() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_level;
}

void Log::write(LogLevel lv, const char* tag, const char* fmt, ...) {
    if (g_file == nullptr || static_cast<int>(lv) < static_cast<int>(g_level)) {
        return;
    }
    char msg[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif

    std::lock_guard<std::mutex> lock(g_mutex);
    std::fprintf(g_file, "[%02d:%02d:%02d] %s [%s] %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec,
                 level_name(lv), tag, msg);
    std::fflush(g_file);
    if (static_cast<int>(lv) >= static_cast<int>(LogLevel::Warn)) {
        std::fprintf(stderr, "[%s] %s\n", tag, msg);
    }
}

}  // namespace emups1
