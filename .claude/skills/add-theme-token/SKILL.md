---
name: add-theme-token
description: Add theme colour tokens for a component instead of hardcoding colours
argument-hint: <QML component and what needs colouring>
---
Add theme tokens for: $ARGUMENTS. Never hardcode colours in QML (`#rrggbb`, `Qt.rgba` for chrome,
named colours). Read `.claude/rules/theming.md` first.

1. The group name is the lowerCamel QML basename (`ThemedChip.qml` -> `themedChip`). Check whether it
   exists: `python3 -c "import json;print(json.load(open('resources/themes/dark.json'))['components'].get('<group>'))"`.
2. Add the group or tokens under `components` in **both** `resources/themes/dark.json` and
   `resources/themes/light.json`, with the same key set. Reference semantic values
   (`"$semantic.panel.border"`, `"$semantic.surface.panel"`) or metrics (`"$metrics.borderWidth"`,
   `"$metrics.radius.sm"`). Only when no semantic colour fits, add a `palette` entry in both files and
   reference it. `graphite.json` and `frost.json` extend dark and light and inherit new groups.
3. Read it in QML as `Theme.c.<group>.<token>`. There is no generator script and no typed token
   class: a misspelt name is `undefined` at runtime, so check the spelling against the JSON.
4. Verify both files still have identical group and token sets (prints `[]` when they match):
   `python3 -c "import json;d=json.load(open('resources/themes/dark.json'))['components'];l=json.load(open('resources/themes/light.json'))['components'];print([g for g in set(d)|set(l) if set(d.get(g,{}))!=set(l.get(g,{}))])"`
5. Leave `ThemeManager::kSchemaVersion` (`include/app/theme/ThemeManager.h`) alone unless an existing
   key changes meaning.
6. `/build`, then `/run-app` and read the log for `Theme.c`-related `undefined` or `TypeError` lines.
   Toggle dark and light in Settings > Appearance and confirm text stays readable in both.
