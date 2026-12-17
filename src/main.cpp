#include <windows.h>
#include <mfapi.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "MfEnumerate.h"
#include "MfVideoSource.h"
#include "Viewer.h"

// Usage: smiss_capture [deviceIndex]   live viewer (default device 0)
//        smiss_capture --list          list devices
//        smiss_capture --test [index]  5 second capture test
int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    if (FAILED(MFStartup(MF_VERSION))) return 1;

    int rc = 0;
    if (argc > 1 && std::strcmp(argv[1], "--list") == 0) {
        auto devices = enumerateCaptureDevices();
        for (size_t i = 0; i < devices.size(); ++i) {
            std::wprintf(L"[%zu] %ls (%zu modes)\n", i, devices[i].name.c_str(), devices[i].modes.size());
        }
    } else {
        bool test = (argc > 1 && std::strcmp(argv[1], "--test") == 0);
        int idxArg = test ? 2 : 1;
        int deviceIndex = (argc > idxArg) ? std::atoi(argv[idxArg]) : 0;

        MfVideoSource source{CaptureRequest{}};
        FrameQueue queue;
        if (!source.open(deviceIndex)) {
            std::wprintf(L"Could not open device %d in 1920x1080 @ 60 YUY2.\n", deviceIndex);
            rc = 1;
        } else {
            std::wprintf(L"Opened: %ls\n", source.deviceName().c_str());
            source.start(queue);
            if (test) {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                source.stop();
                std::wprintf(L"Frames captured: %llu (%.1f fps)\n",
                             static_cast<unsigned long long>(source.framesCaptured()),
                             source.framesCaptured() / 5.0);
            } else {
                rc = runViewer(queue);
                source.stop();
            }
        }
    }

    MFShutdown();
    CoUninitialize();
    return rc;
}
