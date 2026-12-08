#include <UI/StatsPanel.hpp>
#include <UI/UIConstants.hpp>
#include <Threading/ThreadRegistry.hpp>
#include <cstdio>
#include <cmath>
#include <algorithm>

namespace eighty
{

    // Section accent colors
    static constexpr ImU32 kAccentPerf    = IM_COL32(80, 150, 230, 255);   // blue
    static constexpr ImU32 kAccentStream  = IM_COL32(60, 190, 120, 255);   // green
    static constexpr ImU32 kAccentNet     = IM_COL32(90, 180, 220, 255);   // cyan
    static constexpr ImU32 kAccentThreads = IM_COL32(180, 130, 230, 255);  // purple

    // Graph line colors (brighter versions for the plot line)
    static constexpr ImVec4 kLineFps       = {0.40f, 0.70f, 1.00f, 1.f};
    static constexpr ImVec4 kLineFrame     = {0.90f, 0.60f, 0.30f, 1.f};
    static constexpr ImVec4 kLineMain      = {0.50f, 0.65f, 0.95f, 1.f};
    static constexpr ImVec4 kLineRender    = {0.80f, 0.50f, 0.90f, 1.f};
    static constexpr ImVec4 kLineCapFps    = {0.30f, 0.85f, 0.50f, 1.f};
    static constexpr ImVec4 kLineRecvFps   = {0.40f, 0.70f, 1.00f, 1.f};
    static constexpr ImVec4 kLineBitrate   = {0.95f, 0.75f, 0.25f, 1.f};
    static constexpr ImVec4 kLineDropped   = {0.90f, 0.40f, 0.25f, 1.f};
    static constexpr ImVec4 kLineLatency   = {0.40f, 0.80f, 0.90f, 1.f};
    static constexpr ImVec4 kLineLoss      = {0.90f, 0.45f, 0.30f, 1.f};

    StatsPanel::StatsPanel(UIContext& ctx)
        : ctx_(ctx)
    {
        recvFpsTime_ = std::chrono::steady_clock::now();
        lastSampleTime_ = std::chrono::steady_clock::now();
    }

    // ------------------------------------------------------------------
    // Helpers
    // ------------------------------------------------------------------

    bool StatsPanel::SectionHeader(const char* label, ImU32 accentColor, bool defaultOpen)
    {
        // Draw the collapsing header
        ImGuiTreeNodeFlags flags = defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0;
        bool open = ImGui::CollapsingHeader(label, flags);

        // Draw a thin colored accent line under the header
        if (open)
        {
            ImVec2 cursor = ImGui::GetCursorScreenPos();
            float avail = ImGui::GetContentRegionAvail().x;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddLine(ImVec2(cursor.x, cursor.y - 1.f),
                        ImVec2(cursor.x + avail, cursor.y - 1.f),
                        accentColor, 2.f);
            ImGui::Spacing();
        }
        return open;
    }

    void StatsPanel::StatBadge(const char* label, const char* value, ImVec4 valueColor)
    {
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine(0, 4);
        ImGui::TextColored(valueColor, "%s", value);
    }

