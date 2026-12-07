#include <Audio/SDL2AudioCapture.hpp>
#include <SDL.h>
#include <spdlog/spdlog.h>
#include <cmath>
#include <algorithm>
#include <cstring>

namespace eighty
{

    // -----------------------------------------------------------------------
    // Construction / Destruction
    // -----------------------------------------------------------------------

    SDL2AudioCapture::SDL2AudioCapture()
        : ringBuffer_(kRingSize, 0)
    {
    }

    SDL2AudioCapture::~SDL2AudioCapture()
    {
        Stop();
    }

    // -----------------------------------------------------------------------
    // IsAvailable
    // -----------------------------------------------------------------------

    bool SDL2AudioCapture::IsAvailable() const
    {
        if (SDL_WasInit(SDL_INIT_AUDIO) != 0)
            return true;

        // Try to initialise the audio subsystem if it hasn't been already.
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
            return true;

        return false;
    }

    // -----------------------------------------------------------------------
    // EnumerateDevices
    // -----------------------------------------------------------------------

    std::vector<AudioDevice> SDL2AudioCapture::EnumerateDevices() const
    {
        std::vector<AudioDevice> devices;

        // Ensure the audio subsystem is initialised so enumeration works.
        if (SDL_WasInit(SDL_INIT_AUDIO) == 0)
        {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
                return devices;
        }

        const int count = SDL_GetNumAudioDevices(1); // 1 = capture devices
        for (int i = 0; i < count; ++i)
        {
            const char* name = SDL_GetAudioDeviceName(i, 1);
            if (!name)
                continue;

            AudioDevice dev;
            dev.index      = i;
            dev.name       = name;
            dev.isDefault  = (i == 0);
            dev.isLoopback = false;
            dev.sampleRate = 16000;
            dev.channels   = 1;
            devices.push_back(std::move(dev));
        }

        return devices;
    }

    // -----------------------------------------------------------------------
    // OpenDevice (helper: opens a single SDL capture device)
    // -----------------------------------------------------------------------

    bool SDL2AudioCapture::OpenDevice(int deviceIndex)
    {
        const char* deviceName = nullptr;
        if (deviceIndex >= 0)
        {
            deviceName = SDL_GetAudioDeviceName(deviceIndex, 1);
            if (!deviceName)
            {
                error_ = std::string("Invalid capture device index: ") + std::to_string(deviceIndex);
                return false;
            }
        }

        SDL_AudioSpec desired{};
        desired.freq     = sampleRate_;
        desired.format   = AUDIO_S16;
        desired.channels = 1;
        desired.samples  = 1024;
        desired.callback = AudioCallback;
        desired.userdata = this;

        SDL_AudioSpec obtained{};
        uint32_t devId = SDL_OpenAudioDevice(
            deviceName, 1, &desired, &obtained, 0);

        if (devId == 0)
        {
            error_ = std::string("SDL_OpenAudioDevice failed: ") + SDL_GetError();
            return false;
        }

        // Store actual sample rate from first device opened
        if (deviceIds_.empty())
            sampleRate_ = obtained.freq;

        deviceIds_.push_back(devId);

        // Unpause – SDL opens devices in a paused state.
        SDL_PauseAudioDevice(devId, 0);

        return true;
    }

    // -----------------------------------------------------------------------
    // Start
    // -----------------------------------------------------------------------

    bool SDL2AudioCapture::Start(int deviceIndex, int sampleRate)
    {
        if (capturing_)
        {
            error_ = "Already capturing";
            return false;
        }

        // Make sure the audio subsystem is up.
        if (SDL_WasInit(SDL_INIT_AUDIO) == 0)
        {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
            {
                error_ = std::string("SDL_InitSubSystem failed: ") + SDL_GetError();
                return false;
            }
        }

        // SDL2 does not support loopback (output) capture.
        // Check if the requested device index falls outside the range of SDL2 capture
        // devices. This can happen when the user selects a loopback device that was
        // enumerated by a different backend (e.g. WASAPI) and then switches to SDL2.
        if (deviceIndex >= 0)
        {
            const int captureCount = SDL_GetNumAudioDevices(1);
            if (captureCount < 0)
            {
                error_ = std::string("SDL2 failed to enumerate audio devices: ") + SDL_GetError();
                spdlog::error("SDL2AudioCapture: {}", error_);
                return false;
            }
            if (deviceIndex >= captureCount)
            {
                error_ = "SDL2 does not support output/loopback capture (device index "
                         + std::to_string(deviceIndex) + " is out of range; "
                         + std::to_string(captureCount) + " input devices available). "
                         "Use the WASAPI backend for loopback capture.";
                spdlog::warn("SDL2AudioCapture: {}", error_);
                return false;
            }
        }

        sampleRate_ = sampleRate;

        // Reset ring buffer state.
        {
            std::lock_guard<std::mutex> lock(bufferMutex_);
            std::fill(ringBuffer_.begin(), ringBuffer_.end(), int16_t(0));
            writePos_     = 0;
            readPos_      = 0;
            available_    = 0;
            totalSamples_ = 0;
        }

        if (deviceIndex == kCaptureAllDevices)
        {
            // Open ALL capture devices (inputs only -- SDL2 has no loopback support)
            const int count = SDL_GetNumAudioDevices(1);
            if (count <= 0)
            {
                error_ = "No capture devices found";
                return false;
            }

            int opened = 0;
            for (int i = 0; i < count; ++i)
            {
                if (OpenDevice(i))
                    opened++;
            }

            if (opened == 0)
                return false;

            deviceName_ = "All Inputs (" + std::to_string(opened) + " devices)";
        }
        else
        {
            // Open single device
            if (!OpenDevice(deviceIndex))
                return false;

            if (deviceIndex >= 0)
            {
                const char* name = SDL_GetAudioDeviceName(deviceIndex, 1);
                deviceName_ = name ? name : "Capture Device";
            }
            else
            {
                deviceName_ = "Default Capture Device";
            }
        }

        capturing_ = true;
        return true;
    }

