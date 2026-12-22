---
name: add-source
description: Add a new input source kind (a MediaSource type)
argument-hint: <source kind and what it renders or captures>
---
Add this source: $ARGUMENTS. Read `.claude/rules/sources.md` first; it lists every touch point.

1. Append a value to `SourceDescriptor::Kind` in `include/core/sources/SourceDescriptor.h` (append
   only: the int is persisted in `.psm`, and `Ndi = 9` skips a retired 8). Update `isLiveSource`,
   `isFileSource`, `isRepeatable`, `isSeekable`, `isPausable` and `hasSpeedControl` as they apply.
   New descriptor fields also go into `contentKey()`.
2. Write `include/core/sources/<Name>Source.h` and `src/core/sources/<Name>Source.cpp` deriving from
   `MediaSource`, and a `MediaSource::Type` value only if existing code switches on it (audio-only and scene sources have none). List both files in `SOURCES` and
   `HEADERS` in `CMakeLists.txt` (inside a platform or `PRISM_HAVE_*` block if it is optional).
3. Persist: add the new fields to `descriptorToJson` / `descriptorFromJson` in
   `src/core/graph/ClipGraph.cpp`, and the kind name in the `K::` switch there (about line 235).
4. Build it: add a `case Kind::<Name>` to `SourceFactory::create`
   (`src/app/mainwindow/SourceFactory.cpp`). Return null only when the kind cannot be built.
5. File paths: handle the kind in `AssetPathResolver::relinkDescriptor` and
   `collectFromDescriptor` (a file-local function in `src/core/project/ProjectPackager.cpp`) if it references files; list missing media in
   `src/app/show/Preflight.cpp`.
6. Add UI: an entry in `quickAddCatalogue()` (`src/app/nodes/NodeCatalog.cpp`, the `src(...)` helper),
   the kind string in `AppController::requestAddSource`, `AddNodeMenu.qml`, `InputBody.qml`, an editor
   in `src/qml/components/editors/` added to the kind-to-file map in `EditorRouter.qml` if it has settings, and thumbnail
   handling in `GraphRuntime.cpp`.
7. Add MCP: `kindName`, `parseKind` and `opAddSource` in `src/mcp/McpDispatcher.cpp`, `kSourceKinds` and the
   `add_source` schema in `McpCatalog.cpp`, `mcpKindName` in `AppController.cpp`, and `docs/MCP.md`
   (`/add-mcp-tool`).
8. Tests: `tests/test_sources.cpp` (build the source, check readiness and frames),
   `tests/test_persistence.cpp` (round-trip the descriptor), and `tests/test_clipgraph.cpp` when graph
   behaviour changes.
9. `/build`, `/test sources`, `/test persistence`, then `/run-app`. Refresh `i18n/` (`/i18n`).
