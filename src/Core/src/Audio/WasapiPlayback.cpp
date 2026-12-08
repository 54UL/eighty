#include <Audio/WasapiPlayback.hpp>

#ifdef _WIN32

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <cmath>
#include <algorithm>
#include <spdlog/spdlog.h>

static const CLSID CLSID_MMDeviceEnumerator_  = __uuidof(MMDeviceEnumerator);
static const IID   IID_IMMDeviceEnumerator_    = __uuidof(IMMDeviceEnumerator);
static const IID   IID_IAudioClient_           = __uuidof(IAudioClient);
static const IID   IID_IAudioRenderClient_     = __uuidof(IAudioRenderClient);

namespace eighty
{

static std::string WideToUtf8(const wchar_t* wide)
{
    if (!wide || !wide[0]) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), len, nullptr, nullptr);
    return out;
}

template <class T>
static void SafeRelease(T*& ptr)
{
    if (ptr) { ptr->Release(); ptr = nullptr; }
}

// ---------------------------------------------------------------------------
// Constructor / Destructor
// ---------------------------------------------------------------------------

WasapiPlayback::WasapiPlayback()
{
    ringBuffer_.resize(kRingSize, 0);

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
    {
        spdlog::error("WasapiPlayback: CoInitializeEx failed: 0x{:08X}", static_cast<unsigned>(hr));
        error_ = "COM initialization failed";
        return;
    }

    hr = CoCreateInstance(
        CLSID_MMDeviceEnumerator_, nullptr, CLSCTX_ALL,
        IID_IMMDeviceEnumerator_, reinterpret_cast<void**>(&enumerator_));

    if (FAILED(hr) || !enumerator_)
    {
        spdlog::error("WasapiPlayback: Failed to create device enumerator: 0x{:08X}", static_cast<unsigned>(hr));
        error_ = "Failed to create device enumerator";
    }
}

WasapiPlayback::~WasapiPlayback()
{
    Stop();
    SafeRelease(enumerator_);
    CoUninitialize();
}

bool WasapiPlayback::IsAvailable() const
{
    return enumerator_ != nullptr;
}

// ---------------------------------------------------------------------------
// EnumerateDevices (render/output devices only)
// ---------------------------------------------------------------------------

std::vector<AudioDevice> WasapiPlayback::EnumerateDevices() const
{
    std::vector<AudioDevice> devices;
    if (!enumerator_) return devices;

    IMMDeviceCollection* collection = nullptr;
    HRESULT hr = enumerator_->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) return devices;

    UINT count = 0;
    collection->GetCount(&count);

    // Find default render device
    IMMDevice* defaultDev = nullptr;
    std::wstring defaultId;
    hr = enumerator_->GetDefaultAudioEndpoint(eRender, eConsole, &defaultDev);
    if (SUCCEEDED(hr) && defaultDev)
    {
        LPWSTR id = nullptr;
        defaultDev->GetId(&id);
        if (id) { defaultId = id; CoTaskMemFree(id); }
        defaultDev->Release();
    }

    for (UINT i = 0; i < count; ++i)
    {
        IMMDevice* device = nullptr;
        hr = collection->Item(i, &device);
        if (FAILED(hr) || !device) continue;

        AudioDevice ad;
        ad.index = static_cast<int>(i);

        LPWSTR devId = nullptr;
        device->GetId(&devId);
        if (devId)
        {
            if (defaultId == devId) ad.isDefault = true;
            CoTaskMemFree(devId);
        }

        IPropertyStore* props = nullptr;
        hr = device->OpenPropertyStore(STGM_READ, &props);
        if (SUCCEEDED(hr) && props)
        {
            PROPVARIANT varName;
            PropVariantInit(&varName);
            hr = props->GetValue(PKEY_Device_FriendlyName, &varName);
            if (SUCCEEDED(hr) && varName.vt == VT_LPWSTR && varName.pwszVal)
                ad.name = WideToUtf8(varName.pwszVal);
            PropVariantClear(&varName);
            props->Release();
        }

        IAudioClient* tempClient = nullptr;
        hr = device->Activate(IID_IAudioClient_, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&tempClient));
        if (SUCCEEDED(hr) && tempClient)
        {
            WAVEFORMATEX* mixFmt = nullptr;
            hr = tempClient->GetMixFormat(&mixFmt);
            if (SUCCEEDED(hr) && mixFmt)
            {
                ad.sampleRate = static_cast<int>(mixFmt->nSamplesPerSec);
                ad.channels   = static_cast<int>(mixFmt->nChannels);
                CoTaskMemFree(mixFmt);
            }
            tempClient->Release();
        }

        device->Release();
        devices.push_back(std::move(ad));
    }

    collection->Release();
    return devices;
}

