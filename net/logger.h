#ifndef MOUDU_LOGGER_H
#define MOUDU_LOGGER_H

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>

// Usage: LOG_INFO("socket fd=" << fd);
class Logger
{
public:
    static void Write(const char* level, const std::string& message);
};

#define MOUDU_LOG(level, message)                  \
    do {                                         \
        std::ostringstream moudu_log_stream;     \
        moudu_log_stream << message;             \
        Logger::Write(level, moudu_log_stream.str()); \
    } while (false)

#define LOG_INFO(message) MOUDU_LOG("INFO", message)
#define LOG_WARN(message) MOUDU_LOG("WARN", message)
#define LOG_ERROR(message) MOUDU_LOG("ERROR", message)

#endif // MOUDU_LOGGER_H
