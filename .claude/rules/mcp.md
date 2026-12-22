---
paths:
  - "src/mcp/**"
  - "include/mcp/**"
  - "docs/MCP.md"
  - "tests/test_mcp.cpp"
---

# MCP server

The MCP server is localhost HTTP with a per-session bearer token (`McpHttp`, `McpServer`), plus a
`--mcp-stdio` attach mode (`McpStdio`, parsed first in `src/main.cpp`). It is off at every launch.

- **Four places per op, none generated, no test ties them together:**
  1. the `Op` entry in `ops()` in `src/mcp/McpCatalog.cpp` (name, toolbox, `when`, description,
     schema, `readOnly` / `destructive` / `idempotent`);
  2. a branch in `McpDispatcher::applyOne` in `src/mcp/McpDispatcher.cpp`;
  3. `opXxx` declared in `include/mcp/McpDispatcher.h`;
  4. the toolbox row or convention in `docs/MCP.md`.
  A catalog entry without an `applyOne` branch only fails at call time with `unknown_op`.
- **New toolbox:** also `toolboxNames()`, the `boxes[]` in `catalogPayload()`, and the
  `agentGuideText()` toolbox list in `McpCatalog.cpp`. Endpoints `/mcp/<toolbox>` derive from the names.
- Op names are snake_case. The homepage tools (`catalog`, `toolbox`, `apply`, `inspect`, `capture`)
  are not ops: inside `apply` they return `unknown_op`, and `catalog`/`toolbox`/`apply` on a pinned
  `/mcp/<toolbox>` endpoint return `wrong_endpoint` (`McpProtocol.cpp`). An op called on another
  toolbox's endpoint returns `wrong_toolbox`.
- **Conventions** (also in `docs/MCP.md`): times in seconds; node and clip ids accepted as number or
  string (`parseNodeId`, `resolveClip`); a clip op must be given `clip`, never defaulting to the deck;
  scenes by id or 1-based position (`resolveScene`); decks are `"live"` / `"staging"`; results are
  `ok({...})` or `err(code, detail)` with the codes listed in the docs. Reject bad input with
  `bad_args`; use `conflict` for a valid request the current state refuses.
- Every mutating op calls `m_window->mcpBumpRevision()`; `inspect({since})` depends on it.
- Put behaviour in `AppController` or a controller first so GUI and MCP share it. The handler parses
  args and formats the result.
- `apply` is not atomic and cannot reference ids from earlier ops in the same batch.
- Tests in `tests/test_mcp.cpp` (links `prism_qml`): add a case that calls the op and checks its
  effect and one `bad_args`/`not_found` path.
- Bound to `127.0.0.1`; keep it that way. Any holder of the token has full mixer access.
