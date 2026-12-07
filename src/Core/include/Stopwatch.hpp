#pragma once

#include <chrono>
#include <string>
#include <cstdio>

namespace eighty
{

    // Lightweight timer. Call Start()/Stop() or use ElapsedMs() while running.
    class Stopwatch
    {
    public:
        using Clock = std::chrono::steady_clock;

        void Start()  { start_ = Clock::now(); running_ = true; }
        void Stop()   { end_ = Clock::now(); running_ = false; }
        void Reset()  { start_ = end_ = Clock::now(); running_ = false; }

        bool IsRunning() const { return running_; }

        double ElapsedMs() const
        {
            auto t = running_ ? Clock::now() : end_;
            return std::chrono::duration<double, std::milli>(t - start_).count();
        }

        double ElapsedSec() const { return ElapsedMs() / 1000.0; }

        // Format elapsed time with auto-scaling units:
        //   <1s   → "123.4ms"
        //   <60s  → "12.3s"
        //   <60m  → "2m 15s"
        //   else  → "1h 5m"
        static std::string FormatElapsed(double ms)
        {
            char buf[64];
            if (ms < 1000.0)
                snprintf(buf, sizeof(buf), "%.1fms", ms);
            else if (ms < 60000.0)
                snprintf(buf, sizeof(buf), "%.1fs", ms / 1000.0);
            else if (ms < 3600000.0)
            {
                int m = static_cast<int>(ms / 60000.0);
                int s = static_cast<int>((ms - m * 60000.0) / 1000.0);
                snprintf(buf, sizeof(buf), "%dm %ds", m, s);
            }
            else
            {
                int h = static_cast<int>(ms / 3600000.0);
                int m = static_cast<int>((ms - h * 3600000.0) / 60000.0);
                snprintf(buf, sizeof(buf), "%dh %dm", h, m);
            }
            return buf;
        }

    private:
        Clock::time_point start_ = Clock::now();
        Clock::time_point end_   = Clock::now();
        bool running_ = false;
    };

} // namespace eighty
