#include "Recorder.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <wrl/client.h>
#include <initguid.h>
#include <knownfolders.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

constexpr size_t kMaxVideoQueue = 180;
constexpr size_t kMaxAudioChunks = 2000;
constexpr int kSampleRate = 48000;

struct Writer {
    ComPtr<IMFSinkWriter> w;
    DWORD v = 0;
    DWORD a = 0;
    bool hasAudio = false;
};

void yuy2ToNv12(const Frame& f, uint8_t* dst) {
    const uint32_t w = f.width & ~1u;
    const uint32_t h = f.height & ~1u;
    uint8_t* yPlane = dst;
    uint8_t* uvPlane = dst + static_cast<size_t>(f.width) * f.height;
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* s = f.data.data() + static_cast<size_t>(y) * f.stride;
        uint8_t* d = yPlane + static_cast<size_t>(y) * f.width;
        for (uint32_t x = 0; x < w / 2; ++x) {
            d[2 * x] = s[4 * x];
            d[2 * x + 1] = s[4 * x + 2];
        }
    }
    for (uint32_t y = 0; y < h / 2; ++y) {
        const uint8_t* s0 = f.data.data() + static_cast<size_t>(2 * y) * f.stride;
        const uint8_t* s1 = s0 + f.stride;
        uint8_t* d = uvPlane + static_cast<size_t>(y) * f.width;
        for (uint32_t x = 0; x < w / 2; ++x) {
            d[2 * x] = static_cast<uint8_t>((s0[4 * x + 1] + s1[4 * x + 1] + 1) >> 1);
            d[2 * x + 1] = static_cast<uint8_t>((s0[4 * x + 3] + s1[4 * x + 3] + 1) >> 1);
        }
    }
}

#define TRY(expr, label)          \
    do {                          \
        hr = (expr);              \
        if (FAILED(hr)) return L##label; \
    } while (0)

const wchar_t* openWriter(const std::wstring& path, const Frame& f, int fps, int mbps, bool audio, Writer& out, HRESULT& hr) {
    ComPtr<IMFAttributes> attrs;
    TRY(MFCreateAttributes(&attrs, 4), "attributes");
    attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    attrs->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    TRY(MFCreateSinkWriterFromURL(path.c_str(), nullptr, attrs.Get(), &out.w), "create the file");

    const UINT32 range = f.fullRange ? MFNominalRange_0_255 : MFNominalRange_16_235;

    ComPtr<IMFMediaType> vo;
    TRY(MFCreateMediaType(&vo), "video type");
    vo->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    vo->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    vo->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(mbps) * 1000000u);
    vo->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    vo->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    vo->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, range);
    vo->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    vo->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    vo->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
    MFSetAttributeSize(vo.Get(), MF_MT_FRAME_SIZE, f.width, f.height);
    MFSetAttributeRatio(vo.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
    MFSetAttributeRatio(vo.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    TRY(out.w->AddStream(vo.Get(), &out.v), "add the video stream");

    ComPtr<IMFMediaType> vi;
    TRY(MFCreateMediaType(&vi), "video input type");
    vi->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    vi->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    vi->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    vi->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, range);
    vi->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    vi->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    vi->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
    MFSetAttributeSize(vi.Get(), MF_MT_FRAME_SIZE, f.width, f.height);
    MFSetAttributeRatio(vi.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
    MFSetAttributeRatio(vi.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    TRY(out.w->SetInputMediaType(out.v, vi.Get(), nullptr), "set the video input");

    if (audio) {
        ComPtr<IMFMediaType> ao;
        TRY(MFCreateMediaType(&ao), "audio type");
        ao->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        ao->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        ao->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        ao->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kSampleRate);
        ao->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        ao->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
        ao->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 1);
        ao->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);
        ao->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);
        TRY(out.w->AddStream(ao.Get(), &out.a), "add the audio stream");

        ComPtr<IMFMediaType> ai;
        TRY(MFCreateMediaType(&ai), "audio input type");
        ai->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        ai->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        ai->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        ai->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kSampleRate);
        ai->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        ai->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        ai->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kSampleRate * 4);
        TRY(out.w->SetInputMediaType(out.a, ai.Get(), nullptr), "set the audio input");
        out.hasAudio = true;
    }

    TRY(out.w->BeginWriting(), "start writing");
    return nullptr;
}

