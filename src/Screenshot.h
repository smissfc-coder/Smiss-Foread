#pragma once
#include <string>

#include "Frame.h"

// Converts a YUY2 frame (BT.709) to BGRA and writes it as a PNG. Returns false on any failure.
bool saveFramePng(const Frame& f, bool fullRange, const std::wstring& path);
