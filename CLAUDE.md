# residual

Datamosh built as a real codec, as an FFGL **effect** for Resolume Arena/Avenue:
block-matching motion estimation, closed-loop prediction, a quantised DCT
residual, a GOP, and controls that break one stage at a time. C++/GLSL, CMake
MODULE → universal `.bundle` (macOS) + Windows `.dll`. MIT.

Read `AGENTS.md` before changing the motion search, the colour transform, the
GOP logic or anything that reads or writes an integer texture.

## Commands (CMake)
- Configure: `cmake -B build -DCMAKE_BUILD_TYPE=Release`
- Fast dev build: add `-DCMAKE_OSX_ARCHITECTURES=arm64`
- Build: `cmake --build build --parallel`
- Install into Arena: `cmake --install build`
- Render a frame offline: `./build/rstest --out /tmp/f.png --size 1920x1080 --frames 40`
- The datamosh: `--set "Drop I=2" --set "Residual Gain=0"`; the bloom: add `--set "Vector Hold=30"`
- Set anything by name: `--set "Block Size=0" --set "Search Range=32" --set "Q=0"`
- List parameters, with their kinds and real ranges: `./build/rstest --list`
- The demo card on its own: `./build/rstest --card /tmp/card.png`
- Footage through the plugin (the fleet `--pipe` format, how the project video is made):
  `ffmpeg -i in.mov -f rawvideo -pix_fmt rgba - | ./build/rstest --pipe --size 1920x1080 --fps 30 --script cues.txt | ffmpeg -f rawvideo -pix_fmt rgba -s 1920x1080 -r 30 -i - out.mp4`
- Cue sheet: `frame Name value` per line, `#` comments, host units (0..1 floats,
  real integer counts, option index, `1` presses an event). Floats and integers
  hold-then-ramp as plumbicon; options and booleans STEP; `Refresh 1` presses on
  that frame only; `frame Onset 1` injects one loud spectrum frame (drives Drop
  I = On Onset). Unknown names, About and Audio are refused. The codec's
  I-frames, drops, cuts, presses and onsets are printed to stderr at the end.

## Verify
- Everything: `tools/verify.sh` (fresh **universal** Release build + every
  check + the codec checks again at `--repeat 3` + the sweep + the pipe + plist,
  codesign and oxbow + the Arena presets, a few minutes). v0.1.1's run: "all
  checks passed" in 14 steps, 325 assertions in the checks step, 283 in
  `repeat 3`; oxbow skipped (none built beside the worktree)
- Every check in one process: `./build/rstest --transform --vectors --lossless
  --mosh --gop --drift --resize --onset --negative --repeats --glstate
  --construct --alpha`
- Any check, render, pipe or bench with every instant drawn N times at one
  SetTime, as Resolume draws: `--repeat N` (verify.sh and ctest `repeat3` run the
  seven codec checks at 3)
- Or through ctest, one per check: `ctest --test-dir build --output-on-failure`
- The Arena presets are current: verify.sh's "Arena presets" step runs the kit's
  `arena_presets.py build . --check` (kit path overridable with
  `ARENA_PRESETS_KIT`; skipped loudly without the backend checkout)
- The pipe: `tools/verify.sh`'s `pipe` step round-trips 5 frames at Q 0 (source
  back, right way up), drops a trailing partial frame, refuses an unknown cue
- No dead controls: `python3 tools/sweep.py` (`--size WxH`, `--frames N`)
- The cost: `./build/rstest --bench --frames 60`, and at the most expensive
  search: `--set "Block Size=0" --set "Search Range=32"`

Each check, one line each:

