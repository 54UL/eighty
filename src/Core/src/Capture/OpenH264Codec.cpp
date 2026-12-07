#include <Capture/OpenH264Codec.hpp>
#include <Capture/H264Codec.hpp>  // for colorconv::RgbToI420
#include <spdlog/spdlog.h>
#include <cstring>

#ifdef HAS_OPENH264
#include <wels/codec_api.h>
#endif

namespace eighty
{

    bool OpenH264Encoder::IsAvailable()
    {
#ifdef HAS_OPENH264
        return true;
#else
        return false;
#endif
    }

    bool OpenH264Encoder::Init(int width, int height, int bitrate, int fps)
    {
#ifdef HAS_OPENH264
        Release();

        // Even-align dimensions
        width_   = (width  + 1) & ~1;
        height_  = (height + 1) & ~1;
        bitrate_ = bitrate;
        fps_     = fps;

        int rv = WelsCreateSVCEncoder(&encoder_);
        if (rv != 0 || !encoder_)
        {
            spdlog::error("[OpenH264] WelsCreateSVCEncoder failed: {}", rv);
            return false;
        }

        SEncParamBase param{};
        param.iUsageType     = SCREEN_CONTENT_REAL_TIME;
        param.fMaxFrameRate  = static_cast<float>(fps_);
        param.iPicWidth      = width_;
        param.iPicHeight     = height_;
        param.iTargetBitrate = bitrate_;

        rv = encoder_->Initialize(&param);
        if (rv != 0)
        {
            spdlog::error("[OpenH264] Initialize failed: {}", rv);
            WelsDestroySVCEncoder(encoder_);
            encoder_ = nullptr;
            return false;
        }

        // Output Annex B format (start codes)
        int videoFormat = videoFormatI420;
        encoder_->SetOption(ENCODER_OPTION_DATAFORMAT, &videoFormat);

        yuvBuffer_.resize(static_cast<size_t>(width_) * height_ * 3 / 2);
        initialized_ = true;
        spdlog::info("[OpenH264] Initialized {}x{} @ {} kbps, fps={}", width_, height_, bitrate / 1000, fps);
        return true;
#else
        (void)width; (void)height; (void)bitrate; (void)fps;
        spdlog::error("[OpenH264] Not compiled with OpenH264 support");
        return false;
#endif
    }

    bool OpenH264Encoder::Encode(const uint8_t* rgb, int width, int height,
                                  std::vector<uint8_t>& output, bool& isKeyframe)
    {
#ifdef HAS_OPENH264
        if (!initialized_ || !encoder_) return false;

        int alignedW = (width  + 1) & ~1;
        int alignedH = (height + 1) & ~1;
        if (alignedW != width_ || alignedH != height_)
        {
            int b = bitrate_, f = fps_;
            Release();
            if (!Init(width, height, b, f)) return false;
        }

        if (keyframeRequested_)
        {
            encoder_->ForceIntraFrame(true);
            keyframeRequested_ = false;
        }

        // RGB -> I420
        colorconv::RgbToI420(rgb, yuvBuffer_.data(), width_, height_);

        // Set up source picture
        SSourcePicture pic{};
        pic.iPicWidth    = width_;
        pic.iPicHeight   = height_;
        pic.iColorFormat = videoFormatI420;
        pic.iStride[0]   = width_;
        pic.iStride[1]   = width_ / 2;
        pic.iStride[2]   = width_ / 2;
        pic.pData[0]     = yuvBuffer_.data();
        pic.pData[1]     = yuvBuffer_.data() + width_ * height_;
        pic.pData[2]     = pic.pData[1] + (width_ / 2) * (height_ / 2);

        SFrameBSInfo info{};
        int rv = encoder_->EncodeFrame(&pic, &info);
        if (rv != 0)
            return false;

        if (info.eFrameType == videoFrameTypeSkip)
            return false;

        isKeyframe = (info.eFrameType == videoFrameTypeIDR || info.eFrameType == videoFrameTypeI);

        // Collect NAL units into Annex B output
        output.clear();
        for (int layer = 0; layer < info.iLayerNum; layer++)
        {
            const SLayerBSInfo& layerInfo = info.sLayerInfo[layer];
            int layerSize = 0;
            for (int nal = 0; nal < layerInfo.iNalCount; nal++)
                layerSize += layerInfo.pNalLengthInByte[nal];
            output.insert(output.end(), layerInfo.pBsBuf, layerInfo.pBsBuf + layerSize);
        }

        return !output.empty();
#else
        (void)rgb; (void)width; (void)height; (void)output; (void)isKeyframe;
        return false;
#endif
    }

    void OpenH264Encoder::RequestKeyframe()
    {
        keyframeRequested_ = true;
    }

    void OpenH264Encoder::SetBitrate(int bitrate)
    {
#ifdef HAS_OPENH264
        bitrate_ = bitrate;
        if (encoder_)
        {
            SBitrateInfo info{};
            info.iLayer = SPATIAL_LAYER_ALL;
            info.iBitrate = bitrate;
            encoder_->SetOption(ENCODER_OPTION_BITRATE, &info);
        }
#else
        (void)bitrate;
#endif
    }

    void OpenH264Encoder::Release()
    {
#ifdef HAS_OPENH264
        if (encoder_)
        {
            encoder_->Uninitialize();
            WelsDestroySVCEncoder(encoder_);
            encoder_ = nullptr;
        }
#endif
        initialized_ = false;
        yuvBuffer_.clear();
    }

} // namespace eighty