    // -----------------------------------------------------------------------
    // Stop
    // -----------------------------------------------------------------------

    void SDL2AudioCapture::Stop()
    {
        for (auto devId : deviceIds_)
        {
            if (devId != 0)
                SDL_CloseAudioDevice(devId);
        }
        deviceIds_.clear();
        capturing_ = false;
    }

    // -----------------------------------------------------------------------
    // IsCapturing
    // -----------------------------------------------------------------------

    bool SDL2AudioCapture::IsCapturing() const
    {
        return capturing_;
    }

    // -----------------------------------------------------------------------
    // AudioCallback (static)
    // -----------------------------------------------------------------------

    void SDL2AudioCapture::AudioCallback(void* userdata, uint8_t* stream, int len)
    {
        auto* self = static_cast<SDL2AudioCapture*>(userdata);
        const auto* samples = reinterpret_cast<const int16_t*>(stream);
        const size_t count  = static_cast<size_t>(len) / sizeof(int16_t);
        self->OnAudioData(samples, count);
    }

    // -----------------------------------------------------------------------
    // OnAudioData
    // -----------------------------------------------------------------------

    void SDL2AudioCapture::OnAudioData(const int16_t* samples, size_t count)
    {
        std::lock_guard<std::mutex> lock(bufferMutex_);

        for (size_t i = 0; i < count; ++i)
        {
            ringBuffer_[writePos_] = samples[i];
            writePos_ = (writePos_ + 1) % kRingSize;

            if (available_ < kRingSize)
            {
                ++available_;
            }
            else
            {
                // Buffer is full – overwrite oldest data, advance read position.
                readPos_ = (readPos_ + 1) % kRingSize;
            }
        }

        totalSamples_ += count;
    }

    // -----------------------------------------------------------------------
    // ReadSamples
    // -----------------------------------------------------------------------

    size_t SDL2AudioCapture::ReadSamples(std::vector<int16_t>& out, size_t maxSamples)
    {
        std::lock_guard<std::mutex> lock(bufferMutex_);

        const size_t toRead = std::min(maxSamples, available_);
        out.resize(toRead);

        for (size_t i = 0; i < toRead; ++i)
        {
            out[i]   = ringBuffer_[readPos_];
            readPos_ = (readPos_ + 1) % kRingSize;
        }

        available_ -= toRead;
        return toRead;
    }

    // -----------------------------------------------------------------------
    // GetInfo
    // -----------------------------------------------------------------------

    AudioCaptureInfo SDL2AudioCapture::GetInfo() const
    {
        AudioCaptureInfo info;
        info.backendName = "SDL2";
        info.deviceName  = deviceName_;
        info.sampleRate  = sampleRate_;
        info.channels    = 1;
        info.samplesRead = totalSamples_;

        if (!error_.empty())
        {
            info.state = AudioBackendState::Error;
            info.error = error_;
        }
        else if (capturing_)
        {
            info.state = AudioBackendState::Capturing;
        }
        else
        {
            info.state = AudioBackendState::Idle;
        }

        // Compute input level in dB from the most recent samples in the ring buffer.
        {
            std::lock_guard<std::mutex> lock(bufferMutex_);

            // Use up to 1600 of the most recent samples (~100 ms at 16 kHz).
            const size_t window = std::min<size_t>(available_, 1600);
            if (window > 0)
            {
                // Walk backwards from writePos_ to get the most recent samples.
                double sumSquares = 0.0;
                size_t pos = (writePos_ + kRingSize - window) % kRingSize;
                for (size_t i = 0; i < window; ++i)
                {
                    const double s = static_cast<double>(ringBuffer_[pos]) / 32768.0;
                    sumSquares += s * s;
                    pos = (pos + 1) % kRingSize;
                }

                const double rms = std::sqrt(sumSquares / static_cast<double>(window));
                if (rms > 0.0)
                    info.levelDb = static_cast<float>(20.0 * std::log10(rms));
                else
                    info.levelDb = -60.f;
            }
            else
            {
                info.levelDb = -60.f;
            }
        }

        return info;
    }

    // -----------------------------------------------------------------------
    // GetError
    // -----------------------------------------------------------------------

    std::string SDL2AudioCapture::GetError() const
    {
        return error_;
    }

} // namespace eighty
