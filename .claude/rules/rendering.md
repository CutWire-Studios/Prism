---
paths:
  - "include/core/render/**"
  - "src/core/render/**"
  - "include/app/preview/**"
  - "src/app/preview/**"
  - "include/core/media/Gpu*"
  - "src/core/media/Gpu*"
  - "include/core/media/HwAccel.h"
  - "src/core/media/HwAccel.cpp"
  - "include/core/media/D3d11GlInterop.h"
---

# Rendering, GPU upload and Skia

- `Compositor` is a GUI-thread object. It builds its private `QOpenGLContext` and `QOffscreenSurface`
  in its constructor (`isValid()`) because `PreviewItem` queries it from the scene-graph render
  thread, and a context created there could never be made current on the GUI thread. Never create or
  move it from the render thread.
- All Compositor GL goes through `makeCurrent()`/`doneCurrent()`. They nest and restore the previous
  context. `updateFrame()` holds one context for the whole tick, and sources may switch contexts
  inside `nextFrame()`, so never call `m_ctx->makeCurrent` directly.
- Tear down with sources first (`releaseMediaSources()`), then FBOs and
  `TransitionShader::releaseGL()` with the same context current that built the programs.
- `PreviewItem` has two paths that must both keep working: wrap `programTexture()`/`deckTexture()`
  with `fromNative` when Qt Quick is on OpenGL and `texturesShareable()`, otherwise upload the cached
  `QImage`. The viewer count (`addViewer`) is what turns CPU readback on for the second path.
- A texture produced in another shared context (compositor, `EffectPassRunner`, `GpuVideoUploader`)
  needs a flush or sync before another context samples it; a new producer must do the same.
- Row order differs: the program FBO has row 0 at the image top, deck FBOs are GL-upright (row 0 at
  the bottom, `PreviewItem` mirrors them, `TransitionShader::render` takes `flipInput`), and shader
  effect and uploader FBOs are top-row-first.
- Alpha: Skia paints `RGBA8888_Premultiplied`, but `TextSource` and `ShapeSource` convert to straight
  `RGBA8888` and `MediaSource` frames are straight. The deck blend is `GL_SRC_ALPHA`,
  `GL_ONE_MINUS_SRC_ALPHA`. Only the standby logo (a premultiplied image) blends with `GL_ONE`. The
  Qt Quick fallback converts to `ARGB32_Premultiplied`. Do not mix the two conventions.
- Skia is CPU raster only (`SkSurfaces::WrapPixels`); `prism::skia::rasterize` is callable from any
  thread and painters capture by value. Only `SkiaRender.h`, `SkiaRuntime.h` and `VectorPainter.h`
  are Skia-free, so keep other code on those headers.
- Keep the frame path stall-free: sizes are cached in `m_texSizes` (no per-frame `glGet`), and CPU
  readback is a two-PBO ring, one tick late except after a reset or `captureProgramFrame()`.
- `GpuVideoUploader` is GUI-thread only and leaves no context current. Failures of the CUDA, VAAPI and
  D3D11 import paths are sticky per process (`mark*Failed`). Only `mayImport()` is thread-safe, for
  decoder threads. CUDA entry points must be the `_v2` symbols. The D3D11 interop lock must be released
  on every return path, and GL names are leaked rather than deleted without their context.
- Decode backend order depends on the render GPU. `Compositor` seeds it on its first `makeCurrent`
  (`setRenderVendor`, `probeRenderDrmNode`) before any clip opens. Escape hatches are
  `PRISM_NO_HWACCEL` and `PRISM_ZEROCOPY=0/1`.
- Run `test_compositor`, `test_skiarender` and `test_media`.
