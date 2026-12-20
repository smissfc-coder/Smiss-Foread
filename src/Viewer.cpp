#include "Viewer.h"

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include "AudioPassthrough.h"
#include "MpvPlayer.h"
#include "Recorder.h"
#include "Renderer.h"
#include "Screenshot.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

constexpr int kHideSeconds = 3;

const ImVec4 kAccent(0.25f, 0.52f, 0.96f, 1.0f);
const ImVec4 kRed(0.86f, 0.22f, 0.22f, 1.0f);

struct Preset {
    int w;
    int h;
    int fps;
    const char* label;
};
const Preset kPresets[] = {
    {1920, 1080, 60, "1920x1080 @ 60"}, {1920, 1080, 30, "1920x1080 @ 30"}, {1280, 720, 60, "1280x720 @ 60"},
    {1280, 720, 30, "1280x720 @ 30"},   {2560, 1440, 30, "2560x1440 @ 30"}, {3840, 2160, 30, "3840x2160 @ 30"},
};
const int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));
const char* const kHwdec[] = {"auto-safe", "auto", "no", "d3d11va", "d3d11va-copy"};
const char* const kRange[] = {"auto", "full", "limited"};
const char* const kFitLabels[] = {"Keep window size", "Fit window to video", "Fit once, then stay"};

struct Aspect {
    const char* label;
    const char* ratio;
    bool stretch;
    bool fill;
};
const Aspect kAspects[] = {
    {"Auto (original)", "-1", false, false}, {"16:9", "16:9", false, false},          {"4:3", "4:3", false, false},
    {"21:9", "21:9", false, false},           {"Stretch to window", "-1", true, false}, {"Fill window (crop)", "-1", false, true},
};
const int kAspectCount = static_cast<int>(sizeof(kAspects) / sizeof(kAspects[0]));

struct Shortcut {
    const char* keys;
    const char* what;
};
const Shortcut kShortcuts[] = {
    {"Tab", "Switch between capture and player"},
    {"O", "Open a file"},
    {"F1", "Settings"},
    {"F9", "Start or stop recording (capture) / save clip (player)"},
    {"F11 or double-click", "Fullscreen"},
    {"F12", "Screenshot"},
    {"Esc", "Close a window, leave fullscreen, or quit"},
    {"Mouse wheel, Up, Down", "Volume"},
    {"R (capture)", "Cycle color range"},
    {"M", "Mute"},
    {"Space (player)", "Play or pause"},
    {"Left, Right (player)", "Seek 5 seconds"},
    {"Page Up, Page Down (player)", "Seek 60 seconds"},
    {"A, S (player)", "Next audio track, next subtitle track"},
    {"[ and ] (player)", "Slower, faster"},
    {"Backspace (player)", "Reset speed"},
};
const double kSpeeds[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0};

enum Pending { kNone = 0, kOpen, kFullscreen, kTab, kRecord, kClip, kShot, kApplyMode, kOpenRecent, kRestartAudio, kFitWindow };

struct App {
    ViewerConfig* cfg = nullptr;
    HWND hwnd = nullptr;
    Renderer renderer;
    MpvPlayer mpv;
    AudioPassthrough audio;
    Recorder rec;
    bool playerMode = false;
    bool captureOn = false;
    bool fullscreen = false;
    int rangeMode = 0;
    int audioVol = 100;
    WINDOWPLACEMENT prevPlacement = {sizeof(WINDOWPLACEMENT)};
    LONG_PTR prevStyle = 0;

    Pending pending = kNone;
    std::wstring pendingFile;
    Clock::time_point lastMove = Clock::now() - std::chrono::hours(1);
    int lastX = -1;
    int lastY = -1;
    bool barHover = false;
    bool menuHover = false;
    bool menuOpen = false;
    bool cursorHidden = false;
    bool showSettings = false;
    bool showHelp = false;
    bool showAbout = false;
    bool saved = false;
    int capFps = 0;
    int dispFps = 0;
    std::vector<std::wstring> audioDevices;
    bool audioListed = false;
    std::vector<std::wstring> recent;

    int fitMode = 0;
    bool fitPending = false;
    bool fittedOnce = false;
    Clock::time_point fitNotBefore;
    Clock::time_point fitDeadline;
    int aspectMode = 0;

    bool clipping = false;
    Clock::time_point clipStart;
    std::wstring clipPath;

    std::shared_ptr<Frame> lastFrame;
    CaptureRequest lastGood;
    std::string toast;
    Clock::time_point toastUntil = Clock::now();
};

App* g_app = nullptr;

std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string fmtTime(double s) {
    if (!(s > 0.0)) s = 0.0;
    int t = static_cast<int>(s);
    char b[32];
    if (t >= 3600) std::snprintf(b, sizeof(b), "%d:%02d:%02d", t / 3600, (t / 60) % 60, t % 60);
    else std::snprintf(b, sizeof(b), "%02d:%02d", t / 60, t % 60);
    return b;
}

void showToast(App& a, const std::string& msg) {
    a.toast = msg;
    a.toastUntil = Clock::now() + std::chrono::milliseconds(3000);
}

void addRecent(App& a, const std::wstring& path) {
    a.recent.erase(std::remove(a.recent.begin(), a.recent.end(), path), a.recent.end());
    a.recent.insert(a.recent.begin(), path);
    if (a.recent.size() > 8) a.recent.resize(8);
    saveRecent(a.recent);
}

bool ensureMpv(App& a) {
    if (a.mpv.ready()) return true;
    return a.mpv.init(a.renderer.device(), a.cfg->settings.volume, a.cfg->settings.hwdec);
}

