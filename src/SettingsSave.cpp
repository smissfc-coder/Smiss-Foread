#include <windows.h>

#include <string>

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
