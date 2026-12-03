// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdarg>
#include <cstdio>

namespace s3e {

enum class LogLevel { Error = 0, Warn = 1, Info = 2, Debug = 3, Trace = 4 };

LogLevel GetLogLevel();
void SetLogLevel(LogLevel level);
void LogV(LogLevel level, const char* tag, const char* fmt, va_list ap);

#if defined(__clang__) || defined(__GNUC__)
#define S3E_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define S3E_PRINTF(a, b)
#endif

void Log(LogLevel level, const char* tag, const char* fmt, ...) S3E_PRINTF(3, 4);

}  // namespace s3e

#define LOGE(tag, ...) ::s3e::Log(::s3e::LogLevel::Error, tag, __VA_ARGS__)
#define LOGW(tag, ...) ::s3e::Log(::s3e::LogLevel::Warn, tag, __VA_ARGS__)
#define LOGI(tag, ...) ::s3e::Log(::s3e::LogLevel::Info, tag, __VA_ARGS__)
#define LOGD(tag, ...) \
    do { if (::s3e::GetLogLevel() >= ::s3e::LogLevel::Debug) ::s3e::Log(::s3e::LogLevel::Debug, tag, __VA_ARGS__); } while (0)
#define LOGT(tag, ...) \
    do { if (::s3e::GetLogLevel() >= ::s3e::LogLevel::Trace) ::s3e::Log(::s3e::LogLevel::Trace, tag, __VA_ARGS__); } while (0)
