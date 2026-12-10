#include <UI/ScreenViewerPanel.hpp>
#include <UI/UIConstants.hpp>
#include <Capture/ScreenCapture.hpp>
#include <Graphics/GLCompat.hpp>
#include <imgui_internal.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstdio>

namespace eighty
{

    ScreenViewerPanel::ScreenViewerPanel(UIContext& ctx, CaptureStream& stream,
                                         AudioPlaybackService* playback, AudioService* audioCapture)
        : ctx_(ctx), stream_(stream), playback_(playback), audioCapture_(audioCapture)
    {}

    ScreenViewerPanel::~ScreenViewerPanel()
    {
        StopSharing();
        StopReceiving();
        stream_.UnbindClient();
        if (textureId_)
        {
            GLuint tex = textureId_;
            glDeleteTextures(1, &tex);
        }
    }

    // ------------------------------------------------------------------
    // Role / connection helpers
    // ------------------------------------------------------------------

    bool ScreenViewerPanel::IsHost() const
    {
        return ctx_.processingMode && *ctx_.processingMode == ProcessingMode::Local;
    }

    bool ScreenViewerPanel::CanShare() const
    {
        return IsHost() || cfgTwoWay_;
    }

    bool ScreenViewerPanel::CanReceive() const
    {
        return !IsHost() || cfgTwoWay_;
    }

    bool ScreenViewerPanel::IsRemoteConnected() const
    {
        return ctx_.remoteService && ctx_.remoteService->IsConnected();
    }

    FeedClient* ScreenViewerPanel::GetRemoteFeedClient() const
    {
        return ctx_.remoteService ? &ctx_.remoteService->GetFeedClient() : nullptr;
    }

    CaptureStream& ScreenViewerPanel::DisplayStream() const
    {
        // When 2-way and receiving, show remote frames
        if (remoteStream_ && receiving_)
            return *remoteStream_;
        return stream_;
    }

    // ------------------------------------------------------------------
    // Start / Stop
    // ------------------------------------------------------------------

    void ScreenViewerPanel::StartSharing(FeedClient* feedClient)
    {
        if (sharing_) return;

        // Sync audio toggle with current config
        audioStreamEnabled_ = stream_.GetConfig().audioEnabled;

        ApplyConfig();

        // Only start audio capture when audio streaming is enabled
        if (audioStreamEnabled_ && audioCapture_ && !audioCapture_->IsCapturing())
            audioCapture_->StartCapture();

        // Always pass audioCapture_ so the audio worker can be toggled via config
        // without restarting capture. AudioOnce checks config.audioEnabled dynamically.
        stream_.StartCapture(nullptr, audioCapture_, feedClient);
        sharing_ = true;

        spdlog::info("[ScreenViewer] Started sharing (network={})", feedClient != nullptr);
    }

    void ScreenViewerPanel::StopSharing()
    {
        if (!sharing_) return;
        stream_.StopCapture();
        sharing_ = false;
        spdlog::info("[ScreenViewer] Stopped sharing");
    }

    void ScreenViewerPanel::StartReceiving(FeedClient* feedClient)
    {
        if (receiving_ || !feedClient) return;

        if (sharing_ && cfgTwoWay_)
        {
            // 2-way: use a separate stream for receiving so capture isn't disrupted
            if (!remoteStream_)
            {
                remoteStream_ = std::make_unique<CaptureStream>();
                if (ctx_.engine)
                    remoteStream_->SetThreadRegistry(&ctx_.engine->threadRegistry_);
            }
            remoteStream_->BindClient(feedClient);
        }
        else
        {
            // 1-way: use the primary stream
            stream_.BindClient(feedClient);
        }
        receiving_ = true;
        spdlog::info("[ScreenViewer] Started receiving (twoWay={})", cfgTwoWay_);
    }

    void ScreenViewerPanel::StopReceiving()
    {
        if (!receiving_) return;
        if (remoteStream_)
            remoteStream_->UnbindClient();
        stream_.UnbindClient();
        receiving_ = false;
        spdlog::info("[ScreenViewer] Stopped receiving");
    }

