#pragma once

#include <Audio/IAudioCapture.hpp>

namespace eighty
{

    // Stub -- requires miniaudio.h (single-header library).
    // To enable: add miniaudio.h to external/ and define HAS_MINIAUDIO.
    class MiniAudioCapture : public IAudioCapture
    {
    public:
        std::string Name() const override { return "miniaudio"; }
        bool IsAvailable() const override { return false; }

        bool Start(int /*deviceIndex*/ = -1, int /*sampleRate*/ = 16000) override
        {
            error_ = "miniaudio backend is not compiled. Add miniaudio.h and define HAS_MINIAUDIO to enable.";
            return false;
        }
        void Stop() override {}
        bool IsCapturing() const override { return false; }

        std::vector<AudioDevice> EnumerateDevices() const override { return {}; }
        size_t ReadSamples(std::vector<int16_t>&, size_t) override { return 0; }

        AudioCaptureInfo GetInfo() const override
        {
            return {"miniaudio", AudioBackendState::Unavailable, {}, 0, 0, -60.f, 0,
                    "Not compiled -- add miniaudio.h and define HAS_MINIAUDIO"};
        }
        std::string GetError() const override { return error_; }

    private:
        std::string error_ = "miniaudio not available";
    };

} // namespace eighty
