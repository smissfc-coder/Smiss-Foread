#include <windows.h>
#include <mfapi.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "MfEnumerate.h"
#include "MfVideoSource.h"

int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    if (FAILED(MFStartup(MF_VERSION))) return 1;

    if (argc > 1 && std::strcmp(argv[1], "--list") == 0) {
        auto devices = enumerateCaptureDevices();
        for (size_t i = 0; i < devices.size(); ++i) {
            std::wprintf(L"[%zu] %ls (%zu modes)\n", i, devices[i].name.c_str(), devices[i].modes.size());
        }
        MFShutdown();
        CoUninitialize();
        return 0;
    }

    int deviceIndex = (argc > 1) ? std::atoi(argv[1]) : 0;

    CaptureRequest req;
    MfVideoSource source(req);
    FrameQueue queue;

    if (!source.open(deviceIndex)) {
        std::wprintf(L"Could not open device %d in 1920x1080 @ 60 YUY2.\n", deviceIndex);
        MFShutdown();
        CoUninitialize();
        return 1;
    }
    std::wprintf(L"Opened: %ls\nCapturing 5 seconds...\n", source.deviceName().c_str());

    source.start(queue);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    source.stop();

    auto last = queue.take();
    std::wprintf(L"Frames captured: %llu (%.1f fps)\n",
                 static_cast<unsigned long long>(source.framesCaptured()),
                 source.framesCaptured() / 5.0);
    if (last) {
        std::wprintf(L"Last frame: %ux%u, %zu bytes (expected %u)\n", last->width, last->height,
                     last->data.size(), last->width * last->height * 2);
    }

    MFShutdown();
    CoUninitialize();
    return 0;
}