    // ------------------------------------------------------------------
    // Manage — runs every frame, handles connection state changes
    // ------------------------------------------------------------------
    //
    //  Host (ProcessingMode::Local):
    //    Manual "Share Screen" button to start capture.
    //    Disconnected → stop sharing if was streaming over network.
    //
    //  Viewer (ProcessingMode::Remote):
    //    connected   → auto-receive (bind as stream receiver)
    //    disconnected → unbind
    //
    // ------------------------------------------------------------------

    void ScreenViewerPanel::Manage()
    {
        bool connected = IsRemoteConnected();
        bool justDisconnected = !connected && wasConnected_;
        bool justConnected    = connected && !wasConnected_;
        wasConnected_ = connected;

        if (justDisconnected)
        {
            if (sharing_)  StopSharing();
            if (receiving_) StopReceiving();
            return;
        }

        if (IsHost())
        {
            // Host: 2-way auto-receive when connected
            if (cfgTwoWay_ && justConnected && !receiving_)
                StartReceiving(GetRemoteFeedClient());
        }
        else
        {
            // Viewer: auto-receive when connected
            if (justConnected && !receiving_)
                StartReceiving(GetRemoteFeedClient());
        }

        // Auto-stop playback when audio stream stops (receiver adapts quickly)
        if (receiving_ && playback_ && playback_->IsPlaying())
        {
            CaptureStream& display = DisplayStream();
            float sinceAudio = display.GetTimeSinceLastAudio();
            if (sinceAudio > 0.5f)  // 500ms without audio → stop playback
                playback_->StopPlayback();
        }
    }

    // ------------------------------------------------------------------
    // Main draw
    // ------------------------------------------------------------------

