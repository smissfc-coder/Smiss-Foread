#pragma once
#include <memory>
#include <mutex>
#include "Frame.h"

// Newest-frame-only mailbox: a new frame replaces any unread one, so latency never builds up.
class FrameQueue {
public:
    void push(std::shared_ptr<Frame> f) {
        std::lock_guard<std::mutex> lock(m_);
        latest_ = std::move(f);
    }
    std::shared_ptr<Frame> take() {
        std::lock_guard<std::mutex> lock(m_);
        return std::move(latest_);
    }
private:
    std::mutex m_;
    std::shared_ptr<Frame> latest_;
};
