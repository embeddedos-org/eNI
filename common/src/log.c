// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eni/log.h"
#include <stdarg.h>
#include <time.h>

/* A line is written in several calls. Hold the stream's own lock across them,
 * so that lines from different threads do not mix. */
#if defined(_WIN32)
  #define LOG_LOCK(fp)   _lock_file(fp)
  #define LOG_UNLOCK(fp) _unlock_file(fp)
#elif defined(__APPLE__) || defined(__linux__) || defined(__unix__)
  #define LOG_LOCK(fp)   flockfile(fp)
  #define LOG_UNLOCK(fp) funlockfile(fp)
#else /* bare metal: single-threaded */
  #define LOG_LOCK(fp)   ((void)(fp))
  #define LOG_UNLOCK(fp) ((void)(fp))
#endif

static eni_log_level_t s_log_level = ENI_LOG_INFO;
static FILE           *s_log_out   = NULL;

void eni_log_set_level(eni_log_level_t level)
{
    s_log_level = level;
}

void eni_log_set_output(FILE *fp)
{
    s_log_out = fp;
}

void eni_log_write(eni_log_level_t level, const char *module, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *fmt, ...)
{
    if (level < s_log_level) return;

    FILE *out = s_log_out ? s_log_out : stderr;

    const char *level_str;
    switch (level) {
    case ENI_LOG_TRACE: level_str = "TRACE"; break;
    case ENI_LOG_DEBUG: level_str = "DEBUG"; break;
    case ENI_LOG_INFO:  level_str = "INFO";  break;
    case ENI_LOG_WARN:  level_str = "WARN";  break;
    case ENI_LOG_ERROR: level_str = "ERROR"; break;
    case ENI_LOG_FATAL: level_str = "FATAL"; break;
    default:            level_str = "???";   break;
    }

    LOG_LOCK(out);

    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    (void)fprintf(out, "%04d-%02d-%02d %02d:%02d:%02d [%s] [%s] ",
                  t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
                  t->tm_hour, t->tm_min, t->tm_sec,
                  level_str, module ? module : "eni");

    va_list args;
    va_start(args, fmt);
    (void)vfprintf(out, fmt, args);
    va_end(args);

    (void)fprintf(out, "\n");
    (void)fflush(out);

    LOG_UNLOCK(out);
}
