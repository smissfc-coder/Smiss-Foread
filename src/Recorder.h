#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Frame.h"

// Records the live capture to an MP4 (H.264 video, AAC audio) in Videos/Smiss Captures.
// submitVideo / submitAudio are cheap and safe to call from the capture threads.
class Recorder {
public:
    ~Recorder();

    bool start(int fps, int mbps, bool withAudio);
    void stop();
    bool recording() const { return recording_.load(); }

    void submitVideo(const std::shared_ptr<Frame>& f);
    void submitAudio(const float* interleavedStereo, unsigned int frames);

    double elapsedSeconds() const;
    std::wstring path() const;
    std::wstring status() const;
    uint64_t dropped() const { return dropped_.load(); }

private:
    struct VideoItem {
        std::shared_ptr<Frame> frame;
        int64_t pts = 0;
    };
    struct AudioItem {
        std::vector<int16_t> pcm;
        int64_t pts = 0;
    };

    void run();
    int64_t nowPts() const;
    void setStatus(const std::wstring& s);

    int fps_ = 60;
    int mbps_ = 20;
    bool withAudio_ = false;
    bool mfStarted_ = false;
    std::chrono::steady_clock::time_point start_;

    mutable std::mutex m_;
    std::condition_variable cv_;
    std::deque<VideoItem> vq_;
    std::deque<AudioItem> aq_;
    bool audioStarted_ = false;
    int64_t audioStartPts_ = 0;
    int64_t audioSamples_ = 0;
    std::wstring path_;
    std::wstring status_;

    std::atomic<bool> recording_{false};
    std::atomic<bool> stopping_{false};
    std::atomic<uint64_t> dropped_{0};
    std::thread th_;
};
