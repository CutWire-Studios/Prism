---
paths:
  - "src/qml/components/shell/Settings*.qml"
  - "src/qml/components/shell/ShortcutCaptureField.qml"
  - "src/app/editor/PreferencesController.cpp"
  - "include/app/editor/PreferencesController.h"
---

# Settings

- The Settings dialog is `SettingsPane.qml` (opened from `Main.qml`): a page list plus one
  `Settings<Name>Page.qml` per page, built from `SettingsPage`, `SettingsGroupHeader` and
  `SettingsRow`. Pages today: general, appearance, workspaces, keymap, performance, about.
  Feature settings (recording, remote server, OSC, OBS, agent access) are separate dialogs under
  `components/dialogs/app/`, not pages.
- **Where state lives:** app-wide preferences are `Q_PROPERTY`s on `PreferencesController`
  (`PreferencesController.*` in QML), stored in `QSettings` under `<area>/<name>` keys
  (`ui/language`, `editor/autosaveIntervalSeconds`, `ui/scale`). Some bridge keys owned elsewhere
  (`playback/decodeMode`, `recording/videoEncoder`); keep the bridged key. Nothing in
  `PreferencesController` reads the open project. No settings logic in QML.
- **A row** sets `title`, `description`, `keywords` (synonyms users would type) and
  `query: page.query`, and puts its control inside. Use `available:` for platform gating, never
  `visible:` (`SettingsRow` computes `visible` from `available && matches`). Give each group a
  `SettingsGroupHeader` with `query: page.query`; it hides while a search is active.
- **Search** is local to this dialog: `SettingsPane.query` is the lower-cased text field, each row
  matches on `title + description + keywords`, and a page hides when `hasMatches` is false. There is
  no global search index to regenerate. Pages are `Loader`s that load only when open or while a
  query is set, so a row on an unloaded page is searchable only because the query loads every page.
- **A new page** needs four edits in `SettingsPane.qml`: the `pages` array (id, title, keywords for
  the page-level match), a `PageSlot`, the slot in `searchHasMatches`, and the new
  `Settings<Name>Page.qml` (a `SettingsPage` with `pageId` and `title`).