    void ScreenViewerPanel::Draw(bool* open)
    {
        Manage();

        ImGui::SetNextWindowSize(ImVec2(800, 600), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Screen Viewer", open, ImGuiWindowFlags_MenuBar))
        {
            ImGui::End();
            return;
        }

        DrawToolbar();
        UpdateTexture();
        DrawViewer();
        DrawStats();

        ImGui::End();
    }

    // ------------------------------------------------------------------
    // Toolbar
    // ------------------------------------------------------------------

    void ScreenViewerPanel::DrawToolbar()
    {
        if (ImGui::BeginMenuBar())
        {
            bool connected = IsRemoteConnected();

            // Status indicator
            if (sharing_ && connected)
            {
                ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.3f, 1.f), "Sharing");
                float latency = ctx_.remoteService->GetLatencyMs();
                if (latency >= 0.f)
                {
                    ImGui::SameLine(0, 4);
                    ImGui::TextDisabled("(%.0fms)", latency);
                }
            }
            else if (sharing_)
            {
                ImGui::TextDisabled("Capturing (local)");
            }
            else if (receiving_ && connected)
            {
                ImGui::TextColored(ImVec4(0.4f, 0.7f, 1.f, 1.f), "Receiving");
                float latency = ctx_.remoteService->GetLatencyMs();
                if (latency >= 0.f)
                {
                    ImGui::SameLine(0, 4);
                    ImGui::TextDisabled("(%.0fms)", latency);
                }
            }
            else if (connected)
            {
                ImGui::TextDisabled(CanShare() ? "Connected - ready" : "Connected - no stream");
            }
            else
            {
                ImGui::TextDisabled(CanShare() ? "Offline" : "Not connected");
            }

            // Share Screen button (host always, viewer if 2-way)
            if (CanShare())
            {
                ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
                if (!sharing_)
                {
                    if (ImGui::SmallButton("Share Screen"))
                        StartSharing(connected ? GetRemoteFeedClient() : nullptr);
                }
                else
                {
                    if (ImGui::SmallButton("Stop Sharing"))
                        StopSharing();
                }
            }

            // Audio streaming toggle (host side)
            if (sharing_ && CanShare())
            {
                // Sync with config in case Settings panel changed it
                audioStreamEnabled_ = stream_.GetConfig().audioEnabled;

                ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
                if (ImGui::SmallButton(audioStreamEnabled_ ? "Audio: ON" : "Audio: OFF"))
                {
                    audioStreamEnabled_ = !audioStreamEnabled_;

                    // Audio worker is always running — just toggle config
                    auto cfg = stream_.GetConfig();
                    cfg.audioEnabled = audioStreamEnabled_;
                    stream_.SetConfig(cfg);

                    // Ensure system audio capture is running when enabling
                    if (audioStreamEnabled_ && audioCapture_ && !audioCapture_->IsCapturing())
                        audioCapture_->StartCapture();

                    spdlog::info("[ScreenViewer] Audio streaming toggled -> {}", audioStreamEnabled_ ? "enabled" : "disabled");
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Toggle audio streaming with screen share");
            }

            ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);

            // Zoom controls
            if (ImGui::SmallButton("Fit")) { fitToWindow_ = true; zoom_ = 1.0f; panOffset_ = {0,0}; }
            ImGui::SameLine(0, 2);
            if (ImGui::SmallButton("1:1")) { fitToWindow_ = false; zoom_ = 1.0f; panOffset_ = {0,0}; }
            ImGui::SameLine(0, 2);
            if (ImGui::SmallButton("+"))   { fitToWindow_ = false; zoom_ = std::min(zoom_ * 1.25f, 10.f); }
            ImGui::SameLine(0, 2);
            if (ImGui::SmallButton("-"))   { fitToWindow_ = false; zoom_ = std::max(zoom_ / 1.25f, 0.1f); }
            ImGui::SameLine(0, 4);
            ImGui::Text("%.0f%%", zoom_ * 100.0f);

            // Audio controls (inline in toolbar when receiving)
            if (playback_ && receiving_)
            {
                ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);

                // Mute toggle
                if (ImGui::SmallButton(playbackMuted_ ? "Unmute" : "Mute"))
                {
                    playbackMuted_ = !playbackMuted_;
                    playback_->SetVolume(playbackMuted_ ? 0.f : playbackVolume_);
                }

                // Volume slider (0-100)
                ImGui::SameLine(0, 4);
                int volPct = static_cast<int>(playbackVolume_ * 100.f + 0.5f);
                ImGui::SetNextItemWidth(80);
                if (ImGui::SliderInt("##Vol", &volPct, 0, 100, "%d%%"))
                {
                    playbackVolume_ = volPct / 100.f;
                    if (!playbackMuted_)
                        playback_->SetVolume(playbackVolume_);
                }

                // Volume level indicator (always visible when receiving)
                ImGui::SameLine(0, 4);
                auto info = playback_->GetInfo();
                if (playbackMuted_ || volPct == 0)
                {
                    ImGui::TextDisabled("MUTE");
                }
                else if (info.state == AudioPlaybackState::Playing)
                {
                    float level = std::clamp((info.levelDb + 60.f) / 60.f, 0.f, 1.f);
                    smoothedLevel_ = smoothedLevel_ * 0.8f + level * 0.2f;
                    ImGui::ProgressBar(smoothedLevel_, ImVec2(40, ImGui::GetFrameHeight()), "");
                }
                else
                {
                    ImGui::ProgressBar(0.f, ImVec2(40, ImGui::GetFrameHeight()), "");
                }
            }

            // Settings button (host always, or any role if 2-way)
            if (CanShare())
            {
                ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
                ImGui::SmallButton(showSettings_ ? "Settings <<" : "Settings >>");
                if (ImGui::IsItemClicked()) showSettings_ = !showSettings_;
            }

