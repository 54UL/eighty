#pragma once

#include <string>
#include <cstdint>

namespace eighty
{

    struct AudioDevice
    {
        int         index = -1;
        std::string name;
        bool        isDefault   = false;
        bool        isLoopback  = false;   // system audio capture (WASAPI only)
        int         sampleRate  = 0;
        int         channels    = 0;
    };

    enum class AudioBackendState
    {
        Idle,
        Capturing,
        Error,
        Unavailable
    };

    struct AudioCaptureInfo
    {
        std::string        backendName;
        AudioBackendState  state       = AudioBackendState::Idle;
        std::string        deviceName;
        int                sampleRate  = 0;
        int                channels    = 0;
        float              levelDb     = -60.f;   // current input level in dB
        uint64_t           samplesRead = 0;
        std::string        error;
    };

} // namespace eighty