// ---------------------------------------------------------------------------
// Start
// ---------------------------------------------------------------------------

bool WasapiPlayback::Start(int deviceIndex, int sampleRate, int channels)
{
    if (running_) return true;
    if (!enumerator_)
    {
        error_ = "Device enumerator not available";
        return false;
    }

    sampleRate_ = sampleRate;
    channels_   = channels;
    error_.clear();

    // Reset ring buffer
    {
        std::lock_guard<std::mutex> lock(bufferMutex_);
        writePos_     = 0;
        readPos_      = 0;
        available_    = 0;
        totalSamples_ = 0;
        std::fill(ringBuffer_.begin(), ringBuffer_.end(), int16_t{0});
    }

    // Acquire output device
    IMMDevice* device = nullptr;
    HRESULT hr;

    if (deviceIndex < 0)
    {
        hr = enumerator_->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        if (FAILED(hr) || !device)
        {
            error_ = "Failed to get default output device";
            return false;
        }
        deviceName_ = "Default Output Device";

        IPropertyStore* props = nullptr;
        hr = device->OpenPropertyStore(STGM_READ, &props);
        if (SUCCEEDED(hr) && props)
        {
            PROPVARIANT varName;
            PropVariantInit(&varName);
            hr = props->GetValue(PKEY_Device_FriendlyName, &varName);
            if (SUCCEEDED(hr) && varName.vt == VT_LPWSTR && varName.pwszVal)
                deviceName_ = WideToUtf8(varName.pwszVal);
            PropVariantClear(&varName);
            props->Release();
        }
    }
    else
    {
        IMMDeviceCollection* collection = nullptr;
        hr = enumerator_->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
        if (FAILED(hr) || !collection)
        {
            error_ = "Failed to enumerate render devices";
            return false;
        }
        hr = collection->Item(static_cast<UINT>(deviceIndex), &device);
        collection->Release();

        if (FAILED(hr) || !device)
        {
            error_ = "Failed to get output device at index " + std::to_string(deviceIndex);
            return false;
        }

        deviceName_ = "Output Device " + std::to_string(deviceIndex);
        IPropertyStore* props = nullptr;
        hr = device->OpenPropertyStore(STGM_READ, &props);
        if (SUCCEEDED(hr) && props)
        {
            PROPVARIANT varName;
            PropVariantInit(&varName);
            hr = props->GetValue(PKEY_Device_FriendlyName, &varName);
            if (SUCCEEDED(hr) && varName.vt == VT_LPWSTR && varName.pwszVal)
                deviceName_ = WideToUtf8(varName.pwszVal);
            PropVariantClear(&varName);
            props->Release();
        }
    }

    hr = device->Activate(IID_IAudioClient_, CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(&audioClient_));
    device->Release();

    if (FAILED(hr) || !audioClient_)
    {
        error_ = "Failed to activate IAudioClient for render";
        return false;
    }

    WAVEFORMATEX* mixFormat = nullptr;
    hr = audioClient_->GetMixFormat(&mixFormat);
    if (FAILED(hr) || !mixFormat)
    {
        error_ = "Failed to get mix format";
        SafeRelease(audioClient_);
        return false;
    }

    nativeSampleRate_ = static_cast<int>(mixFormat->nSamplesPerSec);
    nativeChannels_   = static_cast<int>(mixFormat->nChannels);

    REFERENCE_TIME bufferDuration = 500000; // 50ms
    hr = audioClient_->Initialize(
        AUDCLNT_SHAREMODE_SHARED, 0, bufferDuration, 0, mixFormat, nullptr);
    CoTaskMemFree(mixFormat);

    if (FAILED(hr))
    {
        error_ = "Failed to initialize audio render client";
        spdlog::error("WasapiPlayback: {} (0x{:08X})", error_, static_cast<unsigned>(hr));
        SafeRelease(audioClient_);
        return false;
    }

    hr = audioClient_->GetService(IID_IAudioRenderClient_,
                                  reinterpret_cast<void**>(&renderClient_));
    if (FAILED(hr) || !renderClient_)
    {
        error_ = "Failed to get IAudioRenderClient";
        SafeRelease(audioClient_);
        return false;
    }

    hr = audioClient_->Start();
    if (FAILED(hr))
    {
        error_ = "Failed to start audio render stream";
        SafeRelease(renderClient_);
        SafeRelease(audioClient_);
        return false;
    }

    running_ = true;
    renderThread_ = std::thread(&WasapiPlayback::RenderThreadFunc, this);

    spdlog::info("[WasapiPlayback] Started (device='{}', native={}Hz/{}ch, input={}Hz/{}ch)",
                 deviceName_, nativeSampleRate_, nativeChannels_, sampleRate_, channels_);
    return true;
}

