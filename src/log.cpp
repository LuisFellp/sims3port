// SPDX-License-Identifier: GPL-2.0-or-later
#include "log.h"

#include <mutex>

namespace s3e {

namespace {
LogLevel g_level = LogLevel::Info;
std::mutex g_mutex;
FILE* g_file = nullptr;
}  // namespace

LogLevel GetLogLevel() { return g_level; }
void SetLogLevel(LogLevel level) { g_level = level; }

void LogV(LogLevel level, const char* tag, const char* fmt, va_list ap) {
    if (level > g_level) return;
    static const char* kNames[] = {"E", "W", "I", "D", "T"};
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_file) g_file = std::fopen("sims3port.log", "w");
    char buf[2048];
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    std::fprintf(stderr, "[%s][%s] %s\n", kNames[static_cast<int>(level)], tag, buf);
    if (g_file) {
        std::fprintf(g_file, "[%s][%s] %s\n", kNames[static_cast<int>(level)], tag, buf);
        std::fflush(g_file);
    }
}

void Log(LogLevel level, const char* tag, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    LogV(level, tag, fmt, ap);
    va_end(ap);
}

}  // namespace s3e
