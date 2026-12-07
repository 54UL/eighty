#pragma once

#include <Audio/AudioDevice.hpp>
#include <vector>
#include <string>
#include <cstdint>

namespace eighty
{

    class IAudioCapture
    {
    public:
        virtual ~IAudioCapture() = default;

        // Special device index: open ALL available capture devices simultaneously
        static constexpr int kCaptureAllDevices = -2;

        // Identity
        virtual std::string Name() const = 0;
        virtual bool IsAvailable() const = 0;

        // Lifecycle
        // Pass kCaptureAllDevices as deviceIndex to capture from all inputs at once.
        virtual bool Start(int deviceIndex = -1, int sampleRate = 16000) = 0;
        virtual void Stop() = 0;
        virtual bool IsCapturing() const = 0;

        // Device enumeration
        virtual std::vector<AudioDevice> EnumerateDevices() const = 0;

        // Pull captured samples (16-bit signed PCM, mono).
        // Returns number of samples written into |out|.
        virtual size_t ReadSamples(std::vector<int16_t>& out, size_t maxSamples = 4096) = 0;

        // Status
        virtual AudioCaptureInfo GetInfo() const = 0;
        virtual std::string GetError() const = 0;
    };

} // namespace eighty
