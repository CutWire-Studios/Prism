---
paths:
  - "include/app/session/**"
  - "src/app/session/**"
  - "include/app/show/**"
  - "src/app/show/**"
  - "include/core/project/**"
  - "src/core/project/**"
  - "tests/test_persistence.cpp"
  - "tests/test_packaging.cpp"
---

# Sessions, shows and packages

- Three independent version numbers exist: `SessionManager::kFormatVersion` (`version` in `.psm`),
  `ProjectPackager::kFormatVersion` (`formatVersion` in a `.prism` manifest) and
  `ClipGraph::kGraphVersion` (per scene graph). They do not move together.
- There are no migrations. `SessionManager::loadFromFile` and `importPackage` accept only an equal
  version (a newer file gets the same "older version" message), `ClipGraph::fromJson` refuses only
  `<`. A refused graph makes `ShowManager::fromJson` return false and reset to a fresh one-scene
  show, after `loadFromFile` has already cleared the clip bin and compositor.
- So an additive change (a new optional key read with a default, like `bpm`) needs no bump, and an
  incompatible change locks out every older save. Bumping means updating the constant, the
  hard-coded `4`s in `test_packaging.cpp` and `test_persistence.cpp`, and any sample files.
- Session root keys: `version`, `transitionProgress`, `bpm`, `sessionDir`, `hotkeys`, `show`,
  `globals`, `scenes`, `assetLibrary`, `assetFolders`, `assetClipFolders`, `assetNames`. A scene is
  `Scene::toJson` with its `graph` inside; every new scene field needs `toJson` and `loadJson`.
- `ShowManager::fromJson` fails the whole load on an empty scene list or a duplicate or non-positive
  scene `serial`. The serial seeds the graph id base (`serial << 40`), so changing it renumbers
  node ids across the show.
- Paths: `relativizeGraphPaths` and `AssetPathResolver::storePath` store Input-node `source.path`,
  custom SVG template ids and asset library keys relative to the session directory when they are
  under it. `resolvePath` tries the stored path, then the session directory, then a recursive
  basename search, and `relinkDescriptor` runs for every Input node after load (`assetsMissing`).
  Any new file reference inside a descriptor must be handled in both places and in
  `collectFromDescriptor` in `ProjectPackager.cpp`.
- The packager only collects Input-node sources and rewrites `source.path` in
  `rewriteSessionPaths`. File paths stored elsewhere in node `params` are not bundled or rewritten.
- `.prism` is a ZIP of `manifest.json` (format `prism-project`, size and sha256 of every file),
  `session.psm`, optional `venue.json` and `assets/`. `importPackage` verifies hashes unless told not
  to. The venue profile maps logical device names to hardware (`SharedSourcePool::setDeviceResolver`).
- `SessionManager` keeps an autosave (`session.psm` in the config directory), at most
  `kDefaultBackupRetention` dated backups, and a lock file for unclean-shutdown detection
  (`markRunning`/`markCleanExit`).
- Run `test_persistence`, `test_packaging`, `test_show` and `test_clipgraph`.
