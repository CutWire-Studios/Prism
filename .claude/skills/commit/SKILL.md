---
name: commit
description: Commit the current change in the repo's one-line conventional style (never pushes)
argument-hint: [hint for the subject or scope]
---
Commit the current change. Context: $ARGUMENTS

Only run this when the user asked for a commit.

1. Inspect: `git status --short`, `git diff --stat`, `git diff --cached --stat`. If something is
   staged, commit only that; otherwise commit the working-tree change.
2. Split unrelated changes (a formatting pass, a second fix) into separate commits. Ask if unsure
   which files belong together. Never stage build output, `build*/`, `.deps/`, local `.claude/`
   settings or personal files.
3. `i18n/prism.ts` (and `i18n/prism_<code>.ts`) changes caused by your strings go in the same commit
   as the code that added them; this repo's history does that. If the build rewrote `i18n/` and you
   added no strings, run `git checkout -- i18n` instead.
4. Subject: `<type>(<optional scope>): <summary>`, at most 10 words after the prefix, lowercase,
   imperative, no trailing period, one line. An issue fix ends with ` closes #N`; use ` (#N)` when it
   only references the issue. Types in use: `feat fix refactor perf test docs ci chore build style`. Scopes in use:
   `compose recording nodes show effects qml graph hotkeys transitions sources scenes audio theme
   mcp panic ui render`. Check `git log --oneline -20` and reuse a scope instead of inventing one.
   Version bumps are `chore: bump app to version X.Y.Z`.
5. Commit with a single `-m` and no body, no `Co-Authored-By`, no "Generated with" line. Stage files
   by name (`git add <paths>`), not `git add -A`.
6. Show `git log --oneline -n <commits made>`. Never push, tag or amend unless asked.
