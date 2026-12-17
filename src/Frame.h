#pragma once
#include <cstdint>
#include <vector>

enum class PixelFormat { NV12, YUY2, P010, BGRA };
enum class ColorMatrix { BT601, BT709, BT2020 };

struct Frame {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride = 0;
    PixelFormat format = PixelFormat::NV12;
    ColorMatrix matrix = ColorMatrix::BT709;
    bool fullRange = false;
    int64_t timestamp100ns = 0;
    std::vector<uint8_t> data;
};
