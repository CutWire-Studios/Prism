---
paths:
  - "CMakeLists.txt"
  - "CMakeModules/**"
  - "CMakePresets.json"
  - "tests/CMakeLists.txt"
  - "flatpak/org.cutwire.Prism.yml"
  - "packaging/arch/PKGBUILD"
  - "third_party/build-skia.sh"
  - ".github/workflows/*.yml"
---

# CMake and dependencies

- Don't add a dependency (FetchContent, Qt module, system library, Python package) without agreeing
  it first. Prefer what is already in the tree.
- **Presets** (`CMakePresets.json`, Ninja, Linux only): `dev` (clang + lld, Debug, `build-dev/`,
  `PRISM_QML_CACHEGEN=OFF`), `dev-gcc` (`build-dev-gcc/`), `ci-linux` (Release, `build/`). Build and
  test presets exist for `dev` and `ci-linux`. All three export `compile_commands.json`, which is what
  `.clang-tidy` and clangd read. Other platforms configure by hand. `.gitignore` ignores
  `*.cmake` except `CMakeModules/*.cmake`, so a CMake include anywhere else is silently untracked.
- **Warnings:** `prism_warnings` (an INTERFACE target in `CMakeLists.txt`) carries `-Wall -Wextra` and
  is linked PRIVATE into `prism_core`, `prismaudiodsp`, `prism_qml`, `prism` and every test, so
  vendored and fetched sources keep their own warning level. It is deliberately not `-Werror`.
- **Source lists are explicit** in `CMakeLists.txt` (`SOURCES`, `HEADERS` for `prism_core`) and in
  `CMakeModules/PrismQml.cmake` (`prism_qml`). QML files and `resources/icons/*.svg` are globbed;
  `resources/resources.qrc` (shaders, transitions, text animations, SVG templates, scripts) is
  hand-maintained, so a new resource file there needs a `<file>` line.
- **Qt:** `find_package(Qt6 REQUIRED COMPONENTS ...)` carries no minimum version, so nothing in CMake
  stops code using newer Qt. CI (`tests.yml`, `package.yml` `QT_VERSION`) uses 6.10.3 and the Flatpak
  runtime is `org.kde.Platform` 6.10: do not use API or QML types newer than 6.10, and the README
  states 6.10+ to match. When bumping Qt, re-pin FFmpeg to the branch QtMultimedia bundles
  (`FFMPEG_TAG`, see the comment in `package.yml`).
- **Pins are repeated by hand.** When one changes, update every copy:
  - JUCE (`PRISM_JUCE_TAG`), kissfft, sol2 and libdatachannel (`FetchContent_Declare` tags) against
    the Flatpak manifest's archives (vendored there because the Flatpak build has no network;
    libdatachannel also pins its submodules).
  - Skia commit and sha256: `third_party/build-skia.sh`, `PKGBUILD` (`_skia_commit`, `sha256sums`) and
    the Flatpak manifest.
  - ONNX Runtime 1.27.0: `CMakeModules/FetchOnnxRuntime.cmake` (per-platform sha256) and the Flatpak manifest.
  - FFmpeg `n7.1` and Qt 6.10.3: `tests.yml` and `package.yml`.
- **System package lists** that mirror `find_package` / `pkg_check_modules` additions: apt lists in
  `tests.yml` and `package.yml`, the `brew install` lines in both, the Windows `vcpkg install` line
  in `package.yml` (there is no `vcpkg.json`), `PKGBUILD` `depends`, the Flatpak `modules`, and the
  README prerequisites. Optional features (`PRISM_WITH_NDI`, `_LUA`, `_WEBRTC`, `_SEGMENTATION`, OBS
  via Qt WebSockets) must still configure when their library is absent.
- `scripts/make-nightly-flatpak-manifest.py` edits the Flatpak manifest by matching its last
  `-DFETCHCONTENT_SOURCE_DIR_LIBDATACHANNEL=...` line; keep that line last when editing the cmake flags.
- `project(Prism VERSION ...)` must stay on one line in the form the workflows grep; see `release.md`.
