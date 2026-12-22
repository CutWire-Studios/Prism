---
name: add-setting
description: Add an app-wide user setting (and optionally a Settings page)
argument-hint: <setting description and which page it belongs on>
---
Add this setting: $ARGUMENTS. Read `.claude/rules/settings.md` first.

1. Decide whether it is an app preference (a Settings page row) or belongs to a feature dialog
   (recording, remote server, OSC, OBS live under `src/qml/components/dialogs/app/`). Prefer an
   existing page: `SettingsGeneralPage`, `SettingsAppearancePage`, `SettingsWorkspacesPage`,
   `SettingsKeymapPage`, `SettingsPerformancePage`, `SettingsAboutPage`.
2. State in C++: add a `Q_PROPERTY(T name READ name WRITE setName NOTIFY nameChanged)` to
   `include/app/editor/PreferencesController.h`. Load it in the constructor
   (`src/app/editor/PreferencesController.cpp`) from `QSettings` under `<area>/<name>` and write it in the
   setter: compare, store, `QSettings().setValue(...)`, emit (copy `setAutosaveIntervalSeconds`).
   A feature-owned setting goes on that feature's controller instead. No settings logic in QML.
3. The row in the page: a `SettingsRow` with `title: qsTr(...)`, `description`, `keywords` (synonyms
   users would type), `query: page.query`, and a themed control (`ThemedSwitch`, `ThemedComboBox`,
   ...) bound to `PreferencesController.<name>`. Platform gating uses `available:`, never `visible:`.
   Put it under a `SettingsGroupHeader { text: ...; query: page.query }`.
4. A new page only: create `Settings<Name>Page.qml` (a `SettingsPage` with `pageId` and `title`). In
   `SettingsPane.qml` add it to `pages` (id, title, keywords), add a `PageSlot`, and add the slot to
   `searchHasMatches`. QML files are globbed, so no CMake edit.
5. Colours come from theme tokens (`/add-theme-token`); strings are `qsTr()` literals; refresh `i18n/`
   (`/i18n`).
6. `/build`, then `/run-app`. Check by hand that searching a keyword in the dialog finds the row and
   that the value survives a restart (the stored `QSettings` key).
