---
paths:
  - "CMakeLists.txt"
  - "packaging/**"
  - "flatpak/org.cutwire.Prism.metainfo.xml"
  - "installer/**"
  - ".github/workflows/release.yml"
  - ".github/workflows/nightly.yml"
  - ".github/workflows/package.yml"
  - ".github/workflows/build.yml"
  - "scripts/extract_release_notes.py"
---

# Releasing (maintainers)

Tags are cut from `main`; there are no release branches and `release.yml` checks none. A release
candidate is `vX.Y.Z-rc.N`, cut with the version files already at X.Y.Z.

- **Where the version lives.** Bump these together, then grep for the old version:
  - `project(Prism VERSION x.y.z ...)` in `CMakeLists.txt`. It is the source of truth: the app, the
    macOS bundle, `scripts/package-macos.sh` and `nightly.yml` all read it with a regex anchored at
    `^project(Prism VERSION`, so do not reformat that line.
  - `pkgver=` in `packaging/arch/PKGBUILD` (`scripts/make-nightly-pkgbuild.sh` rewrites this line).
  - a new `<release version="x.y.z" date="...">` with a non-empty `<description>` in
    `flatpak/org.cutwire.Prism.metainfo.xml`, newest first.
  `installer/windows/Prism.iss` has no version of its own: `package.yml` passes `/DMyAppVersion` from
  the workflow input. The previous bump (`chore: bump app to version 0.1.2`) touched exactly the
  three files above. There is no `CHANGELOG.md`; release notes are the metainfo entry.
- **What `release.yml` verifies** (job "Verify release readiness") on a pushed `v*.*.*` tag:
  1. the tag is `vX.Y.Z` or `vX.Y.Z-rc.N` and `X.Y.Z` equals the `CMakeLists.txt` project version;
  2. `PKGBUILD` `pkgver` equals it;
  3. `scripts/extract_release_notes.py <version> release-notes.md` finds a `<release>` entry with
     notes (it renders the `<p>` and `<li>` text to Markdown). An RC therefore needs the final
     version's metainfo entry too.
  It then calls `package.yml` for every platform, writes `SHA256SUMS` (the in-app updater needs it
  when GitHub gives no digest), publishes a GitHub release with `gh release create` (`--prerelease`
  for an RC), and updates the Homebrew tap and Discord when their secrets exist (the tap is skipped
  for an RC). Packages of an RC carry X.Y.Z, so an RC build reports the final version.
- **Tag format:** the trigger is `v*.*.*`; anything that is not `vX.Y.Z` or `vX.Y.Z-rc.N` fails check 1.
- **Dry run:** the manual `build.yml` workflow builds the release lanes without publishing; use it
  before pushing a tag, because a tag is public once `release.yml` finishes.
- `nightly.yml` publishes a rolling `nightly` pre-release as `X.Y.Z-nightly.<date>.<sha>`; it needs no
  manual version edits. `PRISM_CHANNEL`/`PRISM_BUILD_ID` come from the workflow, never from presets.
- Never change the Windows `AppId` GUIDs in `Prism.iss` or the app ids (`org.cutwire.Prism`,
  `...Nightly`): they let upgrades and side-by-side installs work.
