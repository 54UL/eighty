#pragma once

#include <Audio/IAudioCapture.hpp>

namespace eighty
{

    // Stub -- requires PortAudio library.
    // To enable: vcpkg install portaudio and define HAS_PORTAUDIO.
    class PortAudioCapture : public IAudioCapture
    {
    public:
        std::string Name() const override { return "PortAudio"; }
        bool IsAvailable() const override { return false; }

        bool Start(int /*deviceIndex*/ = -1, int /*sampleRate*/ = 16000) override
        {
            error_ = "PortAudio backend is not compiled. Run 'vcpkg install portaudio' and define HAS_PORTAUDIO to enable.";
            return false;
        }
        void Stop() override {}
        bool IsCapturing() const override { return false; }

        std::vector<AudioDevice> EnumerateDevices() const override { return {}; }
        size_t ReadSamples(std::vector<int16_t>&, size_t) override { return 0; }

        AudioCaptureInfo GetInfo() const override
        {
            return {"PortAudio", AudioBackendState::Unavailable, {}, 0, 0, -60.f, 0,
                    "Not compiled -- vcpkg install portaudio and define HAS_PORTAUDIO"};
        }
        std::string GetError() const override { return error_; }

    private:
        std::string error_ = "PortAudio not available";
    };

} // namespace eighty
