---
paths:
  - "include/core/audio/**"
  - "src/core/audio/**"
  - "include/core/graph/AudioEffects.h"
  - "src/core/graph/AudioEffects.cpp"
  - "include/core/media/Audio*"
  - "src/core/media/Audio*"
  - "include/core/media/PcmResampler.h"
  - "include/core/media/SharedAudioCapture.h"
  - "src/core/media/SharedAudioCapture.cpp"
  - "third_party/btt/**"
---

# Audio

- `core/audio/dsp/` contains no Qt includes, and `AudioGraph` is also free of JUCE. Keep it that way:
  the comments say these sources are shared with Drift's engine and its WebAssembly build. Qt and
  `QJson` stay in `AudioRack` and above.
- The dsp files compile only in the `prismaudiodsp` library, from an explicit list in `CMakeLists.txt`,
  so a new file goes there and not in `SOURCES`. `prism_core` gets JUCE headers only, through
  `prism_juce_headers`. Never link JUCE modules into `prism_core`. Only `juce_dsp` is used.
- There is no audio callback thread. `AudioPlayer::pushAudio` (20 ms `QTimer`), `AudioInputCapture`
  and `AudioLoopbackCapture` call `AudioEffectChain::process` on the GUI thread, on interleaved
  44.1 kHz stereo float. The cost is GUI-thread latency, not callback deadlines. Do not block or do
  I/O in `process`; load IRs and build graphs in `setEffects`.
- `GraphProcessor` does its control work at 128-frame slice boundaries counted from the last
  `reset()`, so output must not depend on how the caller chunks input. Any new per-block logic has to
  keep that property. Call `AudioEffectChain::reset()` on seek.
- `setEffects` rebuilds a stage only when the node id or `shapeSignature` changes (a rebuild drops
  delay and reverb tails). Everything else is pushed in place through `liveValues`/`pushValue`. A new
  rack field must be classified: structural goes into `shapeSignature`, a literal value goes into
  `liveValues` and a `LiveValue::Kind`.
- Limits live in `AudioGraph.h` (`kMaxGraphNodes` 64, `kMaxSplitLanes` 4, `kMaxSplitDepth` 2,
  `kMaxSteps` 16, `kMaxGraphPrerollMs`). `AudioRack` edit ops return false and leave the rack
  untouched on a limit.
- A new pedal needs a `PedalSpec` in `PedalCatalog.cpp` (knob ranges are the widest any manifest
  uses, modulation normalises against them) and a case in `createPedal` in `GraphPedals.cpp`. The
  pedalboard palette in `PedalboardModel.cpp` reads `pedalSpecs()`. A stage that adds delay must
  report it in `latencySamples()`, and bypassing it keeps the dry path delayed to match.
- `AudioAnalyzer` runs on the GUI thread (`GraphRuntime`, `ShaderSource`). `kMaxFftSize` 8192 and
  `kMaxBins` 256 bound the config and the spectrum upload (`ShaderData::spectrumBytes`). `setConfig`
  reallocates. `beatPulse` is tempo-tracked and predicted, `kickPulse` is the raw hit.
- `third_party/btt` is vendored unmodified at the commit in its `README.md` and built with warnings
  off as `prism_btt`. Update by re-vendoring, never patch it. The analyzer reaches it through
  `Opaque_BTT_Struct` and a static callback (`onTrackedBeat`).
- Analyzer output names (`low`, `mid`, `high`, `level`, `beat`, `kick`, `tempo`, `hasAudio`) are a
  contract with shaders and Lua. Changes must also update `docs/shader-data-interface.md`.
- Run `test_audio`, `test_audiofx`, `test_scripting` and `test_sharedpool`.
