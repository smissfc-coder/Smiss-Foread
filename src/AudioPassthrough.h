#pragma once
#include <atomic>
#include <string>
#include <thread>
#include <vector>

// Captures the capture card's audio endpoint and plays it on the default output (WASAPI shared, event driven).
class AudioPassthrough {
public:
    ~AudioPassthrough();

    static std::vector<std::wstring> listCaptureDevices();

    // Picks the first capture endpoint whose name contains nameHint (case-insensitive).
    bool start(const std::wstring& nameHint);
    void stop();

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
};
