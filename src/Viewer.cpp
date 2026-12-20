#include "Viewer.h"

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <chrono>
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
const char* const kHwdec[] = {"auto-safe", "auto", "no", "d3d11va", "d3d11va-copy"};
const char* const kRange[] = {"auto", "full", "limited"};

enum Pending { kNone = 0, kOpen, kFullscreen, kTab, kRecord, kClip, kShot, kApplyMode };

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
    Clock::time_point lastMove = Clock::now() - std::chrono::hours(1);
    int lastX = -1;
    int lastY = -1;
    bool barHover = false;
    bool cursorHidden = false;
    bool showSettings = false;
    bool saved = false;
    int capFps = 0;
    int dispFps = 0;
    std::vector<std::wstring> audioDevices;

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

bool ensureMpv(App& a) {
    if (a.mpv.ready()) return true;
    return a.mpv.init(a.renderer.device(), a.cfg->settings.volume, a.cfg->settings.hwdec);
}

bool startAudio(App& a) {
    if (!a.cfg->settings.audioEnabled) return false;
    std::wstring hint = a.cfg->settings.audioDevice.empty() ? a.cfg->capture->deviceName() : a.cfg->settings.audioDevice;
    a.audio.setVolume(a.audioVol);
    if (!a.audio.start(hint)) {
        std::fprintf(stderr, "No capture audio device matched. Pick one in the settings screen (F1).\n");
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

void openFile(App& a, const std::wstring& path) {
    if (!ensureMpv(a)) {
        SetWindowTextW(a.hwnd, L"Smiss Capture | Player unavailable (libmpv not found)");
        return;
    }
    stopClip(a);
    setPlayerMode(a, true);
    a.mpv.loadFile(path);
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

void openSettings(App& a) {
    a.audioDevices = AudioPassthrough::listCaptureDevices();
    a.saved = false;
    a.showSettings = true;
}

void initUi(App& a) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.FontGlobalScale = 1.25f;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();

    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0.0f;
    st.FrameRounding = 4.0f;
    st.GrabRounding = 4.0f;
    st.WindowBorderSize = 0.0f;
    st.PopupBorderSize = 1.0f;
    st.WindowPadding = ImVec2(12.0f, 10.0f);
    st.ItemSpacing = ImVec2(8.0f, 8.0f);

    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.10f, 0.13f, 1.0f);
    c[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.13f, 0.17f, 1.0f);
    c[ImGuiCol_TitleBg] = ImVec4(0.12f, 0.14f, 0.20f, 1.0f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.16f, 0.20f, 0.32f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(0.17f, 0.19f, 0.25f, 1.0f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.22f, 0.25f, 0.33f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.26f, 0.30f, 0.40f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.20f, 0.28f, 0.46f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.28f, 0.39f, 0.64f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.15f, 0.22f, 0.38f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.38f, 0.58f, 0.98f, 1.0f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.55f, 0.72f, 1.0f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.45f, 0.65f, 1.0f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.20f, 0.28f, 0.46f, 1.0f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.28f, 0.39f, 0.64f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.15f, 0.22f, 0.38f, 1.0f);

    ImGui_ImplWin32_Init(a.hwnd);
    ImGui_ImplDX11_Init(a.renderer.device(), a.renderer.context());
}

void shutdownUi() {
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

void drawActions(App& a) {
    if (ImGui::Button("Open")) a.pending = kOpen;
    ImGui::SameLine();
    if (ImGui::Button(a.playerMode ? "Capture" : "Player")) a.pending = kTab;
    ImGui::SameLine();
    if (ImGui::Button("Snap")) a.pending = kShot;
    ImGui::SameLine();
    if (ImGui::Button("Fullscreen")) a.pending = kFullscreen;
    ImGui::SameLine();
    if (ImGui::Button("Settings")) {
        if (a.showSettings) a.showSettings = false;
        else openSettings(a);
    }
}

void drawBar(App& a) {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiStyle& st = ImGui::GetStyle();
    const float rows = a.playerMode ? 3.0f : 2.0f;
    const float h = ImGui::GetFrameHeightWithSpacing() * rows + st.WindowPadding.y * 2.0f;
    ImGui::SetNextWindowPos(ImVec2(0.0f, io.DisplaySize.y - h));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, h));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##bar", nullptr, flags)) {
        a.barHover = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);

        if (a.playerMode) {
            static bool dragging = false;
            static float dragPos = 0.0f;
            double pos = a.mpv.getDouble("time-pos", 0.0);
            double dur = a.mpv.getDouble("duration", 0.0);
            std::string t = fmtTime(dragging ? dragPos : pos) + " / " + fmtTime(dur);
            float tw = ImGui::CalcTextSize(t.c_str()).x + st.ItemSpacing.x;
            float cur = dragging ? dragPos : static_cast<float>(pos);
            float maxv = dur > 1.0 ? static_cast<float>(dur) : 1.0f;
            ImGui::SetNextItemWidth(io.DisplaySize.x - st.WindowPadding.x * 2.0f - tw);
            if (ImGui::SliderFloat("##seek", &cur, 0.0f, maxv, "")) {
                dragging = true;
                dragPos = cur;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                a.mpv.commandv({"seek", std::to_string(cur), "absolute"});
                dragging = false;
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(t.c_str());

            bool paused = a.mpv.getFlag("pause", false);
            bool muted = a.mpv.getFlag("mute", false);
            if (ImGui::Button(paused ? "Play" : "Pause")) a.mpv.command("cycle", "pause");
            ImGui::SameLine();
            if (ImGui::Button("-10s")) a.mpv.command("seek", "-10");
            ImGui::SameLine();
            if (ImGui::Button("+10s")) a.mpv.command("seek", "10");
            ImGui::SameLine();
            if (ImGui::Button(muted ? "Unmute" : "Mute")) a.mpv.command("cycle", "mute");
            ImGui::SameLine();
            int vol = static_cast<int>(a.mpv.getDouble("volume", 100.0) + 0.5);
            ImGui::SetNextItemWidth(140.0f);
            if (ImGui::SliderInt("##vol", &vol, 0, 130, "vol %d%%")) a.mpv.commandv({"set", "volume", std::to_string(vol)});
            ImGui::SameLine();
            char sp[24];
            std::snprintf(sp, sizeof(sp), "%.2fx", a.mpv.getDouble("speed", 1.0));
            if (ImGui::Button("-")) a.mpv.command("add", "speed", "-0.25");
            ImGui::SameLine();
            if (ImGui::Button(sp)) a.mpv.command("set", "speed", "1");
            ImGui::SameLine();
            if (ImGui::Button("+")) a.mpv.command("add", "speed", "0.25");

            if (ImGui::Button("Audio track")) a.mpv.command("osd-auto", "cycle", "audio");
            ImGui::SameLine();
            if (ImGui::Button("Subtitles")) a.mpv.command("osd-auto", "cycle", "sub");
            ImGui::SameLine();
            const ImVec4 clipRed(0.95f, 0.25f, 0.25f, 1.0f);
            if (a.clipping) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.15f, 0.15f, 1.0f));
            if (ImGui::Button(a.clipping ? "Stop clip" : "Save clip")) a.pending = kClip;
            if (a.clipping) {
                ImGui::PopStyleColor();
                ImGui::SameLine();
                const double secs = std::chrono::duration<double>(Clock::now() - a.clipStart).count();
                ImGui::TextColored(clipRed, "CLIP %s", fmtTime(secs).c_str());
            }
            ImGui::SameLine();
            drawActions(a);
        } else {
            const ImVec4 red(0.95f, 0.25f, 0.25f, 1.0f);
            const bool recNow = a.rec.recording();
            if (recNow) ImGui::TextColored(red, "REC %s", fmtTime(a.rec.elapsedSeconds()).c_str());
            else ImGui::TextUnformatted("Capture");
            ImGui::SameLine();
            const char* audioTxt = !a.audio.running() ? "no audio" : (a.audio.muted() ? "muted" : "audio on");
            ImGui::Text("|  %d fps in  |  %d fps shown  |  %s", a.capFps, a.dispFps, audioTxt);
            ImGui::SameLine();
            if (recNow) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.15f, 0.15f, 1.0f));
            if (ImGui::Button(recNow ? "Stop recording" : "Record")) a.pending = kRecord;
            if (recNow) ImGui::PopStyleColor();
            const std::wstring recStatus = a.rec.status();
            if (!recNow && !recStatus.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(red, "%s", toUtf8(recStatus).c_str());
            }

            if (ImGui::Button(a.audio.muted() ? "Unmute" : "Mute")) a.audio.setMuted(!a.audio.muted());
            ImGui::SameLine();
            int v = a.audioVol;
            ImGui::SetNextItemWidth(140.0f);
            if (ImGui::SliderInt("##avol", &v, 0, 100, "vol %d%%")) {
                a.audioVol = v;
                a.audio.setVolume(v);
            }
            ImGui::SameLine();
            char rb[32];
            std::snprintf(rb, sizeof(rb), "Range: %s", kRange[a.rangeMode]);
            if (ImGui::Button(rb)) cycleRange(a);
            ImGui::SameLine();
            drawActions(a);
        }
    }
    ImGui::End();
}

