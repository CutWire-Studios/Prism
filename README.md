<p align="center">
  <img src="Prism_icon.png" alt="CutWire Prism icon" width="128" height="128">
</p>

<h1 align="center">CutWire Prism</h1>

<p align="center">
  A beginner-friendly live media trigger and overlay tool built with Qt 6, FFmpeg, and OpenGL.<br>
  Perfect for school events, small concerts, and sports—combining the simplicity of instant clip triggering with the power of live visual control.
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue.svg" alt="License: GPL-3.0"></a>
  <img src="https://img.shields.io/badge/platform-Linux%20%7C%20Windows%20%7C%20macOS-lightgrey" alt="Platform: Linux | Windows | macOS">
</p>

<p align="center">
  <strong>CutWire Prism is free and open source (GPLv3).</strong>
</p>

<p align="center">
  <a href="https://github.com/CutWire-Studios/Prism">GitHub</a> ·
  <a href="https://github.com/CutWire-Studios/Prism/issues">Issues</a> ·
  <a href="LICENSE">License</a>
</p>

## Download

<p align="center">
  <a href="https://flathub.org/apps/org.cutwire.Prism">
    <img src="https://flathub.org/api/badge?locale=en" alt="Get it on Flathub" width="240">
  </a>
</p>

**Linux** — install from Flathub:

```bash
flatpak install flathub org.cutwire.Prism
flatpak run org.cutwire.Prism
```

