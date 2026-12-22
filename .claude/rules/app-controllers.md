---
paths:
  - "include/app/**"
  - "src/app/**"
  - "tests/CMakeLists.txt"
---

# Controllers and app sources

- `AppController` (`include/app/AppController.h`, a QML singleton) is the facade the QML shell
  drives. Its constructor (`src/app/AppController.cpp`) creates and owns `Compositor`, `ShowManager`,
  `OutputHub`, `ObsIntegration`, `DeckController`, `HotkeyManager`, `SessionManager`,
  `TransitionController`, `RemoteControlServer`, `OscServer` and the MCP server. It is already about
  3000 lines: a new feature with its own QML surface should be its own singleton (as `Compose`,
  `Takes`, `ExportQueue`, `HotkeyEditor` are), not more `AppController` methods.
- Controllers never open dialogs. They emit a signal (`confirmRequested`, `filePickRequested`,
  `appDialogRequested`, `errorOccurred`) and QML answers through `confirmAnswered()` / `filePicked()`.
- Anything an agent can do must also work through MCP (`mcp.md`). `AppController::mcp*` helpers and
  `mcpBumpRevision()` exist for that; call `mcpBumpRevision()` after a state change MCP can observe.
- **Where a new source file goes** (both `.h` and `.cpp` are listed explicitly; there is no glob):
  - Plain C++ or no QML exposure: `SOURCES` and `HEADERS` in `CMakeLists.txt`, which build the
    `prism_core` static library. Platform-only files go in the `if(WIN32)`, `if(APPLE)` or Linux
    blocks below those lists.
  - Exposed to QML (`QML_ELEMENT`), or depends on `AppController`: `SOURCES` of
    `qt_add_qml_module(prism_qml ...)` in `CMakeModules/PrismQml.cmake`, plus its include dir in
    `target_include_directories(prism_qml ...)`. `McpDispatcher` and `McpServer` are here for that
    reason, while the rest of `src/mcp` is in `prism_core`.
- **Tests:** `prism_add_test(test_x)` in `tests/CMakeLists.txt` builds `tests/test_x.cpp` against
  `prism_core` and Qt Test. Add the `QML` argument to also link `prism_qml` (needed for
  `AppController`, `McpDispatcher`, the QML-exposed controllers). Never add app sources to a test
  target.
- Tests share `QStandardPaths` test-mode state and `SessionManager`'s lock file, so they run
  serially. Call `QStandardPaths::setTestModeEnabled(true)` in `initTestCase` as `test_mcp.cpp` does.
- Header changes to `AppController.h` rebuild most of the tree.
