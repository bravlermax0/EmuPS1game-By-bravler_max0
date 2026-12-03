#pragma once

#include <string>

namespace emups1 {

enum class LogLevel : int { Trace = 0, Debug = 1, Info = 2, Warn = 3, Error = 4, Off = 5 };

class Log {
public:
    static void open(const std::string& path);
    static void close();
    static void set_level(LogLevel lv);
    static LogLevel level();

    static void write(LogLevel lv, const char* tag, const char* fmt, ...);
};

}  // namespace emups1

#define LOG_TRACE(tag, ...) ::emups1::Log::write(::emups1::LogLevel::Trace, tag, __VA_ARGS__)
#define LOG_DEBUG(tag, ...) ::emups1::Log::write(::emups1::LogLevel::Debug, tag, __VA_ARGS__)
#define LOG_INFO(tag, ...) ::emups1::Log::write(::emups1::LogLevel::Info, tag, __VA_ARGS__)
#define LOG_WARN(tag, ...) ::emups1::Log::write(::emups1::LogLevel::Warn, tag, __VA_ARGS__)
#define LOG_ERROR(tag, ...) ::emups1::Log::write(::emups1::LogLevel::Error, tag, __VA_ARGS__)
