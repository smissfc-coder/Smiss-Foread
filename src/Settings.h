#pragma once
#include <cstdint>
#include <string>
#include <vector>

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
    int recordMbps = 20;  // recording video bitrate
};

// Reads settings.ini next to the exe. Creates it with defaults on first run.
Settings loadSettings();

// Reads the [record] section (kept separate from loadSettings).
void loadRecordSettings(Settings& s);

// Writes every setting back to settings.ini.
void saveSettings(const Settings& s);

// Recently opened files, stored in the [recent] section of settings.ini.
std::vector<std::wstring> loadRecent();
void saveRecent(const std::vector<std::wstring>& files);

// Window behaviour when opening a video: 0 keep size, 1 fit to video, 2 fit once.
int loadWindowFit();
void saveWindowFit(int mode);
