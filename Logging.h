#pragma once

// Build sets SPDLOG_ACTIVE_LEVEL. Debug builds compile LOG_DEBUG in. Release builds start at INFO.
#include <spdlog/spdlog.h>

#include <QString>

#define LOG_DEBUG(...) SPDLOG_DEBUG(__VA_ARGS__)
#define LOG_INFO(...)  SPDLOG_INFO(__VA_ARGS__)
#define LOG_WARN(...)  SPDLOG_WARN(__VA_ARGS__)
#define LOG_ERROR(...) SPDLOG_ERROR(__VA_ARGS__)

namespace mf {
QString initLogging();
QString logDir();
void flushLogging();
constexpr qint64 kLogFileMaxBytes = 2 * 1024 * 1024;
constexpr int kLogFilesKept = 3;
}
