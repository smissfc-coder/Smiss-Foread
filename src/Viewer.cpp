#include "Viewer.h"

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>

#include <chrono>
#include <cstdio>
#include <string>

#include "AudioPassthrough.h"
#include "MpvPlayer.h"
#include "Renderer.h"

namespace {

struct App {
    ViewerConfig* cfg = nullptr;
    HWND hwnd = nullptr;
    Renderer renderer;
    MpvPlayer mpv;
    AudioPassthrough audio;
    bool playerMode = false;
    bool captureOn = false;
    bool fullscreen = false;
    int rangeMode = 0;
    int audioVol = 100;
    WINDOWPLACEMENT prevPlacement = {sizeof(WINDOWPLACEMENT)};
    LONG_PTR prevStyle = 0;
};

App* g_app = nullptr;

bool ensureMpv(App& a) {
    if (a.mpv.ready()) return true;
    return a.mpv.init(a.renderer.device(), a.cfg->settings.volume, a.cfg->settings.hwdec);
}

bool startCapture(App& a) {
    if (a.captureOn) return true;
    if (!a.cfg->capture->open(a.cfg->settings.device)) return false;
    a.captureOn = a.cfg->capture->start(*a.cfg->queue);
    if (a.captureOn && a.cfg->settings.audioEnabled) {
        std::wstring hint = a.cfg->settings.audioDevice.empty() ? a.cfg->capture->deviceName() : a.cfg->settings.audioDevice;
        a.audio.setVolume(a.audioVol);
        if (!a.audio.start(hint)) {
            std::fprintf(stderr, "No capture audio device matched. Run with --audio-list and set [audio] device in settings.ini.\n");
        }
    }
    return a.captureOn;
}

void stopCapture(App& a) {
    a.audio.stop();
    if (!a.captureOn) return;
    a.cfg->capture->stop();
    a.captureOn = false;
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

void onKey(App& a, WPARAM vk) {
    switch (vk) {
    case VK_F11: toggleFullscreen(a); return;
    case VK_ESCAPE:
        if (a.fullscreen) toggleFullscreen(a);
        else DestroyWindow(a.hwnd);
        return;
    case VK_TAB: setPlayerMode(a, !a.playerMode); return;
    case 'O': openDialog(a); return;
    }

    if (!a.playerMode) {
        if (vk == 'R') {
            a.rangeMode = (a.rangeMode + 1) % 3;
            a.renderer.setRangeOverride(a.rangeMode);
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
    switch (msg) {
    case WM_SIZE:
        if (a && wp != SIZE_MINIMIZED) a->renderer.resize(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
        if (a) onKey(*a, wp);
        return 0;
    case WM_MOUSEMOVE:
        if (a && a->playerMode) {
            a->mpv.commandv({"mouse", std::to_string(GET_X_LPARAM(lp)), std::to_string(GET_Y_LPARAM(lp))});
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (a && a->playerMode) {
            a->mpv.commandv({"mouse", std::to_string(GET_X_LPARAM(lp)), std::to_string(GET_Y_LPARAM(lp)), "0", "single"});
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (a) changeVolume(*a, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 5 : -5);
        return 0;
    case WM_LBUTTONDBLCLK:
        if (a) toggleFullscreen(*a);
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

    App app;
    app.cfg = &cfg;
    app.rangeMode = cfg.settings.rangeMode;
    app.audioVol = cfg.settings.audioVolume;

    app.hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"Smiss Capture", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                               CW_USEDEFAULT, CW_USEDEFAULT, cfg.settings.windowWidth, cfg.settings.windowHeight,
                               nullptr, nullptr, inst, nullptr);
    if (!app.hwnd) return 1;

    if (!app.renderer.init(app.hwnd)) {
        std::fprintf(stderr, "Renderer init failed.\n");
        return 1;
    }
    app.renderer.setRangeOverride(app.rangeMode);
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

        if (app.playerMode) {
            app.mpv.pumpEvents();
            app.renderer.drawExternal([&](ID3D11Texture2D* target) { app.mpv.render(target); });
            app.mpv.reportSwap();
        } else {
            if (auto f = cfg.queue->take()) {
                app.renderer.upload(*f);
                ++uploaded;
            }
            app.renderer.draw();
        }
        ++shown;

        auto now = clock::now();
        if (now - lastTitle >= std::chrono::seconds(1)) {
            wchar_t title[260];
            if (app.playerMode) {
                swprintf(title, 260, L"Smiss Capture  |  Player  |  display %d fps  |  O open, Tab capture, F11 fullscreen", shown);
            } else {
                const wchar_t* range = app.rangeMode == 0 ? L"auto" : (app.rangeMode == 1 ? L"full" : L"limited");
                wchar_t audioTxt[48];
                if (!app.audio.running()) swprintf(audioTxt, 48, L"no audio");
                else if (app.audio.muted()) swprintf(audioTxt, 48, L"muted");
                else swprintf(audioTxt, 48, L"vol %d%%", app.audioVol);
                swprintf(title, 260, L"Smiss Capture  |  capture %d fps  |  display %d fps  |  range %ls (R)  |  %ls (M, wheel)  |  Tab player",
                         uploaded, shown, range, audioTxt);
            }
            SetWindowTextW(app.hwnd, title);
            lastTitle = now;
            shown = 0;
            uploaded = 0;
        }
    }

    app.mpv.shutdown();
    stopCapture(app);
    g_app = nullptr;
    return 0;
}
