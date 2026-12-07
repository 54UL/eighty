#pragma once

#include <Audio/IAudioCapture.hpp>
#include <mutex>
#include <vector>
#include <cstdint>

namespace eighty
{

    class SDL2AudioCapture : public IAudioCapture
    {
    public:
        SDL2AudioCapture();
        ~SDL2AudioCapture() override;

        std::string Name() const override { return "SDL2"; }
        bool IsAvailable() const override;

        bool Start(int deviceIndex = -1, int sampleRate = 16000) override;
        void Stop() override;
        bool IsCapturing() const override;

        std::vector<AudioDevice> EnumerateDevices() const override;
        size_t ReadSamples(std::vector<int16_t>& out, size_t maxSamples = 4096) override;

        AudioCaptureInfo GetInfo() const override;
        std::string GetError() const override;

    private:
        static void AudioCallback(void* userdata, uint8_t* stream, int len);
        void OnAudioData(const int16_t* samples, size_t count);

        bool OpenDevice(int deviceIndex);  // opens a single SDL capture device

        std::vector<uint32_t> deviceIds_;  // supports multiple devices for "All Inputs"
        bool        capturing_  = false;
        int         sampleRate_ = 16000;
        std::string deviceName_;
        std::string error_;
        uint64_t    totalSamples_ = 0;

        // Ring buffer for captured samples (shared across all open devices)
        mutable std::mutex       bufferMutex_;
        std::vector<int16_t>     ringBuffer_;
        size_t                   writePos_ = 0;
        size_t                   readPos_  = 0;
        size_t                   available_ = 0;
        static constexpr size_t  kRingSize = 48000;  // 3 seconds at 16kHz
    };

} // namespace eighty