bool startAudio(App& a) {
    if (!a.cfg->settings.audioEnabled) return false;
    std::wstring hint = a.cfg->settings.audioDevice.empty() ? a.cfg->capture->deviceName() : a.cfg->settings.audioDevice;
    a.audio.setVolume(a.audioVol);
    if (!a.audio.start(hint)) {
        std::fprintf(stderr, "No capture audio device matched. Pick one in the Audio menu or settings (F1).\n");
        return false;
    }
    return true;
}

void restartAudio(App& a) {
    a.audio.stop();
    if (a.captureOn) startAudio(a);
}

bool startCapture(App& a) {
    if (a.captureOn) return true;
    if (!a.cfg->capture->open(a.cfg->settings.device)) return false;
    a.captureOn = a.cfg->capture->start(*a.cfg->queue);
    if (a.captureOn) startAudio(a);
    return a.captureOn;
}

void stopCapture(App& a) {
    a.rec.stop();
    a.audio.stop();
    if (!a.captureOn) return;
    a.cfg->capture->stop();
    a.captureOn = false;
}

void applyCaptureMode(App& a) {
    if (a.playerMode) {
        showToast(a, "Switch to capture mode first");
        return;
    }
    Settings& s = a.cfg->settings;
    stopCapture(a);

    CaptureRequest req;
    req.width = s.width;
    req.height = s.height;
    req.fps = s.fps;
    req.format = PixelFormat::YUY2;
    a.cfg->capture->setRequest(req);
    if (startCapture(a)) {
        a.lastGood = req;
        char b[96];
        std::snprintf(b, sizeof(b), "Capture mode: %ux%u @ %d", s.width, s.height, s.fps);
        showToast(a, b);
        return;
    }

    s.width = a.lastGood.width;
    s.height = a.lastGood.height;
    s.fps = static_cast<int>(a.lastGood.fps + 0.5);
    a.cfg->capture->setRequest(a.lastGood);
    if (startCapture(a)) showToast(a, "The card does not offer that mode. Kept the previous one.");
    else showToast(a, "Could not reopen the capture device");
}

void toggleRecord(App& a) {
    if (a.rec.recording()) {
        a.rec.stop();
        return;
    }
    if (!a.captureOn || a.playerMode) return;
    a.rec.start(a.cfg->settings.fps, a.cfg->settings.recordMbps, a.audio.running());
}

void stopClip(App& a) {
    if (!a.clipping) return;
    a.mpv.commandv({"set", "stream-record", ""});
    a.clipping = false;
}

void toggleClip(App& a) {
    if (a.clipping) {
        stopClip(a);
        return;
    }
    if (!a.playerMode || !a.mpv.ready()) return;

    wchar_t vids[MAX_PATH] = {};
    fs::path dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYVIDEO | CSIDL_FLAG_CREATE, nullptr, SHGFP_TYPE_CURRENT, vids))) dir = vids;
    else dir = fs::temp_directory_path();
    dir /= L"Smiss Captures";
    std::error_code ec;
    fs::create_directories(dir, ec);

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[64];
    swprintf(name, 64, L"Clip_%04d-%02d-%02d_%02d-%02d-%02d.mkv", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    a.clipPath = (dir / name).wstring();
    a.mpv.commandv({"set", "stream-record", toUtf8(a.clipPath)});
    a.clipping = true;
    a.clipStart = Clock::now();
}

void takeScreenshot(App& a) {
    wchar_t pics[MAX_PATH] = {};
    fs::path dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES | CSIDL_FLAG_CREATE, nullptr, SHGFP_TYPE_CURRENT, pics))) dir = pics;
    else dir = fs::temp_directory_path();
    dir /= L"Smiss Captures";
    std::error_code ec;
    fs::create_directories(dir, ec);

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[64];
    swprintf(name, 64, L"Screenshot_%04d-%02d-%02d_%02d-%02d-%02d.png", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    const fs::path file = dir / name;

    if (a.playerMode) {
        if (!a.mpv.ready()) return;
        a.mpv.commandv({"screenshot-to-file", toUtf8(file.wstring())});
        showToast(a, "Screenshot saved: " + toUtf8(file.filename().wstring()));
        return;
    }
    if (!a.lastFrame) {
        showToast(a, "No frame to save yet");
        return;
    }
    const bool full = (a.rangeMode == 0) ? a.lastFrame->fullRange : (a.rangeMode == 1);
    if (saveFramePng(*a.lastFrame, full, file.wstring())) showToast(a, "Screenshot saved: " + toUtf8(file.filename().wstring()));
    else showToast(a, "Could not save the screenshot");
}

void setPlayerMode(App& a, bool player) {
    if (player == a.playerMode) return;
    if (player) {
        if (!ensureMpv(a)) {
            SetWindowTextW(a.hwnd, L"Smiss Capture | Player unavailable (libmpv not found)");
            return;
        }
        stopCapture(a);
        a.playerMode = true;
    } else {
        stopClip(a);
        a.mpv.command("set", "pause", "yes");
        if (!startCapture(a)) {
            SetWindowTextW(a.hwnd, L"Smiss Capture | Could not open capture device");
            return;
        }
        a.playerMode = false;
    }
}

