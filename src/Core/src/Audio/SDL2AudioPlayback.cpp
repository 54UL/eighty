#include <Audio/SDL2AudioPlayback.hpp>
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

    SDL2AudioPlayback::SDL2AudioPlayback()
        : ringBuffer_(kRingSize, 0)
    {
    }

    SDL2AudioPlayback::~SDL2AudioPlayback()
    {
        Stop();
    }

    // -----------------------------------------------------------------------
    // IsAvailable
    // -----------------------------------------------------------------------

    bool SDL2AudioPlayback::IsAvailable() const
    {
        if (SDL_WasInit(SDL_INIT_AUDIO) != 0)
            return true;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
            return true;
        return false;
    }

    // -----------------------------------------------------------------------
    // EnumerateDevices (output devices)
    // -----------------------------------------------------------------------

    std::vector<AudioDevice> SDL2AudioPlayback::EnumerateDevices() const
    {
        std::vector<AudioDevice> devices;

        if (SDL_WasInit(SDL_INIT_AUDIO) == 0)
        {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
                return devices;
        }

        const int count = SDL_GetNumAudioDevices(0); // 0 = output devices
        for (int i = 0; i < count; ++i)
        {
            const char* name = SDL_GetAudioDeviceName(i, 0);
            if (!name) continue;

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
    // Start
    // -----------------------------------------------------------------------

    bool SDL2AudioPlayback::Start(int deviceIndex, int sampleRate, int channels)
    {
        if (playing_)
        {
            error_ = "Already playing";
            return false;
        }

        if (SDL_WasInit(SDL_INIT_AUDIO) == 0)
        {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
            {
                error_ = std::string("SDL_InitSubSystem failed: ") + SDL_GetError();
                return false;
            }
        }

        sampleRate_ = sampleRate;
        channels_   = channels;

        // Reset ring buffer
        {
            std::lock_guard<std::mutex> lock(bufferMutex_);
            std::fill(ringBuffer_.begin(), ringBuffer_.end(), int16_t(0));
            writePos_     = 0;
            readPos_      = 0;
            available_    = 0;
            totalSamples_ = 0;
        }

        const char* deviceName = nullptr;
        if (deviceIndex >= 0)
        {
            deviceName = SDL_GetAudioDeviceName(deviceIndex, 0);
            if (!deviceName)
            {
                error_ = "Invalid output device index: " + std::to_string(deviceIndex);
                return false;
            }
        }

        SDL_AudioSpec desired{};
        desired.freq     = sampleRate_;
        desired.format   = AUDIO_S16;
        desired.channels = static_cast<uint8_t>(channels_);
        desired.samples  = 1024;
        desired.callback = AudioCallback;
        desired.userdata = this;

        SDL_AudioSpec obtained{};
        deviceId_ = SDL_OpenAudioDevice(
            deviceName, 0, &desired, &obtained, 0);  // 0 = output

        if (deviceId_ == 0)
        {
            error_ = std::string("SDL_OpenAudioDevice (output) failed: ") + SDL_GetError();
            return false;
        }

        sampleRate_ = obtained.freq;
        channels_   = obtained.channels;

        if (deviceIndex >= 0)
        {
            deviceName_ = deviceName ? deviceName : "Output Device";
        }
        else
        {
            deviceName_ = "Default Output Device";
        }

        // Unpause
        SDL_PauseAudioDevice(deviceId_, 0);
        playing_ = true;

        spdlog::info("[SDL2AudioPlayback] Started (device='{}', rate={}, ch={})",
                     deviceName_, sampleRate_, channels_);
        return true;
    }

    // -----------------------------------------------------------------------
    // Stop
    // -----------------------------------------------------------------------

    void SDL2AudioPlayback::Stop()
    {
        if (deviceId_ != 0)
        {
            SDL_CloseAudioDevice(deviceId_);
            deviceId_ = 0;
        }
        playing_ = false;
    }

    bool SDL2AudioPlayback::IsPlaying() const
    {
        return playing_;
    }

    // -----------------------------------------------------------------------
    // AudioCallback (static) — SDL calls this when it needs output data
    // -----------------------------------------------------------------------

    void SDL2AudioPlayback::AudioCallback(void* userdata, uint8_t* stream, int len)
    {
        auto* self = static_cast<SDL2AudioPlayback*>(userdata);
        auto* dst  = reinterpret_cast<int16_t*>(stream);
        size_t sampleCount = static_cast<size_t>(len) / sizeof(int16_t);
        self->OnNeedData(dst, sampleCount);
    }

    // -----------------------------------------------------------------------
    // OnNeedData — fills SDL's output buffer from our ring buffer
    // -----------------------------------------------------------------------

    void SDL2AudioPlayback::OnNeedData(int16_t* dst, size_t sampleCount)
    {
        float vol = volume_.load();
        std::lock_guard<std::mutex> lock(bufferMutex_);

        size_t toRead = std::min(sampleCount, available_);

        for (size_t i = 0; i < toRead; ++i)
        {
            float s = static_cast<float>(ringBuffer_[readPos_]) * vol;
            // Clamp to int16 range
            if (s > 32767.f) s = 32767.f;
            if (s < -32768.f) s = -32768.f;
            dst[i] = static_cast<int16_t>(s);
            readPos_ = (readPos_ + 1) % kRingSize;
        }

        available_ -= toRead;

        // Fill remainder with silence
        if (toRead < sampleCount)
            std::memset(dst + toRead, 0, (sampleCount - toRead) * sizeof(int16_t));
    }

    // -----------------------------------------------------------------------
    // WriteSamples — push PCM into the ring buffer for playback
    // -----------------------------------------------------------------------

    size_t SDL2AudioPlayback::WriteSamples(const int16_t* samples, size_t count)
    {
        if (!playing_ || !samples || count == 0) return 0;

        std::lock_guard<std::mutex> lock(bufferMutex_);

        size_t written = 0;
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
                // Buffer full — drop oldest
                readPos_ = (readPos_ + 1) % kRingSize;
            }
            ++written;
        }

        totalSamples_ += written;
        return written;
    }

    // -----------------------------------------------------------------------
    // Volume
    // -----------------------------------------------------------------------

    void SDL2AudioPlayback::SetVolume(float volume)
    {
        volume_ = std::max(0.f, std::min(1.f, volume));
    }

    float SDL2AudioPlayback::GetVolume() const
    {
        return volume_.load();
    }

    // -----------------------------------------------------------------------
    // GetInfo
    // -----------------------------------------------------------------------

    AudioPlaybackInfo SDL2AudioPlayback::GetInfo() const
    {
        AudioPlaybackInfo info;
        info.backendName    = "SDL2";
        info.deviceName     = deviceName_;
        info.sampleRate     = sampleRate_;
        info.channels       = channels_;
        info.samplesWritten = totalSamples_;

        if (!error_.empty())
        {
            info.state = AudioPlaybackState::Error;
            info.error = error_;
        }
        else if (playing_)
        {
            info.state = AudioPlaybackState::Playing;
        }
        else
        {
            info.state = AudioPlaybackState::Idle;
        }

        // Compute output level from recent buffer content
        {
            std::lock_guard<std::mutex> lock(bufferMutex_);
            const size_t window = std::min<size_t>(available_, 1600);
            if (window > 0)
            {
                double sumSquares = 0.0;
                size_t pos = (writePos_ + kRingSize - window) % kRingSize;
                for (size_t i = 0; i < window; ++i)
                {
                    const double s = static_cast<double>(ringBuffer_[pos]) / 32768.0;
                    sumSquares += s * s;
                    pos = (pos + 1) % kRingSize;
                }
                const double rms = std::sqrt(sumSquares / static_cast<double>(window));
                info.levelDb = rms > 0.0 ? static_cast<float>(20.0 * std::log10(rms)) : -60.f;
            }
            else
            {
                info.levelDb = -60.f;
            }
        }

        return info;
    }

    std::string SDL2AudioPlayback::GetError() const
    {
        return error_;
    }

    size_t SDL2AudioPlayback::GetBufferedSampleCount() const
    {
        std::lock_guard<std::mutex> lock(bufferMutex_);
        return available_;
    }

} // namespace eighty
