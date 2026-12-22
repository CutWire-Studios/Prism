---
name: add-shortcut
description: Add a rebindable global app shortcut (not a per-scene key)
argument-hint: <action id, label, default chord>
---
Add the app shortcut: $ARGUMENTS. Read `.claude/rules/hotkeys.md` first. Scene keys (1-0, Q-P, ...) are
a different system (`HotkeyManager`) and need no code here.

1. Add a row to the `m_actions` list in the `AppShortcuts` constructor
   (`src/app/hotkeys/AppShortcuts.cpp`): `{"group.name", tr("Label"), category, {"Default+Chord"}}`.
   Ids are `<area>.<name>`. Categories in use: File, Edit, Scenes, Panic, Transport, Recording. Every
   action needs a non-empty default (the test loops over all of them); use `standard(QKeySequence::X)`
   for platform standard keys.
2. Pick a chord that is free: a plain or Shift-only default evicts any scene bound to that key on
   load (`evictScenesUsingActionKeys`), and `actionUsing` / `sceneConflictMessage` refuse duplicates
   when rebinding. Check the existing defaults in the constructor first.
3. Wire it in `src/qml/Main.qml`:
   `Shortcut { sequences: HotkeyEditor.appSequences["group.name"]; enabled: window.shortcutsLive; onActivated: AppController.doThing() }`.
   Use `window.modalDepth === 0` instead of `shortcutsLive` for keys that should work while typing, and
   add `!window.inCanvas` or `!window.inSceneList` when the focused canvas or scene list handles the key
   itself. The behaviour lives in a C++ method, not in the handler.
4. The Keyboard shortcuts page lists `HotkeyEditor.appRows` automatically, and overrides persist
   through `AppShortcuts::overridesJson`; no edit in `SettingsKeymapPage.qml`.
5. If the node canvas has focus when the key should work and the canvas handles the same key in its
   `Keys.onPressed`, update `hotkeyReservedKeys` in `NodeCanvas.qml`.
6. Update `tests/test_hotkeys.cpp`: the action count in `appActionDefaultsResolve` (currently 16) and,
   for a non-obvious default, an assertion on its sequence.
7. If the action changes show state, check that an MCP op does the same (`/add-mcp-tool`).
8. `/build test_hotkeys`, `/test test_hotkeys`, then `/run-app`. Refresh `i18n/` (`/i18n`) for the label.
