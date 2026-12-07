#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace eighty
{

    struct SpeechConfig
    {
        std::string modelPath;      // path to model directory/file
        std::string language = "en";
        int         sampleRate = 16000;
    };

    enum class SpeechEngineState
    {
        Uninitialized,
        Ready,
        Processing,
        Error,
        Unavailable
    };

    struct SpeechResult
    {
        std::string text;
        bool        isFinal   = false;   // true = complete utterance, false = partial
        bool        ok        = true;
        std::string error;
        float       confidence = 0.f;
    };

    struct SpeechRecognizerInfo
    {
        std::string        engineName;
        SpeechEngineState  state = SpeechEngineState::Uninitialized;
        std::string        modelName;
        std::string        language;
        std::string        error;
    };

    class ISpeechRecognizer
    {
    public:
        virtual ~ISpeechRecognizer() = default;

        // Identity
        virtual std::string Name() const = 0;
        virtual bool IsAvailable() const = 0;

        // Lifecycle
        virtual bool Initialize(const SpeechConfig& config) = 0;
        virtual void Shutdown() = 0;

        // Feed audio samples (16-bit signed PCM, mono, at config.sampleRate).
        // Returns a result; check isFinal to know if the utterance is complete.
        virtual SpeechResult FeedSamples(const int16_t* samples, size_t count) = 0;

        // Flush any buffered audio and get final result
        virtual SpeechResult Flush() = 0;

        // Reset state for next utterance
        virtual void Reset() = 0;

        // Status
        virtual SpeechRecognizerInfo GetInfo() const = 0;
        virtual std::string GetError() const = 0;
    };

} // namespace eighty
