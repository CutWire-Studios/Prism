---
name: test
description: Build and run the ctest suites serially, as CI does
argument-hint: [ctest -R regex, e.g. test_mcp]
---
Run the tests. Filter: $ARGUMENTS (if empty, run all). Below, `<filter>` is that regex.

1. Build the tests first: `cmake --build --preset dev -j "$J"` (`J` as in `/build`), or one suite:
   `cmake --build build-dev --target test_mcp -j "$J"`. Use `build/` and `--preset ci-linux` if that
   is the tree you configured.
2. Run serially, never `ctest -j`: the suites share `QStandardPaths` test-mode state.
   `ctest --preset dev [-R "<filter>"]` (the preset sets `outputOnFailure`), or
   `ctest --test-dir build-dev --output-on-failure [-R "<filter>"]`.
   `tests/CMakeLists.txt` already sets `QT_QPA_PLATFORM=offscreen` per test, so no display is needed.
3. Test names are the executable names (`test_mcp`, `test_clipgraph`, `test_shadereffects`, ...), plus
   `Translations` and, when `glslangValidator` is installed, `test_shadereffects_glslang`.
   `Translations` runs `update_translations` and fails if `i18n/*.ts` is stale; afterwards run
   `git status -- i18n` and, unless you changed strings, `git checkout -- i18n`.
4. If tests fail to load FFmpeg libraries, CI puts the pinned FFmpeg first:
   `LD_LIBRARY_PATH=<ffmpeg>/lib:$LD_LIBRARY_PATH ctest ...`. QtMultimedia ships a same-named
   libavcodec.
5. For each failure, quote the `FAIL!` / `QFATAL` lines with the test function. Check whether it
   also fails on a clean `main` before blaming the change; if it does, say so rather than working
   around it.
6. Report passed or failed per suite, and any `SKIP` lines that matter (tests that need a GL context,
   hardware or a codec can skip).

`test_osc` binds UDP 39231 and writes `osc/*` to the real `QSettings`.