| | what it proves |
|---|---|
| `--transform` | YCoCg-R round-trips all 16.7M triples; the DCT basis is orthonormal; the float round trip is inside its derived bound. **No GL at all** |
| `--vectors` | a texture translated by (dx, dy) returns exactly (dx, dy) from every interior block; flat blocks return (0, 0); one past the range is not found |
| `--lossless` | Q 0 and gain 1 give the source back. **Bitwise** |
| `--mosh` | no I-frame, no residual: the decoded frame IS the previous decoded frame block-copied by the vectors. **Bitwise.** The headline |
| `--gop` | I-frames land exactly every GOP-th frame; an I-frame is a function of its source alone (**bitwise**); Drop I, Refresh and the scene-cut detector do what they say |
| `--drift` | closed-loop error grows by exactly one code a frame under the quantiser's dead zone, for 31 frames |
| `--resize` | a resize mid-run restarts with an I-frame and never shows a cleared reference |
| `--onset` | the first onset after a clip trigger drops an I-frame; the primed detector fires neither on frame 0 nor at the clock jump |
| `--repeats` | an instant drawn two or three times (seconds and ms clocks) is the instant drawn once, **byte for byte**, every I-frame, drop and onset too; a stopped clock and a host with no SetTime still code frames |
| `--glstate` | a busy host (blending, scissor, culling, eight textures, a program, pixel buffers) gets every state back on every frame, and the same picture as a quiet host, **bitwise** |
| `--construct` | the process's first constructor under 1 ms and no disk, with a quote in the log path too (a fresh process via the internal `--construct-probe DIR`) |
| `--alpha` | on a premultiplied keyed clip no channel exceeds its alpha, moshed or not; an opaque clip is the decoded frame |
| `--negative` | eight perturbations of the model, asserted to **fail** (the eighth: no repeat guard) |

## Notes
- **Every frame of codec state is an INTEGER texture** (`GL_RGBA8UI`, `GL_R8UI`,
  `GL_RGBA32I`) read by `texelFetch`. No filtering, no float-to-fixed conversion
  between a shader and a byte. That is what lets the claims above be bitwise, and
  it is why `Buffer` is its own class: `ffglex::FFGLFBO` uploads with
  `GL_RGBA`/`GL_UNSIGNED_BYTE`, which is `GL_INVALID_OPERATION` for an integer
  format.
- **A motion vector points to where the block came from**: `P(p) = ref(p + v)`,
  MPEG's convention. A frame sampled at `(x + vx, y + vy)` returns `(vx, vy)`.
  Level-0 vectors are stored in **half-pel units**.
- **The search is two passes per level**: one fragment per (block, candidate)
  writes a SAD; one fragment per block selects. One fragment per block doing the
  whole search ran at 23 ms per level at 720p — 3600 threads each walking 6400
  dependent fetches. `BLOCK` and `PAD` are `#define`s, one program per pair.
- **Coarse levels match on a window twice their cell.** A 4×4 cell judged on 16
  samples picked wrong minima on odd shifts, two cells out, where the ±2 fine
  window never looks.
- **The GOP counter is 1 on the I-frame.** Started at 0, every I-frame landed a
  frame late.
- **I-frames reconstruct at unity whatever Residual Gain says.** Scaled, gain 0
  made Refresh paint black — and made `--mosh` pass vacuously, black
  block-copying to black. The negative control caught it; the check now asserts
  the reference is a picture.
- **The onset detector counts frames, not seconds.** Nothing time-like reaches a
  shader, a phase or a filter, so the clock trap the fleet measured (499 million
  ms) has nothing here to spring. The host time is only compared, for the
  repeat guard, never multiplied or accumulated.
- **Repeat draws:** Resolume draws every instant 2+ times (preview, output,
  thumbnails) at one SetTime. A draw whose host time moved less than
  `kRepeatSeconds` (0.0005) since the last CODED draw, at the same size, is a
  repeat: it composites the last decoded frame and returns BEFORE the controls
  are read, `ensureBuffers`, the search, the decision and the readback. New
  per-frame work goes after the guard. More than `kMaxRepeats` (8) in a row is a
  stopped clock and codes again. Before it, every draw was a P-frame (216 of
  288 frames differed in `--repeats`).
