---
name: run-app
description: Launch the built app headlessly to catch QML load errors, with a throwaway profile
argument-hint: [seconds to keep it running, default 15]
---
Keep it running for $ARGUMENTS seconds (default 15; `<S>` below). Load-check the app after a QML or registration change. A green build and ctest do not catch QML
errors. This is a log check, not a visual check: do not screenshot or inspect the UI.

1. Build first if the binary is older than your changes (`/build`). The binary is `build-dev/prism`
   (`build/prism` for the `ci-linux` preset; `Prism.app` on macOS). The QML module lives in
   `<build>/qml/Prism`, not next to the binary.
2. Run it with a throwaway profile so your own settings, session lock and autosave are untouched
   (the app uses `QSettings` org `Prism`, app `Prism`, and `QStandardPaths` app data):
   ```
   export XDG_CONFIG_HOME="$(mktemp -d)" XDG_DATA_HOME="$(mktemp -d)"
   QT_QPA_PLATFORM=offscreen PRISM_AUTO_QUIT_MS=<S>000 \
     timeout 90 build-dev/prism > /tmp/prism-run.log 2>&1; echo "exit=$?"
   ```
   `PRISM_AUTO_QUIT_MS` (read in `src/main.cpp`) closes the main window after that many milliseconds so
   the process exits by itself; `timeout` is only a backstop.
3. Offscreen is what the test suites use, but whether the full window and its OpenGL compositor start
   under it is not verified for the app itself. If the log shows GL or platform plugin errors
   (`could not create GL context`, `Could not load the Qt platform plugin`), ask the user to install
   `xvfb-run` and use `QT_QPA_PLATFORM=xcb xvfb-run -a ...` instead.
4. Read the log. Errors surface as stderr warnings with the file, for example
   `qrc:/qt/qml/Prism/src/qml/...qml:42:5: ...`; `Main.qml` failing to load makes the app exit 1
   (`objectCreationFailed`), and an empty root object makes `main()` return 1.
   `grep -nE '\.qml:[0-9]+|is not a type|not installed|ReferenceError|TypeError|Binding loop|Cannot (assign|read)|Unable to assign' /tmp/prism-run.log`
   Every hit in a file you touched is a bug. List pre-existing hits separately; don't fix them silently.
5. Coverage is limited: only components instantiated at startup are checked (`Main.qml`, the active
   workspace's panels via `PanelPool`). Dialogs wrapped in a `LazyLoader` (Settings, `AppDialogs.qml`
   entries, editors) load only when opened, so an error in them will not show here.
6. Clean up: `rm -rf "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"`, and make sure no `prism` process is left
   (`pgrep -x prism`).
