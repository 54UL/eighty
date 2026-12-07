#include <Capture/H264Codec.hpp>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstring>

#ifdef _WIN32
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
using Microsoft::WRL::ComPtr;
#endif

namespace eighty
{

    // ================================================================
    // Color conversion
    // ================================================================

    namespace colorconv
    {

        void RgbToNv12(const uint8_t* rgb, uint8_t* nv12, int w, int h)
        {
            uint8_t* yPlane  = nv12;
            uint8_t* uvPlane = nv12 + w * h;

            for (int y = 0; y < h; ++y)
            {
                for (int x = 0; x < w; ++x)
                {
                    int idx = (y * w + x) * 3;
                    int r = rgb[idx], g = rgb[idx + 1], b = rgb[idx + 2];

                    int Y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
                    yPlane[y * w + x] = static_cast<uint8_t>(std::clamp(Y, 0, 255));

                    if ((x & 1) == 0 && (y & 1) == 0)
                    {
                        int U = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
                        int V = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
                        int uvIdx = (y / 2) * w + x;
                        uvPlane[uvIdx]     = static_cast<uint8_t>(std::clamp(U, 0, 255));
                        uvPlane[uvIdx + 1] = static_cast<uint8_t>(std::clamp(V, 0, 255));
                    }
                }
            }
        }

        void Nv12ToRgb(const uint8_t* nv12, uint8_t* rgb, int w, int h, int stride)
        {
            const uint8_t* yPlane  = nv12;
            const uint8_t* uvPlane = nv12 + stride * h;

            for (int y = 0; y < h; ++y)
            {
                for (int x = 0; x < w; ++x)
                {
                    int Y = yPlane[y * stride + x] - 16;
                    int uvIdx = (y / 2) * stride + (x & ~1);
                    int U = uvPlane[uvIdx] - 128;
                    int V = uvPlane[uvIdx + 1] - 128;

                    int C = Y * 298;
                    int R = (C + 409 * V + 128) >> 8;
                    int G = (C - 100 * U - 208 * V + 128) >> 8;
                    int B = (C + 516 * U + 128) >> 8;

                    int idx = (y * w + x) * 3;
                    rgb[idx]     = static_cast<uint8_t>(std::clamp(R, 0, 255));
                    rgb[idx + 1] = static_cast<uint8_t>(std::clamp(G, 0, 255));
                    rgb[idx + 2] = static_cast<uint8_t>(std::clamp(B, 0, 255));
                }
            }
        }

        void RgbToI420(const uint8_t* rgb, uint8_t* yuv, int w, int h)
        {
            uint8_t* yPlane = yuv;
            uint8_t* uPlane = yuv + w * h;
            uint8_t* vPlane = uPlane + (w / 2) * (h / 2);

            for (int y = 0; y < h; ++y)
            {
                for (int x = 0; x < w; ++x)
                {
                    int idx = (y * w + x) * 3;
                    int r = rgb[idx], g = rgb[idx + 1], b = rgb[idx + 2];

                    int Y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
                    yPlane[y * w + x] = static_cast<uint8_t>(std::clamp(Y, 0, 255));

                    if ((x & 1) == 0 && (y & 1) == 0)
                    {
                        int U = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
                        int V = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
                        int cx = x / 2, cy = y / 2;
                        int chromaW = w / 2;
                        uPlane[cy * chromaW + cx] = static_cast<uint8_t>(std::clamp(U, 0, 255));
                        vPlane[cy * chromaW + cx] = static_cast<uint8_t>(std::clamp(V, 0, 255));
                    }
                }
            }
        }

    } // namespace colorconv

    // ================================================================
    // H264Encoder
    // ================================================================

    // Helper: activate an MFT from a list, releasing all activates
    static HRESULT ActivateFirst(IMFActivate** ppActivate, UINT32 count,
                                  ComPtr<IMFTransform>& out)
    {
        HRESULT hr = ppActivate[0]->ActivateObject(IID_PPV_ARGS(&out));
        for (UINT32 i = 0; i < count; i++) ppActivate[i]->Release();
        CoTaskMemFree(ppActivate);
        return hr;
    }

