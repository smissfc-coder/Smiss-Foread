# Project state

Goal: native Windows 11 capture-card viewer, best possible quality, C++20.

## Hardware
- Capture card: "USB3.0 Video" (device index 0). Offers uncompressed NV12 and YUY2 at up to 1080p60, 2048x1152p60, 2560x1440p30.
- Chosen mode: 1920x1080 @ 60 fps YUY2 (4:2:2, about 249 MB/s).
- Verified (stage 3): 297 frames in 5 s (59.4 fps), frames are exactly 4147200 bytes.
- Also present: Logitech C925e webcam (ignore).

## Decisions
- Capture: Media Foundation Source Reader, native modes, converters disabled.
- Render: Direct3D 11, YUY2 uploaded as R8G8B8A8 texture (width/2), pixel shader converts BT.709 to RGB with interpolated chroma, flip-model swap chain, vsync.
- Latency: newest-frame-only queue.
- Audio: WASAPI (later stage).
- Toolchain: Visual Studio 2022, CMake presets (win-x64).

## Done
- Stage 1: CMake skeleton, Frame, FrameQueue, IVideoSource.
- Stage 2: device and mode lister (src/MfEnumerate.*).
- Stage 3: MfVideoSource (src/MfVideoSource.*), verified on hardware.
- Stage 4: Renderer + Viewer (live window). Run with no args; --list; --test.

## Next
- Stage 5: WASAPI audio from the card.
- Later: F11 fullscreen, latency measurement, recording, HDR.

## Open questions
- Real input resolution (is 1440p real or upscaled?), recording, HDR.
