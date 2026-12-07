#include <Audio/AudioService.hpp>
#include <spdlog/spdlog.h>

namespace eighty
{

    AudioService::AudioService() = default;

    void AudioService::RegisterBackend(std::unique_ptr<IAudioCapture> backend)
    {
        if (!backend) return;
        spdlog::info("[AudioService] Registered backend '{}' (available={})",
                     backend->Name(), backend->IsAvailable());
        backends_.push_back(std::move(backend));

        // Auto-select the first available backend
        if (activeIndex_ < 0)
        {
            for (int i = 0; i < (int)backends_.size(); ++i)
            {
                if (backends_[i]->IsAvailable())
                {
                    activeIndex_ = i;
                    spdlog::info("[AudioService] Auto-selected backend '{}'", backends_[i]->Name());
                    break;
                }
            }
        }
    }

    bool AudioService::SetActiveBackend(const std::string& name)
    {
        for (int i = 0; i < (int)backends_.size(); ++i)
        {
            if (backends_[i]->Name() == name)
            {
                if (!backends_[i]->IsAvailable())
                {
                    spdlog::warn("[AudioService] Backend '{}' is not available", name);
                    return false;
                }
                // Stop current capture if switching
                if (activeIndex_ >= 0 && activeIndex_ != i && backends_[activeIndex_]->IsCapturing())
                    backends_[activeIndex_]->Stop();
                activeIndex_ = i;
                spdlog::info("[AudioService] Switched to backend '{}'", name);
                return true;
            }
        }
        spdlog::warn("[AudioService] Backend '{}' not found", name);
        return false;
    }

    IAudioCapture* AudioService::GetActiveBackend() const
    {
        if (activeIndex_ >= 0 && activeIndex_ < (int)backends_.size())
            return backends_[activeIndex_].get();
        return nullptr;
    }

    std::string AudioService::ActiveBackendName() const
    {
        auto* b = GetActiveBackend();
        return b ? b->Name() : "(none)";
    }

    std::vector<std::string> AudioService::AvailableBackendNames() const
    {
        std::vector<std::string> names;
        for (auto& b : backends_)
            if (b->IsAvailable())
                names.push_back(b->Name());
        return names;
    }

    // -----------------------------------------------------------------------
    // StartCapture
    //
    // Validates device selection against the active backend's capabilities.
    // Key invariant: loopback (output) devices are only supported by backends
    // that enumerate them (currently WASAPI on Windows). If the user selected
    // a loopback device or "All Devices" and the active backend doesn't
    // enumerate loopback devices, we gracefully degrade.
    // -----------------------------------------------------------------------

    bool AudioService::StartCapture(int deviceIndex, int sampleRate)
    {
        auto* b = GetActiveBackend();
        if (!b)
        {
            spdlog::error("[AudioService] No active backend");
            return false;
        }

        // Use stored device selection if caller didn't specify one
        int dev = (deviceIndex == -1) ? selectedDevice_ : deviceIndex;

        // Validate that the selected device index makes sense for the active backend.
        // The device index namespace comes from the backend that enumerated it.
        // If the user selected a specific device (dev >= 0), verify it exists in
        // the active backend's device list to avoid passing WASAPI indices to SDL2
        // or vice-versa.
        if (dev >= 0)
        {
            auto devices = b->EnumerateDevices();
            bool found = false;
            bool isLoopback = false;
            for (auto& d : devices)
            {
                if (d.index == dev)
                {
                    found = true;
                    isLoopback = d.isLoopback;
                    break;
                }
            }

            if (!found)
            {
                // The selected device index is not in this backend's list.
                // This typically happens when switching from WASAPI (which lists
                // loopback outputs at higher indices) to SDL2 (which only lists
                // input devices). Fall back to the default device.
                spdlog::warn("[AudioService] Device index {} not found in '{}' backend "
                             "(device may belong to a different backend). "
                             "Falling back to default device.",
                             dev, b->Name());
                dev = -1;
            }
            else if (isLoopback)
            {
                spdlog::info("[AudioService] Starting loopback capture on device {} via '{}'",
                             dev, b->Name());
            }
        }

        return b->Start(dev, sampleRate);
    }

    void AudioService::StopCapture()
    {
        auto* b = GetActiveBackend();
        if (b) b->Stop();
    }

    bool AudioService::IsCapturing() const
    {
        auto* b = GetActiveBackend();
        return b && b->IsCapturing();
    }

    std::vector<AudioDevice> AudioService::EnumerateDevices() const
    {
        auto* b = GetActiveBackend();
        return b ? b->EnumerateDevices() : std::vector<AudioDevice>{};
    }

    size_t AudioService::ReadSamples(std::vector<int16_t>& out, size_t maxSamples)
    {
        auto* b = GetActiveBackend();
        return b ? b->ReadSamples(out, maxSamples) : 0;
    }

    AudioCaptureInfo AudioService::GetInfo() const
    {
        auto* b = GetActiveBackend();
        if (b) return b->GetInfo();
        return {"(none)", AudioBackendState::Idle};
    }

} // namespace eighty
