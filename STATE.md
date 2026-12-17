# Project state

Goal: native Windows 11 capture-card viewer, best possible quality, C++20.

## Decisions
- Capture: Media Foundation Source Reader, native NV12/YUY2 (no hidden conversion).
- Render: Direct3D 11, YUV to RGB in a pixel shader, flip-model swap chain.
- Latency: newest-frame-only queue.
- Audio: WASAPI (later stage).
- Toolchain: Visual Studio 2022, CMake presets (win-x64). Stage 1 build verified.

## Done
- Stage 1: CMake skeleton, Frame, FrameQueue, IVideoSource.
- Stage 2: device and native-mode lister (src/MfEnumerate.*), printed by main.

## Next
- Stage 3: MfVideoSource implementing IVideoSource (Source Reader, chosen native mode).
- Stage 4: D3D11 window and NV12/YUY2 shader.

## Open questions
- Capture card model, target resolution/fps, HDR, recording.
