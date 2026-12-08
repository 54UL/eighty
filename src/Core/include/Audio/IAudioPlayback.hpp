#pragma once

#include <Audio/AudioDevice.hpp>
#include <vector>
#include <string>
#include <cstdint>

namespace eighty
{

    enum class AudioPlaybackState
    {
        Idle,
        Playing,
        Error,
        Unavailable
    };

    struct AudioPlaybackInfo
    {
        std::string        backendName;
        AudioPlaybackState state       = AudioPlaybackState::Idle;
        std::string        deviceName;
        int                sampleRate  = 0;
        int                channels    = 0;
        float              levelDb     = -60.f;   // current output level in dB
        uint64_t           samplesWritten = 0;
        std::string        error;
    };

    class IAudioPlayback
    {
    public:
        virtual ~IAudioPlayback() = default;

        // Identity
        virtual std::string Name() const = 0;
        virtual bool IsAvailable() const = 0;

        // Lifecycle
        virtual bool Start(int deviceIndex = -1, int sampleRate = 16000, int channels = 1) = 0;
        virtual void Stop() = 0;
        virtual bool IsPlaying() const = 0;

        // Device enumeration (output devices)
        virtual std::vector<AudioDevice> EnumerateDevices() const = 0;

        // Push samples to output (16-bit signed PCM).
        // Returns number of samples actually queued.
        virtual size_t WriteSamples(const int16_t* samples, size_t count) = 0;

        // Volume control (0.0 = mute, 1.0 = full)
        virtual void  SetVolume(float volume) = 0;
        virtual float GetVolume() const = 0;

        // Status
        virtual AudioPlaybackInfo GetInfo() const = 0;
        virtual std::string GetError() const = 0;

        // How many samples are buffered and not yet played
        virtual size_t GetBufferedSampleCount() const = 0;
    };

} // namespace eighty
