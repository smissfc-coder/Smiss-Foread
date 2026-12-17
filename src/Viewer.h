#pragma once
#include <string>

#include "MfVideoSource.h"
#include "Settings.h"

struct ViewerConfig {
    Settings settings;
    MfVideoSource* capture = nullptr;
    FrameQueue* queue = nullptr;
    std::wstring file;
    bool startInPlayer = false;
};

// Window with capture view and libmpv player modes. Returns 0 on success.
int runViewer(ViewerConfig& cfg);