    bool H264Encoder::Init(int width, int height, int bitrate, int fps)
    {
#ifdef _WIN32
        Release();

        // Ensure even dimensions (NV12 requires it, H.264 macroblocks need multiples of 2)
        width_   = (width  + 1) & ~1;
        height_  = (height + 1) & ~1;
        bitrate_ = bitrate;
        fps_     = fps;
        frameIndex_ = 0;

        HRESULT hr = MFStartup(MF_VERSION);
        if (FAILED(hr))
        {
            spdlog::error("[H264Encoder] MFStartup failed: 0x{:08X}", (unsigned)hr);
            return false;
        }

        // Try HW encoder first, then SW. For each, try ConfigureTypes.
        bool ready = false;

        if (CreateEncoderMFT(true))  // HW
        {
            if (ConfigureTypes())
                ready = true;
            else
            {
                spdlog::warn("[H264Encoder] HW encoder ConfigureTypes failed, trying SW");
                encoder_.Reset();
                codecApi_.Reset();
            }
        }

        if (!ready && CreateEncoderMFT(false))  // SW
        {
            if (ConfigureTypes())
                ready = true;
            else
            {
                spdlog::error("[H264Encoder] SW encoder ConfigureTypes also failed");
                encoder_.Reset();
                codecApi_.Reset();
            }
        }

        if (!ready)
        {
            MFShutdown();
            return false;
        }

        // Low-latency mode
        if (codecApi_)
        {
            VARIANT var;
            var.vt = VT_BOOL;
            var.boolVal = VARIANT_TRUE;
            codecApi_->SetValue(&CODECAPI_AVLowLatencyMode, &var);
        }

        yuvBuffer_.resize(static_cast<size_t>(width_) * height_ * 3 / 2);

        encoder_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        encoder_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);

