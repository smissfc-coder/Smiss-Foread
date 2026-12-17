#include "Settings.h"

#include <windows.h>

static std::wstring iniPath() {
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    std::wstring p = buf;
    size_t slash = p.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? L"" : p.substr(0, slash + 1)) + L"settings.ini";
}

static void ensureKey(const wchar_t* sec, const wchar_t* key, const wchar_t* def, const wchar_t* f) {
    wchar_t b[8] = {};
    GetPrivateProfileStringW(sec, key, L"\x01", b, 8, f);
    if (b[0] == L'\x01') WritePrivateProfileStringW(sec, key, def, f);
}

Settings loadSettings() {
    Settings s;
    const std::wstring p = iniPath();
    const wchar_t* f = p.c_str();

    if (GetFileAttributesW(f) == INVALID_FILE_ATTRIBUTES) {
        WritePrivateProfileStringW(L"capture", L"device", L"0", f);
        WritePrivateProfileStringW(L"capture", L"width", L"1920", f);
        WritePrivateProfileStringW(L"capture", L"height", L"1080", f);
        WritePrivateProfileStringW(L"capture", L"fps", L"60", f);
        WritePrivateProfileStringW(L"capture", L"format", L"YUY2", f);
        WritePrivateProfileStringW(L"capture", L"range", L"auto", f);
        WritePrivateProfileStringW(L"player", L"volume", L"100", f);
        WritePrivateProfileStringW(L"player", L"hwdec", L"auto-safe", f);
        WritePrivateProfileStringW(L"window", L"width", L"1280", f);
        WritePrivateProfileStringW(L"window", L"height", L"720", f);
        WritePrivateProfileStringW(L"window", L"fullscreen", L"0", f);
    }
    ensureKey(L"audio", L"enabled", L"1", f);
    ensureKey(L"audio", L"device", L"", f);
    ensureKey(L"audio", L"volume", L"100", f);

    s.device = static_cast<int>(GetPrivateProfileIntW(L"capture", L"device", 0, f));
    s.width = GetPrivateProfileIntW(L"capture", L"width", 1920, f);
    s.height = GetPrivateProfileIntW(L"capture", L"height", 1080, f);
    s.fps = static_cast<int>(GetPrivateProfileIntW(L"capture", L"fps", 60, f));

    wchar_t buf[256] = {};
    GetPrivateProfileStringW(L"capture", L"format", L"YUY2", buf, 64, f);
    s.format = (_wcsicmp(buf, L"NV12") == 0) ? PixelFormat::NV12 : PixelFormat::YUY2;

    GetPrivateProfileStringW(L"capture", L"range", L"auto", buf, 64, f);
    if (_wcsicmp(buf, L"full") == 0) s.rangeMode = 1;
    else if (_wcsicmp(buf, L"limited") == 0) s.rangeMode = 2;
    else s.rangeMode = 0;

    s.volume = static_cast<int>(GetPrivateProfileIntW(L"player", L"volume", 100, f));

    GetPrivateProfileStringW(L"player", L"hwdec", L"auto-safe", buf, 64, f);
    s.hwdec.clear();
    for (const wchar_t* c = buf; *c; ++c) {
        if (*c < 128) s.hwdec.push_back(static_cast<char>(*c));
    }
    if (s.hwdec.empty()) s.hwdec = "auto-safe";

    s.windowWidth = static_cast<int>(GetPrivateProfileIntW(L"window", L"width", 1280, f));
    s.windowHeight = static_cast<int>(GetPrivateProfileIntW(L"window", L"height", 720, f));
    s.fullscreen = GetPrivateProfileIntW(L"window", L"fullscreen", 0, f) != 0;

    s.audioEnabled = GetPrivateProfileIntW(L"audio", L"enabled", 1, f) != 0;
    GetPrivateProfileStringW(L"audio", L"device", L"", buf, 256, f);
    s.audioDevice = buf;
    s.audioVolume = static_cast<int>(GetPrivateProfileIntW(L"audio", L"volume", 100, f));
    return s;
}
