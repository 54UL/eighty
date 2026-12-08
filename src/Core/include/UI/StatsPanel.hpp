#pragma once

#include <UI/UIContext.hpp>
#include <Capture/CaptureStream.hpp>
#include <Audio/AudioPlaybackService.hpp>
#include <imgui.h>
#include <array>
#include <chrono>

namespace eighty
{

    class StatsPanel
    {
    public:
        explicit StatsPanel(UIContext& ctx);

        void SetCaptureStream(CaptureStream* stream) { captureStream_ = stream; }
        void SetPlaybackService(AudioPlaybackService* svc) { playback_ = svc; }

        void Draw(bool* open);

    private:
        static constexpr int kHistorySize = 120;

        struct RingBuffer
        {
            std::array<float, 120> data{};
            int offset = 0;

            void Push(float v)
            {
                data[offset] = v;
                offset = (offset + 1) % (int)data.size();
            }

            const float* Data() const { return data.data(); }
            int Size() const { return (int)data.size(); }
            int Offset() const { return offset; }
        };

        void SampleData();
        void DrawPerformance();
        void DrawStreaming();
        void DrawNetwork();
        void DrawThreads();

        // Styled graph — full width, colored frame, value overlay
        void PlotGraph(const char* label, const RingBuffer& buf,
                       float scaleMin, float scaleMax,
                       const char* overlay, ImU32 lineColor, float height = 52.f);

        // Section header with colored accent bar
        bool SectionHeader(const char* label, ImU32 accentColor, bool defaultOpen = true);

        // Stat badge: colored value with dimmed label
        void StatBadge(const char* label, const char* value, ImVec4 valueColor);

        UIContext&              ctx_;
        CaptureStream*         captureStream_ = nullptr;
        AudioPlaybackService*  playback_      = nullptr;

        // Performance history
        RingBuffer hMainMs_;
        RingBuffer hRenderMs_;
        RingBuffer hFrameMs_;
        RingBuffer hFps_;

        // Streaming history
        RingBuffer hCaptureFps_;
        RingBuffer hRecvFps_;
        RingBuffer hBitrateKbps_;
        RingBuffer hDropped_;

        // Network history
        RingBuffer hLatencyMs_;
        RingBuffer hPacketLoss_;

        // Receive FPS tracking
        int         recvFrameCount_ = 0;
        float       recvFps_        = 0.f;
        uint32_t    lastRecvSeq_    = 0;
        std::chrono::steady_clock::time_point recvFpsTime_;

        std::chrono::steady_clock::time_point lastSampleTime_;
    };

} // namespace eighty