        initialized_ = true;
        spdlog::info("[H264Encoder] Initialized {}x{} @ {} kbps, fps={}", width_, height_, bitrate / 1000, fps);
        return true;
#else
        (void)width; (void)height; (void)bitrate; (void)fps;
        return false;
#endif
    }

    bool H264Encoder::CreateEncoderMFT(bool tryHardware)
    {
#ifdef _WIN32
        MFT_REGISTER_TYPE_INFO outputInfo = { MFMediaType_Video, MFVideoFormat_H264 };
        IMFActivate** ppActivate = nullptr;
        UINT32 count = 0;

        UINT32 flags = MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER;
        if (tryHardware)
            flags |= MFT_ENUM_FLAG_HARDWARE;

        HRESULT hr = MFTEnumEx(
            MFT_CATEGORY_VIDEO_ENCODER,
            flags, nullptr, &outputInfo, &ppActivate, &count);

        if (FAILED(hr) || count == 0)
        {
            if (ppActivate) CoTaskMemFree(ppActivate);
            spdlog::info("[H264Encoder] No {} H.264 encoder found", tryHardware ? "hardware" : "software");
            return false;
        }

        hr = ActivateFirst(ppActivate, count, encoder_);
        if (FAILED(hr)) return false;

        encoder_.As(&codecApi_);
        spdlog::info("[H264Encoder] Activated {} encoder", tryHardware ? "hardware" : "software");
        return true;
#else
        (void)tryHardware;
        return false;
#endif
    }

    bool H264Encoder::ConfigureTypes()
    {
#ifdef _WIN32
        if (width_ <= 0 || height_ <= 0)
        {
            spdlog::error("[H264Encoder] Invalid dimensions {}x{}", width_, height_);
            return false;
        }

        spdlog::info("[H264Encoder] ConfigureTypes {}x{} @ {}kbps {}fps", width_, height_, bitrate_/1000, fps_);

        // --- Output type: H.264 Baseline ---
        ComPtr<IMFMediaType> outType;
        MFCreateMediaType(&outType);
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(bitrate_));
        MFSetAttributeSize(outType.Get(), MF_MT_FRAME_SIZE, width_, height_);
        MFSetAttributeRatio(outType.Get(), MF_MT_FRAME_RATE, fps_, 1);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        outType->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Base);
        MFSetAttributeRatio(outType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        HRESULT hr = encoder_->SetOutputType(outputStreamId_, outType.Get(), 0);
        if (FAILED(hr))
        {
            spdlog::error("[H264Encoder] SetOutputType failed: 0x{:08X}", (unsigned)hr);
            return false;
        }

        // --- Input type ---
        // Strategy: enumerate available input types, try each YUV format.
        // If enumeration finds nothing, build a manual type with all required attributes.
        const GUID preferredFormats[] = { MFVideoFormat_NV12, MFVideoFormat_IYUV, MFVideoFormat_YV12 };

        bool inputSet = false;

        // Pass 1: try enumerated types (encoder provides them with correct internal attributes)
        int enumCount = 0;
        for (DWORD i = 0; ; i++)
        {
            ComPtr<IMFMediaType> avail;
            hr = encoder_->GetInputAvailableType(inputStreamId_, i, &avail);
            if (FAILED(hr)) break;
            enumCount++;

            GUID subtype{};
            avail->GetGUID(MF_MT_SUBTYPE, &subtype);

            // Check if it's one of our preferred formats
            bool preferred = false;
            for (auto& fmt : preferredFormats)
                if (subtype == fmt) { preferred = true; break; }
            if (!preferred) continue;

            // Clone the type (modifying HW encoder types in-place breaks them)
            ComPtr<IMFMediaType> inputType;
            MFCreateMediaType(&inputType);
            avail->CopyAllItems(inputType.Get());
            MFSetAttributeSize(inputType.Get(), MF_MT_FRAME_SIZE, width_, height_);
            MFSetAttributeRatio(inputType.Get(), MF_MT_FRAME_RATE, fps_, 1);
            inputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeRatio(inputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

            hr = encoder_->SetInputType(inputStreamId_, inputType.Get(), 0);
            if (SUCCEEDED(hr))
            {
                spdlog::info("[H264Encoder] Input type set via enumeration (index {})", i);
                inputSet = true;
                break;
            }
            spdlog::warn("[H264Encoder] Enumerated type {} rejected: 0x{:08X}", i, (unsigned)hr);
        }
        spdlog::info("[H264Encoder] Enumerated {} input types, matched={}", enumCount, inputSet);

        // Pass 2: manual type construction (for SW encoders that accept it)
        if (!inputSet)
        {
            for (auto& fmt : preferredFormats)
            {
                ComPtr<IMFMediaType> inType;
                MFCreateMediaType(&inType);
                inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                inType->SetGUID(MF_MT_SUBTYPE, fmt);
                MFSetAttributeSize(inType.Get(), MF_MT_FRAME_SIZE, width_, height_);
                MFSetAttributeRatio(inType.Get(), MF_MT_FRAME_RATE, fps_, 1);
                inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
                MFSetAttributeRatio(inType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
                inType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
                inType->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, TRUE);

                // NV12 stride = width, IYUV/YV12 stride = width
                inType->SetUINT32(MF_MT_DEFAULT_STRIDE, width_);
                // NV12 sample size = w*h*3/2
                inType->SetUINT32(MF_MT_SAMPLE_SIZE, static_cast<UINT32>(width_ * height_ * 3 / 2));

                hr = encoder_->SetInputType(inputStreamId_, inType.Get(), 0);
                if (SUCCEEDED(hr))
                {
                    spdlog::info("[H264Encoder] Input type set via manual construction");
                    inputSet = true;
                    break;
                }
                spdlog::warn("[H264Encoder] Manual type rejected: 0x{:08X}", (unsigned)hr);
            }
        }

        if (!inputSet)
        {
            spdlog::error("[H264Encoder] All input type attempts failed");
            return false;
        }

        // Detect which format was accepted to pick the right RGB converter
        {
            ComPtr<IMFMediaType> curInput;
            if (SUCCEEDED(encoder_->GetInputCurrentType(inputStreamId_, &curInput)))
            {
                GUID sub{};
                curInput->GetGUID(MF_MT_SUBTYPE, &sub);
                useNv12_ = (sub == MFVideoFormat_NV12);
                const char* name = (sub == MFVideoFormat_NV12) ? "NV12"
                                 : (sub == MFVideoFormat_IYUV) ? "IYUV"
                                 : (sub == MFVideoFormat_YV12) ? "YV12" : "unknown";
                spdlog::info("[H264Encoder] Input format: {}", name);
            }
        }

        // Query output stream info
        MFT_OUTPUT_STREAM_INFO streamInfo{};
        hr = encoder_->GetOutputStreamInfo(outputStreamId_, &streamInfo);
        if (SUCCEEDED(hr))
        {
            mftProvidesSamples_ = (streamInfo.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) != 0;
            outputBufferSize_ = streamInfo.cbSize;
            if (outputBufferSize_ == 0) outputBufferSize_ = 1024 * 1024;
        }

        return true;
#else
        return false;
#endif
    }

    bool H264Encoder::Encode(const uint8_t* rgb, int width, int height,
                              std::vector<uint8_t>& output, bool& isKeyframe)
    {
#ifdef _WIN32
        if (!initialized_) return false;

        // Reinit on resolution change (compare against even-aligned stored size)
        int alignedW = (width  + 1) & ~1;
        int alignedH = (height + 1) & ~1;
        if (alignedW != width_ || alignedH != height_)
        {
            int b = bitrate_, f = fps_;
            Release();
            if (!Init(width, height, b, f)) return false;
        }

        // Apply pending keyframe request
        if (keyframeRequested_ && codecApi_)
        {
            VARIANT var;
            var.vt = VT_UI4;
            var.ulVal = 1;
            codecApi_->SetValue(&CODECAPI_AVEncVideoForceKeyFrame, &var);
            keyframeRequested_ = false;
        }

        // RGB -> YUV
        if (useNv12_)
            colorconv::RgbToNv12(rgb, yuvBuffer_.data(), width_, height_);
        else
            colorconv::RgbToI420(rgb, yuvBuffer_.data(), width_, height_);

        // Create input sample
        ComPtr<IMFSample> inputSample;
        ComPtr<IMFMediaBuffer> inputBuffer;
        DWORD yuvSize = static_cast<DWORD>(yuvBuffer_.size());

        HRESULT hr = MFCreateMemoryBuffer(yuvSize, &inputBuffer);
        if (FAILED(hr)) return false;

        BYTE* bufPtr;
        inputBuffer->Lock(&bufPtr, nullptr, nullptr);
        memcpy(bufPtr, yuvBuffer_.data(), yuvSize);
        inputBuffer->Unlock();
        inputBuffer->SetCurrentLength(yuvSize);

        MFCreateSample(&inputSample);
        inputSample->AddBuffer(inputBuffer.Get());

        int64_t duration = 10000000LL / fps_;
        inputSample->SetSampleTime(frameIndex_ * duration);
        inputSample->SetSampleDuration(duration);
        frameIndex_++;

        // Submit to encoder
        hr = encoder_->ProcessInput(inputStreamId_, inputSample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING)
        {
            // Drain output first
            bool tempKey = false;
            DrainOutput(output, tempKey);
            if (tempKey) isKeyframe = true;
            hr = encoder_->ProcessInput(inputStreamId_, inputSample.Get(), 0);
        }
        if (FAILED(hr)) return false;

        return DrainOutput(output, isKeyframe);
#else
        (void)rgb; (void)width; (void)height; (void)output; (void)isKeyframe;
        return false;
#endif
    }

    bool H264Encoder::DrainOutput(std::vector<uint8_t>& output, bool& isKeyframe)
    {
#ifdef _WIN32
        while (true)
        {
            MFT_OUTPUT_DATA_BUFFER outputData{};
            ComPtr<IMFSample> outputSample;

            if (!mftProvidesSamples_)
            {
                ComPtr<IMFMediaBuffer> outBuf;
                MFCreateSample(&outputSample);
                MFCreateMemoryBuffer(outputBufferSize_, &outBuf);
                outputSample->AddBuffer(outBuf.Get());
                outputData.pSample = outputSample.Get();
            }

            DWORD status = 0;
            HRESULT hr = encoder_->ProcessOutput(0, 1, &outputData, &status);

            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) break;
            if (FAILED(hr)) break;

            IMFSample* pSample = mftProvidesSamples_ ? outputData.pSample : outputSample.Get();
            if (!pSample) break;

            UINT32 isClean = 0;
            if (SUCCEEDED(pSample->GetUINT32(MFSampleExtension_CleanPoint, &isClean)) && isClean)
                isKeyframe = true;

            ComPtr<IMFMediaBuffer> contigBuf;
            if (SUCCEEDED(pSample->ConvertToContiguousBuffer(&contigBuf)))
            {
                BYTE* data;
                DWORD dataLen;
                contigBuf->Lock(&data, nullptr, &dataLen);
                output.insert(output.end(), data, data + dataLen);
                contigBuf->Unlock();
            }

            if (mftProvidesSamples_ && outputData.pSample)
                outputData.pSample->Release();
        }

        return !output.empty();
#else
        (void)output; (void)isKeyframe;
        return false;
#endif
    }

    void H264Encoder::RequestKeyframe()
    {
        keyframeRequested_ = true;
    }

    void H264Encoder::SetBitrate(int bitrate)
    {
#ifdef _WIN32
        bitrate_ = bitrate;
        if (codecApi_)
        {
            VARIANT var;
            var.vt = VT_UI4;
            var.ulVal = static_cast<ULONG>(bitrate);
            codecApi_->SetValue(&CODECAPI_AVEncCommonMeanBitRate, &var);
        }
#else
        (void)bitrate;
#endif
    }

    void H264Encoder::Release()
    {
#ifdef _WIN32
        if (encoder_)
        {
            encoder_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
            encoder_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
            std::vector<uint8_t> discard;
            bool key;
            DrainOutput(discard, key);
        }
        codecApi_.Reset();
        encoder_.Reset();
        if (initialized_)
            MFShutdown();
#endif
        initialized_ = false;
        frameIndex_ = 0;
        yuvBuffer_.clear();
    }

    // ================================================================
    // H264Decoder
    // ================================================================

    bool H264Decoder::Init(int width, int height)
    {
#ifdef _WIN32
        Release();
        width_  = width;
        height_ = height;

        HRESULT hr = MFStartup(MF_VERSION);
        if (FAILED(hr)) return false;

        if (!CreateDecoderMFT())
        {
            MFShutdown();
            return false;
        }

        if (width > 0 && height > 0)
        {
            if (!ConfigureTypes(width, height))
            {
                decoder_.Reset();
                MFShutdown();
                return false;
            }
            typesConfigured_ = true;
        }

        decoder_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        decoder_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);

        initialized_ = true;
        spdlog::info("[H264Decoder] Initialized");
        return true;
