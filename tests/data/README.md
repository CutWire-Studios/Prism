# effects_golden.json

Data for `goldenPixels` in `tests/test_shadereffects.cpp`. Top level is an array of cases; add a case by appending an object (no C++ changes).

- `slug`: effect slug from `effects.json`.
- `input`: `{"type":"solid","color":"#rrggbbaa"}` or `{"type":"hgradient","from":"#..","to":"#.."}` (left to right). Colors are straight, non-premultiplied RGBA.
- Hex colors are CSS order, `#rrggbb` or `#rrggbbaa` (alpha last), parsed by `ShaderEffects::parseHexColor`. Colour defaults in `effects.json` use the same format.
- `size`: `[w,h]`, default `[64,64]`. `params`: merged over the spec defaults. `time`: reserved (default 0).
- `samples`: list of `{"uv":[x,y], "rgba":[r,g,b,a], "tol":3}`; `rgba` is 0-255, `tol` is the max per-channel difference (default 3).
- uv (0,0) is the top-left of the image as seen; pixel is `x = uv.x*(w-1)`, `y = uv.y*(h-1)` (rounded).
- Output is straight alpha (shaders do not premultiply); e.g. invert of `#ff000080` is `[0,255,255,128]`.
- Keys starting with `_` (e.g. `_comment`) are ignored.
- `inputs` (optional): `{"<name>": {input spec}}` feeds the effect's extra input ports, named as in the spec's `inputs` array in `effects.json` (e.g. `"b"` for blend, `"in1"` for switch). Each uses the same input spec as `input`, at the case's `size`. A name left out stays unconnected, i.e. a transparent texture.
- String values in `params` have `$DATA` replaced by this directory, so a `file` param can point at `$DATA/identity2.cube`.

# session-0.2.0.psm

A session written by Prism 0.2.0, loaded by `storedZeroTwoSessionLoads` in
`tests/test_persistence.cpp`. It pins the on-disk format: the round-trip tests either side of it
change with the code on both sides, so only a stored file catches a change that stops Prism opening
what 0.2.0 saved. 0.2.0 is where that promise starts — it is the oldest release
`SessionManager::kMinFormatVersion` accepts.

**Do not regenerate it to make a test pass.** A failure here means either a real break in reading
0.2.0 sessions, or a deliberate format change that needs a migration step and a decision about
older files first — see [project-format.md](../../.claude/rules/project-format.md). Add a second
fixture per format version rather than replacing this one.

It covers two scenes (names, notes, `keepResident`, serials and order), the staged scene, a project
global with its range, and one Text input node inside a scene's graph. It references no media, so
nothing has to be relinked when it loads.
