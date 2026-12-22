---
name: build
description: Build Prism with the dev preset using a memory-bounded -j
argument-hint: [target, default prism]
---
Build target: $ARGUMENTS (if empty, `prism`). Stop once it builds.

1. Configure if `build-dev/` does not exist: `cmake --preset dev` (clang, lld, Ninja, Debug, QML
   cachegen off; Linux only). Use `cmake --preset dev-gcc` (`build-dev-gcc/`) without clang. If
   `cmake`, `ninja`, `clang` or `lld` is missing, ask the user to install it.
2. Configure needs a prebuilt Skia in `third_party/prebuilt/skia/linux-x64` (`FindSkia.cmake` fails
   hard otherwise), and FFmpeg, GStreamer, re2, libzip, SoundTouch and Lua 5.4 dev packages. If
   Skia is missing, ask the user to run `third_party/build-skia.sh linux-x64` (long, needs clang and
   gn). If FFmpeg is in a non-system prefix, set `PKG_CONFIG_PATH` and `CMAKE_PREFIX_PATH`.
3. Pick a bounded job count. There is no helper script; use about 2 GB of free memory per job,
   capped at the CPU count (an unbounded `-j` runs out of memory and looks like a compiler error):
   `J=$(awk -v n="$(nproc)" '/MemAvailable/{j=int($2/1048576/2); if(j<1)j=1; if(j>n)j=n; print j}' /proc/meminfo)`
4. Build, in the background because a full build is slow:
   - the app only: `cmake --build build-dev --target prism -j "$J"`
   - everything including tests (the `dev` build preset has no target filter):
     `cmake --build --preset dev -j "$J"`, or `--target test_mcp` for one suite.
   The binary is `build-dev/prism`.
5. On failure show the first real error (`error:` or `undefined reference`), not the log tail. Fix
   it and rebuild.
6. If the build rewrote `i18n/*.ts` and you did not change strings, run `git checkout -- i18n`.
7. Report that it built. Don't launch the app or take screenshots; use `/run-app` for a QML
   load check.

Touching `CMakeLists.txt` or `include/app/AppController.h` recompiles most of the tree.
