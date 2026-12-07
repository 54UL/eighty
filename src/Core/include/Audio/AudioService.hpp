#pragma once

#include <Audio/IAudioCapture.hpp>
#include <memory>
#include <vector>
#include <string>

namespace eighty
{

    class AudioService
    {
    public:
        AudioService();

        // Backend registration (call before Start)
        void RegisterBackend(std::unique_ptr<IAudioCapture> backend);

        // Backend selection
        bool SetActiveBackend(const std::string& name);
        IAudioCapture* GetActiveBackend() const;
        std::string ActiveBackendName() const;

        // Convenience accessors
        const std::vector<std::unique_ptr<IAudioCapture>>& GetBackends() const { return backends_; }
        std::vector<std::string> AvailableBackendNames() const;

        // Device selection (persisted so SpeechService can start with the right device)
        void SetSelectedDevice(int deviceIndex) { selectedDevice_ = deviceIndex; }
        int  GetSelectedDevice() const { return selectedDevice_; }

        // Delegate to active backend
        bool StartCapture(int deviceIndex = -1, int sampleRate = 16000);
        void StopCapture();
        bool IsCapturing() const;
        std::vector<AudioDevice> EnumerateDevices() const;
        size_t ReadSamples(std::vector<int16_t>& out, size_t maxSamples = 4096);
        AudioCaptureInfo GetInfo() const;

    private:
        std::vector<std::unique_ptr<IAudioCapture>> backends_;
        int activeIndex_ = -1;
        int selectedDevice_ = -1;  // -1=default, -2=all, >=0 specific device
    };

} // namespace eighty