// ---------------------------------------------------------------------------
// Stop
// ---------------------------------------------------------------------------

void WasapiPlayback::Stop()
{
    running_ = false;
    if (renderThread_.joinable())
        renderThread_.join();

    if (audioClient_)
        audioClient_->Stop();

    SafeRelease(renderClient_);
    SafeRelease(audioClient_);
}

bool WasapiPlayback::IsPlaying() const
{
    return running_.load();
}

// ---------------------------------------------------------------------------
// RenderThreadFunc
// ---------------------------------------------------------------------------

void WasapiPlayback::RenderThreadFunc()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    UINT32 bufferFrameCount = 0;
    audioClient_->GetBufferSize(&bufferFrameCount);

    const double resampleRatio = (nativeSampleRate_ > 0 && sampleRate_ > 0)
        ? static_cast<double>(sampleRate_) / static_cast<double>(nativeSampleRate_)
        : 1.0;

    double resamplePos = 0.0;

    while (running_)
    {
        UINT32 padding = 0;
        HRESULT hr = audioClient_->GetCurrentPadding(&padding);
        if (FAILED(hr)) break;

        UINT32 availableFrames = bufferFrameCount - padding;
        if (availableFrames == 0)
        {
            Sleep(2);
            continue;
        }

        BYTE* renderBuffer = nullptr;
        hr = renderClient_->GetBuffer(availableFrames, &renderBuffer);
        if (FAILED(hr)) break;

        float vol = volume_.load();
        auto* outFloat = reinterpret_cast<float*>(renderBuffer);

        // Fill the WASAPI buffer from our ring buffer, resampling + upmixing
        std::lock_guard<std::mutex> lock(bufferMutex_);

        for (UINT32 f = 0; f < availableFrames; ++f)
        {
            // Get one source sample via linear interpolation from ring buffer
            float sample = 0.f;

            size_t idx = static_cast<size_t>(resamplePos);
            double frac = resamplePos - static_cast<double>(idx);

            if (available_ > 1)
            {
                float s0 = static_cast<float>(ringBuffer_[readPos_]) / 32768.f;
                size_t nextPos = (readPos_ + 1) % kRingSize;
                float s1 = static_cast<float>(ringBuffer_[nextPos]) / 32768.f;
                sample = static_cast<float>(s0 * (1.0 - frac) + s1 * frac);

                resamplePos += resampleRatio;
                while (resamplePos >= 1.0 && available_ > 0)
                {
                    resamplePos -= 1.0;
                    readPos_ = (readPos_ + 1) % kRingSize;
                    --available_;
                }
            }
            else if (available_ > 0)
            {
                sample = static_cast<float>(ringBuffer_[readPos_]) / 32768.f;
                readPos_ = (readPos_ + 1) % kRingSize;
                --available_;
                resamplePos = 0.0;
            }

            sample *= vol;
            sample = std::clamp(sample, -1.0f, 1.0f);

            // Write to all native output channels
            for (int ch = 0; ch < nativeChannels_; ++ch)
                outFloat[f * nativeChannels_ + ch] = sample;
        }

        renderClient_->ReleaseBuffer(availableFrames, 0);
        Sleep(2);
    }

    CoUninitialize();
}

