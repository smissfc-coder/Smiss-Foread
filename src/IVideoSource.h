#pragma once
#include <memory>
#include "FrameQueue.h"

class IVideoSource {
public:
    virtual ~IVideoSource() = default;
    virtual bool open(int deviceIndex) = 0;
    virtual bool start(FrameQueue& out) = 0;
    virtual void stop() = 0;
};
