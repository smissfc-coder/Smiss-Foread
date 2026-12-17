#pragma once
#include <cstdint>
#include <string>

#include "Frame.h"

struct Settings {
    int device = 0;
    uint32_t width = 1920;
    uint32_t height = 1080;
    int fps = 60;
    PixelFormat format = PixelFormat::YUY2;
    int rangeMode = 0;  // 0 auto, 1 full, 2 limited
    int volume = 100;
    std::string hwdec = "auto-safe";
    int windowWidth = 1280;
    int windowHeight = 720;
    bool fullscreen = false;
    bool audioEnabled = true;
    std::wstring audioDevice;  // empty = match the video device name
    int audioVolume = 100;
};

// Reads settings.ini next to the exe. Creates it with defaults on first run.
Settings loadSettings();

// Writes every setting back to settings.ini.
void saveSettings(const Settings& s);
