# AGENTS.md

Guide for coding agents and human contributors working on Prism (C++20, Qt 6, QML, FFmpeg, OpenGL,
GPL-3.0). It holds the rules and design decisions you cannot easily work out from the code. Read
[CONTRIBUTING.md](CONTRIBUTING.md) for the PR process and the [README](README.md#building) for setup.

## Rules you must follow

1. **Prism runs live, in front of an audience.** Program output must never stall, go black or
   freeze because of an edit, a missing device or a failed load. Changes to the take, playback,
   render or output paths must say what happens on air when something fails.
2. **No business logic or state in QML JavaScript.** QML JS is view glue only; logic and state go
   in C++ controllers or models. Details: [.claude/rules/qml.md](.claude/rules/qml.md).
3. **MCP parity.** An agent can do what a user can through MCP (`src/mcp/`). A new mixer feature
   needs a GUI and an MCP path, or a line in the PR saying why it has none. Details:
   [.claude/rules/mcp.md](.claude/rules/mcp.md).

Path-specific details live in [`.claude/rules/`](.claude/rules/): one file per area, each listing
the paths it applies to in its `paths:` front matter. Claude Code loads a rule when it touches a
matching file; other agents and humans should open the rule file linked below before working in
that area.

## How to work in this repo

- Choose simple and reliable over clever. Prism is for people who have never used VJ software.
- Do exactly what was asked. Don't refactor, rename, "clean up", replace assets or revert
  neighbouring code that you weren't asked to touch. Report unrelated problems instead of fixing
  them silently.
- Don't over-abstract. No helper, base class or template for a single use; three similar lines
  beat a premature helper. No speculative options, settings or extension points.
- Look for an existing helper, controller or pattern in neighbouring code before writing a new one,
  and follow the conventions of the file you are editing. There is no enforced formatter.
- Fix root causes. Don't hide races with sleeps, timers or retries, don't add null checks or
  try/catch just to silence a crash, and never disable, skip or loosen a test to get green.
- No error handling for situations that cannot happen. Handle real failures (missing files,
  unplugged devices, decode errors, optional features not built in) visibly.
- Remove the code your change replaces. No commented-out code and no TODO without an issue number.
- Don't add a dependency (FetchContent, Qt module, system library, Python package) without
  agreeing it first. Prefer what is already in the tree.
- Playback, render and audio callbacks run continuously: no per-frame heap churn, disk access or
  blocking calls there. Keep decoding, probing, inference, file scans and encoding off the GUI
  thread.
- Prism ships on Linux (Wayland and X11), Windows and macOS. Guard platform code with `Q_OS_*` or a
  platform-suffixed source file, and say which platforms you could not test.
- Ask before you implement when the answer would change the implementation. For UX, look at how
  established tools (OBS, Resolume, vMix, QLab) handle the same thing.
- Never hardcode colours. Use theme tokens. UI must stay readable in both light and dark themes.
- Comment the *why* (a driver bug, a platform quirk, a non-obvious Qt or FFmpeg behaviour), not
  what the code does.
- User-visible strings use `tr()` in C++ and `qsTr()` in QML, with literal arguments. See
  [docs/i18n.md](docs/i18n.md). Never commit `.qm` files.

### Commits

- One-line [Conventional Commits](https://www.conventionalcommits.org/) subject (`feat:`, `fix:`,
  `perf:`, `refactor:`, `docs:`, `test:`, `chore:`, `ci:`, optional scope such as `fix(compose):`).
  At most 10 words after the prefix, imperative, lowercase, no trailing period. No body and no
  trailers (no `Co-Authored-By`, no "Generated with").
- One logical change per commit. Don't mix formatting or refactors into a fix.
- An issue fix ends with `closes #N`. Use `(#N)` instead when the commit only references the issue.

### For coding agents

- Don't commit automatically. When asked to commit, strictly follow the [commit style](#commits).
  Don't push, tag, or open or merge PRs unless asked. Never force-push `main`.
- Never post to GitHub (comments, reviews, labels, closing issues) unless explicitly asked.
- When a request has several readings, list them and ask instead of picking one silently. Give a
  recommendation when you ask.
- If a required tool isn't installed, ask for it instead of working around it. Python tools run in
  a virtualenv, never a global or `--user` pip install.
- For a small change, stop once it builds. Don't take screenshots of the user's desktop.
- Report back briefly: what changed, what you verified, what you could not verify. Show failing
  output instead of paraphrasing it, and never call an unverified fix done.
- Planning lives in a private repo. Don't mention its items in commits, PRs or public comments.

### Releasing (maintainers)

Tags are cut from `main`: `vX.Y.Z` for a release, `vX.Y.Z-rc.N` for a release candidate. The version
is in several places that must be bumped together. See
[.claude/rules/release.md](.claude/rules/release.md).

## Build and test

- `cmake --preset dev` (clang, lld, Ninja, Debug, `build-dev/`, QML cachegen off) is the fast inner
  loop; `dev-gcc` uses gcc and `ci-linux` matches CI. The presets are Linux only. Elsewhere, use the
  README's commands.
- Skia is required. Without a prebuilt, build it once with `third_party/build-skia.sh linux-x64`.
- Build with a bounded job count: `cmake --build --preset dev -j "$(nproc)"`. Lower it on a machine
  with little free memory (about 2 GB per job). Never use an unbounded `-j`; it runs out of memory,
  and that looks like a compiler error.
- Run the tests with `ctest --preset dev`, and one suite with `ctest --preset dev -R test_show`.
  Run them serially, never `ctest -j`: the suites share test-mode app-data state. They set
  `QT_QPA_PLATFORM=offscreen` themselves, so no display or Xvfb is needed.
- A suite that skips still passes. Read the `SKIP` lines before saying a GL, capture or encoder
  change is tested.
- **A green build and ctest do not catch every QML error.** After a QML change, load the app
  (`/run-app`) and check the log for `.qml:` lines.
- Changes to `CMakeLists.txt`, `AppController.h`, `ClipGraph.h` or other widely included headers
  recompile much of the tree. Skip a full build for trivial changes.

## Architecture

- **Layout:** `src/core/` (media, sources, graph, render, audio, scripting; library `prism_core`),
  `src/app/` (controllers and feature logic), `src/mcp/` (agent server) and `src/qml/` (UI).
  Headers mirror the sources under `include/`. Includes are relative to `include/`
  (`"core/graph/ClipGraph.h"`).
- `core` should not include `app` or `mcp`. Two headers already do (`Compositor.h` and
  `InputTelemetry.h`); don't add more.
- **Optional features** (Lua, NDI, WebRTC, background removal) can be missing from a build. The UI
  must say so rather than fail. Released packages are built without NDI.
- **Shows outlive versions.** Changing what a session or `.prism` package saves needs a decision on
  older files first. See [project-format.md](.claude/rules/project-format.md).

| Area | Rule file |
| :- | :- |
| Controllers owned by `AppController` | [app-controllers.md](.claude/rules/app-controllers.md) |
| MCP server | [mcp.md](.claude/rules/mcp.md) |
| Media sources | [sources.md](.claude/rules/sources.md) |
| Node graph, modulators | [node-graph.md](.claude/rules/node-graph.md) |
| Compositor, GPU, Skia | [rendering.md](.claude/rules/rendering.md) |
| Effects, generators, transitions | [effects.md](.claude/rules/effects.md) |
| Audio | [audio.md](.claude/rules/audio.md) |
| Screen recording and Compose | [recording-compose.md](.claude/rules/recording-compose.md) |
| Sessions and `.prism` packages | [project-format.md](.claude/rules/project-format.md) |
| Remote control, OSC, OBS, phone camera | [remote-control.md](.claude/rules/remote-control.md) |
| Optional dependencies | [optional-deps.md](.claude/rules/optional-deps.md) |
| CMake and dependencies | [cmake.md](.claude/rules/cmake.md) |

## UI and QML

| Area | Rule file |
| :- | :- |
| QML (JS, workspaces, panels) | [qml.md](.claude/rules/qml.md) |
| Registering C++ types with QML | [qml-types.md](.claude/rules/qml-types.md) |
| Theming | [theming.md](.claude/rules/theming.md) |
| Settings pages | [settings.md](.claude/rules/settings.md) |
| Hotkeys and shortcuts | [hotkeys.md](.claude/rules/hotkeys.md) |

User-facing references: [MCP](docs/MCP.md), [recording](docs/recording.md),
[scripting](docs/scripting.md), [shader data](docs/shader-data-interface.md),
[translations](docs/i18n.md).
