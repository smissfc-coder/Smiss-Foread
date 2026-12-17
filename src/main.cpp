#include <windows.h>
#include <mfapi.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <string>
#include <thread>

#include "AudioPassthrough.h"
#include "MfEnumerate.h"
#include "MfVideoSource.h"
#include "Settings.h"
#include "Viewer.h"

// Usage: smiss_capture                  live capture viewer (settings.ini next to the exe)
//        smiss_capture <N>              capture device index N
//        smiss_capture <file>           play a file in the player
//        smiss_capture --play [file]    start in the player
//        smiss_capture --list           list capture devices
//        smiss_capture --audio-list     list audio capture devices
//        smiss_capture --test           5 second capture test
static bool allDigits(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t c : s) if (!iswdigit(c)) return false;
    return true;
}

int wmain(int argc, wchar_t** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    if (FAILED(MFStartup(MF_VERSION))) return 1;

    Settings st = loadSettings();
    bool list = false, audioList = false, test = false, play = false;
    std::wstring file;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--list") list = true;
        else if (a == L"--audio-list") audioList = true;
        else if (a == L"--test") test = true;
        else if (a == L"--play") play = true;
        else if (allDigits(a)) st.device = _wtoi(a.c_str());
        else { file = a; play = true; }
    }

    int rc = 0;
    if (list) {
        auto devices = enumerateCaptureDevices();
        for (size_t i = 0; i < devices.size(); ++i) {
            std::wprintf(L"[%zu] %ls (%zu modes)\n", i, devices[i].name.c_str(), devices[i].modes.size());
        }
    } else if (audioList) {
        auto names = AudioPassthrough::listCaptureDevices();
        for (size_t i = 0; i < names.size(); ++i) std::wprintf(L"[%zu] %ls\n", i, names[i].c_str());
    } else {
        CaptureRequest req;
        req.width = st.width;
        req.height = st.height;
        req.fps = st.fps;
        req.format = st.format;
        MfVideoSource source(req);
        FrameQueue queue;

        if (test) {
            if (!source.open(st.device)) {
                std::wprintf(L"Could not open device %d in the configured mode.\n", st.device);
                rc = 1;
            } else {
                std::wprintf(L"Opened: %ls\n", source.deviceName().c_str());
                source.start(queue);
                std::this_thread::sleep_for(std::chrono::seconds(5));
                source.stop();
                std::wprintf(L"Frames captured: %llu (%.1f fps)\n",
                             static_cast<unsigned long long>(source.framesCaptured()),
                             source.framesCaptured() / 5.0);
            }
        } else {
            ViewerConfig cfg;
            cfg.settings = st;
            cfg.capture = &source;
            cfg.queue = &queue;
            cfg.file = file;
            cfg.startInPlayer = play;
            rc = runViewer(cfg);
            source.stop();
        }
    }

    MFShutdown();
    CoUninitialize();
    return rc;
}