#else
        (void)width; (void)height;
        return false;
#endif
    }

    bool H264Decoder::CreateDecoderMFT()
    {
#ifdef _WIN32
        MFT_REGISTER_TYPE_INFO inputInfo = { MFMediaType_Video, MFVideoFormat_H264 };
        IMFActivate** ppActivate = nullptr;
        UINT32 count = 0;

        HRESULT hr = MFTEnumEx(
            MFT_CATEGORY_VIDEO_DECODER,
            MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER,
            &inputInfo, nullptr, &ppActivate, &count);

        if (FAILED(hr) || count == 0)
        {
            spdlog::error("[H264Decoder] No H.264 decoder found");
            if (ppActivate) CoTaskMemFree(ppActivate);
            return false;
        }

        hr = ppActivate[0]->ActivateObject(IID_PPV_ARGS(&decoder_));
        for (UINT32 i = 0; i < count; i++) ppActivate[i]->Release();
        CoTaskMemFree(ppActivate);

        return SUCCEEDED(hr);
#else
        return false;
#endif
    }

    bool H264Decoder::ConfigureTypes(int width, int height)
    {
#ifdef _WIN32
        // Input: H.264
        ComPtr<IMFMediaType> inType;
        MFCreateMediaType(&inType);
        inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        MFSetAttributeSize(inType.Get(), MF_MT_FRAME_SIZE, width, height);

        HRESULT hr = decoder_->SetInputType(inputStreamId_, inType.Get(), 0);
        if (FAILED(hr)) return false;

        // Find NV12 output type
        for (DWORD i = 0; ; i++)
        {
            ComPtr<IMFMediaType> outType;
            hr = decoder_->GetOutputAvailableType(outputStreamId_, i, &outType);
            if (FAILED(hr)) break;

            GUID subtype;
            outType->GetGUID(MF_MT_SUBTYPE, &subtype);
            if (subtype == MFVideoFormat_NV12)
            {
                hr = decoder_->SetOutputType(outputStreamId_, outType.Get(), 0);
                if (SUCCEEDED(hr))
                {
                    MFT_OUTPUT_STREAM_INFO streamInfo{};
                    decoder_->GetOutputStreamInfo(outputStreamId_, &streamInfo);
                    mftProvidesSamples_ = (streamInfo.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) != 0;
                    outputBufferSize_ = streamInfo.cbSize;
                    if (outputBufferSize_ == 0)
                        outputBufferSize_ = static_cast<DWORD>(width * height * 3 / 2 + 1024);

                    width_  = width;
                    height_ = height;
                    return true;
                }
            }
        }

        spdlog::error("[H264Decoder] Could not set NV12 output type");
        return false;
#else
        (void)width; (void)height;
        return false;
#endif
    }

    bool H264Decoder::Decode(const uint8_t* data, size_t len, int& w, int& h,
                              std::vector<uint8_t>& rgbOut)
    {
#ifdef _WIN32
        if (!initialized_) return false;

        // Lazy configure types on first frame
        if (!typesConfigured_ && w > 0 && h > 0)
        {
            if (!ConfigureTypes(w, h)) return false;
            typesConfigured_ = true;
        }

        ComPtr<IMFSample> inputSample;
        ComPtr<IMFMediaBuffer> inputBuffer;

        MFCreateMemoryBuffer(static_cast<DWORD>(len), &inputBuffer);
        BYTE* bufPtr;
        inputBuffer->Lock(&bufPtr, nullptr, nullptr);
        memcpy(bufPtr, data, len);
        inputBuffer->Unlock();
        inputBuffer->SetCurrentLength(static_cast<DWORD>(len));

        MFCreateSample(&inputSample);
        inputSample->AddBuffer(inputBuffer.Get());

        HRESULT hr = decoder_->ProcessInput(inputStreamId_, inputSample.Get(), 0);
        if (FAILED(hr) && hr != MF_E_NOTACCEPTING) return false;

        return DrainOutput(w, h, rgbOut);
#else
        (void)data; (void)len; (void)w; (void)h; (void)rgbOut;
        return false;
#endif
    }

    bool H264Decoder::DrainOutput(int& w, int& h, std::vector<uint8_t>& rgbOut)
    {
#ifdef _WIN32
        while (true)
        {
            MFT_OUTPUT_DATA_BUFFER outputData{};
            ComPtr<IMFSample> outputSample;

            if (!mftProvidesSamples_)
            {
                ComPtr<IMFMediaBuffer> outBuf;
                MFCreateSample(&outputSample);
                MFCreateMemoryBuffer(outputBufferSize_, &outBuf);
                outputSample->AddBuffer(outBuf.Get());
                outputData.pSample = outputSample.Get();
            }

            DWORD status = 0;
            HRESULT hr = decoder_->ProcessOutput(0, 1, &outputData, &status);

            if (hr == MF_E_TRANSFORM_STREAM_CHANGE)
            {
                // Resolution changed — reconfigure output
                ComPtr<IMFMediaType> newType;
                decoder_->GetOutputAvailableType(outputStreamId_, 0, &newType);
                if (newType)
                {
                    UINT32 newW = 0, newH = 0;
                    MFGetAttributeSize(newType.Get(), MF_MT_FRAME_SIZE, &newW, &newH);
                    decoder_->SetOutputType(outputStreamId_, newType.Get(), 0);
                    width_  = static_cast<int>(newW);
                    height_ = static_cast<int>(newH);

                    MFT_OUTPUT_STREAM_INFO streamInfo{};
                    decoder_->GetOutputStreamInfo(outputStreamId_, &streamInfo);
                    mftProvidesSamples_ = (streamInfo.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) != 0;
                    outputBufferSize_ = streamInfo.cbSize;
                    if (outputBufferSize_ == 0)
                        outputBufferSize_ = static_cast<DWORD>(width_ * height_ * 3 / 2 + 1024);
                }
                continue;
            }

            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) break;
            if (FAILED(hr)) break;

            IMFSample* pSample = mftProvidesSamples_ ? outputData.pSample : outputSample.Get();
            if (!pSample) break;

            ComPtr<IMFMediaBuffer> contigBuf;
            if (SUCCEEDED(pSample->ConvertToContiguousBuffer(&contigBuf)))
            {
                BYTE* nv12;
                DWORD nv12Len;
                contigBuf->Lock(&nv12, nullptr, &nv12Len);

                w = width_;
                h = height_;
                rgbOut.resize(static_cast<size_t>(w) * h * 3);
                colorconv::Nv12ToRgb(nv12, rgbOut.data(), w, h, w);

                contigBuf->Unlock();
            }

            if (mftProvidesSamples_ && outputData.pSample)
                outputData.pSample->Release();

            return true;
        }

        return false;
#else
        (void)w; (void)h; (void)rgbOut;
        return false;
#endif
    }

    void H264Decoder::Release()
    {
#ifdef _WIN32
        if (decoder_)
            decoder_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        decoder_.Reset();
        if (initialized_)
            MFShutdown();
#endif
        initialized_ = false;
        typesConfigured_ = false;
    }

} // namespace eighty
