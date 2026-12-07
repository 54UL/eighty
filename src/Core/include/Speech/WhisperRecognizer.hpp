#pragma once

#include <Speech/ISpeechRecognizer.hpp>
#include <vector>

namespace eighty
{

    // Whisper.cpp speech recognizer.
    // Requires: whisper.cpp library (git submodule or vcpkg)
    //   - Set HAS_WHISPER define and link whisper
    //   - Download a model (e.g. ggml-base.en.bin) to config/models/whisper/
    class WhisperRecognizer : public ISpeechRecognizer
    {
    public:
        WhisperRecognizer();
        ~WhisperRecognizer() override;

        std::string Name() const override { return "Whisper"; }
        bool IsAvailable() const override;

        bool Initialize(const SpeechConfig& config) override;
        void Shutdown() override;

        SpeechResult FeedSamples(const int16_t* samples, size_t count) override;
        SpeechResult Flush() override;
        void Reset() override;

        SpeechRecognizerInfo GetInfo() const override;
        std::string GetError() const override;

    private:
#ifdef HAS_WHISPER
        void* ctx_ = nullptr;  // whisper_context*
#endif
        SpeechEngineState state_ = SpeechEngineState::Uninitialized;
        std::string modelPath_;
        std::string error_;

        // Whisper works on accumulated audio, not streaming
        std::vector<float> audioBuffer_;
        int sampleRate_ = 16000;
    };

} // namespace eighty
