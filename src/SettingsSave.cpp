#include <windows.h>

#include <string>
#include <vector>

#include "Settings.h"

static std::wstring iniFilePath() {
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    std::wstring p = buf;
    const std::wstring seps = {L'/', static_cast<wchar_t>(92)};
    size_t slash = p.find_last_of(seps);
    return (slash == std::wstring::npos ? std::wstring() : p.substr(0, slash + 1)) + L"settings.ini";
}

static void put(const wchar_t* sec, const wchar_t* key, const std::wstring& v, const wchar_t* f) {
    WritePrivateProfileStringW(sec, key, v.c_str(), f);
}

void loadRecordSettings(Settings& s) {
    const std::wstring p = iniFilePath();
    int mbps = static_cast<int>(GetPrivateProfileIntW(L"record", L"mbps", 20, p.c_str()));
    if (mbps < 5) mbps = 5;
    if (mbps > 60) mbps = 60;
    s.recordMbps = mbps;
}

void saveSettings(const Settings& s) {
    const std::wstring p = iniFilePath();
    const wchar_t* f = p.c_str();

    put(L"capture", L"device", std::to_wstring(s.device), f);
    put(L"capture", L"width", std::to_wstring(s.width), f);
    put(L"capture", L"height", std::to_wstring(s.height), f);
    put(L"capture", L"fps", std::to_wstring(s.fps), f);
    put(L"capture", L"format", s.format == PixelFormat::NV12 ? L"NV12" : L"YUY2", f);
    put(L"capture", L"range", s.rangeMode == 1 ? L"full" : (s.rangeMode == 2 ? L"limited" : L"auto"), f);

    put(L"player", L"volume", std::to_wstring(s.volume), f);
    put(L"player", L"hwdec", std::wstring(s.hwdec.begin(), s.hwdec.end()), f);

    put(L"window", L"width", std::to_wstring(s.windowWidth), f);
    put(L"window", L"height", std::to_wstring(s.windowHeight), f);
    put(L"window", L"fullscreen", s.fullscreen ? L"1" : L"0", f);

    put(L"audio", L"enabled", s.audioEnabled ? L"1" : L"0", f);
    put(L"audio", L"device", s.audioDevice, f);
    put(L"audio", L"volume", std::to_wstring(s.audioVolume), f);

    put(L"record", L"mbps", std::to_wstring(s.recordMbps), f);
}

std::vector<std::wstring> loadRecent() {
    const std::wstring p = iniFilePath();
    std::vector<std::wstring> out;
    for (int i = 0; i < 8; ++i) {
        wchar_t key[8];
        swprintf(key, 8, L"f%d", i);
        wchar_t buf[1024] = {};
        GetPrivateProfileStringW(L"recent", key, L"", buf, 1024, p.c_str());
        if (buf[0]) out.push_back(buf);
    }
    return out;
}

void saveRecent(const std::vector<std::wstring>& files) {
    const std::wstring p = iniFilePath();
    for (int i = 0; i < 8; ++i) {
        wchar_t key[8];
        swprintf(key, 8, L"f%d", i);
        const std::wstring v = static_cast<size_t>(i) < files.size() ? files[static_cast<size_t>(i)] : std::wstring();
        put(L"recent", key, v, p.c_str());
    }
}

int loadWindowFit() {
    const std::wstring p = iniFilePath();
    int v = static_cast<int>(GetPrivateProfileIntW(L"player", L"fit", 0, p.c_str()));
    if (v < 0 || v > 2) v = 0;
    return v;
}

void saveWindowFit(int mode) {
    const std::wstring p = iniFilePath();
    put(L"player", L"fit", std::to_wstring(mode), p.c_str());
}
