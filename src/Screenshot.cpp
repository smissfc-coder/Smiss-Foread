#include "Screenshot.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdint>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

inline uint8_t to8(float v) {
    v *= 255.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 255.0f) v = 255.0f;
    return static_cast<uint8_t>(v + 0.5f);
}

inline void put(uint8_t* d, float y, float cb, float cr) {
    const float r = y + 1.5748f * cr;
    const float g = y - 0.1873f * cb - 0.4681f * cr;
    const float b = y + 1.8556f * cb;
    d[0] = to8(b);
    d[1] = to8(g);
    d[2] = to8(r);
    d[3] = 255;
}

}  // namespace

bool saveFramePng(const Frame& f, bool fullRange, const std::wstring& path) {
    if (f.format != PixelFormat::YUY2 || f.width < 2 || f.height == 0) return false;
    if (f.data.size() < static_cast<size_t>(f.stride) * f.height) return false;

    const uint32_t w = f.width & ~1u;
    const uint32_t h = f.height;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4);

    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* s = f.data.data() + static_cast<size_t>(y) * f.stride;
        uint8_t* d = bgra.data() + static_cast<size_t>(y) * w * 4;
        for (uint32_t x = 0; x < w / 2; ++x) {
            const float y0 = s[4 * x];
            const float u = s[4 * x + 1];
            const float y1 = s[4 * x + 2];
            const float v = s[4 * x + 3];
            float cb, cr, ya, yb;
            if (fullRange) {
                cb = (u - 128.0f) / 255.0f;
                cr = (v - 128.0f) / 255.0f;
                ya = y0 / 255.0f;
                yb = y1 / 255.0f;
            } else {
                cb = (u - 128.0f) / 224.0f;
                cr = (v - 128.0f) / 224.0f;
                ya = (y0 - 16.0f) / 219.0f;
                yb = (y1 - 16.0f) / 219.0f;
            }
            put(d + 8 * x, ya, cb, cr);
            put(d + 8 * x + 4, yb, cb, cr);
        }
    }

    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return false;
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    if (FAILED(encoder->CreateNewFrame(&frame, &props))) return false;
    if (FAILED(frame->Initialize(props.Get()))) return false;
    if (FAILED(frame->SetSize(w, h))) return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt))) return false;
    if (FAILED(frame->WritePixels(h, w * 4, static_cast<UINT>(bgra.size()), bgra.data()))) return false;
    if (FAILED(frame->Commit())) return false;
    if (FAILED(encoder->Commit())) return false;
    return true;
}
