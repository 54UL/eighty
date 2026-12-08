#include <UI/DashboardPanel.hpp>
#include <UI/UIConstants.hpp>
#include <Service/IAppService.hpp>
#include <imgui_stdlib.h>
#include <Dependencies/Globals.hpp>
#include <GlobalKeys.hpp>
#include <spdlog/spdlog.h>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <ctime>

namespace eighty
{

    void DashboardPanel::Draw(bool* open)
    {
        ImGui::Begin("Dashboard", open);

        if (ctx_.telemetry)
        {
            ctx_.telemetry->uptimeSec += ImGui::GetIO().DeltaTime;
            ctx_.telemetry->avgFrameMs = 1000.0f / ImGui::GetIO().Framerate;
        }

        DrawConnectionStatus();
        DrawRemoteConnect();
        DrawLaunchAndConnect();  // Testing — comment this line to disable

        ImGui::Separator();
        DrawSystems();

        if (ImGui::CollapsingHeader("Connected Clients", ImGuiTreeNodeFlags_DefaultOpen))
            DrawConnectedClients();

        if (ImGui::CollapsingHeader("Performance", ImGuiTreeNodeFlags_DefaultOpen))
            DrawPerformance();

        if (ImGui::CollapsingHeader("Telemetry"))
            DrawTelemetry();

        if (ImGui::CollapsingHeader("Threads"))
            DrawThreads();

        if (ImGui::CollapsingHeader("Environment"))
            DrawEnvironment();

        ImGui::End();
    }

    void DashboardPanel::DrawConnectionStatus()
    {
        if (!ctx_.service) return;

        bool connected = ctx_.service->IsConnected();
        ImGui::TextColored(connected ? ui::kColorConnected : ui::kColorDisconnected,
            "%s", connected ? "CONNECTED" : "DISCONNECTED");
        ImGui::SameLine();

        std::string url = ctx_.service->GetServerUrl();
        if (url == "local://embedded")
            ImGui::TextDisabled("(monolith)");
        else
        {
            ImGui::TextDisabled("(%s)", url.c_str());
            float latency = ctx_.service->GetLatencyMs();
            if (latency >= 0.f)
            {
                ImGui::SameLine();
                ImGui::TextColored(ui::LatencyColor(latency), "%.0fms", latency);
            }
        }

        bool monitoring = ctx_.service->IsMonitoring();
        ImGui::SameLine();
        if (monitoring)
            ImGui::TextColored(ui::kColorMonitoring, "[Monitoring]");
        else
            ImGui::TextDisabled("[Idle]");
    }

