#include "Viewer.h"

#include <windows.h>

#include <chrono>
#include <cstdio>

#include "Renderer.h"

static Renderer* g_renderer = nullptr;

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        if (g_renderer && wp != SIZE_MINIMIZED) g_renderer->resize(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int runViewer(FrameQueue& queue) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SmissCaptureWnd";
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Smiss Capture", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1280, 720, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;

    Renderer renderer;
    if (!renderer.init(hwnd)) {
        std::fprintf(stderr, "Renderer init failed.\n");
        return 1;
    }
    g_renderer = &renderer;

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

        if (auto f = queue.take()) {
            renderer.upload(*f);
            ++uploaded;
        }
        renderer.draw();
        ++shown;

        auto now = clock::now();
        if (now - lastTitle >= std::chrono::seconds(1)) {
            wchar_t title[128];
            swprintf(title, 128, L"Smiss Capture  |  capture %d fps  |  display %d fps", uploaded, shown);
            SetWindowTextW(hwnd, title);
            lastTitle = now;
            shown = 0;
            uploaded = 0;
        }
    }
    g_renderer = nullptr;
    return 0;
}
