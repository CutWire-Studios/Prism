---
paths:
  - "include/core/sources/**"
  - "src/core/sources/**"
  - "include/app/mainwindow/SourceFactory.h"
  - "src/app/mainwindow/SourceFactory.cpp"
---

# Media sources

- `MediaSource` frames are straight alpha (`hasAlpha()` picks RGBA32 over RGB24, and
  `frameBytesPerLine()` is the stride). A source that already has its frame in a GL texture returns
  it from `glTexture()` and the compositor skips the upload. `isReady()` stays false until the first
  frame, so async sources must never block waiting for one.
- Sources are advanced and updated (`nextFrame`, `updateParams`) on the GUI thread with no locking.
  Worker threads (`VideoDecoder`, `SegmentationSource`) hand frames over through their own sync. A
  source with its own GL context (`ShaderSource`, `SlideshowSource`) must not assume the caller's
  context survives, because `Compositor` re-asserts its own after `nextFrame()`.
- Decorators report the inner `type()`: downcast and query `isMissing()` through `innermost()`.
- `SourceDescriptor::Kind` is stored as an int in `.psm` files (`descriptorToJson`). Append only;
  `Ndi = 9` skips the retired 8. `MediaSource::Type` is a separate enum.
- Adding a source type touches, together:
  - `SourceDescriptor::Kind` and its capability helpers (`isLiveSource`, `isFileSource`,
    `isRepeatable`, `isSeekable`, `isPausable`, `hasSpeedControl`), `MediaSource::Type`, and the new
    class under `src/core/sources/`, listed explicitly in `SOURCES` and `HEADERS` in `CMakeLists.txt`.
  - A new descriptor field needs `descriptorToJson`/`descriptorFromJson` in `ClipGraph.cpp` and
    `contentKey()` (deck reuse), or edits will not reload the deck.
  - `SourceFactory::create`, `AssetPathResolver::relinkDescriptor` and
    `collectFromDescriptor` in `ProjectPackager.cpp` (for any file path), `Preflight`, the device/video
    classification in `AppController.cpp`, `generateThumbnail` and `liveThumbKind` in `GraphRuntime.cpp`.
  - MCP (`kindName`/`parseKind`/`opAddSource` in `McpDispatcher.cpp`, `mcpKindName` in
    `AppController.cpp`, `docs/MCP.md`) and UI (`quickAddCatalogue`, `AddNodeMenu.qml`,
    `QuickAddPopup.qml`, `AppController::requestAddSource`).
- Cameras, screens, windows and NDI share one backend per physical device through
  `SharedSourcePool::acquire<T>(key, factory)`; consumers are `SharedFrameSource` views pulling by
  generation. A key must always map to the same `T`, and device names go through `resolve()` (venue
  mapping) before the key is built. The pool takes no lock, so use it on the GUI thread only.
- An absent or failed device becomes a black `MissingSource` so the scene still loads. `nullptr` from
  `SourceFactory::create` means the kind cannot be built (transparent canvas, WebRTC off, audio file).
- Platform files: `ScreenSource_linux.cpp` (portal and GStreamer) and `ScreenSource_qt.cpp`
  (Windows and macOS, `QScreenCapture`) implement the same `ScreenSource`; `CMakeLists.txt` compiles
  exactly one. `SourceFactory` has matching `Q_OS_LINUX` branches: on Linux Screen and Window both go
  through the portal (`sharedScreen`), elsewhere through `WindowCaptureSource` and
  `MacPermissions::ensureScreenCaptureAccess`. Change both sides together.
- Run `test_sources`, `test_sharedpool`, `test_camerasource` and `test_thumbhelper`.
