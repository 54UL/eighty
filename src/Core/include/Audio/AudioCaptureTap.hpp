#pragma once

#include <Audio/IAudioCapture.hpp>
#include <functional>
#include <mutex>
#include <vector>

namespace eighty
{

    // Decorator (tap) that wraps an IAudioCapture backend.
    // Every time ReadSamples is called, it forwards a copy of the
    // captured audio to a registered tap callback (e.g. for network streaming)
    // without modifying the samples returned to the caller.
    //
    // This decouples the streaming layer from the capture backends:
    // the backends don't know about streaming, and CaptureStream doesn't
    // need to call the backend directly.
    class AudioCaptureTap : public IAudioCapture
    {
    public:
        using TapCallback = std::function<void(const int16_t* samples, size_t count)>;

        // Takes ownership of the wrapped backend
        explicit AudioCaptureTap(std::unique_ptr<IAudioCapture> inner)
            : inner_(std::move(inner)) {}

        ~AudioCaptureTap() override = default;

        // Set the tap callback. Pass nullptr to remove.
        void SetTapCallback(TapCallback cb)
        {
            std::lock_guard<std::mutex> lock(tapMutex_);
            tapCallback_ = std::move(cb);
        }

        bool HasTap() const
        {
            std::lock_guard<std::mutex> lock(tapMutex_);
            return tapCallback_ != nullptr;
        }

        // Access the wrapped backend directly (e.g. for identity checks)
        IAudioCapture* GetInner() const { return inner_.get(); }

        // --- IAudioCapture delegation ---

        std::string Name() const override { return inner_->Name(); }
        bool IsAvailable() const override { return inner_->IsAvailable(); }

        bool Start(int deviceIndex = -1, int sampleRate = 16000) override
        {
            return inner_->Start(deviceIndex, sampleRate);
        }

        void Stop() override { inner_->Stop(); }
        bool IsCapturing() const override { return inner_->IsCapturing(); }

        std::vector<AudioDevice> EnumerateDevices() const override
        {
            return inner_->EnumerateDevices();
        }

        size_t ReadSamples(std::vector<int16_t>& out, size_t maxSamples = 4096) override
        {
            size_t read = inner_->ReadSamples(out, maxSamples);

            if (read > 0)
            {
                std::lock_guard<std::mutex> lock(tapMutex_);
                if (tapCallback_)
                    tapCallback_(out.data(), read);
            }

            return read;
        }

        AudioCaptureInfo GetInfo() const override { return inner_->GetInfo(); }
        std::string GetError() const override { return inner_->GetError(); }

    private:
        std::unique_ptr<IAudioCapture> inner_;
        mutable std::mutex tapMutex_;
        TapCallback tapCallback_;
    };

} // namespace eighty
