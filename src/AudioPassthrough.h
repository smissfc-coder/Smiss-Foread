#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Captures the capture card's audio endpoint and plays it on the default output (WASAPI shared, event driven).
class AudioPassthrough {
public:
    using Tap = std::function<void(const float* interleavedStereo, unsigned int frames)>;

    ~AudioPassthrough();

    static std::vector<std::wstring> listCaptureDevices();

    // Picks the first capture endpoint whose name contains nameHint (case-insensitive).
    bool start(const std::wstring& nameHint);
    void stop();

    // Receives every captured packet (48 kHz, float, stereo), before volume or mute are applied.
    void setTap(Tap t) {
        std::lock_guard<std::mutex> lock(tapMutex_);
        tap_ = std::move(t);
    }

    void setVolume(int percent) { volume_ = percent < 0 ? 0 : (percent > 100 ? 100 : percent); }
    void setMuted(bool m) { muted_ = m; }
    int volume() const { return volume_.load(); }
    bool muted() const { return muted_.load(); }
    bool running() const { return running_.load(); }
    const std::wstring& deviceName() const { return name_; }

private:
    void run();

    std::wstring id_;
    std::wstring name_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> muted_{false};
    std::atomic<int> volume_{100};
    std::thread thread_;
    std::mutex tapMutex_;
    Tap tap_;
};