    void StatsPanel::PlotGraph(const char* label, const RingBuffer& buf,
                               float scaleMin, float scaleMax,
                               const char* overlay, ImU32 lineColor, float height)
    {
        float avail = ImGui::GetContentRegionAvail().x;

        // Tinted background card behind the plot
        ImVec2 cursor = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        ImU32 bgColor = IM_COL32(
            (lineColor >> 0)  & 0xFF,
            (lineColor >> 8)  & 0xFF,
            (lineColor >> 16) & 0xFF,
            12);
        ImU32 borderColor = IM_COL32(
            (lineColor >> 0)  & 0xFF,
            (lineColor >> 8)  & 0xFF,
            (lineColor >> 16) & 0xFF,
            40);

        dl->AddRectFilled(cursor, ImVec2(cursor.x + avail, cursor.y + height), bgColor, 4.f);
        dl->AddRect(cursor, ImVec2(cursor.x + avail, cursor.y + height), borderColor, 4.f);

        // Push plot style: colored line, transparent background
        ImGui::PushStyleColor(ImGuiCol_PlotLines, lineColor);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));

        ImGui::PlotLines(label, buf.Data(), buf.Size(), buf.Offset(),
                         overlay, scaleMin, scaleMax, ImVec2(avail, height));

        ImGui::PopStyleColor(2);
    }

    // ------------------------------------------------------------------
    // Sample data into ring buffers
    // ------------------------------------------------------------------

    void StatsPanel::SampleData()
    {
        if (ctx_.engine)
        {
            auto& td = ctx_.engine->threadDebugInfo_;
            hMainMs_.Push(td.mainThread.durationMs);
            hRenderMs_.Push(td.rendering.durationMs);
            float frameMs = td.updatePhaseMs + td.presentPhaseMs;
            hFrameMs_.Push(frameMs);
            hFps_.Push(frameMs > 0.f ? 1000.f / frameMs : 0.f);
        }

        if (captureStream_)
        {
            hCaptureFps_.Push(captureStream_->GetCaptureFps());
            hDropped_.Push(static_cast<float>(captureStream_->GetDroppedFrames()));

            int bitrate = captureStream_->GetAdaptiveBitrate();
            hBitrateKbps_.Push(static_cast<float>(bitrate) / 1000.f);

            uint32_t seq = captureStream_->GetFrameSeq();
            if (seq != lastRecvSeq_)
            {
                recvFrameCount_++;
                lastRecvSeq_ = seq;
            }
            auto now = std::chrono::steady_clock::now();
            float elapsed = std::chrono::duration<float>(now - recvFpsTime_).count();
            if (elapsed >= 1.0f)
            {
                recvFps_ = static_cast<float>(recvFrameCount_) / elapsed;
                recvFrameCount_ = 0;
                recvFpsTime_ = now;
            }
            hRecvFps_.Push(recvFps_);
        }

        if (ctx_.remoteService)
        {
            float latency = ctx_.remoteService->GetLatencyMs();
            hLatencyMs_.Push(latency >= 0.f ? latency : 0.f);
            hPacketLoss_.Push(ctx_.remoteService->GetFeedClient().GetPacketLoss() * 100.f);
        }
        else
        {
            hLatencyMs_.Push(0.f);
            hPacketLoss_.Push(0.f);
        }
    }

    // ------------------------------------------------------------------
    // Main draw
    // ------------------------------------------------------------------

    void StatsPanel::Draw(bool* open)
    {
        SampleData();

        ImGui::SetNextWindowSize(ImVec2(480, 700), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Stats", open))
        {
            ImGui::End();
            return;
        }

        DrawPerformance();
        DrawStreaming();
        DrawNetwork();
        DrawThreads();

        ImGui::End();
    }

    // ------------------------------------------------------------------
    // Performance
    // ------------------------------------------------------------------

    void StatsPanel::DrawPerformance()
    {
        if (!ctx_.engine) return;
        if (!SectionHeader("Performance", kAccentPerf)) return;

        auto& td = ctx_.engine->threadDebugInfo_;
        float frameMs = td.updatePhaseMs + td.presentPhaseMs;
        float fps = frameMs > 0.f ? 1000.f / frameMs : 0.f;

        // Frame timeline bar
        float avail = ImGui::GetContentRegionAvail().x;
        if (frameMs > 0.f)
        {
            float updateFrac = td.updatePhaseMs / frameMs;
            ImVec2 cursor = ImGui::GetCursorScreenPos();
            float barH = 22.f;
            ImDrawList* dl = ImGui::GetWindowDrawList();

            dl->AddRectFilled(cursor,
                              ImVec2(cursor.x + avail * updateFrac, cursor.y + barH),
                              IM_COL32(70, 130, 210, 220), 3.f);
            dl->AddRectFilled(ImVec2(cursor.x + avail * updateFrac, cursor.y),
                              ImVec2(cursor.x + avail, cursor.y + barH),
                              IM_COL32(210, 140, 60, 220), 3.f);
            dl->AddRect(cursor, ImVec2(cursor.x + avail, cursor.y + barH),
                        IM_COL32(255, 255, 255, 30), 3.f);

            char label[96];
            snprintf(label, sizeof(label), "  Update %.1fms  |  Present %.1fms",
                     td.updatePhaseMs, td.presentPhaseMs);
            dl->AddText(ImVec2(cursor.x + 4, cursor.y + 3), IM_COL32(255, 255, 255, 230), label);
            ImGui::Dummy(ImVec2(avail, barH + 2));
        }

        // Stat badges row
        ImGui::Spacing();
        char buf[32];

        snprintf(buf, sizeof(buf), "%.0f", fps);
        StatBadge("FPS", buf, fps >= 55.f ? ui::kColorConnected
                             : fps >= 30.f ? ui::kColorWarning
                             : ui::kColorError);

        ImGui::SameLine(0, 20);
        snprintf(buf, sizeof(buf), "%.1f ms", frameMs);
        StatBadge("Frame", buf, kLineFrame);

        ImGui::SameLine(0, 20);
        snprintf(buf, sizeof(buf), "%.2f ms", td.mainThread.durationMs);
        StatBadge("Main", buf, kLineMain);

        ImGui::SameLine(0, 20);
        snprintf(buf, sizeof(buf), "%.2f ms", td.rendering.durationMs);
        StatBadge("Render", buf, kLineRender);

        ImGui::Spacing();

        // Graphs — one per row, full width
        char overlay[32];

        snprintf(overlay, sizeof(overlay), "%.0f fps", fps);
        PlotGraph("##fps", hFps_, 0.f, 120.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineFps));

        snprintf(overlay, sizeof(overlay), "%.1f ms", frameMs);
        PlotGraph("##frame", hFrameMs_, 0.f, 33.3f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineFrame));

        snprintf(overlay, sizeof(overlay), "%.2f ms", td.mainThread.durationMs);
        PlotGraph("##main", hMainMs_, 0.f, 16.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineMain));

        snprintf(overlay, sizeof(overlay), "%.2f ms", td.rendering.durationMs);
        PlotGraph("##render", hRenderMs_, 0.f, 16.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineRender));

        ImGui::Spacing();
    }

    // ------------------------------------------------------------------
    // Streaming
    // ------------------------------------------------------------------

    void StatsPanel::DrawStreaming()
    {
        if (!captureStream_) return;
        if (!SectionHeader("Streaming", kAccentStream)) return;

        bool capturing = captureStream_->GetCaptureFps() > 0.f;
        bool receiving = lastRecvSeq_ > 0;
        int dropped = captureStream_->GetDroppedFrames();
        int bitrate = captureStream_->GetAdaptiveBitrate();

        // Status + stat badges
        if (capturing)
        {
            ImGui::TextColored(ui::kColorConnected, "CAPTURING");
            ImGui::SameLine(0, 12);
            ImGui::TextDisabled("[%s]", captureStream_->GetBackendName().c_str());
            ImGui::SameLine(0, 12);
            ImGui::TextDisabled("%dx%d",
                captureStream_->GetScreenWidth(), captureStream_->GetScreenHeight());
        }
        else if (receiving)
        {
            ImGui::TextColored(ui::kColorActive, "RECEIVING");
            ImGui::SameLine(0, 12);
            char buf[32];
            snprintf(buf, sizeof(buf), "seq %u", captureStream_->GetFrameSeq());
            ImGui::TextDisabled("%s", buf);
        }
        else
        {
            ImGui::TextColored(ui::kColorDisabled, "IDLE");
        }

        ImGui::Spacing();
        char buf[32];

        snprintf(buf, sizeof(buf), "%.1f", captureStream_->GetCaptureFps());
        StatBadge("Cap FPS", buf, kLineCapFps);

        ImGui::SameLine(0, 20);
        snprintf(buf, sizeof(buf), "%.1f", recvFps_);
        StatBadge("Recv FPS", buf, kLineRecvFps);

        ImGui::SameLine(0, 20);
        snprintf(buf, sizeof(buf), "%d kbps", bitrate / 1000);
        StatBadge("Bitrate", buf, kLineBitrate);

        ImGui::SameLine(0, 20);
        snprintf(buf, sizeof(buf), "%d", captureStream_->GetSentFrames());
        StatBadge("Sent", buf, ui::kColorNeutral);

        if (dropped > 0)
        {
            ImGui::SameLine(0, 20);
            snprintf(buf, sizeof(buf), "%d", dropped);
            StatBadge("Dropped", buf, ui::kColorError);
        }

        ImGui::Spacing();

        char overlay[32];

        snprintf(overlay, sizeof(overlay), "%.1f fps", captureStream_->GetCaptureFps());
        PlotGraph("##capfps", hCaptureFps_, 0.f, 65.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineCapFps));

        snprintf(overlay, sizeof(overlay), "%.1f fps", recvFps_);
        PlotGraph("##recvfps", hRecvFps_, 0.f, 65.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineRecvFps));

        snprintf(overlay, sizeof(overlay), "%d kbps", bitrate / 1000);
        PlotGraph("##bitrate", hBitrateKbps_, 0.f, 8000.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineBitrate));

        if (dropped > 0)
        {
            snprintf(overlay, sizeof(overlay), "%d", dropped);
            PlotGraph("##dropped", hDropped_, 0.f, static_cast<float>(std::max(dropped, 10)),
                      overlay, ImGui::ColorConvertFloat4ToU32(kLineDropped));
        }

        ImGui::Spacing();
    }

    // ------------------------------------------------------------------
    // Network
    // ------------------------------------------------------------------

    void StatsPanel::DrawNetwork()
    {
        if (!SectionHeader("Network", kAccentNet)) return;

        bool connected = ctx_.remoteService && ctx_.remoteService->IsConnected();

        if (connected)
        {
            auto& feed = ctx_.remoteService->GetFeedClient();
            float latency = feed.GetLatencyMs();
            float loss = feed.GetPacketLoss() * 100.f;
            int reconnects = feed.GetReconnectAttempts();
            uint32_t syncSeq = feed.GetLastSyncSeq();

            ImGui::TextColored(ui::kColorConnected, "CONNECTED");

            ImGui::Spacing();
            char buf[32];

            snprintf(buf, sizeof(buf), "%.0f ms", latency);
            StatBadge("Latency", buf, ui::LatencyColor(latency));

            ImGui::SameLine(0, 20);
            snprintf(buf, sizeof(buf), "%.1f%%", loss);
            ImVec4 lossCol = loss < 1.f ? ui::kColorConnected
                           : loss < 5.f ? ui::kColorWarning
                           : ui::kColorError;
            StatBadge("Loss", buf, lossCol);

            if (reconnects > 0)
            {
                ImGui::SameLine(0, 20);
                snprintf(buf, sizeof(buf), "%d", reconnects);
                StatBadge("Reconnects", buf, ui::kColorWarning);
            }

            if (syncSeq > 0)
            {
                ImGui::SameLine(0, 20);
                snprintf(buf, sizeof(buf), "%u", syncSeq);
                StatBadge("ChatSync", buf, ui::kColorNeutral);
            }
        }
        else
        {
            ImGui::TextColored(ui::kColorDisabled, "NOT CONNECTED");
        }

        ImGui::Spacing();

        float latencyNow = ctx_.remoteService ? ctx_.remoteService->GetLatencyMs() : 0.f;
        if (latencyNow < 0.f) latencyNow = 0.f;
        float lossNow = ctx_.remoteService
            ? ctx_.remoteService->GetFeedClient().GetPacketLoss() * 100.f : 0.f;

        char overlay[32];

        snprintf(overlay, sizeof(overlay), "%.0f ms", latencyNow);
        PlotGraph("##latency", hLatencyMs_, 0.f, 200.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineLatency));

        snprintf(overlay, sizeof(overlay), "%.1f%%", lossNow);
        PlotGraph("##loss", hPacketLoss_, 0.f, 10.f, overlay,
                  ImGui::ColorConvertFloat4ToU32(kLineLoss));

        ImGui::Spacing();
    }

    // ------------------------------------------------------------------
    // Threads
    // ------------------------------------------------------------------

    void StatsPanel::DrawThreads()
    {
        if (!ctx_.engine) return;
        if (!SectionHeader("Threads", kAccentThreads, false)) return;

        auto status = ctx_.engine->threadRegistry_.GetStatus();
        if (status.empty())
        {
            ImGui::TextDisabled("No active threads");
            return;
        }

        // Summary badge
        char buf[32];
        snprintf(buf, sizeof(buf), "%zu", status.size());
        StatBadge("Workers", buf, ImVec4(0.70f, 0.55f, 0.95f, 1.f));
        ImGui::Spacing();

        // Styled table
        ImGui::PushStyleColor(ImGuiCol_TableHeaderBg,  ImVec4(0.14f, 0.12f, 0.20f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_TableBorderLight, ImVec4(0.30f, 0.25f, 0.40f, 0.5f));
        ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, ImVec4(0.35f, 0.28f, 0.50f, 0.6f));
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8, 4));

        if (ImGui::BeginTable("##threadStats", 4,
            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg
            | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX))
        {
            ImGui::TableSetupColumn("Name",       0, 2.5f);
            ImGui::TableSetupColumn("State",      0, 1.f);
            ImGui::TableSetupColumn("Iterations", 0, 1.2f);
            ImGui::TableSetupColumn("Last (ms)",  0, 1.f);
            ImGui::TableHeadersRow();

            for (auto& info : status)
            {
                ImGui::TableNextRow();

                // Name
                ImGui::TableNextColumn();
                ImGui::TextColored(ImVec4(0.80f, 0.82f, 0.90f, 1.f), "%s", info.name.c_str());

                // State — colored badge style
                ImGui::TableNextColumn();
                const char* stateStr = "?";
                ImVec4 stateCol = ui::kColorNeutral;
                switch (info.state)
                {
                    case WorkerThread::State::Idle:
                        stateStr = "Idle";     stateCol = ui::kColorNeutral;  break;
                    case WorkerThread::State::Running:
                        stateStr = "Running";  stateCol = ui::kColorConnected; break;
                    case WorkerThread::State::Stopping:
                        stateStr = "Stopping"; stateCol = ui::kColorWarning;  break;
                    case WorkerThread::State::Stopped:
                        stateStr = "Stopped";  stateCol = ui::kColorDisabled; break;
                }
                ImGui::TextColored(stateCol, "%s", stateStr);

                // Iterations
                ImGui::TableNextColumn();
                ImGui::Text("%lld", (long long)info.iterations);

                // Duration — color coded: green < 4ms, yellow < 8ms, red >= 8ms
                ImGui::TableNextColumn();
                ImVec4 durCol = info.lastDurationMs < 4.f  ? ui::kColorConnected
                              : info.lastDurationMs < 8.f  ? ui::kColorWarning
                              : ui::kColorError;
                ImGui::TextColored(durCol, "%.2f", info.lastDurationMs);
            }
            ImGui::EndTable();
        }

        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);

        ImGui::Spacing();
    }

} // namespace eighty
