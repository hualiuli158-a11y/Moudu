#include "logger.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>

void Logger::Write(const char* level, const std::string& message)
{
    static std::mutex mutex;
    const std::lock_guard<std::mutex> lock(mutex);
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &time);
#else
    localtime_r(&time, &local);
#endif
    std::cerr << '[' << std::put_time(&local, "%Y-%m-%d %H:%M:%S")
              << "][" << level << "] " << message << '\n';
}
