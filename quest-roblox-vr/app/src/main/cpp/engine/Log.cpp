#include "Log.h"

#include <cstdarg>
#include <cstdio>
#include <vector>
#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace bb {

void logMessage(LogLevel level, const std::string& msg) {
#ifdef __ANDROID__
    int prio = level == LogLevel::Error ? ANDROID_LOG_ERROR : level == LogLevel::Warn ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
    __android_log_write(prio, "BimBam", msg.c_str());
#else
    std::FILE* out = level == LogLevel::Info ? stdout : stderr;
    std::fprintf(out, "%s%s\n", level == LogLevel::Error ? "[error] " : level == LogLevel::Warn ? "[warn] " : "", msg.c_str());
    std::fflush(out);
#endif
}

void logf(LogLevel level, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char buf[1024];
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    logMessage(level, buf);
}

}  // namespace bb
