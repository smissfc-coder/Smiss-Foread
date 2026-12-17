# Project state

Goal: native Windows 11 capture-card viewer, best possible quality, C++20, plus an optional full media player.

## Hardware
- Capture card: "USB3.0 Video" (device index 0). Offers uncompressed NV12 and YUY2 at up to 1080p60, 2048x1152p60, 2560x1440p30.
- Chosen mode: 1920x1080 @ 60 fps YUY2 (4:2:2, about 249 MB/s). Verified: 59.4 fps, exact frame size. Viewer verified working.
- Also present: Logitech C925e webcam (ignore).

## Decisions
- Capture: Media Foundation Source Reader, native modes, converters disabled.
- Render: Direct3D 11, YUY2 uploaded as R8G8B8A8 texture (width/2), pixel shader converts BT.709 to RGB with interpolated chroma, flip-model swap chain, vsync.
- Player: libmpv loaded at runtime (libmpv-2.dll), rendering into the swap chain back buffer via MPV_RENDER_API_TYPE_D3D11 (needs a libmpv build from mpv 0.42 or newer with the D3D11 backend). mpv draws its own OSD and seek bar.
- Settings: settings.ini next to the exe, created with defaults on first run.
- Toolchain: Visual Studio 2022, CMake presets (win-x64).

## libmpv setup
- Put mpv headers in third_party/mpv/include/mpv (client.h, render.h, render_d3d11.h, stream_cb.h, render_gl.h).
- Put libmpv-2.dll in third_party/mpv. CMake copies it next to the exe.
- third_party/mpv is git-ignored.

## Controls
- Both: Tab switch capture/player, O open file, F11 or double-click fullscreen, Esc exit fullscreen/close, drag-drop a file to play it.
- Capture: R cycle range auto/full/limited.
- Player: Space pause, Left/Right seek 5 s, PgUp/PgDn seek 60 s, Up/Down volume, M mute, A audio track, S subtitle track, [ and ] speed, Backspace speed 1.

## Done
- Stages 1 to 4: skeleton, device lister, MfVideoSource, D3D11 viewer.
- Stage 5: MpvPlayer, Settings, fullscreen, controls, range toggle.

## Next
- WASAPI audio from the capture card.
- Latency measurement, recording, HDR, mouse seek bar, settings screen.

## Open questions
- Real input resolution (is 1440p real or upscaled?), recording, HDR.
