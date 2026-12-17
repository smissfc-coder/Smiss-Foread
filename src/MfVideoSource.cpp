#include "MfVideoSource.h"

#include <mferror.h>

#include <cmath>
#include <cstdio>

using Microsoft::WRL::ComPtr;

MfVideoSource::MfVideoSource(CaptureRequest req) : req_(req) {}

MfVideoSource::~MfVideoSource() { stop(); }

bool MfVideoSource::open(int deviceIndex) {
    stop();
    reader_.Reset();
    source_.Reset();

    ComPtr<IMFAttributes> attrs;
    if (FAILED(MFCreateAttributes(&attrs, 1))) return false;
    attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);

    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (FAILED(MFEnumDeviceSources(attrs.Get(), &devices, &count))) return false;

    bool ok = false;
    if (deviceIndex >= 0 && static_cast<UINT32>(deviceIndex) < count) {
        WCHAR* name = nullptr;
        UINT32 len = 0;
        if (SUCCEEDED(devices[deviceIndex]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, &len))) {
            name_ = name;
            CoTaskMemFree(name);
        }
        ok = SUCCEEDED(devices[deviceIndex]->ActivateObject(IID_PPV_ARGS(&source_)));
    }
    for (UINT32 i = 0; i < count; ++i) devices[i]->Release();
    CoTaskMemFree(devices);
    if (!ok) return false;

    ComPtr<IMFAttributes> readerAttrs;
    if (FAILED(MFCreateAttributes(&readerAttrs, 1))) return false;
    readerAttrs->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, TRUE);
    if (FAILED(MFCreateSourceReaderFromMediaSource(source_.Get(), readerAttrs.Get(), &reader_))) return false;

    const GUID wanted = (req_.format == PixelFormat::YUY2) ? MFVideoFormat_YUY2 : MFVideoFormat_NV12;

    for (DWORD i = 0;; ++i) {
        ComPtr<IMFMediaType> type;
        HRESULT hr = reader_->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, i, &type);
        if (FAILED(hr)) break;

        GUID sub = {};
        UINT32 w = 0, h = 0, num = 0, den = 1;
        type->GetGUID(MF_MT_SUBTYPE, &sub);
        MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h);
        MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &num, &den);
        double fps = den ? static_cast<double>(num) / den : 0.0;

        if (sub == wanted && w == req_.width && h == req_.height && std::fabs(fps - req_.fps) < 0.01) {
            UINT32 range = 0;
            type->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &range);
            fullRange_ = (range == MFNominalRange_0_255);
            return SUCCEEDED(reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type.Get()));
        }
    }
    std::fwprintf(stderr, L"Requested mode not offered by device.\n");
    return false;
}

bool MfVideoSource::start(FrameQueue& out) {
    if (!reader_ || running_.load()) return false;
    running_ = true;
    thread_ = std::thread([this, &out] { run(out); });
    return true;
}

void MfVideoSource::run(FrameQueue& out) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const uint32_t stride = (req_.format == PixelFormat::YUY2) ? req_.width * 2 : req_.width;

    while (running_.load()) {
        DWORD streamIndex = 0, flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = reader_->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &streamIndex, &flags, &ts, &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
        if (!sample) continue;

        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;

        BYTE* p = nullptr;
        DWORD len = 0;
        if (FAILED(buffer->Lock(&p, nullptr, &len))) continue;

        auto frame = std::make_shared<Frame>();
        frame->width = req_.width;
        frame->height = req_.height;
        frame->stride = stride;
        frame->format = req_.format;
        frame->matrix = ColorMatrix::BT709;
        frame->fullRange = fullRange_;
        frame->timestamp100ns = ts;
        frame->data.assign(p, p + len);
        buffer->Unlock();

        out.push(std::move(frame));
        ++count_;
    }
    running_ = false;
    CoUninitialize();
}

void MfVideoSource::stop() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
    if (source_) {
        source_->Shutdown();
    }
    reader_.Reset();
    source_.Reset();
}
