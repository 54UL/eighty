#include <Speech/VoskRecognizer.hpp>
#include <filesystem>
#include <spdlog/spdlog.h>

#ifdef HAS_VOSK

#include <vosk_api.h>
#include <nlohmann/json.hpp>

namespace eighty
{

    VoskRecognizer::VoskRecognizer() = default;

    VoskRecognizer::~VoskRecognizer()
    {
        Shutdown();
    }

    bool VoskRecognizer::IsAvailable() const
    {
        return true;
    }

    bool VoskRecognizer::Initialize(const SpeechConfig& config)
    {
        if (state_ == SpeechEngineState::Ready)
        {
            spdlog::warn("VoskRecognizer::Initialize called while already initialized");
            Shutdown();
        }

        // Vosk's Windows file readers expect forward slashes throughout the model path.
        std::error_code pathError;
        const auto absolutePath = std::filesystem::absolute(config.modelPath, pathError);
        if (pathError)
        {
            error_ = "Could not resolve Vosk model path: " + pathError.message();
            spdlog::error("VoskRecognizer: {}", error_);
            return false;
        }
        modelPath_ = absolutePath.generic_string();

        spdlog::info("VoskRecognizer: loading model from '{}'", modelPath_);

        auto* voskModel = vosk_model_new(modelPath_.c_str());
        if (!voskModel)
        {
            error_ = "Failed to load Vosk model from: " + modelPath_;
            state_ = SpeechEngineState::Error;
            spdlog::error("VoskRecognizer: {}", error_);
            return false;
        }
        model_ = static_cast<void*>(voskModel);

        auto* voskRec = vosk_recognizer_new(voskModel, static_cast<float>(config.sampleRate));
        if (!voskRec)
        {
            error_ = "Failed to create Vosk recognizer";
            state_ = SpeechEngineState::Error;
            spdlog::error("VoskRecognizer: {}", error_);
            vosk_model_free(voskModel);
            model_ = nullptr;
            return false;
        }
        recognizer_ = static_cast<void*>(voskRec);

        state_ = SpeechEngineState::Ready;
        error_.clear();
        spdlog::info("VoskRecognizer: initialized successfully (sampleRate={})", config.sampleRate);
        return true;
    }

    SpeechResult VoskRecognizer::FeedSamples(const int16_t* samples, size_t count)
    {
        SpeechResult result;

        if (state_ != SpeechEngineState::Ready && state_ != SpeechEngineState::Processing)
        {
            result.ok = false;
            result.error = "VoskRecognizer not in a valid state to accept samples";
            return result;
        }

        state_ = SpeechEngineState::Processing;

        auto* rec = static_cast<::VoskRecognizer*>(recognizer_);
        int complete = vosk_recognizer_accept_waveform_s(rec, samples, static_cast<int>(count));

        if (complete == 1)
        {
            // Full result available
            const char* jsonStr = vosk_recognizer_result(rec);
            try
            {
                auto j = nlohmann::json::parse(jsonStr);
                result.text = j.value("text", "");
                result.isFinal = true;
            }
            catch (const nlohmann::json::exception& e)
            {
                spdlog::warn("VoskRecognizer: failed to parse result JSON: {}", e.what());
                result.text = "";
                result.isFinal = true;
            }
        }
        else
        {
            // Partial result
            const char* jsonStr = vosk_recognizer_partial_result(rec);
            try
            {
                auto j = nlohmann::json::parse(jsonStr);
                result.text = j.value("partial", "");
                result.isFinal = false;
            }
            catch (const nlohmann::json::exception& e)
            {
                spdlog::warn("VoskRecognizer: failed to parse partial JSON: {}", e.what());
                result.text = "";
                result.isFinal = false;
            }
        }

        return result;
    }

    SpeechResult VoskRecognizer::Flush()
    {
        SpeechResult result;

        if (state_ != SpeechEngineState::Ready && state_ != SpeechEngineState::Processing)
        {
            result.ok = false;
            result.error = "VoskRecognizer not in a valid state to flush";
            return result;
        }

        auto* rec = static_cast<::VoskRecognizer*>(recognizer_);
        const char* jsonStr = vosk_recognizer_final_result(rec);

        try
        {
            auto j = nlohmann::json::parse(jsonStr);
            result.text = j.value("text", "");
            result.isFinal = true;
        }
        catch (const nlohmann::json::exception& e)
        {
            spdlog::warn("VoskRecognizer: failed to parse final result JSON: {}", e.what());
            result.text = "";
            result.isFinal = true;
        }

        state_ = SpeechEngineState::Ready;
        return result;
    }

    void VoskRecognizer::Reset()
    {
        if (recognizer_)
        {
            auto* rec = static_cast<::VoskRecognizer*>(recognizer_);
            vosk_recognizer_reset(rec);
            spdlog::debug("VoskRecognizer: reset");
        }
        state_ = SpeechEngineState::Ready;
    }

    void VoskRecognizer::Shutdown()
    {
        if (recognizer_)
        {
            vosk_recognizer_free(static_cast<::VoskRecognizer*>(recognizer_));
            recognizer_ = nullptr;
            spdlog::debug("VoskRecognizer: recognizer freed");
        }
        if (model_)
        {
            vosk_model_free(static_cast<VoskModel*>(model_));
            model_ = nullptr;
            spdlog::debug("VoskRecognizer: model freed");
        }
        state_ = SpeechEngineState::Uninitialized;
        error_.clear();
    }

    SpeechRecognizerInfo VoskRecognizer::GetInfo() const
    {
        SpeechRecognizerInfo info;
        info.engineName = "Vosk";
        info.state = state_;
        info.modelName = modelPath_;
        info.error = error_;
        return info;
    }

    std::string VoskRecognizer::GetError() const
    {
        return error_;
    }

} // namespace eighty

#else // !HAS_VOSK

namespace eighty
{

    VoskRecognizer::VoskRecognizer() = default;

    VoskRecognizer::~VoskRecognizer()
    {
        Shutdown();
    }

    bool VoskRecognizer::IsAvailable() const
    {
        return false;
    }

    bool VoskRecognizer::Initialize(const SpeechConfig& /*config*/)
    {
        error_ = "Vosk library not available";
        state_ = SpeechEngineState::Unavailable;
        spdlog::warn("VoskRecognizer::Initialize called but HAS_VOSK is not defined");
        return false;
    }

    SpeechResult VoskRecognizer::FeedSamples(const int16_t* /*samples*/, size_t /*count*/)
    {
        SpeechResult result;
        result.ok = false;
        result.error = "Vosk library not available";
        return result;
    }

    SpeechResult VoskRecognizer::Flush()
    {
        SpeechResult result;
        result.ok = false;
        result.error = "Vosk library not available";
        return result;
    }

    void VoskRecognizer::Reset()
    {
        // No-op when Vosk is not available
    }

    void VoskRecognizer::Shutdown()
    {
        state_ = SpeechEngineState::Unavailable;
    }

    SpeechRecognizerInfo VoskRecognizer::GetInfo() const
    {
        SpeechRecognizerInfo info;
        info.engineName = "Vosk";
        info.state = SpeechEngineState::Unavailable;
        info.error = "Vosk not compiled — download libvosk and define HAS_VOSK";
        return info;
    }

    std::string VoskRecognizer::GetError() const
    {
        return "Vosk library not available";
    }

} // namespace eighty

#endif // HAS_VOSK