HRESULT writeBuffer(IMFSinkWriter* w, DWORD stream, const Frame* video, const int16_t* pcm, size_t pcmBytes, int64_t t, int64_t dur) {
    const DWORD size = video ? static_cast<DWORD>(static_cast<size_t>(video->width) * video->height * 3 / 2) : static_cast<DWORD>(pcmBytes);
    ComPtr<IMFMediaBuffer> buf;
    HRESULT hr = MFCreateMemoryBuffer(size, &buf);
    if (FAILED(hr)) return hr;
    BYTE* p = nullptr;
    hr = buf->Lock(&p, nullptr, nullptr);
    if (FAILED(hr)) return hr;
    if (video) yuy2ToNv12(*video, p);
    else std::memcpy(p, pcm, pcmBytes);
    buf->Unlock();
    buf->SetCurrentLength(size);
    ComPtr<IMFSample> s;
    hr = MFCreateSample(&s);
    if (FAILED(hr)) return hr;
    s->AddBuffer(buf.Get());
    s->SetSampleTime(t);
    s->SetSampleDuration(dur);
    return w->WriteSample(stream, s.Get());
}

}  // namespace

Recorder::~Recorder() {
    recording_ = false;
    stop();
}

int64_t Recorder::nowPts() const {
    using Unit = std::chrono::duration<int64_t, std::ratio<1, 10000000>>;
    return std::chrono::duration_cast<Unit>(std::chrono::steady_clock::now() - start_).count();
}

void Recorder::setStatus(const std::wstring& s) {
    std::lock_guard<std::mutex> lk(m_);
    status_ = s;
}

double Recorder::elapsedSeconds() const {
    if (!recording_.load()) return 0.0;
    return static_cast<double>(nowPts()) / 1e7;
}

std::wstring Recorder::path() const {
    std::lock_guard<std::mutex> lk(m_);
    return path_;
}

std::wstring Recorder::status() const {
    std::lock_guard<std::mutex> lk(m_);
    return status_;
}

bool Recorder::start(int fps, int mbps, bool withAudio) {
    if (recording_.load()) return false;
    stop();

    fs::path vids;
    PWSTR known = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &known)) && known) {
        vids = known;
        CoTaskMemFree(known);
    } else {
        vids = fs::temp_directory_path();
    }
    fs::path dir = vids / L"Smiss Captures";
    std::error_code ec;
    fs::create_directories(dir, ec);

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[64];
    swprintf(name, 64, L"Capture_%04d-%02d-%02d_%02d-%02d-%02d.mp4", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    if (FAILED(MFStartup(MF_VERSION))) {
        setStatus(L"Recording failed: Media Foundation did not start");
        return false;
    }
    mfStarted_ = true;

    {
        std::lock_guard<std::mutex> lk(m_);
        vq_.clear();
        aq_.clear();
        audioStarted_ = false;
        audioStartPts_ = 0;
        audioSamples_ = 0;
        path_ = (dir / name).wstring();
        status_.clear();
    }
    dropped_ = 0;
    fps_ = fps > 0 ? fps : 60;
    mbps_ = mbps;
    withAudio_ = withAudio;
    start_ = std::chrono::steady_clock::now();
    stopping_ = false;
    recording_ = true;
    th_ = std::thread([this] { run(); });
    return true;
}

void Recorder::stop() {
    recording_ = false;
    if (th_.joinable()) {
        {
            std::lock_guard<std::mutex> lk(m_);
            stopping_ = true;
        }
        cv_.notify_all();
        th_.join();
    }
    if (mfStarted_) {
        MFShutdown();
        mfStarted_ = false;
    }
}

void Recorder::submitVideo(const std::shared_ptr<Frame>& f) {
    if (!recording_.load() || !f || f->format != PixelFormat::YUY2) return;
    const int64_t pts = nowPts();
    {
        std::lock_guard<std::mutex> lk(m_);
        vq_.push_back({f, pts});
        while (vq_.size() > kMaxVideoQueue) {
            vq_.pop_front();
            ++dropped_;
        }
    }
    cv_.notify_one();
}

