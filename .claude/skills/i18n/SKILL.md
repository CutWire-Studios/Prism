---
name: i18n
description: Refresh the translation catalogue after string changes
argument-hint: [locale code to add, e.g. fr]
---
Update translations. Optional locale: $ARGUMENTS. Background: `docs/i18n.md`.

1. Make every new user-visible string translatable: `qsTr("...")` in QML, `tr("...")` in a `QObject`
   subclass, `QT_TRANSLATE_NOOP("Context", "...")` for static tables (`AppShortcuts` uses `tr` in its
   constructor; `ComposeNodeRegistry` uses the NOOP form). Use string literals: lupdate misses
   non-literal arguments. Don't build sentences by concatenation; use `%1` with `.arg()`.
2. Regenerate: `cmake --build build-dev --target update_translations` (or `build`). It runs `lupdate`
   with `-no-obsolete -locations none` over `prism_core` sources and every `src/qml` file.
3. lupdate needs QML support. If the configure output says "lupdate has no QML support", do not run
   it: without it `-no-obsolete` deletes every QML string. Run `git checkout -- i18n` and ask the user
   for a Qt install that has qtdeclarative's lupdate.
4. Review `git diff --stat -- i18n` and `git diff -- i18n`. Removed strings whose context moved
   (code moved to another class) lose their translations; carry them to the new context.
5. A new locale (only if asked): `cp i18n/prism.ts i18n/prism_<code>.ts` with a Qt locale code
   (`fr`, `pt_BR`, `zh_Hans`), translate it in Qt Linguist, and reconfigure so the glob picks it up.
   `.qm` files are generated into the binary; never commit them.
6. Commit the catalogue with the code that changed the strings (see `/commit`).
7. Run `ctest --test-dir build-dev -R Translations --output-on-failure` to confirm the committed
   catalogues are current.
