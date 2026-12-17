#include <windows.h>
#include <mfapi.h>
#include <cstdio>

#include "MfEnumerate.h"

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    if (FAILED(MFStartup(MF_VERSION))) return 1;

    auto devices = enumerateCaptureDevices();
    if (devices.empty()) std::wprintf(L"No video capture devices found.\n");

    for (const auto& d : devices) {
        std::wprintf(L"\nDevice: %ls\n", d.name.c_str());
        for (const auto& m : d.modes) {
            std::wprintf(L"  %ux%u @ %.2f fps  %ls\n", m.width, m.height, m.fps, m.subtype.c_str());
        }
    }

    MFShutdown();
    CoUninitialize();
    return 0;
}