Or grab a build for your platform from the [latest release](https://github.com/CutWire-Studios/Prism/releases/latest):

| Platform | Package |
|----------|---------|
| Linux | [Flathub](https://flathub.org/apps/org.cutwire.Prism) · [AppImage](https://github.com/CutWire-Studios/Prism/releases/latest) |
| Windows | [Installer (.exe)](https://github.com/CutWire-Studios/Prism/releases/latest) |
| macOS | [Disk image (.dmg)](https://github.com/CutWire-Studios/Prism/releases/latest) — Apple silicon |

See [all releases](https://github.com/CutWire-Studios/Prism/releases) for previous versions and full changelogs.

> **NDI is not in the released packages.** They are built with `PRISM_WITH_NDI=OFF`, so the NDI
> source and NDI program output only appear in a build you make yourself with the NDI SDK
> installed. See [Building](#building).

## Features

- **Node Graph Canvas**: Free-form visual pipeline — wire **Input → Process → Layer → Output** nodes; zoom, pan, and minimap for large shows
- **Process & Layer Nodes**: Crop, flip, and ML background removal in Process nodes; stack and layout multiple inputs in Layer nodes with canvas sizing and transform editing
- **AI Background Removal**: Remove-Background process node runs MediaPipe's selfie-segmentation model (via ONNX Runtime) to key out a webcam's background live, compositing the subject over the layers below
- **Multiple Media Source Types**: Video files, images, slideshows, webcams, screen/window capture, custom canvases, GLSL shaders, SVG templates, text, phone cameras (WebRTC), and NDI inputs (source builds only)
- **Scenes and Live/Staging**: A show is an ordered list of scenes, each with its own node graph. Stage a scene, then **TAKE** or **CUT** it to Live. Each scene can override the transition, set an end action (hold, loop, auto-advance, black), carry notes and a hotkey, and shows a thumbnail. Preflight lists missing media and devices across all scenes
- **Master Audio Routing**: Master audio-input and master audio-output nodes for per-device capture and mixing inside the graph
- **Asset Library**: Reusable sidebar of imported media — drag assets onto the node canvas or double-click to add files
- **Dockable Panels**: Every panel can be split, tabbed, dragged to another dock or torn off into its own window, and the layout is saved per workspace
- **Source Editing**: Per-input trim, crop, and transform, edited inline in the inspector
  - **Trim**: Set in/out points with frame-accurate playback preview
  - **Crop**: Visual move/resize crop selector with numeric controls
  - **Base Canvas**: Drag/resize the source inside a fixed canvas
- **GLSL Shader Sources**: Built-in visual generators plus custom fragment shaders, including audio-reactive presets
- **SVG Templates**: Data-driven scoreboards, clocks, countdown timers, lower thirds, and bugs from SVG files with `{token}` placeholders, rendered with Skia
- **Lua Scripting**: Script nodes that generate live text/data overlays via an embedded Lua runtime (sol2, optional at build time)
- **Phone Camera (WebRTC)**: Stream a smartphone camera into CutWire Prism over LAN or a public relay, paired by QR code
- **Audio FFT Visualization**: Real-time spectrum analysis with kissfft-driven shader inputs
- **Hotkeys**: Bind a key (1–0, Q–P, A–L, Z–M) to a scene — bare key stages it, Shift+key stages and takes it — plus rebindable app-wide shortcuts with conflict checking
- **Session & Project Management**: Save/load sessions, autosave, smart asset relinking, and portable `.prism` project export/import
- **Panic Controls**: Emergency **Blackout**, **Pause** (freeze on current frame), and **Stay Tuned** overlay
- **Device Recovery**: A camera that is unplugged reconnects by itself when it returns, and audio moves to another output when its device disappears — both as a toast, never a dialog, so nothing interrupts a show in progress
- **Program Output Hub**: Mirror windows, virtual-camera output, program video recording with markers, FLAC program-audio recording, freeze-frame capture, and NDI program output (source builds only)
- **OBS Integration**: Optional WebSocket connection for scene switching and per-source OBS scene links
- **Remote Control**: Built-in server for triggering sources and decks from another device on the network
- **OSC Control**: UDP OSC server (**Outputs → OSC…**) for show-control software such as Linux Show Player; `/prism/scene/stage <n>`, `/prism/scene/take`, `/prism/scene/next`, `/prism/scene/prev`, `/prism/cut`, `/prism/take`, `/prism/fader` (progress toward Staging), `/prism/{live,staging}/play|pause|toggle|seek`, `/prism/transition/mode|duration`, `/prism/panic`, with optional state feedback to a host/port
- **Screen Recording and Compose**: Record takes (screen, cursor, keys, audio, extra sources) and turn them into polished MP4 or GIF exports (see [docs/recording.md](docs/recording.md))
- **Agent Access**: Optional localhost MCP server so Cursor, Claude Code, or other agents can drive the mixer (off at every launch; see [docs/MCP.md](docs/MCP.md))
- **Real-time Playback**: FFmpeg decoding on a background thread with low-latency OpenGL compositing
- **Hardware Acceleration**: NVDEC, VAAPI and Direct3D 11 decoding with zero-copy GPU import where the driver allows, plus NVENC / Quick Sync / AMF / VAAPI encoding for recordings (**Settings → Performance**)
- **Drag & Drop**: Import media into the asset library or drop files directly onto the node canvas
- **Themes**: Light, Dark, Frost and Graphite, with a purple accent and a colour token file you can copy to make your own

## Screenshots

<p align="center">
  <img src="docs/screenshots/main-window.png" alt="Main window with asset library, node graph canvas, and control panel" width="900">
</p>

<p align="center"><em>The main window — asset library, node graph canvas, and control panel</em></p>

<table>
  <tr>
    <td width="50%">
      <img src="docs/screenshots/node-editor.png" alt="Node graph canvas" width="100%"><br>
      <sub>Wiring inputs, effects, and outputs on the node graph canvas</sub>
    </td>
    <td width="50%">
      <img src="docs/screenshots/input-types.png" alt="Supported media source types" width="100%"><br>
      <sub>Choosing from many supported media source types</sub>
    </td>
  </tr>
  <tr>
    <td width="50%">
      <img src="docs/screenshots/video-effects.png" alt="Live video effects in a process node" width="100%"><br>
      <sub>Applying live video effects in a process node</sub>
    </td>
    <td width="50%">
      <img src="docs/screenshots/text-overlays.png" alt="Animated text overlays" width="100%"><br>
      <sub>Compositing animated text overlays onto a source</sub>
    </td>
  </tr>
  <tr>
    <td width="50%">
      <img src="docs/screenshots/overlay-editor.png" alt="Overlay editor" width="100%"><br>
      <sub>Editing composited text and image overlays</sub>
    </td>
    <td width="50%">
      <img src="docs/screenshots/lua-scripting.png" alt="Lua scripting" width="100%"><br>
      <sub>Generating live overlays with the embedded Lua scripting runtime</sub>
    </td>
  </tr>
</table>

## Architecture

### UI Layout

<p align="center">
  <img src="docs/prism-ui-screenshot.png" alt="CutWire Prism main window — asset library, node graph canvas, and control panel" width="900">
</p>

Prism opens in one of three **workspaces**, switched from the title bar. Each is a dockable panel
layout saved with your settings. Rearrange one in **Settings → Workspaces**: drag a panel onto the
edge of another to split it, or onto its middle to add a tab, optionally across several windows.
**Reset** brings a built-in workspace back to its shipped arrangement.

| Workspace | Panels | What it is for |
| :- | :- | :- |
| **Live** | Assets, Scenes, Node Graph, Inspector, Mixer, Outputs, Control | Running the show |
| **Record** | Capture, Permissions, Preview, Takes | Recording screen takes |
| **Compose** | Preview, Graph, Inspector, Time Strip, Export Queue | Editing a take into an MP4 or GIF |

In **Live**, the node graph in the centre is the edited scene's pipeline of Input, Process, Layer
and Output nodes; the Mixer holds the Live and Staging previews, the transition control and the
panic buttons; and Outputs lists the mirror windows, virtual camera and recordings the program is
going to.

Program output opens in a separate window (mirror, virtual camera, recording, or NDI in a source
build).

### Tech Stack

| Layer | Technology |
|-------|-----------|
| Framework | Qt 6 Quick / QML — cross-platform GUI |
| Video Decode | FFmpeg (libavcodec, libavformat, libavutil, libswscale, libswresample) |
| Rendering | OpenGL, composited off-screen and shown through a QML `PreviewItem` |
| Camera / Screen sources | Qt Multimedia (`QScreenCapture` / `QWindowCapture`); Linux uses a PipeWire portal + GStreamer pipeline |
| Screen recording | PipeWire portal on Linux (X11 falls back to an XGetImage grab), Windows Graphics Capture, ScreenCaptureKit on macOS |
| Text / SVG Rendering | Skia (CPU raster) |
| Scripting | Lua 5.4 + sol2 (optional) |
| Audio Effects | JUCE DSP + SoundTouch pedalboard |
| Audio Analysis | kissfft (FFT spectrum for shaders), vendored BTT beat and tempo tracking (`third_party/`) |
| Background Removal | ONNX Runtime + MediaPipe selfie-segmentation model (optional) |
| Pattern Matching | RE2 |
| Session Bundles | libzip (portable `.prism` packages) |
| Recording | FFmpeg encoders with NVENC / Quick Sync / AMF / VAAPI where available |
| Streaming Output | NDI SDK (optional, off in released packages) |
| Phone Camera | libdatachannel (WebRTC) + OpenSSL + Qt WebSockets (optional) |
| OBS / Remote Control | Qt WebSockets / Qt Network (optional), UDP OSC, localhost MCP |
| QR Codes | vendored qrcodegen (`third_party/`) |
| Build System | CMake 3.25+, C++20 |
| License | GPLv3 (compatible with FFmpeg GPL) |

## Project Structure

Headers live under `include/` and implementations under `src/`, mirroring the same subtree layout.
Includes are written relative to `include/` (`"core/graph/ClipGraph.h"`). The code builds into a
`prism_core` static library and a `prism_qml` QML module, which both the `prism` app and the unit
tests link against. `core/` does not depend on `app/` or `mcp/`.

```
src/
  ├── main.cpp
  ├── core/                  # library: prism_core — no UI, no app or mcp includes
  │   ├── sources/           # MediaSource interface + every source type
  │   │     VideoFileSource, ImageSource, SlideshowSource, CameraSource,
  │   │     ScreenSource, WindowCaptureSource, CanvasSource, ShaderSource,
  │   │     TextSource, ShapeSource, SvgTemplateSource, NdiSource, WebRtcSource,
  │   │     EffectSources, SceneSource, shared device pool
  │   ├── media/             # VideoPlayer, AudioDecoder, AudioPlayer, VideoEncoder,
  │   │                      # AudioAnalyzer (FFT/beat), ThumbnailExtractor
  │   ├── graph/             # ClipGraph: nodes, ports, edges, expressions, modulators
  │   ├── render/            # Compositor, framebuffers, TransitionShader
  │   ├── effects/           # Data-driven shader effect manifests and the prelude
  │   ├── audio/             # Pedalboard (JUCE/SoundTouch), routing, dsp/
  │   ├── text/              # Skia text, shapes, SVG templates, keyframes
  │   ├── platform/capture/  # Per-OS screen capture and input telemetry backends
  │   ├── project/           # ClipManager, ClipSettings, AssetPathResolver,
  │   │                      # ProjectPackager (portable .prism bundles)
  │   ├── scripting/         # Sandboxed Lua runtime (sol2) for Script nodes
  │   ├── segmentation/      # ONNX background removal
  │   ├── time/              # Monotonic clock for takes
  │   └── webrtc/            # Phone-camera signaling, pairing, TLS, RTP depack
  ├── app/                   # Controllers and feature logic owned by AppController
  │   ├── mainwindow/        # AppController, DeckController, SourceFactory
  │   ├── show/              # ShowManager, Scene, cue list, venue profile, preflight
  │   ├── graph/             # Graph models and the QML-facing GraphRuntime
  │   ├── nodes/             # Node catalog, capabilities, inspector forms
  │   ├── take/              # Live/Staging take model and loading
  │   ├── transitions/       # TransitionController and transition specs
  │   ├── recording/         # Take recorder, program recorder, disk guards, recovery
  │   ├── compose/           # Compose graph, offline renderer, export queue, auto-zoom
  │   ├── output/            # OutputHub, mirror windows, NDI and virtual-camera sinks
  │   ├── preview/           # PreviewItem and thumbnail plumbing
  │   ├── editors/           # Shader, script, text and SVG template editing
  │   ├── session/           # Session save/load, autosave, recovery
  │   ├── hotkeys/           # Rebindable app shortcuts and scene keys
  │   ├── remote/            # Remote-control server, OSC server and Control In
  │   ├── obs/               # OBS WebSocket scene control
  │   ├── online/updates/    # Update check and self-install
  │   ├── theme/             # Theme tokens loaded from resources/themes
  │   └── common/            # AssetLibrary, ThumbHelper, Icons, QrCodeHelper
  ├── mcp/                   # MCP server: stdio and HTTP transports, catalog, dispatch
  └── qml/                   # UI: workspace shell, panels, node editor, dialogs

include/                   # Public headers, mirroring the src/ subtree
third_party/qrcodegen/     # Vendored QR code generator (WebRTC pairing)
third_party/btt/           # Vendored Beat and Tempo Tracking (audio analyzer)
third_party/softcam/       # Windows virtual-camera backend (fetched + built)
third_party/build-skia.sh  # Builds the Skia the app links against
scripts/                   # Packaging, release and signaling-relay scripts
tests/                     # Qt Test unit tests (linked against prism_core)
docs/                      # MCP, recording, scripting, shader data, i18n
i18n/                      # Translation source catalogue (prism.ts)
resources/
  ├── themes/              # Light, Dark, Frost, Graphite colour tokens + schema
  ├── workspaces/          # Shipped Live / Record / Compose panel layouts
  ├── icons/, fonts/       # Lucide SVG icons (ISC)
  ├── shaders/             # Built-in GLSL generators and effect packs
  ├── transitions/         # Shader transitions ported from gl-transitions (MIT)
  ├── text-animations/     # Built-in text animation presets
  ├── scripts/             # Sample Lua scripts (clock, counter, …)
  ├── svg-templates/       # Built-in SVG overlay templates
  ├── models/              # Selfie-segmentation ONNX model
  └── standby/             # Stay Tuned slate assets

flatpak/                   # Flatpak packaging (org.cutwire.Prism)
packaging/                 # Arch PKGBUILD, macOS entitlements
installer/windows/         # Inno Setup script
CMakeModules/              # FindSkia / FindFFmpeg / FindNDI / Findre2 and build helpers
.github/workflows/         # build, tests, package, release, nightly
```

## Design Philosophy

CutWire Prism prioritizes **simplicity over features**. Every button should feel intuitive even for users touching VJ software for the first time. Unlike Resolume Arena (complex, $$$) or TouchDesigner (steep learning curve), CutWire Prism is:

- **Node-based**: A visual node graph with process, layer, and audio routing — wire sources to decks without scenes or playlists to manage
- **Tactile**: Real-time feedback, instant controls (< 50ms latency)
- **Open**: Free, community-driven, built on open-source (FFmpeg, Qt)
- **Modular**: Abstract `MediaSource` interface makes adding new source types straightforward

## Building

### Prerequisites

**All platforms**

- **CMake 3.25+** and a C++20 compiler
- **Qt 6.10+** — Core, Gui, Svg, OpenGL, Multimedia, Network, Qml, Quick, QuickControls2,
  QuickEffects (and WebSockets for OBS / WebRTC). CI builds and tests against 6.10.3 and the
  Flatpak runtime is 6.10; earlier releases are not exercised and the code uses newer API
- **Skia** — required, and not a system package. Build it once with
  `third_party/build-skia.sh linux-x64` (or `win-x64` / `mac-arm64` / `mac-x64` / `linux-arm64`);
  it installs under `third_party/prebuilt/skia/<target>`, where CMake finds it. Point CMake at
  another copy with `-DPRISM_SKIA_DIR=…`
- **FFmpeg** — `avcodec`, `avformat`, `avutil`, `swscale`, `swresample`
- **RE2**, **libzip**, **SoundTouch**
- **kissfft**, **sol2** and **JUCE** — fetched automatically by CMake when not installed
  (`PRISM_FETCH_JUCE=OFF` with `PRISM_JUCE_DIR=…` to use your own)

**Linux only**

- **Qt DBus** (screen portal integration)
- **GStreamer 1.0** (`gstreamer-1.0`, `gstreamer-app-1.0`, `gstreamer-video-1.0`) — PipeWire
  screen capture pipeline
- **libpipewire-0.3** — screen *recording* (the Record workspace). Without it the build still
  succeeds and recording is disabled
- **libevdev** — click and key telemetry for recorded takes (optional)
- **x11**, **xext**, **xfixes**, **xrandr** — the X11 capture fallback used when the portal is
  unavailable (optional)

**Optional (all platforms when SDKs are present)**

- **Lua 5.4** — Lua Script nodes (`PRISM_WITH_LUA`, default ON)
- **libdatachannel** + **OpenSSL** + **Qt WebSockets** — WebRTC phone camera (`PRISM_WITH_WEBRTC`, default ON; libdatachannel fetched by CMake)
- **NDI SDK** — NDI input/output (`PRISM_WITH_NDI`, default ON; set `NDI_ROOT` on Windows).
  Released packages are built with this **OFF**
- **ONNX Runtime** — ML background removal Process node (`PRISM_WITH_SEGMENTATION`, default ON; set `ONNXRUNTIME_ROOT` if not on the default path)

#### Linux (Debian/Ubuntu)

```bash
sudo apt install -y \
  qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-svg-dev qt6-tools-dev \
  qt6-multimedia-dev qt6-websockets-dev \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev \
  libre2-dev libzip-dev libsoundtouch-dev libssl-dev liblua5.4-dev \
  libgl1-mesa-dev libegl1-mesa-dev libdbus-1-dev \
  libpipewire-0.3-dev libevdev-dev libx11-dev libxext-dev libxfixes-dev libxrandr-dev \
  libharfbuzz-dev libfreetype6-dev libfontconfig1-dev libexpat1-dev libpng-dev \
  cmake ninja-build build-essential pkg-config
```

Then build Skia once (it is not packaged by any distro):

```bash
third_party/build-skia.sh linux-x64
```

#### macOS

Requires macOS 11+ and the Xcode command-line tools (`xcode-select --install`).

```bash
brew install qt ffmpeg re2 libzip sound-touch lua openssl
```

Screen and window capture use Qt Multimedia (`QScreenCapture` / `QWindowCapture`)
— no GStreamer or DBus (those are Linux-only). Point CMake at the Homebrew Qt and
pkg-config kegs when configuring:

```bash
export PKG_CONFIG_PATH="$(brew --prefix lua)/lib/pkgconfig:$(brew --prefix openssl@3)/lib/pkgconfig:$PKG_CONFIG_PATH"
cmake -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt);$(brew --prefix re2);$(brew --prefix openssl@3)"
cmake --build build --parallel
```

The build produces an app bundle at `build/Prism.app`. Its `Info.plist` carries the
camera / microphone / local-network usage strings macOS requires.

**Permissions on macOS**

- **Camera & microphone** — Prism requests these on first launch; approve the system
  prompt (or later in **System Settings → Privacy & Security → Camera / Microphone**).
- **Screen Recording** — the first time you add a Screen or Window source, macOS opens
  **System Settings → Privacy & Security → Screen Recording**. Enable Prism there, then
  **relaunch** — macOS only applies a new Screen Recording grant after restart, so the
  first attempt won't capture until you reopen the app.

**macOS platform notes**

| Feature | macOS |
|---------|-------|
| Video, images, shaders, SVG templates, webcam, audio | Supported |
| Screen / window capture | `QScreenCapture` / `QWindowCapture` (needs Screen Recording permission) |
| NDI | Supported when the [NDI SDK](https://ndi.video/) is installed (`-DNDI_ROOT=…`) |
| Virtual camera output | Not available (needs a signed Camera Extension); the menu item is disabled |

#### Windows

CutWire Prism builds natively on Windows with **Visual Studio 2022**, **vcpkg**, and the **Qt 6 MSVC kit**. Screen and window capture use Qt Multimedia (`QScreenCapture` / `QWindowCapture`) — no GStreamer or DBus required.

**1. Install tools**

| Tool | Install |
|------|---------|
| Visual Studio 2022 | [Build Tools](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++** |
| CMake | `winget install Kitware.CMake` |
| Qt 6.10+ | [Qt Online Installer](https://www.qt.io/download) — MSVC 2022 64-bit, modules: *Qt Multimedia*, *Qt WebSockets* |
| vcpkg | `git clone https://github.com/microsoft/vcpkg.git` then `.\bootstrap-vcpkg.bat` |

**2. Install native libraries (vcpkg)**

```powershell
cd C:\path\to\vcpkg
.\vcpkg install re2 ffmpeg libzip soundtouch --triplet x64-windows
# Optional:
.\vcpkg install lua openssl --triplet x64-windows
```

**3. Configure and build**

```powershell
cd C:\path\to\Prism

cmake -B build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:\path\to\vcpkg\scripts\buildsystems\vcpkg.cmake `
  -DCMAKE_PREFIX_PATH=C:\Qt\6.8.0\msvc2022_64 `
  -DPRISM_WITH_NDI=OFF `
  -DPRISM_WITH_WEBRTC=OFF `
  -DPRISM_WITH_LUA=OFF

cmake --build build --config Release --parallel
```

**4. Deploy Qt DLLs and run**

```powershell
C:\Qt\6.8.0\msvc2022_64\bin\windeployqt.exe --no-translations build\Release\prism.exe
.\build\Release\prism.exe
```

Or use the helper script (installs vcpkg deps, configures, builds):

```powershell
.\scripts\build-windows.ps1 -QtPath C:\Qt\6.8.0\msvc2022_64 -Deploy
```

**Windows platform notes**

| Feature | Windows |
|---------|---------|
| Video, images, shaders, SVG templates, webcam | Supported |
| Screen / window capture | `QScreenCapture` / `QWindowCapture` |
| NDI | Supported when [NDI SDK](https://ndi.video/) is installed (`-DNDI_ROOT="C:\Program Files\NDI\NDI 6 SDK"`) |
| Virtual camera output | Built-in via [softcam](https://github.com/tshino/softcam) (MIT) — appears as **DirectShow Softcam**; `softcam.dll` is copied next to `prism.exe` at build time |
| WebRTC phone camera | Build with `-DPRISM_WITH_WEBRTC=ON` + OpenSSL; firewall rules are not auto-opened yet |

Enable virtual camera output from the **Outputs** panel. In OBS, Zoom, or a browser, pick the camera named **DirectShow Softcam**. Only one softcam sender can run at a time on the system.

### Build Steps

```bash
# Clone and enter project
git clone https://github.com/CutWire-Studios/Prism.git
cd Prism

# Configure and build
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Run
./build/prism                # Linux
open build/Prism.app         # macOS  (or: ./build/Prism.app/Contents/MacOS/Prism)
# build\Release\prism.exe    # Windows
```

#### CMake Options

| Option | Default | Description |
|--------|---------|-------------|
| `PRISM_WITH_NDI` | `ON` | Enable NDI program output/input when the NDI SDK is found |
| `PRISM_WITH_LUA` | `ON` | Enable Lua Script nodes (Linux: system Lua 5.4; Windows: vcpkg `lua`) |
| `PRISM_WITH_WEBRTC` | `ON` | Enable the WebRTC phone-camera source (libdatachannel fetched by CMake; needs OpenSSL + Qt WebSockets) |
| `PRISM_WITH_SEGMENTATION` | `ON` | Enable the ML background-removal Process node (needs ONNX Runtime; set `ONNXRUNTIME_ROOT`) |

OBS integration is enabled automatically when Qt WebSockets is present. Disable an
optional feature with e.g. `-DPRISM_WITH_WEBRTC=OFF`.

### Flatpak

CutWire Prism can be built and run as a Flatpak using the included manifest:

```bash
./flatpak/build.sh install   # build and install locally
./flatpak/build.sh run         # build and launch
./flatpak/build.sh export      # create a .flatpak bundle in flatpak/dist/
```

Requires `flatpak` and `flatpak-builder`.

### GitHub Release Workflow

`release.yml` builds release artifacts for:

- Linux: `AppImage`
- Windows: Inno Setup `.exe` installer

Run it manually from **Actions -> Release -> Run workflow** (`workflow_dispatch`).
Optional inputs let you set the version string and limit the build to one platform.
The workflow uploads the artifacts to the run; it does not create a GitHub Release.

## Quick Start

1. **Import media**: Use **File → Add Media Files…** or **Add Media Folder…** to populate the Assets panel
2. **Add sources**: Press <kbd>Space</kbd> on the node canvas (or **File → Add Source…**) and search for video, photos, slideshows, cameras, screen/window capture, canvases, shaders, SVG templates, text or generators
3. **Wire the graph**: Connect **Input → Process → Layer → Output** nodes in a scene to build its pipeline
4. **Stage scenes**: Add scenes in the Scenes panel, click one to stage it, double-click to take it (or assign hotkeys — **Outputs → Hotkeys…**)
5. **Mix live**: Take the staged scene with the slider, **TAKE** or **CUT**; set per-clip speed in the Inspector
6. **Edit a source**: Open node edit dialogs for trim, crop, transform, and layout
7. **Open output**: Add a preview output window from the **Outputs** panel for projection, and start recording there too
8. **Save your show**: Use **File → Save Session**; sessions autosave and relink missing assets on load
9. **Panic if needed**: Use **Blackout**, **Pause**, or **Stay Tuned** during live events
10. **Drag & drop**: Drop video or image files onto the asset library or node canvas

## Supported Media

| Type | Formats / Notes |
|------|-----------------|
| Video | MP4, M4V, MOV, 3GP, MKV, WebM, AVI, WMV, FLV, MPEG-PS/TS (MPG, TS, M2TS, MTS, VOB), OGV, MXF, DV, Y4M — any FFmpeg-demuxable file can be dropped in. Phone rotation metadata is honoured |
| Images | PNG, JPG/JPEG, BMP, GIF, WebP, TIFF, HEIC/HEIF, AVIF (displayed as stills, EXIF orientation applied) |
| Slideshow | Folders of images with configurable interval and GPU transition effects |
| Live | Webcam, display capture, window capture |
| Generator | Custom canvas (solid color, checkerboard, or transparent) |
| Shader | GLSL fragment shaders, including built-in audio-reactive presets |
| SVG Template | Data-driven overlays from SVG files with `{token}` placeholders (scoreboards, clocks, countdowns, lower thirds) |
| Text | Styled text source for titles and lower thirds |
| Script | Lua-driven dynamic text/data overlays |
| Network | NDI sources (when NDI runtime is available) |
| Phone | Smartphone camera over WebRTC (LAN or public relay), paired by QR code |

## Use Cases

- **School Events**: Instant highlight reels and replays during cricket/football matches
- **Live Concerts**: Music videos and audio-reactive shader visuals
- **Visual Performances**: Dance, theater, immersive installations
- **Sports Broadcasting**: SVG score overlays, freeze-frame holds, and program recording

## Testing

Unit tests use Qt Test and link against the `prism_core` library. They run
headless (they set `QT_QPA_PLATFORM=offscreen` themselves, so no display or Xvfb is needed) and
are registered with CTest:

```bash
cmake --build build
ctest --test-dir build --output-on-failure
```

Run them serially, never with `ctest -j`: the suites share test-mode application-data state. A
suite that has nothing to exercise on the machine skips and still passes, so read the `SKIP` lines
before concluding that a GL, capture or encoder change is covered.

On Linux there are CMake presets for the usual loops — `dev` (clang + lld, Debug), `dev-gcc` and
`ci-linux` (what CI builds):

```bash
cmake --preset dev
cmake --build --preset dev -j "$(nproc)"   # about 2 GB per job; lower it on a small machine
ctest --preset dev
```

## Contributing

Contributions welcome! Please fork [CutWire-Studios/Prism](https://github.com/CutWire-Studios/Prism) and submit pull requests.

## License

CutWire Prism is licensed under GPLv3. See [LICENSE](LICENSE) for details.

## Troubleshooting

### Reporting a problem

**Settings → About → Copy diagnostics** puts the version, your system, the GPU and the recent log
on the clipboard, with tokens and pairing codes removed. Paste it into the bug report.

Prism also writes a log file, so you do not have to reproduce a fault from a terminal — on some
distributions Qt sends terminal output to the systemd journal rather than the shell, and you would
see nothing there. **Settings → About → Log file** shows the path; the same folder keeps the
previous log, and each is capped at 2 MB.

| Platform | Log folder |
| :- | :- |
| Linux | `~/.local/share/Prism/Prism/logs/` |
| Linux (Flatpak) | `~/.var/app/org.cutwire.Prism/data/Prism/Prism/logs/` |
| Windows | `%LOCALAPPDATA%\Prism\Prism\logs\` |
| macOS | `~/Library/Application Support/Prism/Prism/logs/` |

### FFmpeg not found

- **Linux**: `sudo apt install libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev`
- **macOS**: `brew install ffmpeg`
- **Windows**: `vcpkg install ffmpeg --triplet x64-windows` and pass `-DCMAKE_TOOLCHAIN_FILE=...\vcpkg.cmake`

### Qt not found

- Ensure Qt 6.10+ is installed with the Multimedia module
- **Linux/macOS**: set `CMAKE_PREFIX_PATH` or `Qt6_DIR` (e.g. `/opt/Qt/6.7.0/gcc_64`)
- **Windows**: `-DCMAKE_PREFIX_PATH=C:\Qt\6.x.x\msvc2022_64` (must match your MSVC kit)

### GStreamer not found (Linux only)

GStreamer is required on **Linux** for PipeWire screen capture. It is not used on
Windows or macOS (those use Qt Multimedia's `QScreenCapture`).

- **Linux**: `sudo apt install libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev`

### RE2 or libzip not found

- **Linux**: `sudo apt install libre2-dev libzip-dev`
- **macOS**: `brew install re2 libzip`
- **Windows**: `vcpkg install re2 libzip --triplet x64-windows`

### Visual Studio / MSVC not found (Windows)

- Install VS 2022 with the **Desktop development with C++** workload
- Open **x64 Native Tools Command Prompt for VS 2022**, or use the Visual Studio generator as shown above
- vcpkg requires a working MSVC toolchain before installing packages

### Missing DLLs at runtime (Windows)

Run `windeployqt` on `prism.exe` after building (see Windows build steps). FFmpeg and other vcpkg DLLs may need to be copied from `vcpkg\installed\x64-windows\bin` into the same folder as the executable.

### NDI or OBS features disabled

- NDI requires the [NDI SDK](https://ndi.video/) installed and discoverable by CMake (`NDI_ROOT`)
- OBS integration requires `qt6-websockets`; without it, OBS menu actions are disabled at build time

### Background removal disabled / node missing

The **Remove Background** process node only appears when the project is built with ONNX Runtime.

- Install ONNX Runtime, or download a release from [onnxruntime.ai](https://onnxruntime.ai/) and point CMake at it with `-DONNXRUNTIME_ROOT=/path/to/onnxruntime`
- Rebuild; CMake prints `ONNX Runtime found … background removal enabled` when detected
- Disable the feature explicitly with `-DPRISM_WITH_SEGMENTATION=OFF`
- The selfie-segmentation model is bundled in `resources/models/` and embedded via the Qt resource system — no extra download needed at runtime

### Build failures

```bash
rm -rf build && cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
```

Check the CMake output for missing dependencies.

## Credits

Built by [CutWire Studios](https://github.com/CutWire-Studios).