- **`HostGLState` (`GLState.h`)** wraps InitGL and ProcessOpenGL: the host's
  viewport, program, vertex array, array/pack/unpack buffers, framebuffers,
  active unit, units 0-4 and the four enables are put back on exit. While
  coding, blend, depth, scissor and cull are off and the pixel buffers unbound:
  a host's blend spoiled the float DCT targets, a bound unpack buffer failed
  every allocation. The SDK's scoped bindings put back 0, not what they found.
- **The composite clamps colour to alpha** (`min( d.rgb, d.a )`, in integers,
  before the conversion): premultiplied out, so colour past alpha was light
  added to the layers beneath a keyed clip. Opaque output is byte-identical.
- **`diag::init` touches no disk** (the constructor calls it): the folder
  (mkdir(2), never a shell), the file and the build line wait for the first line
  logged. A constructor must not shell out or touch the disk; `installBundled`
  is the one exception, and only inside Arena/Avenue.
- **Reserved GLSL words**: `patch sample input output filter common active half
  layout flat`. `half` was the first thing this repo tripped on.
- **GLSL `%`, `/` and `>>` are not to be trusted on negative ints.** `fd2()`
  offsets by 65536 before shifting; the harness's `blockCopy` divides only even
  numbers.
- **The scene-cut readback is a CPU–GPU sync**, one `uint` per frame, costing
  about 1–2 ms. `--bench` prints the frame with and without it.
- **Commit before a mutation test.** `git checkout <file>` to undo one character
  reverts to the last commit, and took an hour's uncommitted rewrite with it
  here. BSD `sed` has no `0,/re/` range either: the first mutation never landed
  and `--mosh` passed honestly.
- **Parameter names must be unique** — `--set` and the sweep find them by name.
  Integer controls (`Search Range`, `GOP`, `Vector Hold`) are `FF_TYPE_INTEGER`
  with real ranges; `SetParamInfo` only clamps `FF_TYPE_STANDARD` defaults.
- Override `SetTextParameter` to return `FF_SUCCESS` for the About block, or no
  host can instantiate the plugin at all.
- `residual_core` is an OBJECT library, not STATIC — the plugin registers itself
  from a file-scope constructor nothing references by name.
- macOS build must be universal. Verify with `lipo`, never the build log.
- FFGL id is `RS01`, type `effect`, name `SW Residual`.
- Test hooks: `SetOpenLoopForTest`, `SetTieBreakForTest`,
  `SetReadbackForTest`, `SetRepeatGuardForTest`, `Onset::SetPrimedForTest`,
  `ReadDecodedForTest`, `ReadVectorsForTest`, and the `LastXxxForTest` frame facts.
- Version 0.1.1 is in `CMakeLists.txt` (`project( … VERSION )`); verify.sh's plist
  step reads it from there.

## Arena presets
- Six in Resolume's own menu (`presets/arena/Video Effects/SW Residual/`):
  Classic Mosh, Bloom, Slow Heal, Crushed, Melt, Mosh on the Beat. No Preset
  control, so all are Arena-only. Ledger key `RS01`
  (`arena_presets_embed(residual_core … RS01)` in CMakeLists.txt).
- **Edit `presets/arena.json` by hand**, then
  `python3 ~/Projects/infrastructure/stoatworks-backend/resolume-presets/arena_presets.py build <worktree>`
  for `presets/arena/**.xml`, which `cmake/ArenaPresets.cmake` compiles in.
  Commit both: the build only embeds the XML. Choices by option NAME, looked up
  in `presets/arena-schema.json`; controls a preset doesn't name get their
  defaults.
- `keep`: Search Range, Audio, Show Vectors, Mix, Opacity. Refresh and the About
  block are never carried.
- `presets/arena-schema.json` is `arena_presets.py harvest` against a running
  Arena; redo it when a control changes. `check` and `shots` need Arena
  restarted on the new build.
