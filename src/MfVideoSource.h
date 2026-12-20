#pragma once
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "IVideoSource.h"

struct CaptureRequest {
    uint32_t width = 1920;
    uint32_t height = 1080;
    double fps = 60.0;
    PixelFormat format = PixelFormat::YUY2;
};

class MfVideoSource : public IVideoSource {
public:
    explicit MfVideoSource(CaptureRequest req = {});
    ~MfVideoSource() override;

    bool open(int deviceIndex) override;
    bool start(FrameQueue& out) override;
    void stop() override;

    // Changes the requested mode; takes effect on the next open(). Call while stopped.
    void setRequest(const CaptureRequest& r) { req_ = r; }

    uint64_t framesCaptured() const { return count_.load(); }
    const std::wstring& deviceName() const { return name_; }

private:
    void run(FrameQueue& out);

    CaptureRequest req_;
    Microsoft::WRL::ComPtr<IMFMediaSource> source_;
    Microsoft::WRL::ComPtr<IMFSourceReader> reader_;
    std::wstring name_;
    bool fullRange_ = false;
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> count_{0};
    std::thread thread_;
};
