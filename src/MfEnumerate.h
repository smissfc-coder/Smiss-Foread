#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct CaptureMode {
    uint32_t width = 0;
    uint32_t height = 0;
    double fps = 0.0;
    std::wstring subtype;
};

struct CaptureDevice {
    std::wstring name;
    std::vector<CaptureMode> modes;
};

// Requires CoInitializeEx and MFStartup to have been called.
std::vector<CaptureDevice> enumerateCaptureDevices();
