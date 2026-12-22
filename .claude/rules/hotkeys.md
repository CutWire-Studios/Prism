---
paths:
  - "src/app/hotkeys/**"
  - "include/app/hotkeys/**"
  - "src/app/dialogs/HotkeyEditor.cpp"
  - "include/app/dialogs/HotkeyEditor.h"
  - "src/qml/Main.qml"
  - "src/qml/components/nodes/NodeCanvas.qml"
  - "src/qml/components/shell/SettingsKeymapPage.qml"
  - "tests/test_hotkeys.cpp"
---

# Hotkeys

Two systems share one keyboard and must not collide.

- **App shortcuts** (`AppShortcuts`): registry of id, label, category and default `PortableText`
  sequences; only overrides are persisted. In QML they are `Shortcut { sequences:
  HotkeyEditor.appSequences["id"] }` items in `Main.qml`. Adding one means: a row in the
  `AppShortcuts` constructor, a `Shortcut` in `Main.qml` with the right `enabled` guard, and the action
  count and default-chord checks in `appActionDefaultsResolve` (`tests/test_hotkeys.cpp`, which
  asserts 16 actions and a non-empty default for each). Dialogs have their own non-rebindable
  `Shortcut`s.
- **Scene keys** (`HotkeyManager`): an application event filter that stages the scene bound to a
  bare key (`sceneTriggered`), or stages and takes it with Shift. Keys auto-assign in
  `hotkeySequence()` order. Only unmodified keys are bindable.
- **Conflicts:** app shortcuts win. `setActionSequence` refuses a chord used by another action or by a
  scene, `setBinding` refuses a key an app action uses (`usesPlainKey`), and legacy scene bindings on
  app keys are dropped on load. `HotkeyEditor` returns `{ok, message}` for the UI.
- **When scene keys must stand aside:** the filter returns early when suspended, when a modal window
  is up, when text input has focus (`focusIsTextInput`), and when the focused item or an ancestor
  has `hotkeyCaptureAll` true (`ShortcutCaptureField` while armed) or lists the combo in
  `hotkeyReservedKeys`. `NodeCanvas.qml` reserves `M`, `F` and `Shift+F`; keep that list equal to the
  plain/Shift letters its `Keys.onPressed` handles, or those keys stage scenes while the canvas has focus.
- **Modal dialogs:** `ThemedDialog` and `ToolWindow` call `pushOverlayModal`, and `Main.qml`
  `onModalDepthChanged` calls `AppController.setHotkeysSuspended`. Dialogs built without
  `ThemedDialog` need the same call. `shortcutsLive` (`modalDepth === 0 && !typing`) gates the
  app shortcuts that act on the show.
- **Focus-scoped keys:** `Main.qml` detects `inCanvas` and `inSceneList` by probing the focused item
  for the property `spaceDown` / `sceneListFocus` (declared in `NodeCanvas.qml` and
  `ScenesPanel.qml`); renaming either property silently turns off the undo and Space/Return guards.
  `edit.undo`, `edit.redo`, `transport.cut` and `transport.take` are disabled while `inCanvas` (the
  canvas handles Ctrl+Z and Space itself); the last two are also off while `inSceneList`.
