# Editor layout reference

Status: concept only, nothing built yet. See TODO.txt for the full requirements.

The user's sketch is meant to be saved as `docs/editor_layout.jpg` (add it with `git add docs`).
It is concept art, so it shows the general arrangement, not exact controls.

## What the sketch shows

- Left: media bin with a thumbnail preview below it
- Center: two monitors side by side (source and program)
- Under the monitors: transport and tool strip
- Middle band: timeline with colored clips on stacked tracks, track controls on its left edge
- Bottom left: round control (jog/shuttle dial or master volume)
- Bottom right: audio waveform and level meters
- Style: dark navy background, cyan and blue accents (matches the current app theme)

## Wireframe (with the adjustments we agreed on)

```
+--------------------------------------------------------------------------+
| Menu: File  Edit  Clip  Effects  View  Export  Help        [Player mode] |
+-----------------+-----------------------------+--------------------------+
| MEDIA BIN       |  SOURCE        |  PROGRAM   |  INSPECTOR               |
| tabs:           |  monitor       |  monitor   |  - Transform (pos/scale) |
| Media           |                |  [select   |  - Opacity               |
| Effects         |                |   region]  |  - Keyframes             |
| Transitions     |                |            |  - Effects stack         |
| Titles          |                |            |    chroma key, color,    |
| Emoji / GIF     |----------------+------------|    speed, stabilize      |
|                 | transport: play, mark in/out, |  - Text styles           |
| [thumbnail]     | split, jog dial               |  - Audio clip settings   |
+-----------------+-------------------------------+--------------------------+
| TIMELINE   [+ video track] [+ audio track]   zoom   snap   proxy on/off   |
| V3 | [clip][title ]       [emoji]                                         |
| V2 |      [overlay clip  ][ gif ]                                         |
| V1 | [clip A       ][fade][clip B        ][clip C     ]                    |
| A1 | [audio waveform ............................]                       |
| A2 | [music .....................................]                       |
|    | (unlimited tracks, vertical scroll)                                  |
+------------------------------+-------------------------------------------+
| AUDIO MIXER                  | WAVEFORM / LEVEL METERS                   |
| one simple slider per track  | [Clean audio] noise removal button        |
| mute / solo, master knob     |                                           |
+------------------------------+-------------------------------------------+
```

## Panel notes

### Media bin (left)
Tabs: Media, Effects, Transitions, Titles, Emoji/GIF. Drag items onto the timeline or the program monitor.

### Monitors (center)
- Source: pick a clip, set in and out points, then send it to the timeline.
- Program: shows the timeline result.
- Select-to-image tool on the program monitor: drag a rectangle on the video, press "Use as image",
  and the cropped region becomes an overlay clip that can be moved, scaled and animated.
  Screenshots taken in the player can feed the same path.

### Inspector (right, added to the sketch)
Properties of the selected clip: transform, opacity, keyframes, effect stack (chroma key, color
correction, speed ramps, stabilization), text style presets, per-clip audio.

### Timeline (middle)
- Unlimited video and audio tracks, vertical scroll, "+ track" buttons.
- Transitions and fades drawn between or at the ends of clips.
- Keyframe lanes for position, scale and opacity.
- Proxy toggle (1080p or 2K proxies) for smooth editing on the integrated Intel GPU.

### Audio (bottom)
- Mixer with one simple slider per track, mute and solo.
- Waveform and level meters.
- "Clean audio" button for noise removal.

## Behaviour

- The editor is a separate mode of the same app (like Tab between capture and player).
- Going back to the player requires saving the project first.
- Right-click in the player: "Open in editor".
- Export presets prioritize YouTube (normal videos and Shorts).
