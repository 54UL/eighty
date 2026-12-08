#pragma once

#include <UI/UIContext.hpp>
#include <imgui.h>
#include <unordered_map>
#include <string>

namespace eighty
{
    class DashboardPanel
    {
    public:
        explicit DashboardPanel(UIContext& ctx) : ctx_(ctx) {}

        void Draw(bool* open);

    private:
        UIContext& ctx_;

        void DrawConnectionStatus();
        void DrawRemoteConnect();
        void DrawSystems();
        void DrawConnectedClients();
        void DrawPerformance();
        void DrawTelemetry();
        void DrawThreads();
        void DrawEnvironment();

        // Env var edit buffers
        std::unordered_map<std::string, std::string> envEditBuffers_;
        bool envBuffersInit_ = false;

        // Remote connection UI state
        char remoteAddress_[128] = "localhost:8099";
        bool showConnectPanel_   = false;

        // --- Testing: Launch Server & Connect (comment out to disable) ---
        float launchConnectTimer_ = 0.f;
        void DrawLaunchAndConnect();
    };

} // namespace eighty
