#pragma once

#include <cstdint>
#include <vector>

#ifdef HAS_OPUS
#include <opus/opus.h>
#endif

namespace eighty
{

    // ================================================================
    // Opus Audio Encoder
    // Encodes PCM 16-bit samples into Opus compressed frames.
    // Output: concatenated [frameLen:2][opusData:N] entries.
    // ================================================================

    class OpusAudioEncoder
    {
    public:
        OpusAudioEncoder() = default;
        ~OpusAudioEncoder() { Release(); }

        OpusAudioEncoder(const OpusAudioEncoder&) = delete;
        OpusAudioEncoder& operator=(const OpusAudioEncoder&) = delete;

        bool Init(int sampleRate = 16000, int channels = 1, int bitrate = 32000);

        // Encode PCM samples. Splits into 20ms Opus frames.
        // Returns length-prefixed Opus frames: [len:2][data:N]...
        std::vector<uint8_t> Encode(const int16_t* pcm, int sampleCount);

        void SetBitrate(int bitrate);
        void Release();
        bool IsInitialized() const { return initialized_; }

    private:
#ifdef HAS_OPUS
        OpusEncoder* encoder_ = nullptr;
#endif
        int sampleRate_ = 16000;
        int channels_ = 1;
        int frameSamples_ = 320;  // 20ms at 16kHz
        bool initialized_ = false;
    };

    // ================================================================
    // Opus Audio Decoder
    // Decodes length-prefixed Opus frames back to PCM 16-bit samples.
    // ================================================================

    class OpusAudioDecoder
    {
    public:
        OpusAudioDecoder() = default;
        ~OpusAudioDecoder() { Release(); }

        OpusAudioDecoder(const OpusAudioDecoder&) = delete;
        OpusAudioDecoder& operator=(const OpusAudioDecoder&) = delete;

        bool Init(int sampleRate = 16000, int channels = 1);

        // Decode length-prefixed Opus frames: [len:2][data:N]...
        std::vector<int16_t> Decode(const uint8_t* data, size_t len);

        void Release();
        bool IsInitialized() const { return initialized_; }

    private:
#ifdef HAS_OPUS
        OpusDecoder* decoder_ = nullptr;
#endif
        int sampleRate_ = 16000;
        int channels_ = 1;
        int frameSamples_ = 320;
        bool initialized_ = false;
    };

} // namespace eighty
