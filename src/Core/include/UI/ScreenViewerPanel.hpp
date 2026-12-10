#pragma once

#include <UI/UIContext.hpp>
#include <Capture/CaptureStream.hpp>
#include <Audio/AudioPlaybackService.hpp>
#include <Audio/AudioService.hpp>
#include <imgui.h>
#include <chrono>
#include <cstdint>
#include <memory>

namespace eighty
{

    class ScreenViewerPanel
    {
    public:
        ScreenViewerPanel(UIContext& ctx, CaptureStream& stream,
                          AudioPlaybackService* playback = nullptr,
                          AudioService* audioCapture = nullptr);
        ~ScreenViewerPanel();

        void Draw(bool* open);
        bool IsSharing() const { return sharing_; }

    private:
        void DrawToolbar();
        void DrawViewer();
        void DrawPlaceholder(ImVec2 avail);
        void DrawStallOverlay(ImVec2 avail, float stallSec);
        void DrawStats();
        void DrawAudioControls();
        void UpdateTexture();
        void ApplyConfig();
        void StartSharing(FeedClient* feedClient);
        void StopSharing();
        void StartReceiving(FeedClient* feedClient);
        void StopReceiving();
        void Manage();

        // Helpers
        bool IsHost() const;
        bool CanShare() const;
        bool CanReceive() const;
        bool IsRemoteConnected() const;
        FeedClient* GetRemoteFeedClient() const;

        // Which stream to display frames from
        CaptureStream& DisplayStream() const;

        UIContext&              ctx_;
        CaptureStream&         stream_;          // primary: capture/send + 1-way receive
        AudioPlaybackService*  playback_ = nullptr;
        AudioService*          audioCapture_ = nullptr;  // for audio streaming with screen share

        // 2-way: separate receive stream so capture and receive don't conflict
        std::unique_ptr<CaptureStream> remoteStream_;

        // State
        bool        sharing_       = false;  // capturing + sending
        bool        receiving_     = false;  // bound as receiver
        bool        wasConnected_  = false;  // previous frame connection state
        float       zoom_          = 1.0f;
        ImVec2      panOffset_     = {0, 0};
        bool        isPanning_     = false;
        ImVec2      lastMousePos_  = {0, 0};
        bool        fitToWindow_   = true;
        bool        showSettings_  = false;

        // OpenGL texture
        uint32_t    textureId_     = 0;
        int         texWidth_      = 0;
        int         texHeight_     = 0;
        uint32_t    lastFrameSeq_  = 0;

        // Stall detection + receive FPS
        std::chrono::steady_clock::time_point lastFrameTime_;
        static constexpr float kStallThresholdSec = 2.0f;
        int         recvFrameCount_  = 0;
        float       recvFps_         = 0.f;
        std::chrono::steady_clock::time_point recvFpsTime_;

        // Panel-local config
        bool  cfgTwoWay_         = false;  // 2-way screen sharing

        // Reusable RGB buffer for texture upload (avoids ~6MB alloc per frame)
        std::vector<uint8_t> rgbBuf_;

        // Audio playback state
        float playbackVolume_    = 1.0f;
        bool  playbackMuted_     = false;
        float smoothedLevel_     = 0.f;
        bool  audioStreamEnabled_ = true;  // host toggle: send audio with screen

        void UpdateViewportRegion(ImVec2 avail);
    };

} // namespace eighty
