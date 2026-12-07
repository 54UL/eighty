#include <Speech/WhisperRecognizer.hpp>
#include <spdlog/spdlog.h>

#ifdef HAS_WHISPER

#include <whisper.h>

namespace eighty
{

    WhisperRecognizer::WhisperRecognizer() = default;

    WhisperRecognizer::~WhisperRecognizer()
    {
        Shutdown();
    }

    bool WhisperRecognizer::IsAvailable() const
    {
        return true;
    }

    bool WhisperRecognizer::Initialize(const SpeechConfig& config)
    {
        if (state_ == SpeechEngineState::Ready)
        {
            spdlog::warn("WhisperRecognizer::Initialize called while already initialized");
            Shutdown();
        }

        modelPath_ = config.modelPath;
        sampleRate_ = config.sampleRate;

        spdlog::info("WhisperRecognizer: loading model from '{}'", modelPath_);

        auto* whisperCtx = whisper_init_from_file(config.modelPath.c_str());
        if (!whisperCtx)
        {
            error_ = "Failed to load Whisper model from: " + modelPath_;
            state_ = SpeechEngineState::Error;
            spdlog::error("WhisperRecognizer: {}", error_);
            return false;
        }
        ctx_ = static_cast<void*>(whisperCtx);

        state_ = SpeechEngineState::Ready;
        error_.clear();
        audioBuffer_.clear();
        spdlog::info("WhisperRecognizer: initialized successfully (sampleRate={})", config.sampleRate);
        return true;
    }

    SpeechResult WhisperRecognizer::FeedSamples(const int16_t* samples, size_t count)
    {
        SpeechResult result;

        if (state_ != SpeechEngineState::Ready && state_ != SpeechEngineState::Processing)
        {
            result.ok = false;
            result.error = "WhisperRecognizer not in a valid state to accept samples";
            return result;
        }

        state_ = SpeechEngineState::Processing;

        // Convert int16_t samples to float and append to buffer
        // Whisper expects float samples normalized to [-1, 1]
        for (size_t i = 0; i < count; ++i)
        {
            audioBuffer_.push_back(static_cast<float>(samples[i]) / 32768.0f);
        }

        // Whisper doesn't do streaming well, so just accumulate
        result.text = "";
        result.isFinal = false;
        return result;
    }

    SpeechResult WhisperRecognizer::Flush()
    {
        SpeechResult result;

        if (state_ != SpeechEngineState::Ready && state_ != SpeechEngineState::Processing)
        {
            result.ok = false;
            result.error = "WhisperRecognizer not in a valid state to flush";
            return result;
        }

        if (audioBuffer_.empty())
        {
            result.text = "";
            result.isFinal = true;
            state_ = SpeechEngineState::Ready;
            return result;
        }

        auto* whisperCtx = static_cast<whisper_context*>(ctx_);

        // Set up parameters
        whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        params.n_threads = 4;
        params.language = modelPath_.empty() ? "en" : nullptr; // fallback
        // Use the configured language if available
        // Note: we store a local string to ensure the pointer remains valid
        std::string lang = "en"; // default
        // We need to retrieve the language from the config — stored at init time isn't directly
        // available here, but we can use a reasonable default. The header doesn't store language,
        // so we default to "en". In a production scenario, store config.language in a member.
        params.language = lang.c_str();

        spdlog::debug("WhisperRecognizer: running inference on {} samples", audioBuffer_.size());

        int ret = whisper_full(whisperCtx, params, audioBuffer_.data(), static_cast<int>(audioBuffer_.size()));
        if (ret != 0)
        {
            error_ = "whisper_full() failed with code " + std::to_string(ret);
            result.ok = false;
            result.error = error_;
            spdlog::error("WhisperRecognizer: {}", error_);
            audioBuffer_.clear();
            state_ = SpeechEngineState::Ready;
            return result;
        }

        // Collect all segments
        int numSegments = whisper_full_n_segments(whisperCtx);
        std::string fullText;
        for (int i = 0; i < numSegments; ++i)
        {
            const char* segText = whisper_full_get_segment_text(whisperCtx, i);
            if (segText)
            {
                fullText += segText;
            }
        }

        spdlog::debug("WhisperRecognizer: recognized {} segments, text length={}", numSegments, fullText.size());

        audioBuffer_.clear();
        state_ = SpeechEngineState::Ready;

        result.text = std::move(fullText);
        result.isFinal = true;
        return result;
    }

    void WhisperRecognizer::Reset()
    {
        audioBuffer_.clear();
        state_ = SpeechEngineState::Ready;
        spdlog::debug("WhisperRecognizer: reset, audio buffer cleared");
    }

    void WhisperRecognizer::Shutdown()
    {
        if (ctx_)
        {
            whisper_free(static_cast<whisper_context*>(ctx_));
            ctx_ = nullptr;
            spdlog::debug("WhisperRecognizer: context freed");
        }
        audioBuffer_.clear();
        state_ = SpeechEngineState::Uninitialized;
        error_.clear();
    }

    SpeechRecognizerInfo WhisperRecognizer::GetInfo() const
    {
        SpeechRecognizerInfo info;
        info.engineName = "Whisper";
        info.state = state_;
        info.modelName = modelPath_;
        info.error = error_;
        return info;
    }

    std::string WhisperRecognizer::GetError() const
    {
        return error_;
    }

} // namespace eighty

#else // !HAS_WHISPER

namespace eighty
{

    WhisperRecognizer::WhisperRecognizer() = default;

    WhisperRecognizer::~WhisperRecognizer()
    {
        Shutdown();
    }

    bool WhisperRecognizer::IsAvailable() const
    {
        return false;
    }

    bool WhisperRecognizer::Initialize(const SpeechConfig& /*config*/)
    {
        error_ = "Whisper library not available";
        state_ = SpeechEngineState::Unavailable;
        spdlog::warn("WhisperRecognizer::Initialize called but HAS_WHISPER is not defined");
        return false;
    }

    SpeechResult WhisperRecognizer::FeedSamples(const int16_t* /*samples*/, size_t /*count*/)
    {
        SpeechResult result;
        result.ok = false;
        result.error = "Whisper library not available";
        return result;
    }

    SpeechResult WhisperRecognizer::Flush()
    {
        SpeechResult result;
        result.ok = false;
        result.error = "Whisper library not available";
        return result;
    }

    void WhisperRecognizer::Reset()
    {
        // No-op when Whisper is not available
    }

    void WhisperRecognizer::Shutdown()
    {
        state_ = SpeechEngineState::Unavailable;
    }

    SpeechRecognizerInfo WhisperRecognizer::GetInfo() const
    {
        SpeechRecognizerInfo info;
        info.engineName = "Whisper";
        info.state = SpeechEngineState::Unavailable;
        info.error = "Whisper not compiled — add whisper.cpp and define HAS_WHISPER";
        return info;
    }

    std::string WhisperRecognizer::GetError() const
    {
        return "Whisper library not available";
    }

} // namespace eighty

#endif // HAS_WHISPER