    void DashboardPanel::DrawRemoteConnect()
    {
        ImGui::Spacing();

        if (!ctx_.service) return;

        bool isRemote = ctx_.service->GetServerUrl() != "local://embedded";

        if (isRemote)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.6f, 0.15f, 0.15f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.2f, 0.2f, 1.f));
            if (ImGui::Button("Disconnect", ImVec2(90, 0)))
            {
                if (ctx_.connectToServer)
                    ctx_.connectToServer("");
                showConnectPanel_ = false;
            }
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
        }

        {
            const char* label = showConnectPanel_ ? "Hide##connect" : "Connect to Remote";
            if (ImGui::Button(label))
                showConnectPanel_ = !showConnectPanel_;
        }

        if (ctx_.showServerLauncher)
        {
            ImGui::SameLine();
            if (ImGui::SmallButton("Launch Local Server"))
                *ctx_.showServerLauncher = true;
        }

        if (!showConnectPanel_)
        {
            ImGui::Spacing();
            return;
        }

        ImGui::Spacing();

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 cursor = ImGui::GetCursorScreenPos();
        float avail = ImGui::GetContentRegionAvail().x;
        float panelH = 82.f;

        ImVec2 panelMin(cursor.x, cursor.y);
        ImVec2 panelMax(cursor.x + avail, cursor.y + panelH);
        dl->AddRectFilled(panelMin, panelMax, IM_COL32(18, 22, 32, 240), 6.f);
        dl->AddRect(panelMin, panelMax, IM_COL32(55, 70, 110, 180), 6.f, 0, 1.2f);

        ImGui::Dummy(ImVec2(avail, panelH));

        float pad = 8.f;
        ImGui::SetCursorScreenPos(ImVec2(panelMin.x + pad, panelMin.y + pad));
        ImGui::TextColored(ImVec4(0.55f, 0.65f, 0.85f, 1.f), "Server Address");

        ImGui::SetCursorScreenPos(ImVec2(panelMin.x + pad, panelMin.y + pad + 22.f));

        ImGui::PushStyleColor(ImGuiCol_FrameBg,        ImVec4(0.08f, 0.10f, 0.16f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.12f, 0.15f, 0.22f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive,  ImVec4(0.15f, 0.18f, 0.28f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_Border,         ImVec4(0.25f, 0.35f, 0.55f, 0.8f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f, 6.f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);

        float inputW = avail - pad * 2.f - 90.f;
        ImGui::SetNextItemWidth(inputW);

        bool enterPressed = ImGui::InputText("##remoteAddr", remoteAddress_, sizeof(remoteAddress_),
            ImGuiInputTextFlags_EnterReturnsTrue);

        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(4);

        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.15f, 0.45f, 0.75f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,  ImVec4(0.20f, 0.55f, 0.85f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,   ImVec4(0.25f, 0.60f, 0.90f, 1.f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f);

        bool doConnect = ImGui::Button("Connect", ImVec2(74, 0)) || enterPressed;

        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);

        if (doConnect && remoteAddress_[0] != '\0')
        {
            if (ctx_.connectToServer)
                ctx_.connectToServer(remoteAddress_);
            showConnectPanel_ = false;
        }

        ImGui::Spacing();
    }

    // --- Testing: Launch server process and auto-connect after delay ---
    void DashboardPanel::DrawLaunchAndConnect()
    {
        // Timer tick: auto-connect when server has had time to start
        if (launchConnectTimer_ > 0.f)
        {
            launchConnectTimer_ -= ImGui::GetIO().DeltaTime;
            if (launchConnectTimer_ <= 0.f)
            {
                launchConnectTimer_ = 0.f;
                if (ctx_.connectToServer)
                {
                    std::string addr = std::string(remoteAddress_);
                    if (addr.empty()) addr = "localhost:8099";
                    ctx_.connectToServer(addr);
                }
            }
            else
            {
                ImGui::TextColored(ui::kColorWarning, "Connecting in %.0fs...", launchConnectTimer_);
            }
            return;
        }

        if (!ctx_.showServerLauncher) return;

        ImGui::SameLine();
        if (ImGui::SmallButton("Launch & Connect"))
        {
            // Launch server process and auto-connect after delay
            if (ctx_.launchServer)
                ctx_.launchServer();
            launchConnectTimer_ = 2.0f;  // give server 2s to start
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Launch local server and auto-connect after 2 seconds");
    }

    void DashboardPanel::DrawSystems()
    {
        if (!ImGui::CollapsingHeader("Systems", ImGuiTreeNodeFlags_DefaultOpen)) return;
        if (!ctx_.systemToggles || !ctx_.envOverrides) return;

        auto& t = *ctx_.systemToggles;
        auto& env = *ctx_.envOverrides;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        auto drawSystem = [&](const char* label, bool& enabled, const char* envKey,
                              const ImVec4& activeColor, const char* tooltip)
        {
            ImVec2 cursor = ImGui::GetCursorScreenPos();
            float dotRadius = 5.f;
            float dotY = cursor.y + ImGui::GetTextLineHeight() * 0.5f;

            bool hasKey = envKey ? env.IsSet(envKey) : true;
            bool running = enabled && hasKey;

            ImU32 dotCol = running
                ? ImGui::ColorConvertFloat4ToU32(activeColor)
                : IM_COL32(80, 80, 80, 200);
            dl->AddCircleFilled(ImVec2(cursor.x + dotRadius, dotY), dotRadius, dotCol);

            if (running)
            {
                float pulse = 0.4f + 0.3f * std::sin((float)ImGui::GetTime() * 2.5f);
                ImU32 glowCol = IM_COL32(
                    (int)(activeColor.x * 255), (int)(activeColor.y * 255),
                    (int)(activeColor.z * 255), (int)(pulse * 100));
                dl->AddCircleFilled(ImVec2(cursor.x + dotRadius, dotY), dotRadius + 3.f, glowCol);
            }

            ImGui::SetCursorScreenPos(ImVec2(cursor.x + dotRadius * 2.f + 8.f, cursor.y));

            ImGui::PushID(label);
            if (!hasKey)
            {
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.45f);
                bool dummy = false;
                ImGui::Checkbox(label, &dummy);
                ImGui::PopStyleVar();
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.85f, 0.5f, 0.2f, 1.f), "(no key)");
            }
            else
            {
                ImGui::Checkbox(label, &enabled);
                ImGui::SameLine();
                ImGui::TextColored(running ? ImVec4(0.3f, 0.85f, 0.4f, 1.f) : ImVec4(0.5f, 0.5f, 0.5f, 1.f),
                                   running ? "ON" : "OFF");
            }

            if (ImGui::IsItemHovered() && tooltip)
                ImGui::SetTooltip("%s", tooltip);

            ImGui::PopID();
        };

        ImGui::Spacing();
        ImGui::Indent(4.f);

        // AI works if CLI mode is on OR an API key is set
        bool aiAvailable = (ctx_.chat && ctx_.chat->IsAvailable());
        const char* aiEnvKey = aiAvailable ? nullptr : "CLAUDE_API_KEY";
        drawSystem("AI Analysis",       t.ai,             aiEnvKey,
                   ImVec4(0.55f, 0.4f, 0.9f, 1.f),  "Claude AI for chat & analysis (API or CLI mode)");
        drawSystem("Server Monitor",    t.serverMonitor,   nullptr,
                   ImVec4(0.2f, 0.8f, 0.5f, 1.f),   "Background server monitoring loop");

        ImGui::Spacing();

        // Processing mode toggle
        if (ctx_.processingMode)
        {
            ImGui::Separator();
            ImGui::TextDisabled("Processing");

            int mode = (int)*ctx_.processingMode;
            ImGui::RadioButton("Local (AI runs here)", &mode, 0);
            ImGui::SameLine();
            ImGui::RadioButton("Remote (AI via relay server)", &mode, 1);
            *ctx_.processingMode = (ProcessingMode)mode;

            if (*ctx_.processingMode == ProcessingMode::Remote && ctx_.service)
            {
                if (ctx_.service->GetServerUrl() == "local://embedded")
                    ImGui::TextColored(ui::kColorWarning,
                        "Server mode selected but no remote server connected.");
                else if (!ctx_.service->GetServerTelemetry().hasHostClient)
                    ImGui::TextColored(ui::kColorWarning,
                        "No host client connected to server — chat will not be processed.");
            }
        }

        ImGui::Unindent(4.f);
        ImGui::Spacing();
    }

    void DashboardPanel::DrawConnectedClients()
    {
        if (!ctx_.service)
        {
            ImGui::TextDisabled("No service active");
            return;
        }

        auto clients = ctx_.service->GetConnectedClients();
        auto telemetry = ctx_.service->GetServerTelemetry();

        // Summary line
        ImGui::Text("%d client(s) connected", (int)clients.size());
        if (telemetry.hasHostClient)
        {
            ImGui::SameLine();
            ImGui::TextColored(ui::kColorConnected, "[Host Client Online]");
        }
        else if (ctx_.service->GetServerUrl() != "local://embedded")
        {
            ImGui::SameLine();
            ImGui::TextColored(ui::kColorWarning, "[No Host Client]");
        }

        if (clients.empty())
        {
            if (ctx_.service->GetServerUrl() == "local://embedded")
                ImGui::TextDisabled("Running in monolith mode — no network clients");
            else
                ImGui::TextDisabled("No clients connected to server");
            return;
        }

        ImGui::Spacing();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        int64_t now = std::time(nullptr);

        for (size_t i = 0; i < clients.size(); ++i)
        {
            auto& c = clients[i];
            ImGui::PushID(static_cast<int>(i));

            ImVec2 cursor = ImGui::GetCursorScreenPos();
            float avail = ImGui::GetContentRegionAvail().x;
            float cardH = 42.f;

            // Card background
            ImVec2 cardMin(cursor.x, cursor.y);
            ImVec2 cardMax(cursor.x + avail, cursor.y + cardH);
            ImU32 cardBg = c.role == "host"
                ? IM_COL32(20, 35, 25, 220)
                : IM_COL32(18, 22, 32, 220);
            ImU32 cardBorder = c.role == "host"
                ? IM_COL32(50, 130, 70, 180)
                : IM_COL32(55, 70, 110, 180);
            dl->AddRectFilled(cardMin, cardMax, cardBg, 5.f);
            dl->AddRect(cardMin, cardMax, cardBorder, 5.f, 0, 1.f);

            // Role indicator dot
            float dotRadius = 5.f;
            float dotX = cardMin.x + 12.f;
            float dotY = cardMin.y + cardH * 0.5f;
            ImVec4 dotColor = c.role == "host"
                ? ImVec4(0.2f, 0.85f, 0.4f, 1.f)
                : ImVec4(0.4f, 0.65f, 1.f, 1.f);
            dl->AddCircleFilled(ImVec2(dotX, dotY), dotRadius,
                                ImGui::ColorConvertFloat4ToU32(dotColor));

            // Pulsing glow for host client
            if (c.role == "host")
            {
                float pulse = 0.3f + 0.25f * std::sin((float)ImGui::GetTime() * 2.5f);
                dl->AddCircleFilled(ImVec2(dotX, dotY), dotRadius + 3.f,
                    IM_COL32(50, 220, 100, (int)(pulse * 100)));
            }

            // Text layout
            float textX = cardMin.x + 26.f;
            float textY1 = cardMin.y + 4.f;
            float textY2 = cardMin.y + 22.f;

            // Line 1: label + role badge
            std::string displayLabel = c.label.empty() ? c.address : c.label;
            dl->AddText(ImVec2(textX, textY1), IM_COL32(220, 225, 235, 255),
                        displayLabel.c_str());

            // Role badge
            const char* roleBadge = c.role == "host" ? "HOST" : "UI";
            ImVec4 badgeColor = c.role == "host"
                ? ImVec4(0.2f, 0.75f, 0.4f, 1.f)
                : ImVec4(0.4f, 0.55f, 0.8f, 1.f);
            float badgeX = textX + ImGui::CalcTextSize(displayLabel.c_str()).x + 10.f;
            dl->AddText(ImVec2(badgeX, textY1),
                        ImGui::ColorConvertFloat4ToU32(badgeColor), roleBadge);

            // Line 2: address, latency, uptime
            char detail[128];
            int64_t uptime = now - c.connectedSince;
            char uptimeStr[32];
            ui::FormatAge(uptimeStr, sizeof(uptimeStr), uptime > 0 ? uptime : 0);

            if (c.latencyMs > 0.f)
                snprintf(detail, sizeof(detail), "%s  |  %.0fms  |  %s",
                         c.address.c_str(), c.latencyMs, uptimeStr);
            else
                snprintf(detail, sizeof(detail), "%s  |  %s",
                         c.address.c_str(), uptimeStr);

            dl->AddText(ImVec2(textX, textY2), IM_COL32(140, 150, 165, 200), detail);

            ImGui::Dummy(ImVec2(avail, cardH + 2.f));
            ImGui::PopID();
        }

        ImGui::Spacing();
    }

    void DashboardPanel::DrawPerformance()
    {
        if (!ctx_.engine) return;

        auto& td = ctx_.engine->threadDebugInfo_;
        float frameMs = td.updatePhaseMs + td.presentPhaseMs;
        float fps = frameMs > 0.f ? 1000.f / frameMs : 0.f;

        ImGui::Text("%.0f FPS  |  %.1f ms  |  Main %.2f ms  |  Render %.2f ms",
                    fps, frameMs, td.mainThread.durationMs, td.rendering.durationMs);

        if (ctx_.telemetry)
        {
            int upH = (int)(ctx_.telemetry->uptimeSec / 3600.f);
            int upM = (int)(std::fmod(ctx_.telemetry->uptimeSec, 3600.f) / 60.f);
            int upS = (int)std::fmod(ctx_.telemetry->uptimeSec, 60.f);
            ImGui::SameLine(0, 16);
            ImGui::TextDisabled("Uptime: %02d:%02d:%02d", upH, upM, upS);
        }

        ImGui::TextDisabled("(detailed graphs in Stats panel)");
    }

    void DashboardPanel::DrawTelemetry()
    {
        if (!ctx_.telemetry) return;

        auto& t = *ctx_.telemetry;
        ImGui::TextDisabled("Client");
        ImGui::Text("HTTP Requests: %lld", (long long)t.httpRequests);
        ImGui::Text("Chat Messages: %lld", (long long)t.chatMessages);

        // Server telemetry (remote mode)
        if (ctx_.service && ctx_.service->GetServerUrl() != "local://embedded"
            && ctx_.service->IsConnected())
        {
            auto st = ctx_.service->GetServerTelemetry();
            ImGui::Spacing();
            ImGui::TextDisabled("Server");
            ImGui::Text("Requests Served:   %lld", (long long)st.requestsServed);
            ImGui::Text("Data Broadcast:    %lld", (long long)st.dataBroadcast);
            ImGui::Text("Connected Clients: %d", st.clients);

            if (st.uptimeSec > 0)
            {
                int sH = st.uptimeSec / 3600;
                int sM = (st.uptimeSec % 3600) / 60;
                int sS = st.uptimeSec % 60;
                ImGui::Text("Server Uptime:     %02d:%02d:%02d", sH, sM, sS);
            }
        }
    }

    void DashboardPanel::DrawThreads()
    {
        if (!ctx_.engine) return;

        auto& reg = ctx_.engine->threadRegistry_;
        auto status = reg.GetStatus();

        // Pool info (always present — handles async decode, encode, AI, HTTP)
        ImGui::Text("Thread pool: %zu threads, %zu pending",
                     reg.GetPoolSize(), reg.GetPoolPendingCount());

        if (status.empty())
        {
            ImGui::TextDisabled("No named worker threads");
        }
        else
        {
            ImGui::Text("%zu worker thread(s)", status.size());
            for (auto& info : status)
            {
                const char* stateStr = "?";
                switch (info.state)
                {
                    case WorkerThread::State::Idle:     stateStr = "Idle"; break;
                    case WorkerThread::State::Running:  stateStr = "Running"; break;
                    case WorkerThread::State::Stopping: stateStr = "Stopping"; break;
                    case WorkerThread::State::Stopped:  stateStr = "Stopped"; break;
                }
                ImGui::BulletText("%s [%s] %.2fms", info.name.c_str(), stateStr, info.lastDurationMs);
            }
        }
        ImGui::TextDisabled("(detailed table in Stats panel)");
    }

    void DashboardPanel::DrawEnvironment()
    {
        if (!ctx_.envOverrides) return;

        if (!envBuffersInit_)
        {
            for (auto& [key, entry] : ctx_.envOverrides->entries)
                envEditBuffers_[key] = ctx_.envOverrides->Get(key);
            envBuffersInit_ = true;
        }

        for (auto& [key, entry] : ctx_.envOverrides->entries)
        {
            ImGui::PushID(key.c_str());

            ImGuiInputTextFlags flags = entry.isSecret ? ImGuiInputTextFlags_Password : 0;
            auto& buf = envEditBuffers_[key];

            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 80.f);
            if (ImGui::InputText(key.c_str(), &buf, flags))
            {
                entry.value = buf;
                entry.overridden = true;
            }

            ImGui::PopID();
        }

        if (ImGui::Button("Save .env") && ctx_.saveEnv)
            ctx_.saveEnv();
    }

} // namespace eighty
