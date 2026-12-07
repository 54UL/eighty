#ifndef PLATFORM_HPP
#define PLATFORM_HPP

#include <ctime>
#include <string>
#include <filesystem>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <unistd.h>
#endif

namespace eighty::platform
{
    inline void LocalTime(struct tm* out, const time_t* timer)
    {
#ifdef _WIN32
        localtime_s(out, timer);
#else
        localtime_r(timer, out);
#endif
    }

    inline void GmTime(struct tm* out, const time_t* timer)
    {
#ifdef _WIN32
        gmtime_s(out, timer);
#else
        gmtime_r(timer, out);
#endif
    }

    inline std::string GetExecutableDir()
    {
#ifdef _WIN32
        char buf[512] = {};
        if (GetModuleFileNameA(nullptr, buf, sizeof(buf)))
            return std::filesystem::path(buf).parent_path().string();
#else
        char buf[512] = {};
        ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
        if (len > 0)
        {
            buf[len] = '\0';
            return std::filesystem::path(buf).parent_path().string();
        }
#endif
        return {};
    }
} // namespace eighty::platform

#endif