void Recorder::submitAudio(const float* d, unsigned int frames) {
    if (!recording_.load() || !withAudio_ || frames == 0) return;
    const int64_t now = nowPts();
    AudioItem item;
    item.pcm.resize(static_cast<size_t>(frames) * 2);
    for (size_t i = 0; i < item.pcm.size(); ++i) {
        float v = std::clamp(d[i], -1.0f, 1.0f);
        item.pcm[i] = static_cast<int16_t>(v * 32767.0f);
    }
    {
        std::lock_guard<std::mutex> lk(m_);
        if (!audioStarted_) {
            audioStarted_ = true;
            int64_t start = now - static_cast<int64_t>(frames) * 10000000 / kSampleRate;
            audioStartPts_ = start > 0 ? start : 0;
            audioSamples_ = 0;
        }
        item.pts = audioStartPts_ + audioSamples_ * 10000000 / kSampleRate;
        audioSamples_ += frames;
        aq_.push_back(std::move(item));
        while (aq_.size() > kMaxAudioChunks) aq_.pop_front();
    }
    cv_.notify_one();
}

void Recorder::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    auto fail = [this](const wchar_t* what, HRESULT hr) {
        wchar_t b[200];
        swprintf(b, 200, L"Recording failed: %ls (0x%08X)", what, static_cast<unsigned>(hr));
        setStatus(b);
        recording_ = false;
    };

    Writer wr;
    int64_t base = 0;
    {
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait(lk, [&] { return !vq_.empty() || stopping_.load(); });
        if (vq_.empty()) {
            CoUninitialize();
            return;
        }
        const Frame& first = *vq_.front().frame;
        const int64_t firstPts = vq_.front().pts;
        std::wstring path = path_;
        const bool audio = withAudio_;
        lk.unlock();

        HRESULT hr = S_OK;
        const wchar_t* err = openWriter(path, first, fps_, mbps_, audio, wr, hr);
        if (err) {
            fail(err, hr);
            CoUninitialize();
            return;
        }
        lk.lock();
        base = firstPts;
        if (!aq_.empty()) base = std::min(base, aq_.front().pts);
    }

    const int64_t frameDur = 10000000 / fps_;
    bool failed = false;
    for (;;) {
        std::vector<VideoItem> vs;
        std::vector<AudioItem> as;
        bool done = false;
        {
            std::unique_lock<std::mutex> lk(m_);
            cv_.wait_for(lk, std::chrono::milliseconds(100), [&] { return !vq_.empty() || !aq_.empty() || stopping_.load(); });
            while (!vq_.empty()) {
                vs.push_back(std::move(vq_.front()));
                vq_.pop_front();
            }
            while (!aq_.empty()) {
                as.push_back(std::move(aq_.front()));
                aq_.pop_front();
            }
            done = stopping_.load() && vs.empty() && as.empty();
        }

        size_t i = 0;
        size_t j = 0;
        while (!failed && (i < as.size() || j < vs.size())) {
            const bool takeAudio = j >= vs.size() || (i < as.size() && as[i].pts <= vs[j].pts);
            HRESULT hr = S_OK;
            if (takeAudio) {
                const AudioItem& a = as[i++];
                if (wr.hasAudio) {
                    const int64_t t = std::max<int64_t>(0, a.pts - base);
                    const int64_t dur = static_cast<int64_t>(a.pcm.size() / 2) * 10000000 / kSampleRate;
                    hr = writeBuffer(wr.w.Get(), wr.a, nullptr, a.pcm.data(), a.pcm.size() * sizeof(int16_t), t, dur);
                }
            } else {
                const VideoItem& v = vs[j++];
                const int64_t t = std::max<int64_t>(0, v.pts - base);
                hr = writeBuffer(wr.w.Get(), wr.v, v.frame.get(), nullptr, 0, t, frameDur);
            }
            if (FAILED(hr)) {
                fail(L"write a sample", hr);
                failed = true;
            }
        }
        if (done || failed) break;
    }

    HRESULT hr = wr.w->Finalize();
    if (FAILED(hr) && !failed) fail(L"finish the file", hr);
    CoUninitialize();
}
