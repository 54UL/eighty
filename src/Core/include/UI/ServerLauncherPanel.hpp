#pragma once

#include <UI/UIContext.hpp>
#include <imgui.h>

#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <vector>
#include <cstdint>

namespace eighty
{
    class ServerLauncherPanel
    {
    public:
        explicit ServerLauncherPanel(UIContext& ctx);
        ~ServerLauncherPanel();

        void Draw(bool* open);

        bool IsRunning() const { return running_.load(); }
        void StopServer();
        void Launch();  // programmatic launch (same as clicking Launch button)

    private:
        UIContext& ctx_;

        struct ServerConfig
        {
            char host[64]       = "0.0.0.0";
            int  port           = 8099;
            int  feedPort       = 8100;
            int  pollInterval   = 30;
            char dbName[128]    = "app.db";
            char logPath[256]   = "config/server.log";

            // API keys (read from env on init)
            char claudeKey[128] = "";
        };

        ServerConfig config_;

        // Process management
        std::atomic<bool>   running_{false};
        std::thread         processThread_;
        std::mutex          logMutex_;
        std::vector<std::string> logLines_;
        int                 exitCode_ = -1;

#ifdef _WIN32
        void*               processHandle_ = nullptr;  // HANDLE
        unsigned long        processPid_    = 0;        // DWORD
#else
        pid_t               pid_ = -1;
#endif

        std::string serverBinaryPath_;

        void LaunchServer();
        std::string BuildCommandLine() const;
        std::string FindServerBinary() const;

        void DrawConfig();
        void DrawStatus();
        void DrawLog();

        int logFilter_ = 0;
        bool PassesLogFilter(const std::string& line) const;

        static constexpr int kMaxLogLines = 500;
    };

} // namespace eighty
