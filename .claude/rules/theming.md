---
paths:
  - "src/qml/**"
  - "resources/themes/**"
  - "src/app/theme/**"
  - "include/app/theme/**"
---

# Theming

- Never hardcode colours in QML. UI must stay readable in both light and dark. Existing literals are
  data, not chrome (`NodePalette.qml` port and frame hues, `StyleColorButton.qml` contrast text); do
  not add more for UI chrome.
- The model is `ThemeManager` (QML singleton, `include/app/theme/ThemeManager.h`) holding
  `palette` -> `semantic` -> `components` groups (plus `metrics`, `typography`, `motion`, `window`),
  resolved from JSON `"$palette.x"` / `"$semantic.x"` / `"$metrics.x"` references. `Theme.qml` exposes
  them; components read `Theme.c.<group>.<token>`.
- **Adding a token:** add it to the component group in **both** `resources/themes/dark.json` and
  `resources/themes/light.json` (they have identical group and token sets; keep it so).
  The group name is the lowerCamel QML basename (`ThemedButton.qml` -> `themedButton`). Reference
  `$semantic.*` or `$metrics.*`; add a `palette` entry only when no semantic colour fits, in both
  files. `graphite.json` and `frost.json` `extends` dark and light and inherit new tokens.
- There is **no generator script and no typed token classes**: `Theme.c` is a `QQmlPropertyMap`, so a
  misspelt token is `undefined` at runtime, not a build error. Check both themes in the running app.
- `ThemeManager::kSchemaVersion` (currently 1) changes only when a release adds tokens theme authors
  should know about or an existing key changes meaning. Missing tokens in a user theme are filled
  from the built-in of its variant.
- Light/dark: `Theme.darkMode` follows the OS until the user toggles, or the selected theme pins a
  variant (`PreferencesController.darkModeOverridden`).
- `Themed*` controls draw their background through `ThemeSlot` with a slot name
  (`"ThemedToolTipBackground"`). Folder themes can override a slot with `qml/<slot>.qml` once trusted.
  Renaming a slot breaks those themes.
- User themes are validated in `ThemeManager.cpp` (an `extends` cycle is an error, unknown top-level
  keys a warning); `theme.schema.json` is the authoring schema and is not read by C++. No test
  covers `ThemeManager`.
