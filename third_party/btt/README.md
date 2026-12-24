Beat and Tempo Tracking (BTT) by Michael Krzyzaniak, MIT licensed (see LICENSE).

Upstream: https://github.com/michaelkrzyzaniak/Beat-and-Tempo-Tracking
Commit: c039090f1af771092d95c3ffc402e557940f7384

Vendored: BTT.h, LICENSE and src/{BTT,DFT,STFT,Filter,Statistics,fastsin}.{c,h}.
Used by AudioAnalyzer for the tempo-tracked `beat` and `tempo` outputs.

Local changes, needed because MSVC's C frontend does not build upstream as-is:

- `src/BTT.c`: the three tempo-candidate arrays were C99 variable-length arrays, which MSVC has
  never implemented. They are now `BTT_MAX_NUM_TEMPO_CANDIDATES` long, and
  `btt_set_num_tempo_candidates` clamps to that bound — it previously clamped only the lower one,
  so a large value also meant an unbounded stack allocation. Prism never calls the setter, so it
  runs at the default 10 either way.
- `BTT.h`: added `BTT_MAX_NUM_TEMPO_CANDIDATES` for the above.
- `src/Statistics.c`: `statistics_random_flat` called POSIX `random()`, which the MSVC CRT does not
  have, and divided it by `RAND_MAX` — `rand()`'s bound, not `random()`'s. It now uses `rand()`, so
  the call and the bound finally agree. Nothing in BTT or Prism calls these helpers.
- `src/STFT.c`: dropped a stray second semicolon after `output_index` in both
  `Opaque_STFT_Struct` and `Opaque_TWO_STFTS_Struct`. MSVC rejects the empty declaration and then
  treats the struct as undefined, which cascades into every member access.

Keep this list current when re-vendoring.
