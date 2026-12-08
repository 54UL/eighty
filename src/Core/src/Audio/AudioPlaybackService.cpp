#include <Audio/AudioPlaybackService.hpp>
#include <spdlog/spdlog.h>

namespace eighty
{

    AudioPlaybackService::AudioPlaybackService() = default;

    void AudioPlaybackService::RegisterBackend(std::unique_ptr<IAudioPlayback> backend)
    {
        if (!backend) return;
        spdlog::info("[AudioPlaybackService] Registered backend '{}' (available={})",
                     backend->Name(), backend->IsAvailable());
        backends_.push_back(std::move(backend));

        // Auto-select first available backend
        if (activeIndex_ < 0)
        {
            for (int i = 0; i < static_cast<int>(backends_.size()); ++i)
            {
                if (backends_[i]->IsAvailable())
                {
                    activeIndex_ = i;
                    spdlog::info("[AudioPlaybackService] Auto-selected backend '{}'", backends_[i]->Name());
                    break;
                }
            }
        }
    }

    bool AudioPlaybackService::SetActiveBackend(const std::string& name)
    {
        for (int i = 0; i < static_cast<int>(backends_.size()); ++i)
        {
            if (backends_[i]->Name() == name)
            {
                if (!backends_[i]->IsAvailable())
                {
                    spdlog::warn("[AudioPlaybackService] Backend '{}' is not available", name);
                    return false;
                }
                if (activeIndex_ >= 0 && activeIndex_ != i && backends_[activeIndex_]->IsPlaying())
                    backends_[activeIndex_]->Stop();
                activeIndex_ = i;
                spdlog::info("[AudioPlaybackService] Switched to backend '{}'", name);
                return true;
            }
        }
        spdlog::warn("[AudioPlaybackService] Backend '{}' not found", name);
        return false;
    }

    IAudioPlayback* AudioPlaybackService::GetActiveBackend() const
    {
        if (activeIndex_ >= 0 && activeIndex_ < static_cast<int>(backends_.size()))
            return backends_[activeIndex_].get();
        return nullptr;
    }

    std::string AudioPlaybackService::ActiveBackendName() const
    {
        auto* b = GetActiveBackend();
        return b ? b->Name() : "(none)";
    }

    std::vector<std::string> AudioPlaybackService::AvailableBackendNames() const
    {
        std::vector<std::string> names;
        for (auto& b : backends_)
            if (b->IsAvailable())
                names.push_back(b->Name());
        return names;
    }

    bool AudioPlaybackService::StartPlayback(int deviceIndex, int sampleRate, int channels)
    {
        auto* b = GetActiveBackend();
        if (!b)
        {
            spdlog::error("[AudioPlaybackService] No active backend");
            return false;
        }

        int dev = (deviceIndex == -1) ? selectedDevice_ : deviceIndex;

        // Validate device index against active backend
        if (dev >= 0)
        {
            auto devices = b->EnumerateDevices();
            bool found = false;
            for (auto& d : devices)
            {
                if (d.index == dev) { found = true; break; }
            }
            if (!found)
            {
                spdlog::warn("[AudioPlaybackService] Device index {} not in '{}'. Falling back to default.",
                             dev, b->Name());
                dev = -1;
            }
        }

        return b->Start(dev, sampleRate, channels);
    }

    void AudioPlaybackService::StopPlayback()
    {
        auto* b = GetActiveBackend();
        if (b) b->Stop();
    }

    bool AudioPlaybackService::IsPlaying() const
    {
        auto* b = GetActiveBackend();
        return b && b->IsPlaying();
    }

    std::vector<AudioDevice> AudioPlaybackService::EnumerateDevices() const
    {
        auto* b = GetActiveBackend();
        return b ? b->EnumerateDevices() : std::vector<AudioDevice>{};
    }

    size_t AudioPlaybackService::WriteSamples(const int16_t* samples, size_t count)
    {
        auto* b = GetActiveBackend();
        return b ? b->WriteSamples(samples, count) : 0;
    }

    AudioPlaybackInfo AudioPlaybackService::GetInfo() const
    {
        auto* b = GetActiveBackend();
        if (b) return b->GetInfo();
        return {"(none)", AudioPlaybackState::Idle};
    }

    void AudioPlaybackService::SetVolume(float volume)
    {
        auto* b = GetActiveBackend();
        if (b) b->SetVolume(volume);
    }

    float AudioPlaybackService::GetVolume() const
    {
        auto* b = GetActiveBackend();
        return b ? b->GetVolume() : 0.f;
    }

} // namespace eighty
