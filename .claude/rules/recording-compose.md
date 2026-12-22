---
paths:
  - "include/app/take/**"
  - "src/app/take/**"
  - "include/app/compose/**"
  - "src/app/compose/**"
  - "include/app/recording/**"
  - "src/app/recording/**"
  - "include/core/platform/**"
  - "src/core/platform/**"
  - "include/core/time/**"
  - "src/core/time/**"
  - "docs/recording.md"
  - "tests/ComposeTakeFixture.h"
---

# Recording, takes and Compose

- Every frame, cursor, click, key and audio buffer is stamped with `prism::MonoClock::nowNs()`.
  Native clocks must be converted (`MacClock.h` re-bases `mach_absolute_time`, which stops in sleep),
  and event times in take files are `MonoClock` minus `TakeManifest::originNs`. Never use
  `QElapsedTimer` or `QDateTime` for event times.
- `TakeRecorder::accepts`/`timelineOf` map absolute time to a pause-free timeline, round to a frame
  index at the take fps and drop repeated indexes.
- Each video stream encodes on its own `EncodeWorker` thread behind a bounded queue (default 6
  frames). `enqueue` must never block capture: a full queue drops the frame, and the count becomes a
  manifest warning. Do not add waits between capture and encoder.
- `ScreenCaptureBackend` and `InputTelemetry` emit their signals on the thread that owns them, so a
  backend with its own capture thread must hop to the owner first. Frames arrive without the system
  cursor; position and shape travel separately.
- `take.json` is written atomically (`TakeStore::writeManifest`) as the take progresses, with
  `finalized=false` until the end. Unknown top-level fields are kept in `unknown` and written back,
  and `fromJson` refuses a newer `kVersion`.
- Crash recovery is automatic: `TakeModel::refresh` runs `TakeRecovery::recover` on a worker thread
  for each unfinalized take that is not active, once per path per session. It stream-copies MKV and
  FLAC for an index, rebuilds durations and drops a half-written last log line. A new take file type
  needs a step there.
- `DiskSpace::kRecordFloorBytes` stops a recording and `kWarnMinutes` drives the panel warning;
  `docs/recording.md` quotes both numbers.
- Compose frames depend only on take, plan and output time (no wall clock, no state from earlier
  frames), `FrameSource` decodes exact frames in software, and `AudioMixdown` is reproducible. Keep
  it so; the `ExportQueue` ETA is the only clock use. Encodes are bit-reproducible only with the
  Export node's `deterministic` (software, one thread).
- Export renders on a worker thread, but its `QOffscreenSurface` must be created on the GUI thread
  (`Exporter`); the GL context is made on first use on the worker.
- `compose.json` carries `ComposeGraph::kVersion` and a load fails on a newer version. A Compose node
  is a `ComposeNodeRegistry` descriptor plus `ComposePlan` resolution and `ComposeRenderer` drawing;
  update the node list in `docs/recording.md`.
- Backends are picked per OS in `CaptureFactory.cpp` and listed per OS in `CMakeLists.txt`. On Linux
  the portal backend needs libpipewire (`PRISM_HAVE_PIPEWIRE`), `X11GrabBackend` only runs on an X11
  session whose portal probe fails (`PRISM_HAVE_X11GRAB`), and clicks and keys need libevdev
  (`PRISM_HAVE_EVDEV`). `probe()` hints are shown in the Permissions panel.
- Run the `test_take_*`, `test_compose_*`, `test_offline_render`, `test_audio_mixdown`,
  `test_recording`, `test_disk_space`, `test_capture_exclusion` and `test_input_keymaps` tests.
