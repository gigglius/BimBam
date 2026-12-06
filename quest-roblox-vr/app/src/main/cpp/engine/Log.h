#pragma once
#include <string>

namespace bb {
enum class LogLevel { Info, Warn, Error };
void setLogFilePath(const std::string& path);
void logMessage(LogLevel level, const std::string& msg);
void logf(LogLevel level, const char* fmt, ...);
}  // namespace bb
#define BB_LOGI(...) ::bb::logf(::bb::LogLevel::Info, __VA_ARGS__)
#define BB_LOGW(...) ::bb::logf(::bb::LogLevel::Warn, __VA_ARGS__)
#define BB_LOGE(...) ::bb::logf(::bb::LogLevel::Error, __VA_ARGS__)
