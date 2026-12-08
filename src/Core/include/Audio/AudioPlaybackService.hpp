#pragma once

#include <Audio/IAudioPlayback.hpp>
#include <memory>
#include <vector>
#include <string>

namespace eighty
{

    class AudioPlaybackService
    {
    public:
        AudioPlaybackService();

        // Backend registration (call before Start)
        void RegisterBackend(std::unique_ptr<IAudioPlayback> backend);

        // Backend selection
        bool SetActiveBackend(const std::string& name);
        IAudioPlayback* GetActiveBackend() const;
        std::string ActiveBackendName() const;

        const std::vector<std::unique_ptr<IAudioPlayback>>& GetBackends() const { return backends_; }
        std::vector<std::string> AvailableBackendNames() const;

        // Device selection (persisted)
        void SetSelectedDevice(int deviceIndex) { selectedDevice_ = deviceIndex; }
        int  GetSelectedDevice() const { return selectedDevice_; }

        // Delegate to active backend
        bool StartPlayback(int deviceIndex = -1, int sampleRate = 16000, int channels = 1);
        void StopPlayback();
        bool IsPlaying() const;
        std::vector<AudioDevice> EnumerateDevices() const;
        size_t WriteSamples(const int16_t* samples, size_t count);
        AudioPlaybackInfo GetInfo() const;

        // Volume control
        void  SetVolume(float volume);
        float GetVolume() const;

    private:
        std::vector<std::unique_ptr<IAudioPlayback>> backends_;
        int activeIndex_    = -1;
        int selectedDevice_ = -1;
    };

} // namespace eighty
