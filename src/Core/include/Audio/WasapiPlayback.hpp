#pragma once

#include <Audio/IAudioPlayback.hpp>

#ifdef _WIN32
#include <mutex>
#include <thread>
#include <atomic>
#include <vector>
#include <string>
#include <cstdint>
// Forward-declare Windows/COM types
struct IAudioClient;
struct IAudioRenderClient;
struct IMMDeviceEnumerator;
#endif

namespace eighty
{

    class WasapiPlayback : public IAudioPlayback
    {
    public:
        WasapiPlayback();
        ~WasapiPlayback() override;

        std::string Name() const override { return "WASAPI"; }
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
#ifdef _WIN32
        void RenderThreadFunc();

        IMMDeviceEnumerator* enumerator_    = nullptr;
        IAudioClient*        audioClient_   = nullptr;
        IAudioRenderClient*  renderClient_  = nullptr;
        std::thread          renderThread_;
        std::atomic<bool>    running_{false};
        int                  nativeSampleRate_ = 0;
        int                  nativeChannels_   = 0;
        int                  sampleRate_    = 16000;
        int                  channels_      = 1;
        std::string          deviceName_;
        std::string          error_;
        uint64_t             totalSamples_  = 0;
        std::atomic<float>   volume_{1.0f};

        // Ring buffer for samples to play
        mutable std::mutex       bufferMutex_;
        std::vector<int16_t>     ringBuffer_;
        size_t                   writePos_  = 0;
        size_t                   readPos_   = 0;
        size_t                   available_ = 0;
        static constexpr size_t  kRingSize  = 96000;
#else
        std::string error_ = "WASAPI is only available on Windows";
#endif
    };

} // namespace eighty
