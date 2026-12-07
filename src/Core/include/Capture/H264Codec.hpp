#pragma once

#include <cstdint>
#include <vector>
#include <memory>

#ifdef _WIN32
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <icodecapi.h>
#include <codecapi.h>
#include <wrl/client.h>
#endif

namespace eighty
{

    // ================================================================
    // H.264 Encoder (Windows Media Foundation)
    // Tries hardware encoder (NVENC/AMF/QSV) first, falls back to software.
    // ================================================================

    class H264Encoder
    {
    public:
        H264Encoder() = default;
        ~H264Encoder() { Release(); }

        H264Encoder(const H264Encoder&) = delete;
        H264Encoder& operator=(const H264Encoder&) = delete;

        bool Init(int width, int height, int bitrate = 2000000, int fps = 30);

        // Encode RGB frame to H.264 NAL units (Annex B).
        bool Encode(const uint8_t* rgb, int width, int height,
                    std::vector<uint8_t>& output, bool& isKeyframe);

        void RequestKeyframe();
        void SetBitrate(int bitrate);
        void Release();
        bool IsInitialized() const { return initialized_; }

    private:
#ifdef _WIN32
        bool CreateEncoderMFT(bool tryHardware);
        bool ConfigureTypes();
        bool DrainOutput(std::vector<uint8_t>& output, bool& isKeyframe);

        Microsoft::WRL::ComPtr<IMFTransform> encoder_;
        Microsoft::WRL::ComPtr<ICodecAPI> codecApi_;
        DWORD inputStreamId_ = 0;
        DWORD outputStreamId_ = 0;
        bool mftProvidesSamples_ = false;
        DWORD outputBufferSize_ = 0;
#endif

        int width_ = 0;
        int height_ = 0;
        int bitrate_ = 2000000;
        int fps_ = 30;
        bool initialized_ = false;
        bool keyframeRequested_ = false;
        bool useNv12_ = true;    // false = IYUV/I420
        int64_t frameIndex_ = 0;
        std::vector<uint8_t> yuvBuffer_;
    };

    // ================================================================
    // H.264 Decoder (Windows Media Foundation)
    // ================================================================

    class H264Decoder
    {
    public:
        H264Decoder() = default;
        ~H264Decoder() { Release(); }

        H264Decoder(const H264Decoder&) = delete;
        H264Decoder& operator=(const H264Decoder&) = delete;

        bool Init(int width = 0, int height = 0);

        // Decode H.264 data to RGB pixels.
        bool Decode(const uint8_t* data, size_t len, int& w, int& h,
                    std::vector<uint8_t>& rgbOut);

        void Release();
        bool IsInitialized() const { return initialized_; }

    private:
#ifdef _WIN32
        bool CreateDecoderMFT();
        bool ConfigureTypes(int width, int height);
        bool DrainOutput(int& w, int& h, std::vector<uint8_t>& rgbOut);

        Microsoft::WRL::ComPtr<IMFTransform> decoder_;
        DWORD inputStreamId_ = 0;
        DWORD outputStreamId_ = 0;
        bool mftProvidesSamples_ = false;
        DWORD outputBufferSize_ = 0;
#endif

        int width_ = 0;
        int height_ = 0;
        bool initialized_ = false;
        bool typesConfigured_ = false;
    };

    // Color space conversion utilities
    namespace colorconv
    {
        void RgbToNv12(const uint8_t* rgb, uint8_t* nv12, int w, int h);
        void RgbToI420(const uint8_t* rgb, uint8_t* yuv, int w, int h);
        void Nv12ToRgb(const uint8_t* nv12, uint8_t* rgb, int w, int h, int stride);
    }

} // namespace eighty
