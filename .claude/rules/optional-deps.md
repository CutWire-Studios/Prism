---
paths:
  - "CMakeLists.txt"
  - "CMakeModules/**"
  - "include/core/scripting/**"
  - "src/core/scripting/**"
  - "include/core/webrtc/**"
  - "src/core/webrtc/**"
  - "include/core/segmentation/**"
  - "src/core/segmentation/**"
  - "include/core/sources/Ndi*"
  - "src/core/sources/Ndi*"
  - "include/core/sources/WebRtcSource.h"
  - "src/core/sources/WebRtcSource.cpp"
  - "include/core/sources/SegmentationSource.h"
  - "src/core/sources/SegmentationSource.cpp"
  - "include/app/obs/**"
  - "src/app/obs/**"
  - "src/app/output/NdiProgramSink.cpp"
---

# Optional dependencies

- `PRISM_WITH_LUA`, `PRISM_WITH_NDI`, `PRISM_WITH_WEBRTC` and `PRISM_WITH_SEGMENTATION` (all ON) set
  `PRISM_HAVE_LUA`, `PRISM_HAVE_NDI`, `PRISM_HAVE_WEBRTC` and `PRISM_HAVE_SEGMENTATION`, which are
  PUBLIC compile definitions of `prism_core`. `PRISM_HAVE_OBS_WS` has no option: it is set when
  `Qt6::WebSockets` is found. On Linux libpipewire, libevdev and X11 libs are likewise auto-detected
  (`PRISM_HAVE_PIPEWIRE`, `_EVDEV`, `_X11GRAB`).
- Whether an ON option actually turns the feature on differs. NDI and segmentation degrade quietly when
  the SDK or ONNX Runtime is not found (segmentation first downloads a prebuilt one while
  `PRISM_FETCH_ONNXRUNTIME` is ON). Lua needs `lua5.4` through pkg-config off Windows and fails the
  configure without it, and WebRTC requires Qt WebSockets and OpenSSL.
- Guard style: the classes stay declared in both configurations and only members and bodies are
  guarded (`NdiSource`, `NdiLibrary`, `NdiProgramSink`, `WebRtcSource`, `ScriptRuntime`,
  `ObsWebSocketClient`). Stubs report failure or "not available". Members QML calls
  (`SourcePrompts::ndiAvailable`, `NodeCatalog::scriptingAvailable`) exist in both and return false;
  only private helpers such as `SourcePrompts::webrtcCreateSession` are guarded.
- The exception is segmentation: `SelfieSegmenter` and `SegmentationSource` are only added to
  `SOURCES`/`HEADERS` when on, and `ProcessEffects.cpp` includes them under `#ifdef`.
- Saved data must still load with a feature off. The enums, node types and effect ids stay
  (`Remove BG` is id 3 with `available = false` and no `wrapSource`, so it round-trips and passes
  through). An NDI source builds a `MissingSource`, and `SourceFactory::create` returns `nullptr` for
  `Kind::WebRtc` without WebRTC.
- The UI asks the code, never the build flag: `SourcePrompts::ndiAvailable`/`webrtcAvailable` hide
  the NDI and phone camera entries in `AddNodeMenu.qml` and `QuickAddPopup.qml`,
  `NodeCatalog::scriptingAvailable()` gates the Script menu, and `ObsWebSocketClient::isAvailable`,
  `OutputHub::ndiAvailable` and `ProcessEffectDescriptor::available` do the same for OBS, NDI output
  and effects. Without Lua the Script, Audio Analyzer and Modulator entries are missing from
  `quickAddCatalogue()`, and expressions report that Lua was disabled at build time.
- Any new optional feature follows the same shape: option, `PRISM_HAVE_*` definition on `prism_core`,
  an `isAvailable()` the UI can query, stub bodies, and a graceful load of saved data.
- CI (`tests.yml`) builds with NDI off and WebRTC and segmentation on, and never with Lua,
  WebRTC or segmentation off. Three suites carry a feature-off branch: `test_sources` (NDI and
  WebRTC), and `test_scripting` and `test_show`, whose `PRISM_REQUIRE_LUA()` skips every test that
  runs a script or an expression. A Lua-off build is therefore only exercised by hand.
