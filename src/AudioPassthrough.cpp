#include "AudioPassthrough.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <deque>

using Microsoft::WRL::ComPtr;

namespace {

struct Dev {
    std::wstring id;
    std::wstring name;
};

std::wstring friendlyName(IMMDevice* dev) {
    ComPtr<IPropertyStore> store;
    if (FAILED(dev->OpenPropertyStore(STGM_READ, &store))) return L"";
    PROPVARIANT v;
    PropVariantInit(&v);
    std::wstring n;
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR && v.pwszVal) n = v.pwszVal;
    PropVariantClear(&v);
    return n;
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::vector<Dev> captureDevices() {
    std::vector<Dev> out;
    ComPtr<IMMDeviceEnumerator> e;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e)))) return out;
    ComPtr<IMMDeviceCollection> coll;
    if (FAILED(e->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &coll))) return out;
    UINT n = 0;
    coll->GetCount(&n);
    for (UINT i = 0; i < n; ++i) {
        ComPtr<IMMDevice> d;
        if (FAILED(coll->Item(i, &d))) continue;
        LPWSTR id = nullptr;
        if (FAILED(d->GetId(&id))) continue;
        Dev dev;
        dev.id = id;
        dev.name = friendlyName(d.Get());
        CoTaskMemFree(id);
        out.push_back(std::move(dev));
    }
    return out;
}

}  // namespace

AudioPassthrough::~AudioPassthrough() { stop(); }

std::vector<std::wstring> AudioPassthrough::listCaptureDevices() {
    std::vector<std::wstring> names;
    for (const auto& d : captureDevices()) names.push_back(d.name);
    return names;
}

bool AudioPassthrough::start(const std::wstring& nameHint) {
    stop();
    if (nameHint.empty()) return false;
    const std::wstring hint = lower(nameHint);
    for (const auto& d : captureDevices()) {
        if (lower(d.name).find(hint) != std::wstring::npos) {
            id_ = d.id;
            name_ = d.name;
            stop_ = false;
            running_ = true;
            thread_ = std::thread([this] { run(); });
            return true;
        }
    }
    return false;
}

void AudioPassthrough::stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    running_ = false;
}

void AudioPassthrough::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DWORD task = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
    HANDLE evCap = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE evRen = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    {
        ComPtr<IMMDeviceEnumerator> e;
        ComPtr<IMMDevice> capDev, renDev;
        ComPtr<IAudioClient> capC, renC;
        ComPtr<IAudioCaptureClient> cap;
        ComPtr<IAudioRenderClient> ren;
        UINT32 renFrames = 0;

        WAVEFORMATEX wf = {};
        wf.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        wf.nChannels = 2;
        wf.nSamplesPerSec = 48000;
        wf.wBitsPerSample = 32;
        wf.nBlockAlign = 8;
        wf.nAvgBytesPerSec = 48000 * 8;
        wf.cbSize = 0;
        const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;

        bool ok = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e))) &&
                  SUCCEEDED(e->GetDevice(id_.c_str(), &capDev)) &&
                  SUCCEEDED(e->GetDefaultAudioEndpoint(eRender, eConsole, &renDev)) &&
                  SUCCEEDED(capDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(capC.GetAddressOf()))) &&
                  SUCCEEDED(renDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(renC.GetAddressOf()))) &&
                  SUCCEEDED(capC->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &wf, nullptr)) &&
                  SUCCEEDED(renC->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &wf, nullptr)) &&
                  SUCCEEDED(capC->SetEventHandle(evCap)) && SUCCEEDED(renC->SetEventHandle(evRen)) &&
                  SUCCEEDED(capC->GetService(IID_PPV_ARGS(&cap))) && SUCCEEDED(renC->GetService(IID_PPV_ARGS(&ren))) &&
                  SUCCEEDED(renC->GetBufferSize(&renFrames));

        if (!ok) {
            std::fprintf(stderr, "Audio pass-through could not be started.\n");
        } else {
            BYTE* p = nullptr;
            if (SUCCEEDED(ren->GetBuffer(renFrames, &p))) ren->ReleaseBuffer(renFrames, AUDCLNT_BUFFERFLAGS_SILENT);
            renC->Start();
            capC->Start();

            std::deque<float> q;
            const size_t maxFloats = 48000 * 2 * 80 / 1000;
            const size_t keepFloats = 48000 * 2 * 30 / 1000;
            HANDLE handles[2] = {evCap, evRen};

            auto emit = [this](const float* d, UINT32 n) {
                std::lock_guard<std::mutex> lk(tapMutex_);
                if (tap_) tap_(d, n);
            };

            while (!stop_.load()) {
                DWORD wr = WaitForMultipleObjects(2, handles, FALSE, 200);
                if (wr == WAIT_FAILED) break;

                UINT32 pkt = 0;
                while (SUCCEEDED(cap->GetNextPacketSize(&pkt)) && pkt > 0) {
                    BYTE* d = nullptr;
                    UINT32 n = 0;
                    DWORD fl = 0;
                    if (FAILED(cap->GetBuffer(&d, &n, &fl, nullptr, nullptr))) break;
                    if (fl & AUDCLNT_BUFFERFLAGS_SILENT) {
                        q.insert(q.end(), static_cast<size_t>(n) * 2, 0.0f);
                        std::vector<float> zeros(static_cast<size_t>(n) * 2, 0.0f);
                        emit(zeros.data(), n);
                    } else {
                        const float* f = reinterpret_cast<const float*>(d);
                        q.insert(q.end(), f, f + static_cast<size_t>(n) * 2);
                        emit(f, n);
                    }
                    cap->ReleaseBuffer(n);
                }
                if (q.size() > maxFloats) q.erase(q.begin(), q.begin() + (q.size() - keepFloats));

                UINT32 pad = 0;
                if (FAILED(renC->GetCurrentPadding(&pad))) break;
                UINT32 avail = renFrames - pad;
                UINT32 frames = static_cast<UINT32>(std::min<size_t>(avail, q.size() / 2));
                if (frames > 0) {
                    BYTE* d = nullptr;
                    if (SUCCEEDED(ren->GetBuffer(frames, &d))) {
                        float* o = reinterpret_cast<float*>(d);
                        float g = muted_.load() ? 0.0f : volume_.load() / 100.0f;
                        for (UINT32 i = 0; i < frames * 2; ++i) {
                            o[i] = q.front() * g;
                            q.pop_front();
                        }
                        ren->ReleaseBuffer(frames, 0);
                    }
                }
            }
            capC->Stop();
            renC->Stop();
        }
    }

    if (evCap) CloseHandle(evCap);
    if (evRen) CloseHandle(evRen);
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    running_ = false;
    CoUninitialize();
}
