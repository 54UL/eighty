#include <Audio/OpusCodec.hpp>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstring>

namespace eighty
{

    // ================================================================
    // OpusAudioEncoder
    // ================================================================

    bool OpusAudioEncoder::Init(int sampleRate, int channels, int bitrate)
    {
#ifdef HAS_OPUS
        Release();

        sampleRate_ = sampleRate;
        channels_   = channels;
        frameSamples_ = sampleRate * 20 / 1000;  // 20ms frames

        int error = 0;
        encoder_ = opus_encoder_create(sampleRate, channels, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &error);
        if (error != OPUS_OK || !encoder_)
        {
            spdlog::error("[OpusEncoder] opus_encoder_create failed: {}", opus_strerror(error));
            return false;
        }

        opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(bitrate));
        opus_encoder_ctl(encoder_, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
        opus_encoder_ctl(encoder_, OPUS_SET_COMPLEXITY(5));

        initialized_ = true;
        spdlog::info("[OpusEncoder] Initialized: {}Hz, {}ch, {}kbps", sampleRate, channels, bitrate / 1000);
        return true;
#else
        (void)sampleRate; (void)channels; (void)bitrate;
        spdlog::warn("[OpusEncoder] Not available (compiled without HAS_OPUS)");
        return false;
#endif
    }

    std::vector<uint8_t> OpusAudioEncoder::Encode(const int16_t* pcm, int sampleCount)
    {
        std::vector<uint8_t> result;
#ifdef HAS_OPUS
        if (!initialized_ || !encoder_) return result;

        std::vector<uint8_t> frameBuf(4000);

        for (int offset = 0; offset + frameSamples_ <= sampleCount; offset += frameSamples_)
        {
            int encoded = opus_encode(encoder_, pcm + offset * channels_,
                                       frameSamples_, frameBuf.data(),
                                       static_cast<opus_int32>(frameBuf.size()));
            if (encoded < 0) continue;

            // Length-prefix: [len:2][data:N]
            uint16_t len = static_cast<uint16_t>(encoded);
            result.push_back(static_cast<uint8_t>(len & 0xFF));
            result.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
            result.insert(result.end(), frameBuf.data(), frameBuf.data() + encoded);
        }
#else
        (void)pcm; (void)sampleCount;
#endif
        return result;
    }

    void OpusAudioEncoder::SetBitrate(int bitrate)
    {
#ifdef HAS_OPUS
        if (encoder_)
            opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(bitrate));
#else
        (void)bitrate;
#endif
    }

    void OpusAudioEncoder::Release()
    {
#ifdef HAS_OPUS
        if (encoder_)
        {
            opus_encoder_destroy(encoder_);
            encoder_ = nullptr;
        }
#endif
        initialized_ = false;
    }

    // ================================================================
    // OpusAudioDecoder
    // ================================================================

    bool OpusAudioDecoder::Init(int sampleRate, int channels)
    {
#ifdef HAS_OPUS
        Release();

        sampleRate_ = sampleRate;
        channels_   = channels;
        frameSamples_ = sampleRate * 20 / 1000;

        int error = 0;
        decoder_ = opus_decoder_create(sampleRate, channels, &error);
        if (error != OPUS_OK || !decoder_)
        {
            spdlog::error("[OpusDecoder] opus_decoder_create failed: {}", opus_strerror(error));
            return false;
        }

        initialized_ = true;
        return true;
#else
        (void)sampleRate; (void)channels;
        return false;
#endif
    }

    std::vector<int16_t> OpusAudioDecoder::Decode(const uint8_t* data, size_t len)
    {
        std::vector<int16_t> result;
#ifdef HAS_OPUS
        if (!initialized_ || !decoder_) return result;

        std::vector<int16_t> frameBuf(frameSamples_ * channels_);
        size_t offset = 0;

        while (offset + 2 <= len)
        {
            uint16_t frameLen = static_cast<uint16_t>(data[offset])
                              | (static_cast<uint16_t>(data[offset + 1]) << 8);
            offset += 2;
            if (offset + frameLen > len) break;

            int decoded = opus_decode(decoder_, data + offset, frameLen,
                                       frameBuf.data(), frameSamples_, 0);
            if (decoded > 0)
                result.insert(result.end(), frameBuf.data(), frameBuf.data() + decoded * channels_);

            offset += frameLen;
        }
#else
        (void)data; (void)len;
#endif
        return result;
    }

    void OpusAudioDecoder::Release()
    {
#ifdef HAS_OPUS
        if (decoder_)
        {
            opus_decoder_destroy(decoder_);
            decoder_ = nullptr;
        }
#endif
        initialized_ = false;
    }

} // namespace eighty