bool fitWindow(App& a) {
    if (!a.playerMode || a.fullscreen || IsZoomed(a.hwnd)) return false;
    const double dw = a.mpv.getDouble("dwidth", 0.0);
    const double dh = a.mpv.getDouble("dheight", 0.0);
    if (dw < 16.0 || dh < 16.0) return false;

    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(MonitorFromWindow(a.hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    const double workW = static_cast<double>(mi.rcWork.right - mi.rcWork.left);
    const double workH = static_cast<double>(mi.rcWork.bottom - mi.rcWork.top);

    const double limit = std::min(workW * 0.9 / dw, workH * 0.9 / dh);
    double scale = std::min(1.0, limit);
    if (dw * scale < 640.0) scale = std::min(640.0 / dw, limit);
    const int cw = std::max(320, static_cast<int>(dw * scale + 0.5));
    const int ch = std::max(180, static_cast<int>(dh * scale + 0.5));

    RECT r = {0, 0, cw, ch};
    AdjustWindowRectEx(&r, static_cast<DWORD>(GetWindowLongPtrW(a.hwnd, GWL_STYLE)), FALSE,
                       static_cast<DWORD>(GetWindowLongPtrW(a.hwnd, GWL_EXSTYLE)));
    const int ww = r.right - r.left;
    const int wh = r.bottom - r.top;
    const int x = mi.rcWork.left + (static_cast<int>(workW) - ww) / 2;
    const int y = mi.rcWork.top + (static_cast<int>(workH) - wh) / 2;
    SetWindowPos(a.hwnd, nullptr, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
    return true;
}

void armFit(App& a) {
    if (a.fitMode == 1 || (a.fitMode == 2 && !a.fittedOnce)) {
        a.fitPending = true;
        a.fitNotBefore = Clock::now() + std::chrono::milliseconds(400);
        a.fitDeadline = Clock::now() + std::chrono::seconds(6);
    }
}

void setAspect(App& a) {
    if (!a.mpv.ready()) return;
    const Aspect& s = kAspects[a.aspectMode];
    a.mpv.commandv({"set", "keepaspect", s.stretch ? "no" : "yes"});
    a.mpv.commandv({"set", "panscan", s.fill ? "1.0" : "0.0"});
    a.mpv.commandv({"set", "video-aspect-override", s.ratio});
}

void openFile(App& a, const std::wstring& path) {
    if (!ensureMpv(a)) {
        SetWindowTextW(a.hwnd, L"Smiss Capture | Player unavailable (libmpv not found)");
        return;
    }
    stopClip(a);
    setPlayerMode(a, true);
    a.mpv.loadFile(path);
    addRecent(a, path);
    armFit(a);
}

void openDialog(App& a) {
    wchar_t file[MAX_PATH * 4] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = a.hwnd;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.lpstrFilter = L"Media files\0*.mp4;*.mkv;*.avi;*.mov;*.webm;*.ts;*.m2ts;*.wmv;*.mp3;*.flac;*.wav;*.m4a;*.ogg;*.opus\0All files\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (GetOpenFileNameW(&ofn)) openFile(a, file);
}

void toggleFullscreen(App& a) {
    if (!a.fullscreen) {
        GetWindowPlacement(a.hwnd, &a.prevPlacement);
        a.prevStyle = GetWindowLongPtrW(a.hwnd, GWL_STYLE);
        MONITORINFO mi = {sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(a.hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrW(a.hwnd, GWL_STYLE, a.prevStyle & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
        SetWindowPos(a.hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        a.fullscreen = true;
    } else {
        SetWindowLongPtrW(a.hwnd, GWL_STYLE, a.prevStyle);
        SetWindowPlacement(a.hwnd, &a.prevPlacement);
        SetWindowPos(a.hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        a.fullscreen = false;
    }
}

void changeVolume(App& a, int delta) {
    if (a.playerMode) {
        a.mpv.command("osd-auto", "add", "volume", delta > 0 ? "5" : "-5");
    } else {
        a.audioVol += delta;
        if (a.audioVol < 0) a.audioVol = 0;
        if (a.audioVol > 100) a.audioVol = 100;
        a.audio.setVolume(a.audioVol);
    }
}

void cycleRange(App& a) {
    a.rangeMode = (a.rangeMode + 1) % 3;
    a.renderer.setRangeOverride(a.rangeMode);
}

void refreshAudioDevices(App& a) {
    a.audioDevices = AudioPassthrough::listCaptureDevices();
    a.audioListed = true;
}

void openSettings(App& a) {
    refreshAudioDevices(a);
    a.saved = false;
    a.showSettings = true;
}

ImVec4 scaled(const ImVec4& c, float k) {
    return ImVec4(std::min(c.x * k, 1.0f), std::min(c.y * k, 1.0f), std::min(c.z * k, 1.0f), c.w);
}

void initUi(App& a) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    ImFont* font = io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 19.0f);
    io.FontGlobalScale = font ? 1.0f : 1.4f;

    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 8.0f;
    st.ChildRounding = 6.0f;
    st.PopupRounding = 8.0f;
    st.FrameRounding = 7.0f;
    st.GrabRounding = 7.0f;
    st.TabRounding = 7.0f;
    st.ScrollbarRounding = 8.0f;
    st.WindowBorderSize = 0.0f;
    st.PopupBorderSize = 1.0f;
    st.FrameBorderSize = 0.0f;
    st.WindowPadding = ImVec2(14.0f, 12.0f);
    st.FramePadding = ImVec2(12.0f, 7.0f);
    st.ItemSpacing = ImVec2(10.0f, 9.0f);
    st.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    st.GrabMinSize = 14.0f;

    const ImVec4 bg(0.07f, 0.08f, 0.10f, 1.0f);
    const ImVec4 panel(0.10f, 0.11f, 0.14f, 1.0f);
    const ImVec4 field(0.15f, 0.17f, 0.22f, 1.0f);
    const ImVec4 btn(0.18f, 0.21f, 0.28f, 1.0f);
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = panel;
    c[ImGuiCol_Border] = ImVec4(0.22f, 0.25f, 0.32f, 1.0f);
    c[ImGuiCol_MenuBarBg] = panel;
    c[ImGuiCol_TitleBg] = panel;
    c[ImGuiCol_TitleBgActive] = panel;
    c[ImGuiCol_FrameBg] = field;
    c[ImGuiCol_FrameBgHovered] = scaled(field, 1.25f);
    c[ImGuiCol_FrameBgActive] = scaled(field, 1.45f);
    c[ImGuiCol_Button] = btn;
    c[ImGuiCol_ButtonHovered] = scaled(btn, 1.3f);
    c[ImGuiCol_ButtonActive] = kAccent;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = scaled(kAccent, 1.2f);
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_Header] = ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.35f);
    c[ImGuiCol_HeaderHovered] = ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.55f);
    c[ImGuiCol_HeaderActive] = ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.75f);
    c[ImGuiCol_Separator] = ImVec4(0.22f, 0.25f, 0.32f, 1.0f);
    c[ImGuiCol_Tab] = panel;
    c[ImGuiCol_TabHovered] = scaled(kAccent, 0.9f);
    c[ImGuiCol_TabSelected] = kAccent;
    c[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.58f, 0.65f, 1.0f);

    ImGui_ImplWin32_Init(a.hwnd);
    ImGui_ImplDX11_Init(a.renderer.device(), a.renderer.context());
}

void shutdownUi() {
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

bool pill(const char* label, const ImVec4& col) {
    ImGui::PushStyleColor(ImGuiCol_Button, col);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, scaled(col, 1.18f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, scaled(col, 0.8f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 20.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(24.0f, ImGui::GetStyle().FramePadding.y));
    const bool r = ImGui::Button(label);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
    return r;
}

float buttonWidth(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

void alignRight(float width) {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiStyle& st = ImGui::GetStyle();
    const float after = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + st.ItemSpacing.x;
    const float wanted = io.DisplaySize.x - st.WindowPadding.x - width;
    ImGui::SameLine(std::max(after, wanted));
}

void drawMenuBar(App& a) {
    Settings& s = a.cfg->settings;
    if (!ImGui::BeginMainMenuBar()) return;
    a.menuHover = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByPopup);

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Open...", "O")) a.pending = kOpen;
        if (ImGui::BeginMenu("Open recent", !a.recent.empty())) {
            for (size_t i = 0; i < a.recent.size(); ++i) {
                const std::string name = toUtf8(fs::path(a.recent[i]).filename().wstring());
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::MenuItem(name.c_str())) {
                    a.pendingFile = a.recent[i];
                    a.pending = kOpenRecent;
                }
                ImGui::PopID();
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Screenshot", "F12")) a.pending = kShot;
        ImGui::Separator();
        if (ImGui::MenuItem("Exit", "Esc")) PostMessageW(a.hwnd, WM_CLOSE, 0, 0);
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Capture")) {
        if (ImGui::MenuItem(a.rec.recording() ? "Stop recording" : "Start recording", "F9", false, !a.playerMode)) a.pending = kRecord;
        if (ImGui::BeginMenu("Mode")) {
            for (int i = 0; i < kPresetCount; ++i) {
                const bool sel = static_cast<int>(s.width) == kPresets[i].w && static_cast<int>(s.height) == kPresets[i].h && s.fps == kPresets[i].fps;
                if (ImGui::MenuItem(kPresets[i].label, nullptr, sel)) {
                    s.width = static_cast<uint32_t>(kPresets[i].w);
                    s.height = static_cast<uint32_t>(kPresets[i].h);
                    s.fps = kPresets[i].fps;
                    a.pending = kApplyMode;
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Range")) {
            for (int i = 0; i < 3; ++i) {
                if (ImGui::MenuItem(kRange[i], nullptr, a.rangeMode == i)) {
                    a.rangeMode = i;
                    a.renderer.setRangeOverride(i);
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Audio")) {
            if (!a.audioListed) refreshAudioDevices(a);
            if (ImGui::MenuItem("Pass audio to speakers", nullptr, s.audioEnabled)) {
                s.audioEnabled = !s.audioEnabled;
                a.pending = kRestartAudio;
            }
            const bool muted = a.audio.muted();
            if (ImGui::MenuItem("Mute", "M", muted)) a.audio.setMuted(!muted);
            ImGui::Separator();
            ImGui::TextDisabled("Device");
            if (ImGui::MenuItem("Auto (match video device)", nullptr, s.audioDevice.empty())) {
                s.audioDevice.clear();
                a.pending = kRestartAudio;
            }
            for (size_t i = 0; i < a.audioDevices.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::MenuItem(toUtf8(a.audioDevices[i]).c_str(), nullptr, a.audioDevices[i] == s.audioDevice)) {
                    s.audioDevice = a.audioDevices[i];
                    a.pending = kRestartAudio;
                }
                ImGui::PopID();
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Player")) {
        const bool pm = a.playerMode;
        if (ImGui::MenuItem(a.clipping ? "Stop clip" : "Save clip", "F9", false, pm)) a.pending = kClip;
        ImGui::Separator();
        if (ImGui::MenuItem("Next audio track", "A", false, pm)) a.mpv.command("osd-auto", "cycle", "audio");
        if (ImGui::MenuItem("Next subtitle track", "S", false, pm)) a.mpv.command("osd-auto", "cycle", "sub");
        if (ImGui::BeginMenu("Speed", pm)) {
            const double cur = a.mpv.getDouble("speed", 1.0);
            for (double v : kSpeeds) {
                char label[16];
                std::snprintf(label, sizeof(label), "%.2fx", v);
                if (ImGui::MenuItem(label, nullptr, std::abs(cur - v) < 0.01)) a.mpv.commandv({"set", "speed", std::to_string(v)});
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Aspect ratio", pm)) {
            for (int i = 0; i < kAspectCount; ++i) {
                if (ImGui::MenuItem(kAspects[i].label, nullptr, a.aspectMode == i)) {
                    a.aspectMode = i;
                    setAspect(a);
                }
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("Fullscreen", "F11", a.fullscreen)) a.pending = kFullscreen;
        if (ImGui::MenuItem("Resize window to video", nullptr, false, a.playerMode && !a.fullscreen)) a.pending = kFitWindow;
        if (ImGui::MenuItem(a.playerMode ? "Switch to capture" : "Switch to player", "Tab")) a.pending = kTab;
        ImGui::Separator();
        if (ImGui::MenuItem("Settings...", "F1")) openSettings(a);
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("Keyboard shortcuts")) a.showHelp = true;
        if (ImGui::MenuItem("About")) a.showAbout = true;
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void drawBottomBar(App& a) {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiStyle& st = ImGui::GetStyle();
    ImGui::SetNextWindowPos(ImVec2(0.0f, io.DisplaySize.y), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, 0.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);

    if (ImGui::Begin("##bar", nullptr, flags)) {
        a.barHover = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);

        if (a.playerMode) {
            static bool dragging = false;
            static float dragPos = 0.0f;
            const double pos = a.mpv.getDouble("time-pos", 0.0);
            const double dur = a.mpv.getDouble("duration", 0.0);
            const std::string t = fmtTime(dragging ? dragPos : pos) + " / " + fmtTime(dur);
            const float tw = ImGui::CalcTextSize(t.c_str()).x + st.ItemSpacing.x;
            float cur = dragging ? dragPos : static_cast<float>(pos);
            const float maxv = dur > 1.0 ? static_cast<float>(dur) : 1.0f;

            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(st.FramePadding.x, 7.0f));
            ImGui::SetNextItemWidth(io.DisplaySize.x - st.WindowPadding.x * 2.0f - tw);
            if (ImGui::SliderFloat("##seek", &cur, 0.0f, maxv, "")) {
                dragging = true;
                dragPos = cur;
            }
            const bool seekHovered = ImGui::IsItemHovered();
            const ImVec2 mn = ImGui::GetItemRectMin();
            const ImVec2 mx = ImGui::GetItemRectMax();
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                a.mpv.commandv({"seek", std::to_string(cur), "absolute"});
                dragging = false;
            }
            ImGui::PopStyleVar();
            if (seekHovered && dur > 1.0 && mx.x > mn.x) {
                const float f = std::clamp((io.MousePos.x - mn.x) / (mx.x - mn.x), 0.0f, 1.0f);
                ImGui::SetTooltip("%s", fmtTime(f * dur).c_str());
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(t.c_str());

            const bool paused = a.mpv.getFlag("pause", false);
            const bool muted = a.mpv.getFlag("mute", false);
            if (pill(paused ? "Play" : "Pause", kAccent)) a.mpv.command("cycle", "pause");
            ImGui::SameLine();
            if (ImGui::Button("-10s")) a.mpv.command("seek", "-10");
            ImGui::SameLine();
            if (ImGui::Button("+10s")) a.mpv.command("seek", "10");
            ImGui::SameLine();
            if (ImGui::Button(muted ? "Unmute" : "Mute")) a.mpv.command("cycle", "mute");
            ImGui::SameLine();
            int vol = static_cast<int>(a.mpv.getDouble("volume", 100.0) + 0.5);
            ImGui::SetNextItemWidth(130.0f);
            if (ImGui::SliderInt("##vol", &vol, 0, 130, "vol %d%%")) a.mpv.commandv({"set", "volume", std::to_string(vol)});
            ImGui::SameLine();
            char sp[24];
            std::snprintf(sp, sizeof(sp), "%.2fx", a.mpv.getDouble("speed", 1.0));
            if (ImGui::Button("-")) a.mpv.command("add", "speed", "-0.25");
            ImGui::SameLine();
            if (ImGui::Button(sp)) a.mpv.command("set", "speed", "1");
            ImGui::SameLine();
            if (ImGui::Button("+")) a.mpv.command("add", "speed", "0.25");

            std::string clipLabel = "Save clip###clip";
            if (a.clipping) {
                const double secs = std::chrono::duration<double>(Clock::now() - a.clipStart).count();
                clipLabel = "Stop clip " + fmtTime(secs) + "###clip";
            }
            const float rw = buttonWidth("Snap") + buttonWidth(clipLabel.c_str()) + buttonWidth("Fullscreen") + st.ItemSpacing.x * 2.0f;
            alignRight(rw);
            if (ImGui::Button("Snap")) a.pending = kShot;
            ImGui::SameLine();
            if (a.clipping) ImGui::PushStyleColor(ImGuiCol_Button, kRed);
            if (ImGui::Button(clipLabel.c_str())) a.pending = kClip;
            if (a.clipping) ImGui::PopStyleColor();
            ImGui::SameLine();
            if (ImGui::Button("Fullscreen")) a.pending = kFullscreen;
        } else {
            const bool recNow = a.rec.recording();
            if (recNow) ImGui::TextColored(kRed, "REC %s", fmtTime(a.rec.elapsedSeconds()).c_str());
            else ImGui::TextColored(kAccent, "LIVE");
            ImGui::SameLine();
            const char* audioTxt = !a.audio.running() ? "no audio" : (a.audio.muted() ? "muted" : "audio on");
            ImGui::TextDisabled("%d fps in   |   %d fps shown   |   range %s   |   %s", a.capFps, a.dispFps, kRange[a.rangeMode], audioTxt);
            const std::wstring recStatus = a.rec.status();
            if (!recNow && !recStatus.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(kRed, "%s", toUtf8(recStatus).c_str());
            }

            if (pill(recNow ? "Stop recording" : "Record", recNow ? kRed : kAccent)) a.pending = kRecord;
            ImGui::SameLine();
            if (ImGui::Button(a.audio.muted() ? "Unmute" : "Mute")) a.audio.setMuted(!a.audio.muted());
            ImGui::SameLine();
            int v = a.audioVol;
            ImGui::SetNextItemWidth(150.0f);
            if (ImGui::SliderInt("##avol", &v, 0, 100, "vol %d%%")) {
                a.audioVol = v;
                a.audio.setVolume(v);
            }
            ImGui::SameLine();
            char rb[32];
            std::snprintf(rb, sizeof(rb), "Range: %s", kRange[a.rangeMode]);
            if (ImGui::Button(rb)) cycleRange(a);

            const float rw = buttonWidth("Snap") + buttonWidth("Fullscreen") + st.ItemSpacing.x;
            alignRight(rw);
            if (ImGui::Button("Snap")) a.pending = kShot;
            ImGui::SameLine();
            if (ImGui::Button("Fullscreen")) a.pending = kFullscreen;
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void drawShortcutTable() {
    if (ImGui::BeginTable("shortcuts", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Keys", ImGuiTableColumnFlags_WidthFixed, 260.0f);
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
        for (const Shortcut& sc : kShortcuts) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(kAccent, "%s", sc.keys);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(sc.what);
        }
        ImGui::EndTable();
    }
}

void drawSettings(App& a) {
    ImGuiIO& io = ImGui::GetIO();
    Settings& s = a.cfg->settings;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(640.0f, 470.0f), ImGuiCond_Appearing);
    bool open = true;
    if (ImGui::Begin("Settings", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        const float footer = ImGui::GetFrameHeightWithSpacing() + 8.0f;
        if (ImGui::BeginChild("##tabs", ImVec2(0.0f, -footer), false)) {
            if (ImGui::BeginTabBar("settingsTabs")) {
                if (ImGui::BeginTabItem("General")) {
                    ImGui::Spacing();
                    ImGui::Checkbox("Start in fullscreen", &s.fullscreen);
                    ImGui::TextDisabled("Settings are stored in settings.ini next to the program.");
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Capture")) {
                    ImGui::Spacing();
                    int cur = -1;
                    for (int i = 0; i < kPresetCount; ++i) {
                        if (static_cast<int>(s.width) == kPresets[i].w && static_cast<int>(s.height) == kPresets[i].h && s.fps == kPresets[i].fps) cur = i;
                    }
                    char custom[64];
                    std::snprintf(custom, sizeof(custom), "%ux%u @ %d", s.width, s.height, s.fps);
                    ImGui::SetNextItemWidth(360.0f);
                    if (ImGui::BeginCombo("Mode (YUY2)", cur >= 0 ? kPresets[cur].label : custom)) {
                        for (int i = 0; i < kPresetCount; ++i) {
                            if (ImGui::Selectable(kPresets[i].label, i == cur)) {
                                s.width = static_cast<uint32_t>(kPresets[i].w);
                                s.height = static_cast<uint32_t>(kPresets[i].h);
                                s.fps = kPresets[i].fps;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    if (ImGui::Button("Apply capture mode now")) a.pending = kApplyMode;
                    ImGui::SetNextItemWidth(360.0f);
                    if (ImGui::BeginCombo("Color range", kRange[a.rangeMode])) {
                        for (int i = 0; i < 3; ++i) {
                            if (ImGui::Selectable(kRange[i], i == a.rangeMode)) {
                                a.rangeMode = i;
                                a.renderer.setRangeOverride(i);
                            }
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Audio")) {
                    ImGui::Spacing();
                    ImGui::Checkbox("Pass capture audio to speakers", &s.audioEnabled);
                    const std::string preview = s.audioDevice.empty() ? std::string("Auto (match video device)") : toUtf8(s.audioDevice);
                    ImGui::SetNextItemWidth(400.0f);
                    if (ImGui::BeginCombo("Audio device", preview.c_str())) {
                        if (ImGui::Selectable("Auto (match video device)", s.audioDevice.empty())) s.audioDevice.clear();
                        for (size_t i = 0; i < a.audioDevices.size(); ++i) {
                            ImGui::PushID(static_cast<int>(i));
                            if (ImGui::Selectable(toUtf8(a.audioDevices[i]).c_str(), a.audioDevices[i] == s.audioDevice)) s.audioDevice = a.audioDevices[i];
                            ImGui::PopID();
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SetNextItemWidth(400.0f);
                    if (ImGui::SliderInt("Audio volume", &a.audioVol, 0, 100)) a.audio.setVolume(a.audioVol);
                    if (ImGui::Button("Apply audio now")) a.pending = kRestartAudio;
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Recording")) {
                    ImGui::Spacing();
                    ImGui::SetNextItemWidth(400.0f);
                    ImGui::SliderInt("Video bitrate (Mbps)", &s.recordMbps, 5, 60);
                    ImGui::TextDisabled("Recordings and clips: Videos/Smiss Captures");
                    ImGui::TextDisabled("Screenshots: Pictures/Smiss Captures");
                    const std::wstring lastPath = a.rec.path();
                    if (!lastPath.empty()) ImGui::TextDisabled("Last recording: %s", toUtf8(lastPath).c_str());
                    if (!a.clipPath.empty()) ImGui::TextDisabled("Last clip: %s", toUtf8(a.clipPath).c_str());
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Player")) {
                    ImGui::Spacing();
                    ImGui::SetNextItemWidth(360.0f);
                    if (ImGui::BeginCombo("When opening a video", kFitLabels[a.fitMode])) {
                        for (int i = 0; i < 3; ++i) {
                            if (ImGui::Selectable(kFitLabels[i], i == a.fitMode)) a.fitMode = i;
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SetNextItemWidth(360.0f);
                    if (ImGui::BeginCombo("Hardware decoding", s.hwdec.c_str())) {
                        for (const char* h : kHwdec) {
                            if (ImGui::Selectable(h, s.hwdec == h)) s.hwdec = h;
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SetNextItemWidth(360.0f);
                    ImGui::SliderInt("Start volume", &s.volume, 0, 130);
                    ImGui::TextDisabled("Hardware decoding and start volume apply after restart.");
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Shortcuts")) {
                    ImGui::Spacing();
                    drawShortcutTable();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::EndChild();

        if (ImGui::Button("Save")) {
            s.rangeMode = a.rangeMode;
            s.audioVolume = a.audioVol;
            saveSettings(s);
            saveWindowFit(a.fitMode);
            a.saved = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Close")) open = false;
        if (a.saved) {
            ImGui::SameLine();
            ImGui::TextColored(kAccent, "Saved");
        }
    }
    ImGui::End();
    if (!open) a.showSettings = false;
}

void drawHelp(App& a) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(640.0f, 0.0f), ImGuiCond_Appearing);
    bool open = true;
    if (ImGui::Begin("Keyboard shortcuts", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
        drawShortcutTable();
    }
    ImGui::End();
    if (!open) a.showHelp = false;
}

void drawAbout(App& a) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool open = true;
    if (ImGui::Begin("About", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(kAccent, "Smiss Capture");
        ImGui::TextUnformatted("Capture viewer, media player and recorder.");
        ImGui::TextDisabled("Media Foundation, WASAPI, libmpv and Dear ImGui.");
    }
    ImGui::End();
    if (!open) a.showAbout = false;
}

void drawToast(App& a) {
    if (Clock::now() >= a.toastUntil || a.toast.empty()) return;
    ImGui::SetNextWindowPos(ImVec2(16.0f, 52.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##toast", nullptr, flags)) ImGui::TextUnformatted(a.toast.c_str());
    ImGui::End();
}

void updateCursor(App& a, bool hide) {
    if (hide == a.cursorHidden) return;
    a.cursorHidden = hide;
    POINT pt;
    if (!GetCursorPos(&pt) || WindowFromPoint(pt) != a.hwnd) return;
    RECT rc;
    GetClientRect(a.hwnd, &rc);
    ScreenToClient(a.hwnd, &pt);
    if (PtInRect(&rc, pt)) SetCursor(hide ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
}

void drawUi(App& a) {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    const bool recent = Clock::now() - a.lastMove < std::chrono::seconds(kHideSeconds);
    const bool windows = a.showSettings || a.showHelp || a.showAbout;
    const bool visible = recent || a.barHover || a.menuHover || a.menuOpen || windows;
    if (visible) {
        drawMenuBar(a);
        a.menuOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
        drawBottomBar(a);
    } else {
        a.barHover = false;
        a.menuHover = false;
        a.menuOpen = false;
    }
    if (a.showSettings) drawSettings(a);
    if (a.showHelp) drawHelp(a);
    if (a.showAbout) drawAbout(a);
    drawToast(a);
    updateCursor(a, !visible);

    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void onKey(App& a, WPARAM vk) {
    switch (vk) {
    case VK_F11: toggleFullscreen(a); return;
    case VK_F12: takeScreenshot(a); return;
    case VK_F9:
        if (a.playerMode) toggleClip(a);
        else toggleRecord(a);
        return;
    case VK_F1:
        if (a.showSettings) a.showSettings = false;
        else openSettings(a);
        return;
    case VK_ESCAPE:
        if (a.showHelp) a.showHelp = false;
        else if (a.showAbout) a.showAbout = false;
        else if (a.showSettings) a.showSettings = false;
        else if (a.fullscreen) toggleFullscreen(a);
        else DestroyWindow(a.hwnd);
        return;
    case VK_TAB: setPlayerMode(a, !a.playerMode); return;
    case 'O': openDialog(a); return;
    }

    if (!a.playerMode) {
        if (vk == 'R') {
            cycleRange(a);
        } else if (vk == 'M') {
            a.audio.setMuted(!a.audio.muted());
        } else if (vk == VK_UP) {
            changeVolume(a, 5);
        } else if (vk == VK_DOWN) {
            changeVolume(a, -5);
        }
        return;
    }

    switch (vk) {
    case VK_SPACE: a.mpv.command("osd-auto", "cycle", "pause"); break;
    case VK_LEFT: a.mpv.command("osd-auto", "seek", "-5"); break;
    case VK_RIGHT: a.mpv.command("osd-auto", "seek", "5"); break;
    case VK_PRIOR: a.mpv.command("osd-auto", "seek", "60"); break;
    case VK_NEXT: a.mpv.command("osd-auto", "seek", "-60"); break;
    case VK_UP: changeVolume(a, 5); break;
    case VK_DOWN: changeVolume(a, -5); break;
    case 'M': a.mpv.command("osd-auto", "cycle", "mute"); break;
    case 'A': a.mpv.command("osd-auto", "cycle", "audio"); break;
    case 'S': a.mpv.command("osd-auto", "cycle", "sub"); break;
    case VK_OEM_4: a.mpv.command("osd-auto", "add", "speed", "-0.1"); break;
    case VK_OEM_6: a.mpv.command("osd-auto", "add", "speed", "0.1"); break;
    case VK_BACK: a.mpv.command("osd-auto", "set", "speed", "1"); break;
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* a = g_app;
    if (a && ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    const bool uiMouse = a && ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse;
    switch (msg) {
    case WM_SIZE:
        if (a && wp != SIZE_MINIMIZED) a->renderer.resize(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_SETCURSOR:
        if (a && LOWORD(lp) == HTCLIENT) {
            SetCursor(a->cursorHidden ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
        if (a && !(ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput)) onKey(*a, wp);
        return 0;
    case WM_MOUSEMOVE:
        if (a) {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            if (x != a->lastX || y != a->lastY) {
                a->lastX = x;
                a->lastY = y;
                a->lastMove = Clock::now();
            }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (a && !uiMouse) changeVolume(*a, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 5 : -5);
        return 0;
    case WM_LBUTTONDBLCLK:
        if (a && !uiMouse) toggleFullscreen(*a);
        return 0;
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        wchar_t path[MAX_PATH * 4] = {};
        if (a && DragQueryFileW(drop, 0, path, MAX_PATH * 4)) openFile(*a, path);
        DragFinish(drop);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int runViewer(ViewerConfig& cfg) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SmissCaptureWnd";
    RegisterClassW(&wc);

    loadRecordSettings(cfg.settings);

    App app;
    app.cfg = &cfg;
    app.rangeMode = cfg.settings.rangeMode;
    app.audioVol = cfg.settings.audioVolume;
    app.recent = loadRecent();
    app.fitMode = loadWindowFit();
    app.lastGood.width = cfg.settings.width;
    app.lastGood.height = cfg.settings.height;
    app.lastGood.fps = cfg.settings.fps;
    app.lastGood.format = PixelFormat::YUY2;

    app.hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"Smiss Capture", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                               CW_USEDEFAULT, CW_USEDEFAULT, cfg.settings.windowWidth, cfg.settings.windowHeight,
                               nullptr, nullptr, inst, nullptr);
    if (!app.hwnd) return 1;

    if (!app.renderer.init(app.hwnd)) {
        std::fprintf(stderr, "Renderer init failed.\n");
        return 1;
    }
    app.renderer.setRangeOverride(app.rangeMode);
    initUi(app);
    app.renderer.setOverlay([&app]() { drawUi(app); });
    cfg.queue->setTap([&app](const std::shared_ptr<Frame>& f) { app.rec.submitVideo(f); });
    app.audio.setTap([&app](const float* d, unsigned int n) { app.rec.submitAudio(d, n); });
    g_app = &app;

    if (cfg.startInPlayer) {
        setPlayerMode(app, true);
        if (app.playerMode && !cfg.file.empty()) {
            app.mpv.loadFile(cfg.file);
            armFit(app);
        }
    }
    if (!app.playerMode) {
        if (!startCapture(app)) {
            std::fprintf(stderr, "Could not open the capture device. Falling back to the player.\n");
            setPlayerMode(app, true);
            if (!app.playerMode) {
                g_app = nullptr;
                cfg.queue->setTap(nullptr);
                app.audio.setTap(nullptr);
                app.renderer.setOverlay(nullptr);
                shutdownUi();
                return 1;
            }
        }
    }
    if (cfg.settings.fullscreen) toggleFullscreen(app);

    using clock = std::chrono::steady_clock;
    auto lastTitle = clock::now();
    int shown = 0;
    int uploaded = 0;

    bool running = true;
    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        Pending p = app.pending;
        app.pending = kNone;
        if (p == kOpen) openDialog(app);
        else if (p == kOpenRecent) openFile(app, app.pendingFile);
        else if (p == kFullscreen) toggleFullscreen(app);
        else if (p == kTab) setPlayerMode(app, !app.playerMode);
        else if (p == kRecord) toggleRecord(app);
        else if (p == kClip) toggleClip(app);
        else if (p == kShot) takeScreenshot(app);
        else if (p == kApplyMode) applyCaptureMode(app);
        else if (p == kRestartAudio) restartAudio(app);
        else if (p == kFitWindow) {
            if (!fitWindow(app)) showToast(app, "Nothing to fit yet");
        }

        if (app.playerMode) {
            app.mpv.pumpEvents();
            if (app.fitPending) {
                const auto tnow = Clock::now();
                if (tnow > app.fitDeadline) {
                    app.fitPending = false;
                } else if (tnow >= app.fitNotBefore && fitWindow(app)) {
                    app.fitPending = false;
                    app.fittedOnce = true;
                }
            }
            app.renderer.drawExternalWithOverlay([&](ID3D11Texture2D* target) { app.mpv.render(target); });
            app.mpv.reportSwap();
        } else {
            if (auto f = cfg.queue->take()) {
                app.renderer.upload(*f);
                app.lastFrame = f;
                ++uploaded;
            }
            app.renderer.drawWithOverlay();
        }
        ++shown;

        auto now = clock::now();
        if (now - lastTitle >= std::chrono::seconds(1)) {
            wchar_t title[260];
            if (app.playerMode) {
                swprintf(title, 260, L"Smiss Capture  |  Player  |  display %d fps", shown);
            } else {
                const wchar_t* recTxt = app.rec.recording() ? L"[REC] " : L"";
                swprintf(title, 260, L"%lsSmiss Capture  |  capture %d fps  |  display %d fps", recTxt, uploaded, shown);
            }
            SetWindowTextW(app.hwnd, title);
            app.capFps = uploaded;
            app.dispFps = shown;
            lastTitle = now;
            shown = 0;
            uploaded = 0;
        }
    }

    g_app = nullptr;
    app.renderer.setOverlay(nullptr);
    stopClip(app);
    app.mpv.shutdown();
    stopCapture(app);
    cfg.queue->setTap(nullptr);
    app.audio.setTap(nullptr);
    shutdownUi();
    return 0;
}
