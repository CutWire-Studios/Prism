---
name: pre-pr
description: Check a branch against the repo rules before opening a PR and draft its description
argument-hint: [base ref, default origin/main]
---
Check the current branch before a PR. Base: $ARGUMENTS (if empty, `origin/main`, else `main`). Report
a checklist; fix nothing without asking. Prism has no `pre_pr` script, so run the checks by hand.

1. Scope: `git log --oneline <base>..HEAD` and `git diff --stat <base>...HEAD`. It should be one
   logical change with no unrelated edits.
2. Commit subjects: conventional, lowercase, imperative, one line, no trailers, no body (`/commit`).
3. Hardcoded colours: `git diff <base>...HEAD -- 'src/qml/**' | grep -nE '^\+.*(#[0-9a-fA-F]{6,8}|Qt\.rgba)'`.
   Each hit needs a reason (data colour, not chrome); otherwise use `Theme.c.<group>.<token>`.
4. JS state in QML: `git diff <base>...HEAD -- 'src/qml/**' | grep -nE '^\+.*(property var|\.push\(|\.filter\(|\.map\()'`.
   Arrays or objects of app data belong in a C++ model or controller.
5. New strings are translatable and `i18n/prism.ts` is current: `/i18n`, then
   `ctest --test-dir build-dev -R Translations`.
6. Registration checks, if the diff touches them:
   - new `.cpp` or `.h` listed in `CMakeLists.txt` (`SOURCES`/`HEADERS`) or `CMakeModules/PrismQml.cmake`;
   - new resource file listed in `resources/resources.qrc`;
   - new MCP op present in `McpCatalog.cpp`, `McpDispatcher.cpp`, `McpDispatcher.h` and `docs/MCP.md`;
   - new app shortcut in `AppShortcuts.cpp`, `Main.qml` and the count in `tests/test_hotkeys.cpp`;
   - new theme token in both `resources/themes/dark.json` and `light.json`;
   - persisted enums (`NodeType`, `SourceDescriptor::Kind`, effect ids) only appended.
7. Dependency or version changes follow `.claude/rules/cmake.md` and `release.md` (every pinned copy
   updated; no version bump outside a release).
8. Build and test: `/build`, then `/test`. For QML changes also `/run-app`.
9. Output the checklist (pass, fail or n/a, with evidence), then a draft PR description: what
   changed, why, how it was tested, and `Closes #N` if relevant. Don't open the PR.
