#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include "Frame.h"

// Newest-frame-only mailbox: a new frame replaces any unread one, so latency never builds up.
// An optional tap sees every pushed frame (used by the recorder so no frames are dropped).
class FrameQueue {
public:
    using Tap = std::function<void(const std::shared_ptr<Frame>&)>;

    void push(std::shared_ptr<Frame> f) {
        Tap tap;
        {
            std::lock_guard<std::mutex> lock(m_);
            latest_ = f;
            tap = tap_;
        }
        if (tap) tap(f);
    }
    std::shared_ptr<Frame> take() {
        std::lock_guard<std::mutex> lock(m_);
        return std::move(latest_);
    }
    void setTap(Tap t) {
        std::lock_guard<std::mutex> lock(m_);
        tap_ = std::move(t);
    }

private:
    std::mutex m_;
    std::shared_ptr<Frame> latest_;
    Tap tap_;
};
