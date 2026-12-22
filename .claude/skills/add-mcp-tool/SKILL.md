---
name: add-mcp-tool
description: Add an MCP op so agents can do what the GUI can
argument-hint: <op name and what it does>
---
Add this MCP op: $ARGUMENTS. Read `.claude/rules/mcp.md` and `docs/MCP.md` first.

1. Pick the toolbox from `toolboxNames()` in `src/mcp/McpCatalog.cpp` (`sources`, `decks`,
   `transition`, `panic`, `output`, `session`, `graph`). Check that no existing op already does it:
   `grep -n '{"' src/mcp/McpCatalog.cpp`.
2. Put the behaviour in `AppController` or the feature's controller first, so the GUI and MCP call
   the same method. The handler only reads args and formats the result.
3. Add the entry to `ops()` in `src/mcp/McpCatalog.cpp`:
   `{"op_name", "toolbox", "When: hint", "Description with the return shape", objectSchema({...}, {required}), readOnly, destructive, idempotent}`.
   Use snake_case, helpers from `include/mcp/McpJson.h` (`stringProp`, `numberProp`, `integerProp`,
   `enumProp`, `objectProp`), and reuse `clipRefProps()` / `sceneRefProps()`. Times are seconds.
4. Declare `QJsonObject opOpName(const QJsonObject &args);` in `include/mcp/McpDispatcher.h`, define
   it in `src/mcp/McpDispatcher.cpp`, and add `if (tool == QLatin1String("op_name")) return opOpName(args);`
   to `McpDispatcher::applyOne`. Without that branch the op is listed but returns `unknown_op`.
5. In the handler: resolve clips with `resolveClip(m_window, args, &error)` and scenes with
   `resolveScene`; accept ids as numbers or strings (`parseNodeId`); return `ok({...})` or
   `err("bad_args" | "not_found" | "type_mismatch" | "conflict", detail)`. After any state change call
   `m_window->mcpBumpRevision()`.
6. A new toolbox also needs its name in `toolboxNames()`, a row in the `boxes[]` of
   `catalogPayload()`, and a mention in `agentGuideText()`.
7. Document it in `docs/MCP.md` (toolbox table row, or a Conventions row if it adds a concept).
8. Add a test in `tests/test_mcp.cpp`: call the op through `McpDispatcher::apply`/`applyOne`, check
   its effect, and check one error path (`bad_args` or `not_found`). The suite links `prism_qml`.
9. `/build test_mcp`, then `/test test_mcp`.
