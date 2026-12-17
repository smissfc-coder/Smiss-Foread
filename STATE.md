# Project state

Goal: native Windows 11 capture-card viewer, best possible quality, C++20.

## Decisions
- Capture: Media Foundation Source Reader, native NV12/YUY2 (no hidden conversion).
- Render: Direct3D 11, YUV to RGB in a pixel shader, flip-model swap chain.
- Latency: newest-frame-only queue.
- Audio: WASAPI (later stage).

## Done
- Stage 1: CMake skeleton, Frame, FrameQueue, IVideoSource.

## Next
- Stage 2: Media Foundation device enumeration and format selection.
- Stage 3: D3D11 window and NV12 shader.

## Open questions
- Capture card model, target resolution/fps, HDR, recording.
