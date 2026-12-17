#include "MfEnumerate.h"

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>

using Microsoft::WRL::ComPtr;

static std::wstring subtypeName(const GUID& g) {
    if (g == MFVideoFormat_NV12) return L"NV12";
    if (g == MFVideoFormat_YUY2) return L"YUY2";
    if (g == MFVideoFormat_UYVY) return L"UYVY";
    if (g == MFVideoFormat_P010) return L"P010";
    if (g == MFVideoFormat_MJPG) return L"MJPG";
    if (g == MFVideoFormat_H264) return L"H264";
    if (g == MFVideoFormat_RGB32) return L"RGB32";
    if (g == MFVideoFormat_RGB24) return L"RGB24";
    if (g == MFVideoFormat_I420) return L"I420";
    std::wstring s;
    DWORD d = g.Data1;
    for (int i = 0; i < 4; ++i) {
        wchar_t c = static_cast<wchar_t>((d >> (8 * i)) & 0xFF);
        s.push_back(c >= 32 && c < 127 ? c : L'?');
    }
    return s;
}

static void readModes(IMFMediaSource* source, std::vector<CaptureMode>& out) {
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromMediaSource(source, nullptr, &reader))) return;

    for (DWORD i = 0;; ++i) {
        ComPtr<IMFMediaType> type;
        HRESULT hr = reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, i, &type);
        if (hr == MF_E_NO_MORE_TYPES || FAILED(hr)) break;

        GUID sub = {};
        UINT32 w = 0, h = 0, num = 0, den = 1;
        type->GetGUID(MF_MT_SUBTYPE, &sub);
        MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h);
        MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &num, &den);

        CaptureMode m;
        m.width = w;
        m.height = h;
        m.fps = den ? static_cast<double>(num) / den : 0.0;
        m.subtype = subtypeName(sub);
        out.push_back(m);
    }

    std::sort(out.begin(), out.end(), [](const CaptureMode& a, const CaptureMode& b) {
        if (a.width * a.height != b.width * b.height) return a.width * a.height > b.width * b.height;
        if (a.fps != b.fps) return a.fps > b.fps;
        return a.subtype < b.subtype;
    });
    out.erase(std::unique(out.begin(), out.end(), [](const CaptureMode& a, const CaptureMode& b) {
        return a.width == b.width && a.height == b.height && a.fps == b.fps && a.subtype == b.subtype;
    }), out.end());
}

std::vector<CaptureDevice> enumerateCaptureDevices() {
    std::vector<CaptureDevice> result;

    ComPtr<IMFAttributes> attrs;
    if (FAILED(MFCreateAttributes(&attrs, 1))) return result;
    attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);

    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (FAILED(MFEnumDeviceSources(attrs.Get(), &devices, &count))) return result;

    for (UINT32 i = 0; i < count; ++i) {
        CaptureDevice dev;

        WCHAR* name = nullptr;
        UINT32 len = 0;
        if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, &len))) {
            dev.name = name;
            CoTaskMemFree(name);
        }

        ComPtr<IMFMediaSource> source;
        if (SUCCEEDED(devices[i]->ActivateObject(IID_PPV_ARGS(&source)))) {
            readModes(source.Get(), dev.modes);
            source->Shutdown();
        }
        devices[i]->ShutdownObject();
        devices[i]->Release();
        result.push_back(std::move(dev));
    }
    CoTaskMemFree(devices);
    return result;
}