// ---------------------------------------------------------------------------
// WriteSamples
// ---------------------------------------------------------------------------

size_t WasapiPlayback::WriteSamples(const int16_t* samples, size_t count)
{
    if (!running_ || !samples || count == 0) return 0;

    std::lock_guard<std::mutex> lock(bufferMutex_);

    size_t written = 0;
    for (size_t i = 0; i < count; ++i)
    {
        ringBuffer_[writePos_] = samples[i];
        writePos_ = (writePos_ + 1) % kRingSize;
        if (available_ < kRingSize)
            ++available_;
        else
            readPos_ = (readPos_ + 1) % kRingSize;
        ++written;
    }
    totalSamples_ += written;
    return written;
}

// ---------------------------------------------------------------------------
// Volume
// ---------------------------------------------------------------------------

void WasapiPlayback::SetVolume(float volume)
{
    volume_ = std::clamp(volume, 0.f, 1.f);
}

float WasapiPlayback::GetVolume() const
{
    return volume_.load();
}

// ---------------------------------------------------------------------------
// GetInfo
// ---------------------------------------------------------------------------

AudioPlaybackInfo WasapiPlayback::GetInfo() const
{
    AudioPlaybackInfo info;
    info.backendName    = "WASAPI";
    info.deviceName     = deviceName_;
    info.sampleRate     = sampleRate_;
    info.channels       = channels_;
    info.samplesWritten = totalSamples_;

    if (!error_.empty() && !running_)
        info.state = AudioPlaybackState::Error;
    else if (running_)
        info.state = AudioPlaybackState::Playing;
    else
        info.state = AudioPlaybackState::Idle;

    info.error = error_;

    {
        std::lock_guard<std::mutex> lock(bufferMutex_);
        const size_t window = std::min<size_t>(available_, 1600);
        if (window > 0)
        {
            double sumSq = 0.0;
            size_t pos = (writePos_ + kRingSize - window) % kRingSize;
            for (size_t i = 0; i < window; ++i)
            {
                double s = static_cast<double>(ringBuffer_[pos]) / 32768.0;
                sumSq += s * s;
                pos = (pos + 1) % kRingSize;
            }
            double rms = std::sqrt(sumSq / static_cast<double>(window));
            info.levelDb = (rms > 1e-10) ? static_cast<float>(20.0 * std::log10(rms)) : -60.f;
        }
        else
        {
            info.levelDb = -60.f;
        }
    }

    return info;
}

std::string WasapiPlayback::GetError() const
{
    return error_;
}

size_t WasapiPlayback::GetBufferedSampleCount() const
{
    std::lock_guard<std::mutex> lock(bufferMutex_);
    return available_;
}

} // namespace eighty

#else // !_WIN32

#include <spdlog/spdlog.h>

namespace eighty
{

WasapiPlayback::WasapiPlayback()  = default;
WasapiPlayback::~WasapiPlayback() = default;

bool WasapiPlayback::IsAvailable() const { return false; }

std::vector<AudioDevice> WasapiPlayback::EnumerateDevices() const { return {}; }

bool WasapiPlayback::Start(int, int, int)
{
    spdlog::warn("WASAPI playback not available on this platform");
    return false;
}

void WasapiPlayback::Stop() {}
bool WasapiPlayback::IsPlaying() const { return false; }

size_t WasapiPlayback::WriteSamples(const int16_t*, size_t) { return 0; }
void   WasapiPlayback::SetVolume(float) {}
float  WasapiPlayback::GetVolume() const { return 0.f; }

AudioPlaybackInfo WasapiPlayback::GetInfo() const
{
    AudioPlaybackInfo info;
    info.backendName = "WASAPI";
    info.state = AudioPlaybackState::Unavailable;
    info.error = "WASAPI not available on this platform";
    return info;
}

std::string WasapiPlayback::GetError() const { return error_; }
size_t WasapiPlayback::GetBufferedSampleCount() const { return 0; }

} // namespace eighty

#endif // _WIN32
