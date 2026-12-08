#pragma once

#include <Audio/IAudioPlayback.hpp>
#include <mutex>
#include <vector>
#include <cstdint>
#include <atomic>

namespace eighty
{

    class SDL2AudioPlayback : public IAudioPlayback
    {
    public:
        SDL2AudioPlayback();
        ~SDL2AudioPlayback() override;

        std::string Name() const override { return "SDL2"; }
        bool IsAvailable() const override;

        bool Start(int deviceIndex = -1, int sampleRate = 16000, int channels = 1) override;
        void Stop() override;
        bool IsPlaying() const override;

        std::vector<AudioDevice> EnumerateDevices() const override;
        size_t WriteSamples(const int16_t* samples, size_t count) override;

        void  SetVolume(float volume) override;
        float GetVolume() const override;

        AudioPlaybackInfo GetInfo() const override;
        std::string GetError() const override;
        size_t GetBufferedSampleCount() const override;

    private:
        static void AudioCallback(void* userdata, uint8_t* stream, int len);
        void OnNeedData(int16_t* dst, size_t sampleCount);

        uint32_t    deviceId_   = 0;
        bool        playing_    = false;
        int         sampleRate_ = 16000;
        int         channels_   = 1;
        std::string deviceName_;
        std::string error_;
        uint64_t    totalSamples_ = 0;
        std::atomic<float> volume_{1.0f};

        // Ring buffer for playback samples
        mutable std::mutex       bufferMutex_;
        std::vector<int16_t>     ringBuffer_;
        size_t                   writePos_  = 0;
        size_t                   readPos_   = 0;
        size_t                   available_ = 0;
        static constexpr size_t  kRingSize  = 96000;  // 6 seconds at 16kHz
    };

} // namespace eighty