void drawSettings(App& a) {
    ImGuiIO& io = ImGui::GetIO();
    Settings& s = a.cfg->settings;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool open = true;
    if (ImGui::Begin("Settings", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::SeparatorText("Audio");
        ImGui::Checkbox("Pass capture audio to speakers", &s.audioEnabled);

        std::string preview = s.audioDevice.empty() ? std::string("Auto (match video device)") : toUtf8(s.audioDevice);
        ImGui::SetNextItemWidth(380.0f);
        if (ImGui::BeginCombo("Audio device", preview.c_str())) {
            if (ImGui::Selectable("Auto (match video device)", s.audioDevice.empty())) s.audioDevice.clear();
            for (size_t i = 0; i < a.audioDevices.size(); ++i) {
                std::string n = toUtf8(a.audioDevices[i]);
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(n.c_str(), a.audioDevices[i] == s.audioDevice)) s.audioDevice = a.audioDevices[i];
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(380.0f);
        if (ImGui::SliderInt("Audio volume", &a.audioVol, 0, 100)) a.audio.setVolume(a.audioVol);
        if (ImGui::Button("Apply audio now")) restartAudio(a);

        ImGui::SeparatorText("Capture");
        int cur = -1;
        for (int i = 0; i < static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0])); ++i) {
            if (static_cast<int>(s.width) == kPresets[i].w && static_cast<int>(s.height) == kPresets[i].h && s.fps == kPresets[i].fps) cur = i;
        }
        char custom[64];
        std::snprintf(custom, sizeof(custom), "%ux%u @ %d", s.width, s.height, s.fps);
        ImGui::SetNextItemWidth(380.0f);
        if (ImGui::BeginCombo("Mode (YUY2)", cur >= 0 ? kPresets[cur].label : custom)) {
            for (int i = 0; i < static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0])); ++i) {
                if (ImGui::Selectable(kPresets[i].label, i == cur)) {
                    s.width = static_cast<uint32_t>(kPresets[i].w);
                    s.height = static_cast<uint32_t>(kPresets[i].h);
                    s.fps = kPresets[i].fps;
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::Button("Apply capture mode now")) a.pending = kApplyMode;
        ImGui::SetNextItemWidth(380.0f);
        if (ImGui::BeginCombo("Color range", kRange[a.rangeMode])) {
            for (int i = 0; i < 3; ++i) {
                if (ImGui::Selectable(kRange[i], i == a.rangeMode)) {
                    a.rangeMode = i;
                    a.renderer.setRangeOverride(i);
                }
            }
            ImGui::EndCombo();
        }

        ImGui::SeparatorText("Recording");
        ImGui::SetNextItemWidth(380.0f);
        ImGui::SliderInt("Video bitrate (Mbps)", &s.recordMbps, 5, 60);
        ImGui::TextDisabled("Saved to Videos/Smiss Captures. F9 starts and stops.");
        ImGui::TextDisabled("Screenshots go to Pictures/Smiss Captures (F12).");
        const std::wstring lastPath = a.rec.path();
        if (!lastPath.empty()) ImGui::TextDisabled("Last file: %s", toUtf8(lastPath).c_str());
        if (!a.clipPath.empty()) ImGui::TextDisabled("Last clip: %s", toUtf8(a.clipPath).c_str());

        ImGui::SeparatorText("Player");
        ImGui::SetNextItemWidth(380.0f);
        if (ImGui::BeginCombo("Hardware decoding", s.hwdec.c_str())) {
            for (const char* h : kHwdec) {
                if (ImGui::Selectable(h, s.hwdec == h)) s.hwdec = h;
            }
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(380.0f);
        ImGui::SliderInt("Start volume", &s.volume, 0, 130);

        ImGui::TextDisabled("Hardware decoding applies after restart.");
        if (ImGui::Button("Save")) {
            s.rangeMode = a.rangeMode;
            s.audioVolume = a.audioVol;
            saveSettings(s);
            a.saved = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Close")) open = false;
        if (a.saved) {
            ImGui::SameLine();
            ImGui::TextUnformatted("Saved to settings.ini");
        }
    }
    ImGui::End();
    if (!open) a.showSettings = false;
}

void drawToast(App& a) {
    if (Clock::now() >= a.toastUntil || a.toast.empty()) return;
    ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f));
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

    bool recent = Clock::now() - a.lastMove < std::chrono::seconds(kHideSeconds);
    bool visible = recent || a.barHover || a.showSettings;
    if (visible) drawBar(a);
    else a.barHover = false;
    if (a.showSettings) drawSettings(a);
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
        if (a.showSettings) a.showSettings = false;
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
        if (app.playerMode && !cfg.file.empty()) app.mpv.loadFile(cfg.file);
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
        else if (p == kFullscreen) toggleFullscreen(app);
        else if (p == kTab) setPlayerMode(app, !app.playerMode);
        else if (p == kRecord) toggleRecord(app);
        else if (p == kClip) toggleClip(app);
        else if (p == kShot) takeScreenshot(app);
        else if (p == kApplyMode) applyCaptureMode(app);

        if (app.playerMode) {
            app.mpv.pumpEvents();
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
                swprintf(title, 260, L"Smiss Capture  |  Player  |  display %d fps  |  F1 settings, F9 save clip, F12 screenshot", shown);
            } else {
                const wchar_t* range = app.rangeMode == 0 ? L"auto" : (app.rangeMode == 1 ? L"full" : L"limited");
                wchar_t audioTxt[48];
                if (!app.audio.running()) swprintf(audioTxt, 48, L"no audio");
                else if (app.audio.muted()) swprintf(audioTxt, 48, L"muted");
                else swprintf(audioTxt, 48, L"vol %d%%", app.audioVol);
                const wchar_t* recTxt = app.rec.recording() ? L"[REC] " : L"";
                swprintf(title, 260, L"%lsSmiss Capture  |  capture %d fps  |  display %d fps  |  range %ls  |  %ls  |  F1 settings, F9 record, F12 screenshot",
                         recTxt, uploaded, shown, range, audioTxt);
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
