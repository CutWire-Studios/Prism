---
paths:
  - "resources/shaders/**"
  - "resources/transitions/**"
  - "include/core/effects/**"
  - "src/core/effects/**"
  - "include/core/render/TransitionShader.h"
  - "src/core/render/TransitionShader.cpp"
  - "tests/test_shadereffects.cpp"
  - "tests/test_generators.cpp"
  - "tests/data/**"
  - "docs/shader-data-interface.md"
---

# Shader effects, generators and transitions

- Shader files and manifests only load if they are listed in `resources/resources.qrc`. A new
  `effects.json` entry needs its `.frag` in the qrc (`manifest_hasFragResourceForEveryEntry` and
  `test_generators` `manifest_complete` check this). No test covers `resources/transitions`, so check
  the qrc by hand there.
- `effects.json` ids are persisted in sessions. 12-66 are taken, 67 is the Shader node
  (`ProcessEffects::kShaderEffectId`), so the next id is 68. Never renumber, and keep slugs unique
  and stable (`ProcessEffects::byName`, MCP and golden data use them).
- Effect output is straight alpha. Golden data lives in `tests/data/effects_golden.json`: add a case
  per new effect by appending JSON, no C++ needed (format in `tests/data/README.md`). Pixel (0,0) is
  the top left, colors are CSS-order `#rrggbbaa`.
- Coordinate conventions differ: a generator implements `vec4 generate(vec2 uv)` with the origin at
  the bottom left, the Shader process node reads `v_uv` with the origin at the top left, and
  transitions use `v_texCoord` with `u_flipInput` handling GL-upright inputs through `prism_texture`.
- Generators and the Shader node are compiled with no `#version` line (GLSL 1.10 style: `texture2D`,
  `gl_FragColor`). Transitions are `#version 120` after `preamble.glsl`.
- Param changes must not recompile: `ShaderEffectSource::updateParams` and
  `ShaderSource::updateParams` set uniforms in place. A custom shader's `code` hash is part of
  `sourceEffectsKey`, so editing code rebuilds the source tree.
- `@params` is the first `/* @params ... */` comment of custom code, either a param array or
  `{ "params": [...], "history": N }`. Each param becomes `p_<name>`. History is capped at
  `EffectPassRunner::kHistoryCapBytes` overall and `kHistorySourceBytes` per source: tiles shrink and
  the pass falls back to pass-through when it still does not fit.
- `EffectPassRunner` owns a context shared with the global one. Every use is `begin()` ...
  `end()` (which flushes) and the output texture is only valid afterwards.
- Changing the uniform contract (built-in names, the audio block, key mapping in `ShaderData`)
  requires updating `docs/shader-data-interface.md`, which still says "SwitchX" in places.
- Transitions are ported from gl-transitions through drift-addons. Adding one needs the `.glsl`, a
  `catalog.json` entry, a `resources.qrc` line and an `ATTRIBUTION.md` row. Ids are persisted as
  strings (scene `transition.mode`, slideshow `slideshowTransition`), and an unknown id falls back to
  crossfade, so never rename one. Order in `catalog.json` is only the display order.
- Run `test_shadereffects`, `test_generators`, `test_processnodes` and `test_compositor`.
  `test_shadereffects_glslang` only exists when `glslangValidator` is installed.
