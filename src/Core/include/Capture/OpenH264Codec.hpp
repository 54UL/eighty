#pragma once

#include <cstdint>
#include <vector>

#ifdef HAS_OPENH264
struct ISVCEncoder;
#endif

namespace eighty
{

    // ================================================================
    // H.264 Encoder via OpenH264 (Cisco)
    // Pure software — no GPU, no Windows Media Foundation required.
    // ================================================================

    class OpenH264Encoder
    {
    public:
        OpenH264Encoder() = default;
        ~OpenH264Encoder() { Release(); }

        OpenH264Encoder(const OpenH264Encoder&) = delete;
        OpenH264Encoder& operator=(const OpenH264Encoder&) = delete;

        bool Init(int width, int height, int bitrate = 2000000, int fps = 30);

        // Encode RGB frame to H.264 NAL units (Annex B).
        bool Encode(const uint8_t* rgb, int width, int height,
                    std::vector<uint8_t>& output, bool& isKeyframe);

        void RequestKeyframe();
        void SetBitrate(int bitrate);
        void Release();
        bool IsInitialized() const { return initialized_; }

        static bool IsAvailable();

    private:
#ifdef HAS_OPENH264
        ISVCEncoder* encoder_ = nullptr;
#endif
        int width_ = 0;
        int height_ = 0;
        int bitrate_ = 2000000;
        int fps_ = 30;
        bool initialized_ = false;
        bool keyframeRequested_ = false;
        std::vector<uint8_t> yuvBuffer_;
    };

} // namespace eighty