- `source/ArenaPresets.{h,cpp}` and `cmake/ArenaPresets.cmake` are vendored by
  the kit's `sync.sh`; edit the master. The constructor calls `installBundled`,
  which writes only inside Arena/Avenue, once per process;
  `STOATWORKS_ARENA_PRESETS=off` stops it.

## Not done yet
- **v0.1.1 in Resolume on macOS: only the presets** (Arena 7.29, all six listed
  and recalled exactly through REST, `arena_presets.py check`; drawn as stills,
  not checked moving). The repeat guard, GL state, alpha clamp and constructor
  fixes are proven by the harness, not in Arena. v0.1.1 on Windows:
  loads, registers and renders in Arena 7.27.1 on win-lab (Mesa llvmpipe) with every control as declared, and all 6 presets are listed and recall exactly; its one failed check, Block Size, is the gate's still picture (no motion for the blocks to follow, as with Search Range).
- v0.1.0 was never loaded into Resolume on macOS. The Windows CI build of v0.1.0 passed the
  Arena gate 8 of 9 on win-lab (Arena 7.27.1, llvmpipe) on 2026-09-23; the ninth read
  Search Range, Half Pel, Scene Cut, Scene Threshold and Drop I dead on the gate's
  still picture, and `tools/sweep.py` proves them live.
- No 4:2:0 chroma subsampling (Co/Cg are coded at full resolution with their own
  quantiser), no B-frames, no Preset control, no OpenFX port. The browser demo is below.
- Never run on Intel. CI runs all fourteen ctest entries and the sweep on
  GitHub's GPU-less macOS runner (Apple's software rasteriser), green since
  2026-11-30 (5db472b); the plugin also rendered on llvmpipe in the Arena gate.
  The entries run in parallel, `repeat3` first (its COST in CMakeLists): one at
  a time they need about 46 minutes there, because the rasteriser draws on one
  core, and they hit the step's old 40-minute cap with nothing failed.

## Diagnostics

`source/Diag.{h,cpp}` — log file only, no crash handler (this runs inside
Resolume).

    ~/Library/Logs/residual/residual.YYYY-MM-DD.log       (macOS)
    %LOCALAPPDATA%\residual\logs\residual.YYYY-MM-DD.log  (Windows)

It records the build, the GL driver, which shader failed to compile if one did,
every resize (which restarts the GOP), the preset installer's one line inside
Resolume, and at frame 60 the host's clock, the repeated draws so far, the
block grid and the motion-compensated SAD. The folder and file are made on the
first line logged, never by `diag::init` in the constructor.

## Browser demo

`demo/` is a static page at **residual-demo.stoatworks-labs.com**, deployed by
`cf-run npx wrangler deploy` from the repo root (`wrangler.toml`, a
static-assets-only Worker — no build step, no Pages, no `_redirects`).

- `demo/vendor/` is vendored from
  `infrastructure/stoatworks-backend/resolume-demo/kit/` and is **not** a place
  to edit. Re-sync with
  `~/Projects/infrastructure/stoatworks-backend/resolume-demo/sync.sh residual`
  and confirm it says `synced residual` rather than skipping.
- The fifteen shader pieces in `demo/plugin.js` (`kVertexShader`, `kCommon`,
  thirteen bodies) are `source/Shaders.cpp` verbatim, assembled by
  `assemble()` / `assembleMotion()` exactly as the C++ does, and
  `demo/tools/check_shaders.py` (run by `verify.sh`) fails on a single
  character of drift.
- **Everything else in `demo/plugin.js` is a hand port** of `Controls.cpp`,
  `quantStep`/`dctBasis`/the lattice helpers, `searchLevel`'s chunk schedule,
  `decideIntra`, the Drop I latch and Vector Hold, and **nothing checks it but
  a reader.**
- The page binds a 1×1 RGBA32I dummy where the plugin binds a pass's own render
  target to a sampler the pass has switched off (WebGL2 refuses the feedback
  loop). The page cuts to colour bars every 3 s by itself (transport: Cuts).
  Absent and said so: `Audio`/`Onset.cpp`, the About block.