            ImGui::EndMenuBar();
        }

        if (showSettings_ && CanShare())
        {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3, 2));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 2));

            ImGui::Checkbox("2-Way", &cfgTwoWay_);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Enable bidirectional screen sharing.\n"
                                  "Both sides can share and view each other's screen.");

            if (sharing_ && ctx_.engine && ctx_.engine->appInstance_)
            {
                bool excluded = ctx_.engine->appInstance_->GetExcludeFromCapture();
                if (excluded)
                {
                    ImGui::SameLine(0, 16);
                    ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.2f, 1.f),
                        "App hidden from capture!");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Show"))
                        ctx_.engine->appInstance_->SetExcludeFromCapture(false);
                }
            }

            ImGui::SameLine(0, 16);
            ImGui::TextDisabled("(more in Settings)");

            ImGui::PopStyleVar(2);
        }
    }

    void ScreenViewerPanel::ApplyConfig()
    {
        // Config is managed by the Settings panel — nothing to apply here.
        // This is called by StartSharing as a hook point for future panel-local overrides.
    }

    // ------------------------------------------------------------------
    // Texture update
    // ------------------------------------------------------------------

    void ScreenViewerPanel::UpdateTexture()
    {
        CaptureStream& display = DisplayStream();
        // Use decodedSeq: only advances after async decode completes (not on compressed arrival)
        uint32_t currentSeq = display.GetDecodedSeq();
        if (currentSeq == lastFrameSeq_) return;

        auto now = std::chrono::steady_clock::now();
        lastFrameTime_ = now;

        // Track received FPS
        recvFrameCount_++;
        float elapsed = std::chrono::duration<float>(now - recvFpsTime_).count();
        if (elapsed >= 1.0f)
        {
            recvFps_ = static_cast<float>(recvFrameCount_) / elapsed;
            recvFrameCount_ = 0;
            recvFpsTime_ = now;
        }

        int w = 0, h = 0;
        // Swap-based: reuses rgbBuf_ allocation, avoids ~6MB copy per frame
        size_t got = display.GetLatestRawRGBInto(rgbBuf_, w, h);

        if (got == 0)
        {
            CompressedFrame frame = display.GetLatestFrame();
            if (frame.data.empty() || frame.width == 0 || frame.height == 0) return;
            if (frame.codec == VideoCodec::JPEG)
                rgbBuf_ = jpeg::Decode(frame.data.data(), static_cast<int>(frame.data.size()), w, h);
            if (rgbBuf_.empty()) return;
        }
        if (!textureId_)
        {
            GLuint tex;
            glGenTextures(1, &tex);
            textureId_ = tex;
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        else
        {
            glBindTexture(GL_TEXTURE_2D, textureId_);
        }

        if (w != texWidth_ || h != texHeight_)
        {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, rgbBuf_.data());
            texWidth_ = w;
            texHeight_ = h;
        }
        else
        {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgbBuf_.data());
        }

        lastFrameSeq_ = currentSeq;
    }

    // ------------------------------------------------------------------
    // Viewer canvas
    // ------------------------------------------------------------------

    void ScreenViewerPanel::DrawViewer()
    {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        avail.y -= ImGui::GetFrameHeightWithSpacing();
        if (avail.x < 10 || avail.y < 10) return;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.08f, 0.08f, 0.08f, 1.0f));
        ImGui::BeginChild("##ScreenViewerCanvas", avail, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (textureId_ && texWidth_ > 0 && texHeight_ > 0)
        {
            float displayW, displayH;

            if (fitToWindow_)
            {
                float aspectImg = static_cast<float>(texWidth_) / static_cast<float>(texHeight_);
                float aspectWnd = avail.x / avail.y;
                if (aspectImg > aspectWnd)
                {
                    displayW = avail.x;
                    displayH = avail.x / aspectImg;
                }
                else
                {
                    displayH = avail.y;
                    displayW = avail.y * aspectImg;
                }
            }
            else
            {
                displayW = static_cast<float>(texWidth_) * zoom_;
                displayH = static_cast<float>(texHeight_) * zoom_;
            }

            // Mouse interactions
            if (ImGui::IsWindowHovered())
            {
                float wheel = ImGui::GetIO().MouseWheel;
                if (wheel != 0.0f)
                {
                    fitToWindow_ = false;
                    float zoomFactor = (wheel > 0) ? 1.1f : (1.0f / 1.1f);
                    zoom_ = std::clamp(zoom_ * zoomFactor, 0.1f, 10.0f);
                }

                if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
                    ImGui::IsMouseDown(ImGuiMouseButton_Right))
                {
                    if (!isPanning_)
                    {
                        isPanning_ = true;
                        lastMousePos_ = ImGui::GetIO().MousePos;
                    }
                    else
                    {
                        ImVec2 mouse = ImGui::GetIO().MousePos;
                        panOffset_.x += mouse.x - lastMousePos_.x;
                        panOffset_.y += mouse.y - lastMousePos_.y;
                        lastMousePos_ = mouse;
                    }
                }
                else
                {
                    isPanning_ = false;
                }
            }
            else
            {
                isPanning_ = false;
            }

            float offsetX = (avail.x - displayW) * 0.5f + panOffset_.x;
            float offsetY = (avail.y - displayH) * 0.5f + panOffset_.y;

            ImGui::SetCursorPos(ImVec2(offsetX, offsetY));
            ImGui::Image(reinterpret_cast<ImTextureID>(static_cast<intptr_t>(textureId_)),
                         ImVec2(displayW, displayH));

            // Stall overlay when receiving and no new frames
            if (receiving_ && lastFrameTime_.time_since_epoch().count() > 0)
            {
                float stallSec = std::chrono::duration<float>(
                    std::chrono::steady_clock::now() - lastFrameTime_).count();
                if (stallSec > kStallThresholdSec)
                    DrawStallOverlay(avail, stallSec);
            }
        }
        else
        {
            DrawPlaceholder(avail);
        }

        if (sharing_ && textureId_ && texWidth_ > 0 && texHeight_ > 0)
            UpdateViewportRegion(avail);

        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    // ------------------------------------------------------------------
    // Viewport region
    // ------------------------------------------------------------------

    void ScreenViewerPanel::UpdateViewportRegion(ImVec2 avail)
    {
        int screenW = stream_.GetScreenWidth();
        int screenH = stream_.GetScreenHeight();
        if (screenW <= 0 || screenH <= 0 || fitToWindow_) {
            stream_.SetViewportRegion({0, 0, 0, 0});
            return;
        }

        float displayW = static_cast<float>(texWidth_) * zoom_;
        float displayH = static_cast<float>(texHeight_) * zoom_;

        float offsetX = (avail.x - displayW) * 0.5f + panOffset_.x;
        float offsetY = (avail.y - displayH) * 0.5f + panOffset_.y;

        float visLeft   = std::max(0.f, -offsetX) / displayW;
        float visTop    = std::max(0.f, -offsetY) / displayH;
        float visRight  = std::min(1.f, (avail.x - offsetX) / displayW);
        float visBottom = std::min(1.f, (avail.y - offsetY) / displayH);

        if (visRight <= visLeft || visBottom <= visTop) return;

        CaptureRect region;
        region.x      = static_cast<int>(visLeft   * screenW);
        region.y      = static_cast<int>(visTop    * screenH);
        region.width  = static_cast<int>((visRight  - visLeft)   * screenW);
        region.height = static_cast<int>((visBottom - visTop)    * screenH);

        float coverage = (visRight - visLeft) * (visBottom - visTop);
        if (coverage < 0.9f)
            stream_.SetViewportRegion(region);
        else
            stream_.SetViewportRegion({0, 0, 0, 0});
    }

    // ------------------------------------------------------------------
    // Placeholders and overlays
    // ------------------------------------------------------------------

    static void DrawSpinner(const char* label)
    {
        const char frames[] = { '|', '/', '-', '\\' };
        int idx = static_cast<int>(ImGui::GetTime() * 8.0f) % 4;
        ImGui::Text("%c %s", frames[idx], label);
    }

    static void CenteredText(const char* text, ImVec2 avail, float y, ImVec4 color)
    {
        ImVec2 ts = ImGui::CalcTextSize(text);
        ImGui::SetCursorPos(ImVec2((avail.x - ts.x) * 0.5f, y));
        ImGui::TextColored(color, "%s", text);
    }

    static void CenteredSpinner(const char* text, ImVec2 avail, float y)
    {
        // Approximate spinner width: "| " + text
        char buf[128];
        snprintf(buf, sizeof(buf), "| %s", text);
        ImVec2 ts = ImGui::CalcTextSize(buf);
        ImGui::SetCursorPos(ImVec2((avail.x - ts.x) * 0.5f, y));
        DrawSpinner(text);
    }

    void ScreenViewerPanel::DrawPlaceholder(ImVec2 avail)
    {
        float lineH = ImGui::GetTextLineHeightWithSpacing();
        float centerY = (avail.y - lineH) * 0.5f;
        bool connected = IsRemoteConnected();

        if (sharing_)
        {
            CenteredSpinner("Starting capture...", avail, centerY);
        }
        else if (receiving_ && connected)
        {
            CenteredSpinner("Waiting for stream data...", avail, centerY);
        }
        else if (connected && CanShare())
        {
            float startY = (avail.y - lineH * 2) * 0.5f;
            CenteredText("No Active Stream", avail, startY, ImVec4(0.6f, 0.6f, 0.6f, 1.f));
            CenteredText("Click 'Share Screen' to start sharing",
                         avail, startY + lineH, ImVec4(0.4f, 0.4f, 0.4f, 1.f));
        }
        else if (connected)
        {
            CenteredText("Connected - no stream yet", avail, centerY,
                         ImVec4(0.5f, 0.5f, 0.5f, 1.f));
        }
        else
        {
            float startY = (avail.y - lineH * 2) * 0.5f;
            CenteredText("Not Connected", avail, startY,
                         ImVec4(0.6f, 0.6f, 0.6f, 1.f));
            CenteredText(CanShare() ? "Click 'Share Screen' to capture locally"
                                    : "Connect to a server to view remote screen",
                         avail, startY + lineH, ImVec4(0.4f, 0.4f, 0.4f, 1.f));
        }
    }

    void ScreenViewerPanel::DrawStallOverlay(ImVec2 avail, float stallSec)
    {
        ImVec2 canvasPos = ImGui::GetWindowPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(canvasPos,
                          ImVec2(canvasPos.x + avail.x, canvasPos.y + avail.y),
                          IM_COL32(0, 0, 0, 120));

        char buf[64];
        snprintf(buf, sizeof(buf), "Stream stalled (%.0fs)", stallSec);
        float lineH = ImGui::GetTextLineHeightWithSpacing();
        float centerY = (avail.y - lineH) * 0.5f;
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.8f, 0.3f, 1.f));
        CenteredSpinner(buf, avail, centerY);
        ImGui::PopStyleColor();
    }

    // ------------------------------------------------------------------
    // Audio playback controls (only shown when receiving)
    // ------------------------------------------------------------------

    void ScreenViewerPanel::DrawAudioControls()
    {
        // Audio controls are now inline in DrawToolbar()
    }

    // ------------------------------------------------------------------
    // Stats bar
    // ------------------------------------------------------------------

    void ScreenViewerPanel::DrawStats()
    {
        CaptureStream& display = DisplayStream();
        int dropped = display.GetDroppedFrames();

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 2));

        // FPS: use capture fps when sharing, receive fps when receiving
        if (sharing_)
        {
            ImGui::TextDisabled("Cap %.1f fps", display.GetCaptureFps());
            ImGui::SameLine(0, 8);
            ImGui::TextDisabled("Net %.1f fps", display.GetNetworkSendFps());
        }
        else
        {
            ImGui::TextDisabled("%.1f fps", recvFps_);
        }

        ImGui::SameLine(0, 12);
        ImGui::TextDisabled("%dx%d", texWidth_, texHeight_);

        if (sharing_)
        {
            int encSkips = display.GetEncodeSkips();
            ImGui::SameLine(0, 12);
            ImGui::TextDisabled("%d sent (%d net)", display.GetSentFrames(), display.GetNetworkSentFrames());
            if (encSkips > 0)
            {
                ImGui::SameLine(0, 8);
                ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.2f, 1.f), "%d enc-skip", encSkips);
            }
        }
        else
        {
            int decSkips = display.GetDecodeSkips();
            int decoded  = display.GetDecodeCount();
            uint32_t seqGap = display.GetSeqGap();
            ImGui::SameLine(0, 12);
            if (seqGap > 2)
                ImGui::TextColored(ImVec4(0.9f, 0.5f, 0.2f, 1.f), "seq %u (-%u behind, %d decoded)", display.GetFrameSeq(), seqGap, decoded);
            else
                ImGui::TextDisabled("seq %u (%d decoded)", display.GetFrameSeq(), decoded);
            if (decSkips > 0)
            {
                ImGui::SameLine(0, 8);
                ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.2f, 1.f), "%d dec-skip", decSkips);
            }
        }

        if (dropped > 0)
        {
            ImGui::SameLine(0, 12);
            ImGui::TextColored(ImVec4(0.9f, 0.5f, 0.2f, 1.f), "%d dropped", dropped);
        }

        ImGui::SameLine(0, 12);
        if (sharing_ && receiving_)
        {
            const char* sentCodec = stream_.GetLastSentCodec() == VideoCodec::H264 ? "H264" : "JPEG";
            ImGui::TextDisabled("2-Way [%s %s]", stream_.GetBackendName().c_str(), sentCodec);
            int bitrate = stream_.GetAdaptiveBitrate();
            if (bitrate > 0 && IsRemoteConnected())
            {
                ImGui::SameLine(0, 12);
                ImGui::TextDisabled("%d kbps", bitrate / 1000);
            }
        }
        else if (sharing_)
        {
            const char* sentCodec = stream_.GetLastSentCodec() == VideoCodec::H264 ? "H264" : "JPEG";
            ImGui::TextDisabled("Sharing [%s %s]", stream_.GetBackendName().c_str(), sentCodec);
            int bitrate = stream_.GetAdaptiveBitrate();
            if (bitrate > 0 && IsRemoteConnected())
            {
                ImGui::SameLine(0, 12);
                ImGui::TextDisabled("%d kbps", bitrate / 1000);
            }
        }
        else if (receiving_)
        {
            // Show received codec + frame size so host codec changes are visible
            const char* codecName = display.GetLastReceivedCodec() == VideoCodec::H264 ? "H264" : "JPEG";
            int frameKB = display.GetLastFrameBytes() / 1024;
            ImGui::TextDisabled("Receiving [%s %dKB]", codecName, frameKB);
            if (IsRemoteConnected() && ctx_.remoteService)
            {
                float latency = ctx_.remoteService->GetLatencyMs();
                if (latency >= 0.f)
                {
                    ImGui::SameLine(0, 12);
                    ImGui::TextDisabled("RTT %.0fms", latency);
                }
            }
            float decDelay = display.GetDecodeDelayMs();
            if (decDelay > 0.f)
            {
                ImGui::SameLine(0, 8);
                ImGui::TextDisabled("dec %.0fms", decDelay);
            }
        }
        else
        {
            ImGui::TextDisabled("Idle");
        }

        // Audio stats
        if (sharing_ && audioStreamEnabled_)
        {
            uint32_t aseq = display.GetAudioSeq();
            auto acfg = stream_.GetConfig();
            const char* acodec = acfg.audioCodec == AudioCodec::Opus ? "Opus" : "PCM";
            ImGui::SameLine(0, 12);
            ImGui::TextDisabled("Audio: %s seq %u", acodec, aseq);
        }
        else if (receiving_)
        {
            uint32_t aseq = display.GetAudioSeq();
            if (aseq > 0)
            {
                const char* acodec = display.GetLastReceivedAudioCodec() == AudioCodec::Opus ? "Opus" : "PCM";
                int abytes = display.GetLastAudioChunkBytes();
                ImGui::SameLine(0, 12);
                ImGui::TextDisabled("Audio: %s %dB seq %u", acodec, abytes, aseq);
            }
        }

        ImGui::PopStyleVar();
    }

} // namespace eighty
