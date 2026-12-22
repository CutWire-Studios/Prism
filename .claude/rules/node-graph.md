---
paths:
  - "include/core/graph/**"
  - "src/core/graph/**"
  - "include/app/graph/**"
  - "src/app/graph/**"
  - "include/app/nodes/**"
  - "src/app/nodes/**"
  - "src/qml/components/nodes/**"
---

# Node graph

- `ClipGraph` is the model, `ClipGraphController` (in `ClipGraphModels`) adds undo and selection for
  QML, and `GraphRuntime` follows the graph's signals to run scripts, modulators, analyzers and
  thumbnails. Values the runtime writes (expressions, scripts) must use `setDrivenParams`, which does
  not emit `changed()` and so does not dirty the session.
- Persisted ints are append-only: `EdgeKind` (values 3, 4 and 8 are unused), process effect ids
  (`ProcessEffectDescriptor::id`) and `ModulatorEngine::Kind` order. A process node whose effect id is
  unknown is dropped on load (`ClipGraph::fromJson`), so never renumber or reuse an id.
- `ClipGraph::kGraphVersion` (6) is only checked as `<`: an older graph makes `fromJson` return false,
  and `Scene::loadJson`/`ShowManager::fromJson` turn that into a refused load. There is no migration.
  Prefer new optional keys read with a default.
- Each node type has its own array in `toJson`/`fromJson` (`inputNodes`, `processNodes`,
  `modulatorNodes`, `rerouteNodes`, ...). Crop also writes legacy `cropX..cropH` keys.
- Adding a node type touches: `NodeType` and `defaultParams` in `ClipGraph`, `buildPorts` and
  `baseNodeSize`, the `toJson`/`fromJson` array, a `quickAddCatalogue()` entry in `NodeCatalog.cpp`
  (its `id` string is stored in recent-node settings), the QML (`NodeDelegate`, `NodePalette`,
  `AddNodeMenu`, `NodeCanvas`, `InspectorPanel`), `GraphRuntime` sync, `McpDispatcher`, `docs/MCP.md`.
- Adding a port kind also needs `directionOf`, `portsCompatible`, `isSingleConnection` and (if wired)
  a new `EdgeKind` plus `edgeKindName`. `NodeCatalog::portsCompatible` and the quick-add filter read
  the same table. Script, Audio Analyzer and Modulator catalogue entries sit inside
  `#ifdef PRISM_HAVE_LUA`.
- Adding a process effect: one `ProcessEffectDescriptor` in `ProcessEffects.cpp` (fold-family mutates
  `ResolvedLayer`, decorator-family sets `wrapSource` and its `MediaSource` must implement
  `updateParams`, or every param change rebuilds the source tree). ids 12-66 are the `effects.json`
  effects and 67 is the Shader node, so a new id is 68 or higher. See `effects.md`.
- Ids: node, frame and group ids share one space. Each scene sets `setIdBase(serial << 40)` so ids
  are unique across a show, and `kProbeThumbId` is reserved in the thumbnail store.
- Thumbnails: `generateThumbnail` is a switch over `SourceDescriptor::Kind`, regenerated when the
  serialized source map changes (`sourceKey`). Live thumbnails only run for kinds in `liveThumbKind`
  (never devices or scenes, so they cannot contend with a deck), at `ThumbScheduler::kBudget` per
  `kTickMs`, from standalone source trees. The `NodeThumbStore` is shared by all scenes.
- `ModulatorEngine` is a plain class ticked from `GraphRuntime::pollDataConsumers`; wiring a modulator
  to one evaluated later has one tick of lag.
- Run `test_clipgraph`, `test_nodecatalog`, `test_processnodes`, `test_modulators`, `test_scripting`
  and `test_thumbhelper`.
