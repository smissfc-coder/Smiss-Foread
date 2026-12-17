# Project state

Goal: native Windows 11 capture-card viewer, best possible quality, C++20, plus an optional full media player.

## Hardware
- Capture card: "USB3.0 Video" (device index 0). Offers uncompressed NV12 and YUY2 at up to 1080p60, 2048x1152p60, 2560x1440p30.
- Chosen mode: 1920x1080 @ 60 fps YUY2 (4:2:2, about 249 MB/s). Verified: 59.4 fps, exact frame size. Viewer verified working.
- Also present: Logitech C925e webcam (ignore).

## Decisions
- Capture: Media Foundation Source Reader, native modes, converters disabled.
- Render: Direct3D 11, YUY2 uploaded as R8G8B8A8 texture (width/2), pixel shader converts BT.709 to RGB with interpolated chroma, flip-model swap chain, vsync.
- Player: libmpv loaded at runtime (libmpv-2.dll), rendering into the swap chain back buffer via MPV_RENDER_API_TYPE_D3D11 (needs mpv 0.42+ build with the D3D11 backend). mpv draws its own OSD and on-screen controller (osc=yes, needs a build with Lua). Mouse moves and clicks are forwarded with the mpv `mouse` command.
- Capture audio: WASAPI shared mode, event driven. Captures the card's audio endpoint (matched by name, default = video device name, override in [audio] device) and plays on the default output. Float 48 kHz stereo with auto-convert, 30 ms target latency, drops the oldest samples above 80 ms.
- Settings: settings.ini next to the exe, created with defaults on first run. [audio] keys are added if missing.
- Toolchain: Visual Studio 2022, CMake presets (win-x64).

## libmpv setup
- Put mpv headers in third_party/mpv/include/mpv (client.h, render.h, render_d3d11.h, stream_cb.h, render_gl.h).
- Put libmpv-2.dll in third_party/mpv. CMake copies it next to the exe.
- third_party/mpv is git-ignored.

## Controls
- Both: Tab switch capture/player, O open file, F11 or double-click fullscreen, Esc exit fullscreen/close, drag-drop a file to play it, mouse wheel volume.
- Capture: R cycle range auto/full/limited, M mute, Up/Down volume.
- Player: Space pause, Left/Right seek 5 s, PgUp/PgDn seek 60 s, Up/Down volume, M mute, A audio track, S subtitle track, [ and ] speed, Backspace speed 1, mouse on the on-screen controller to seek.
- CLI: --list (video devices), --audio-list (audio capture devices), --test, --play [file], <file>, <N>.

## Done
- Stages 1 to 5: skeleton, device lister, MfVideoSource, D3D11 viewer, libmpv player, settings, fullscreen. Stage 5 verified to build.
- Batch 1: AudioPassthrough, mouse and wheel input, mpv OSC.

## Next
- Batch 2: in-app settings screen (Dear ImGui).
- Batch 3: recording (hardware encode, with audio).
- Batch 4: HDR (card showed no P010 mode; check first).

## Open questions
- Real input resolution (is 1440p real or upscaled?), whether the card's audio endpoint name contains "USB3.0 Video".
