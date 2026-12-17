# Project state

Goal: native Windows 11 capture-card viewer, best possible quality, C++20.

## Hardware
- Capture card: "USB3.0 Video" (device index 0). Offers uncompressed NV12 and YUY2 at up to 1080p60, 2048x1152p60, 2560x1440p30.
- Chosen mode: 1920x1080 @ 60 fps YUY2 (4:2:2, about 249 MB/s).
- Also present: Logitech C925e webcam (ignore).

## Decisions
- Capture: Media Foundation Source Reader, native modes, converters disabled.
- Render: Direct3D 11, YUV to RGB in a pixel shader, flip-model swap chain.
- Latency: newest-frame-only queue.
- Audio: WASAPI (later stage).
- Toolchain: Visual Studio 2022, CMake presets (win-x64). Stage 1 and 2 build verified.

## Done
- Stage 1: CMake skeleton, Frame, FrameQueue, IVideoSource.
- Stage 2: device and mode lister (src/MfEnumerate.*).
- Stage 3: MfVideoSource, 5 second capture test in main. Run with no args (device 0), a device index, or --list.

## Next
- Stage 4: D3D11 window and YUY2 shader.
- Stage 5: WASAPI audio.

## Open questions
- Real input resolution (is 1440p real or upscaled?), HDR, recording.
