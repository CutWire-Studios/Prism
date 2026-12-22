---
paths:
  - "src/qml/**"
  - "CMakeModules/PrismQml.cmake"
---

# QML

- **Logic and state live in C++.** QML JS is view glue: bindings, small handlers, scalars. Panels
  call `AppController`, `Workspaces`, `Compose`, `Takes` and other C++ singletons; selection, graph
  edits, hit-testing and models belong in C++ (`NodeGridItem`, `ClipGraphController`,
  `MediaBinModel`). `DesignerTree.js` is the one `.pragma library` file, pure tree functions only.
- **Shell:** `Main.qml` is the `ApplicationWindow` (global `Shortcut`s, File menu, dialogs, toasts).
  `EditorWorkspace` seats the active workspace; `PanelPool.qml` creates each panel once and parks
  it between layouts. Workspaces are `resources/workspaces/*.json` split trees of panel `type`s.
- **New panel:** add a `Component` and a `componentFor` case in `PanelPool.qml`, and an entry in
  `kPanelTypes` in `src/app/editor/WorkspaceStore.cpp`. `tests/test_workspaces.cpp` iterates
  `panelTypes()`. Without a `PanelPool` case the panel shows `PlaceholderPanel`.
- **Reaching shared objects:** panels use the singletons directly (`AppController.graph`,
  `AppController.compositor`). There is no bridge object and no `Window.window` lookup. Main-window
  modal state is reached through `Overlay.overlay.Window.window` (`pushOverlayModal`), as
  `ThemedDialog.qml` and `ToolWindow.qml` do.
- **App dialogs** go in `components/dialogs/app/`, wrapped in a `LazyLoader` in `AppDialogs.qml`
  and opened by `AppController::appDialogRequested(id)`. Dialog sizing uses `ThemedDialog`.
- **Menus and tooltips:** right-click menus use `ThemedContextMenu` + `ThemedMenuItem`; tree menus
  use `CascadeMenu` (`AddNodeMenu.qml`). Tooltips: `IconButton.tooltip`, or `ThemedToolTip`. Not
  raw `Menu` or `ToolTip` items.
- **Colours** come from `Theme.c.<group>.<token>`; see `theming.md`. Strings use `qsTr()` literals.
- **File registration:** `PrismQml.cmake` globs `src/qml/*.qml` and `*.js` (`CONFIGURE_DEPENDS`) into
  the `Prism` module. There is no `qmldir` and no manual list: a new file is picked up on
  reconfigure. All files share one namespace, so a basename must be unique across directories. A
  QML singleton needs `pragma Singleton` and a line in the `foreach(_prism_singleton ...)` list (or
  its own `set_source_files_properties`) in `PrismQml.cmake`.
- **Cachegen:** `PRISM_QML_CACHEGEN` defaults ON; the `dev` preset sets it OFF (`NO_CACHEGEN`), and
  `ci-linux` leaves it ON. A binding that works in `build-dev/` can behave differently when
  compiled, so check a `ci-linux` build before relying on tricks such as unused reads to force
  re-evaluation.
- A `Q_INVOKABLE` call in a binding does not track what the method reads; use a `Q_PROPERTY` with
  `NOTIFY`.
- Global app shortcuts are `Shortcut`s in `Main.qml` bound to `HotkeyEditor.appSequences[...]`;
  see `hotkeys.md`.
- QML runtime errors are warnings on stderr; the build and ctest do not catch them. Use `/run-app`.
