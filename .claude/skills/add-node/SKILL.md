---
name: add-node
description: Add a process effect (shader or C++) or a new graph node type
argument-hint: <effect or node type, and what it does>
---
Add this node: $ARGUMENTS. Read `.claude/rules/node-graph.md` and `effects.md` first. Persisted ids and enum
values are append-only: never renumber or reuse one.

**A. Data-driven shader process effect (the usual case)**
1. Write `resources/shaders/effects/<slug>.frag` (a body implementing the effect, see a neighbour such as
   `invert.frag`; output is straight alpha). Add the file to `resources/resources.qrc`.
2. Append an entry to `resources/shaders/effects/effects.json`: unique `slug`, `name`, `category`,
   `description`, `frag`, `params`, and the next free `id` (12-66 are taken and 67 is the Shader node
   `ProcessEffects::kShaderEffectId`, so 68 at the time of writing). Optional keys read by
   `ShaderEffects.cpp`: `inputs` (extra input port names), `multiPass`, `needsPrevFrame`, `history`
   (frames, max 32). `docs/shader-data-interface.md` documents the uniforms.
3. Nothing else registers it: `ProcessEffects::all()` builds a descriptor per spec, and the node
   menu, `NodeCatalog` and MCP `list_process_effects` read that registry.
4. Add a golden-pixel case by appending JSON to `tests/data/effects_golden.json` (format in
   `tests/data/README.md`). Run `/test shadereffects` and `/test processnodes`.

**B. C++ decorator or fold effect**
1. Add a `make<Name>()` descriptor in `src/core/graph/ProcessEffects.cpp` with the next id, `defaultParams`,
   `wrapSource` (decorator) or `fold` (like crop and flip), `editLabel` if it has an editor, and list it in
   the registry in `all()`. The decorator class goes in `include/core/effects/` and `src/core/effects/`
   (both in `CMakeLists.txt`). `builtinIds_keepTheirNames` in `tests/test_shadereffects.cpp` pins ids 0-11.
2. If it has an editor, add a QML editor under `src/qml/components/editors/` and an entry in the kind-to-file map in `EditorRouter.qml`.

**C. A new `ClipGraph::NodeType`** (rare)
1. Append to `NodeType` in `include/core/graph/ClipGraph.h` and mirror it in `nodeType` in
   `src/qml/components/nodes/NodePalette.qml`. Add `defaultParams`, ports (`buildPorts`), node size,
   and the `toJson`/`fromJson` array in `src/core/graph/ClipGraph.cpp`.
2. UI: a `<Name>Body.qml` in `src/qml/components/nodes/bodies/` and its `Component` and `case` in
   `NodeDelegate.qml`, a `quickAddCatalogue()` entry in `src/app/nodes/NodeCatalog.cpp`, and the inspector
   form in `src/qml/components/panels/inspector/`.
3. Runtime: `GraphRuntime` sync if it evaluates, MCP (`list_nodes`, an add op, `docs/MCP.md`).
4. Tests: `tests/test_clipgraph.cpp` (round-trip and wiring) and `tests/test_nodecatalog.cpp`.

Finish with `/build`, `/test`, `/run-app` and `/i18n` for any new labels.
