# Screen recording and Compose

Prism records the screen as a take of separate raw streams, then turns it into a polished MP4 or GIF
in the Compose workspace. Nothing is composited while recording.

## Record workspace

- **Capture**: choose a display or window, audio (microphone, system), cursor and click logging,
  keystroke logging (off by default), frame rate and countdown. The panel warns when free disk space
  covers less than 10 minutes of recording and shows dropped frames per stream while recording.
- **Record preview**: the raw screen plus any extra Prism sources (camera, media file, NDI, scene).
  Arrange extra sources as picture-in-picture; the arrangement is saved with the take.
- **Takes**: the library. Open in Compose, rename, reveal, trash. Takes recovered after a crash carry a
  Recovered badge.
- **Permissions**: what each OS still needs.

While a take is arming, recording, paused or finalizing, a tray icon shows the elapsed time and offers
Pause/Resume, Stop and Show Prism. Clicking it brings Prism back. Recording stops and finalizes by
itself if free space drops below 500 MB.

## Take format

A take is a folder `<Takes dir>/<date>_<name>.prismtake/`:

| File | Content |
|---|---|
| `take.json` | Manifest: streams with codec, size, fps, start offset and duration, PiP layout, markers, warnings |
| `screen.mkv` | Screen video without the system cursor (high-bitrate intermediate) |
| `cursor.jsonl`, `cursor_shapes/` | Cursor moves, clicks, scrolls and cursor images, integer nanosecond times |
| `keys.jsonl` | Key events (only when keystrokes were on) |
| `src_<id>.mkv` | One file per extra source |
| `mic.flac`, `system.flac` | Audio stems |
| `compose.json` | The Compose graph, written by Compose |

Every stream is stamped with one monotonic clock, so they stay in sync. The manifest is written as the
take goes; if Prism exits unexpectedly, the next launch repairs the files, rebuilds durations and
marks the take as recovered.

## Permissions

**Linux**
- Screen: Wayland uses the xdg-desktop-portal ScreenCast picker and PipeWire. On X11 without a
  working ScreenCast portal Prism grabs the screen directly (whole displays only).
- Clicks and keys come from `/dev/input`. Add yourself to the `input` group, then log out and in:
  `sudo usermod -aG input $USER`. Membership exposes every input device on the machine to any
  program you run, not only to Prism. Without it, Prism records no clicks or keystrokes and says so.

**macOS**: grant Screen Recording, Microphone (if used), Accessibility and Input Monitoring in System
Settings > Privacy & Security. The Permissions panel has buttons that open the right panes. System audio needs
macOS 13 or later.

**Windows**: screen capture uses Windows Graphics Capture (Windows 10 version 1903 or later; Windows 11
recommended). Prism's own windows are excluded from the capture.

## Compose workspace

Opening a take builds the graph Screen > AutoZoom > CursorRender > Frame > Export. Nodes:

- Inputs: Screen, Cursor, Keys, Source (per extra stream), Audio (per stem)
- AutoZoom: zoom regions from click clusters; edited regions survive regeneration
- SpringCamera: frame-rate independent camera motion
- CursorRender: smoothing, size, shape, idle fade, click ripple
- Frame: background, padding, corners, shadow, border
- PipPlace: position, shape, size and border of extra sources
- KeystrokeOverlay: shortcut labels or typed text
- TimeMap (trim, cut, speed)
- AudioMix: per-stem gain, mute, ducking
- Layer, Export

The **time strip** shows click and key ticks, audio waveforms and video thumbnails, and edits the trim
ranges and zoom regions. The preview scrubs through the same renderer the export uses.

**Export** queues jobs (MP4 or GIF, size, fps, codec). Rendering is offline and deterministic. An export
is refused if the estimated size does not fit in free disk space.

## Privacy

With keystrokes on, every key is logged with its time, including passwords. The log lives in the
take folder and is shared with anyone you send the take to. Keep it off unless you want key overlays.

## Known limitations

- Linux cannot hide Prism from the capture, so its windows are minimized while recording (switchable).
  Stop from the tray icon.
- GNOME shows tray icons only with an AppIndicator extension. The tray uses Qt.labs.platform.
- The Windows and macOS backends have not been tested on real machines yet.
- The X11 fallback cannot capture single windows.
- The PipeWire path copies frames through system memory; a dmabuf zero-copy path is future work.
