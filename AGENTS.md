# residual — orientation for another LLM (or a newcomer)

**What it is:** an FFGL 2.1 effect for Resolume Arena/Avenue that is a real video
codec — block-matching motion estimation, closed-loop prediction, a quantised DCT
residual, a GOP — with controls that break one stage of it at a time, which is
what datamosh is. C++17 + GLSL 4.10, CMake, universal macOS `.bundle` and a
Windows `.dll`. MIT. Home `github.com/stoatworks-labs/residual`, released v0.1.0.
**v0.1.1** adds six Arena-native presets (below) and the fixes under "Resolume's
habits, found for v0.1.1" in the traps. On macOS Resolume has only checked its
presets; v0.1.1 on Windows: loads, registers and renders in Arena 7.27.1 on win-lab (Mesa llvmpipe) with every control as declared, and all 6 presets are listed and recall exactly; its one failed check, Block Size, is the gate's still picture (no motion for the blocks to follow, as with Search Range).

`CLAUDE.md` is the command reference — build, render, verify. This file is the
*why*: read it before touching the motion search, the colour transform, the GOP
logic, or anything that reads or writes an integer texture.

---

## The one idea

**Datamosh is not a glitch. It is a decoder doing exactly its job with the wrong
information.** A P-frame is a vector field and a residual applied to the last
frame the decoder reconstructed. Every datamosh look is one term of that loop
removed:

    decoded = blockcopy( previous DECODED, vectors ) + gain * Q( source - prediction )

- drop the I-frame at a cut: the loop keeps predicting the new scene from the
  old picture;
- gain 0: nothing ever corrects the prediction;
- hold the vectors: the pixels keep going the way they were going — the bloom;
- scale the vectors (0 to 4x): everything moves too far, or not at all;
- Q high: blocks, and a loop that slowly loses the picture between I-frames.

Nothing is drawn. The controls that produce the looks are the codec's own
controls with one of them set to a value no encoder would choose.

### What makes it a codec and not an imitation

- **The prediction is from the decoded frame, not the source.** That is what
  "closed-loop" means, it is what makes drift accumulate the way it does in a
  real decoder, and `--drift`'s negative control (predict from the source) is
  the proof that the distinction is load-bearing.
- **The residual is a quantised 8×8 DCT in Y/Co/Cg**, not a blend.
- **The vectors come from a real search on luma**, hierarchical, with a
  deterministic tie-break, the same as an encoder's — and the harness proves
  they are exact where they can be.
- **A GOP, a scene-cut detector, and a decision every frame.**

### What is deliberately not here

4:2:0 chroma subsampling (Co and Cg are coded at full resolution with their own
quantiser — the chroma-block look of a real mosh is a v0.2), B-frames, a
deblocking filter, rate control, a Preset control, OFX. (A browser demo did
arrive, on 2026-09-24 — see the end of this file. Presets arrived in v0.1.1 as
Resolume's own menu, not as a control — see "Arena-native presets".)

---

## The shape of the code

    source/Codec.*       the arithmetic, no GL: block grid, pyramid, quantiser step,
                         YCoCg-R, the DCT basis, a CPU intra reference and a CPU
                         block copy for the harness
    source/Controls.*    0..1 host parameters to physical units, and the enums
    source/Onset.*       the onset detector, counted in frames, primed
    source/Buffer.*      an integer or float render target. NOT PassBuffer -- see below
    source/Shaders.cpp   the passes, as GLSL. Two things mirror Codec.h and are marked
    source/Residual.*    the plugin: parameters, buffers, the passes, the decision, the repeat guard
    source/GLState.h     HostGLState: the host's GL state saved on entry, put back on exit
    source/Diag.*        a log file, for the shader that will not compile (tinsel's)
    source/ArenaPresets.*  the fleet kit's installer, vendored (Arena's preset folder, once per process)
    presets/arena.json   the six Arena presets, by hand: names, values, `keep`
    presets/arena-schema.json  Arena's own names, ranges and choice values (`harvest`)
    presets/arena/       the preset XML, built by the kit and compiled in (cmake/ArenaPresets.cmake)
    tools/rstest/        the offline harness
    tools/sweep.py       no control is silently dead
    tools/verify.sh      all of it

Per frame, in order: copy (host texture → RGBA8UI), luma, three downsamples,
the motion search (two passes per pyramid level, several at the coarsest), the
SAD reduction and its one-uint readback, the I/P decision on the CPU, predict,
dctRow, dctCol (quantise), idctCol, idctRow (reconstruct), composite. A repeat
(a draw at the host time of the last coded one) does the composite alone.

**Every frame of state is an integer texture and every read is a texelFetch.**
`GL_RGBA8UI` for the two source copies, the two decoded copies and the
prediction; `GL_R8UI` for the luma pyramid; `GL_RGBA32I` for vectors; `GL_R32I`
for candidate SADs; `GL_R32UI` for the reduction. Only the two DCT intermediates
are float, and their error has a derived bound (`codec::dctRoundTripBound`,
0.25 codes against the 0.5 the reconstruction's rounding absorbs). That is why
the harness can say **bitwise** and mean it, on any rasteriser: the GL
specification's float-to-fixed conversion returns "one of the two" nearest
integers with round-to-nearest merely "preferred", and a normalised 8-bit target
would have put that between every shader and every byte asserted on.

---

## Decisions taken without asking

The brief said decide and write it down.

**A motion vector points to where the block came from.** `P(p) = ref(p + v)`,
MPEG's convention. So a frame sampled at `(x + vx, y + vy)` — which moves the
picture by `-v` on screen — returns `(vx, vy)`. The first version of `--vectors`
had the sign the other way and every vector came back exactly negated, which is
the cheapest possible way to learn a convention.

**Level-0 vectors are stored in half-pel units**, `(2vx, 2vy)` plus 0 or 1, so
the predict pass has one representation whether Half Pel is on or not. Coarser
levels store whole level pixels.

**Coarse levels match on a window twice the cell.** The coarsest level has 4×4
cells (8 → 4; 16 → 8 → 4; 32 → 16 → 8 → 4). A 4×4 cell judged on its own 16
samples of a half-resolution picture picked wrong minima on odd shifts, two
cells out, where the fine level's ±2 window never looks: 581 of 31,992 blocks
wrong on the first run. Matching each coarse cell on the 2×-window around it
(`PAD` = half the cell) took that to 0 of 29,961. The block being *coded* is
still the block; only the support the coarse search judges it on is wider. The
harness's flat-block margin grew by B/2 to match.

**Zero is always a candidate**, evaluated by the select pass itself, whether or
not the window around the coarse vector contains it. Standard practice, and it
is half of what makes "flat blocks return (0, 0)" true at every level.

**The tie-break is a total order**: lower SAD, then smaller |vx|+|vy|, then
lower y, then lower x. Not "first wins" — that would depend on chunk order and
candidate order, and a deterministic vector field is what the harness asserts
on. With the tie-break off (`SetTieBreakForTest(false)`) the last equal
candidate wins and every flat block on a flat frame comes back non-zero.

**I-frames reconstruct at unity whatever Residual Gain says.** An I-frame is all
residual; scaled by gain 0 it is a black frame, and the operator's Refresh
button has to produce a picture. This was also a bug the negative controls
caught — see the audit below.

**The GOP counter is 1 on an I-frame**, so frame G after it reads G and is due.
Started at 0 every I-frame landed a frame late: `--gop` found it on its first
run (I-frames at 0, 7, 14 for GOP 6).

**A dropped I-frame still ends the GOP.** The encoder made one; the decoder never
saw it; the next comes a GOP later. So Drop I = All means no I-frame ever, and
Drop I = Next drops one and the cadence carries on from where it would have
been.

**Drop I = Next arms on selection**, not on every frame the host restates it.
Choosing it again after it has spent itself arms it again; leaving the mode
disarms. On Onset arms the same latch from the detector.

**The frame after a resize is an I-frame whatever Drop I says**, and the log
says so. Reallocation clears the buffer that was the reference and there is
nothing to predict from. `--resize` renders under Drop I = All and gain 0 —
the harshest possible settings, where the only way a pixel gets a value is from
the reference — and requires every pixel after the resize to be the picture.

**The scene-cut decision is on the CPU, from one readback.** The alternative —
a decision texture on the GPU, read back a frame late — splits the GOP state
across two sides a frame apart. The readback is a synchronisation point and
costs about 1 ms; `--bench` prints the frame with and without it, and
`SetReadbackForTest` exists for that measurement alone. The detector judges
only frames whose vectors are fresh: under Vector Hold the held SAD belongs to
another frame.

**The onset detector counts frames, not seconds.** Resolume delivers one
spectrum per frame, so a frame is the finest thing it can resolve anyway;
between 30 and 60 fps its time constants move by two, which for "did a hit just
land" is nothing. The gain is that **nothing time-like reaches a shader, a phase
or a filter**: the clock trap the fleet measured (499 million ms, where a float
resolves 0.03 s) has nothing here to spring. `SetTime` is recorded for one line
in the log and, from v0.1.1, compared for one thing: telling a repeated draw
from a new instant (the traps). It is never multiplied or accumulated. The
detector is primed on the first frame and has no Reset(), so a clip retrigger
leaves it as it was.

**Alpha is not coded.** The decoded frame carries the current source's alpha.
From v0.1.1 the composite lets no channel past that alpha (see the traps).

**`Buffer` is not `PassBuffer`.** `ffglex::FFGLFBO::Initialise` uploads its
colour texture with `GL_RGBA` and `GL_UNSIGNED_BYTE`/`GL_FLOAT`; for an integer
internal format that pair is `GL_INVALID_OPERATION` and the texture is never
allocated. So the integer buffers needed their own class, and it keeps
PassBuffer's discipline — reallocate only on change, clear on allocation with
`glClearBuffer*iv` (glClear's float clear colour is undefined on an integer
target), `GL_NEAREST`, no depth attachment, restore rather than zero the
bindings it touched, no leak on Destroy.

**Chroma is not subsampled**, and Chroma Q is a separate quantiser rather than an
offset. Subsampling would have to come with an upsampler that breaks Q 0's
losslessness, and the round this was built in was about the verification
pass. It is the obvious v0.2 for the look.

**`--pipe` is the fleet's format, and the cue sheet is plumbicon's with two
deliberate differences.** Raw RGBA on stdin and stdout at `--size`, stderr for
everything else, a trailing partial frame dropped rather than rendered (half a
frame of garbage would be a reference every later P-frame predicts from).
`frame Name value` per line in HOST units: 0..1 for standard sliders, the real
count for the `FF_TYPE_INTEGER` ones, the element value for options, 0/1 for
booleans. Standard and integer tracks follow plumbicon exactly -- held before
the first cue and after the last, linear between. The differences:

- **Options and booleans STEP.** Drop I arms on *selection*, so a ramp from
  Off (0) to All (2) would pass through Next (1) and arm a latch nobody asked
  for. macroblock documents the same hazard and leaves it to the author; here
  it is not reachable.
- **An event is pressed on its cue's own frame (1 then 0), never held.**
  Under plumbicon's rule a single `150 Refresh 1` would be held from frame 0
  and make every frame an I-frame.

`frame Onset 1` is the one name that is not a parameter: it hands the plugin one
frame of `--onset`'s loud spectrum on a bed of silence, through the host's own
`SetParamElementValue` call, so Drop I = On Onset can be filmed. It cannot fire
on frame 0 (the detector is primed there) or within five frames of the last
onset (its refractory period). A name that is not a parameter is refused before
a frame is read, and so are the About buttons (they open a browser) and Audio
(a spectrum, not a number). The clock is `SetTime( n * 1000 / fps )` in
milliseconds from the frame number, as Resolume sends it, never accumulated --
and used by the plugin for one log line and the repeat guard. `--repeat N`
draws every piped frame N times at that time.

**The user guide claims only what the code does.** `docs/USER-GUIDE.md` was
written against `Controls.cpp`, `decideIntra`, `Onset.cpp` and the predict and
composite shaders, not against the README. Writing it found one README claim the
code does not support -- Vector Scale moving things "backwards"; the control is
0 to 4x and cannot reverse -- and that line was corrected. Three things are
stated with care rather than guessed: the macOS download's signing is not
described (the release job signs ad hoc; whether the fleet re-signs it is not
this repo's to say); the GPU memory column is computed from the buffers
`ensureBuffers` allocates, not measured; and "put it on the layer, not the clip"
rests on a clip effect being its own instance, which is how Resolume's clip
effect chains work but has not been watched happening with this plugin. The
About block kept `guide=""` -- its URL is the backend's to hand out -- so the
guide's About section listed only the three buttons that existed. (Registration
has since generated the header with the guide URL, and the About section lists
the fourth button.)

---

## The traps

Ordered by how much time they will cost you.

**One fragment per block is not a motion search, it is a CPU emulator.** The
first search did the whole thing in one fragment per block: 23 ms for level 0 of
a 720p frame, 3600 threads each walking 6400 dependent fetches. Same total taps
with 8-pixel blocks (four times the threads, a quarter the serial work each) ran
in 6.6 ms; with 32-pixel blocks, 42 ms. Occupancy, not arithmetic. The search
is now one fragment per (block, candidate) writing one SAD, then one fragment
per block selecting, in 9×9 candidate chunks merged through the select pass's
`Previous` input: ten times faster, every vector still exact. `BLOCK` and `PAD`
are `#define`s — one program per (block, pad) pair — because as uniforms the
SAD loops were dynamic and another factor slower still.

**A GLSL uniform named `half`.** `half` is reserved (so are `patch sample input
output filter common active layout flat`); it compiled nowhere and said only
`syntax error` with a line number in a file that does not exist. The first thing
this repo tripped on, before a single frame was rendered.

**`git checkout <file>` is not "undo the mutation".** The mutation test changes
one character of the shipped GLSL and checks a check fails. Reverting it with
`git checkout` reverts to the last COMMIT, and the two-pass search rewrite was
not committed yet: an hour's work gone, rebuilt from the transcript. Commit
first, mutate, `git checkout`, and never the other way round.

**BSD `sed` has no `0,/re/` range.** The first mutation was applied with a
GNU-ism, silently did nothing, and `--mosh` passed — honestly, because the
shader was unchanged. Confirm a mutation is in the binary (`strings` finds the
mutated text) before believing what the checks say about it.

**`--mosh` can pass on nothing.** With I-frames scaled by Residual Gain, the
whole mosh run under gain 0 was black from frame 0, and black block-copies to
black: six "bitwise" passes that proved nothing. The negative control — shift
the vectors by one pixel and require a mismatch — found 0 samples differing,
which is impossible on a real picture. The check now asserts its reference IS
a picture before comparing anything. A check that cannot fail is not a check;
the negative controls are not decoration.

**Odd shifts and small coarse cells.** See the decision above: a 4×4 cell on a
half-resolution picture is sixteen samples, and sixteen samples of a shifted
texture whose 4×4 means are not a shift of the means will pick a neighbour.
The ±2 fine window cannot recover a coarse pick two cells out.

**The GOP counter's origin.** Frame 0 is intra; if the counter is 0 there and
increments on every P-frame, frame G reads G − 1 and is not due. 1 on the
I-frame.

**The vector sign.** Above. Not a bug in the plugin, a bug in the harness's idea
of what "translated by" means, and the codec convention is the one that gives
the block copy its meaning.

**`ScopedFBOBinding` does not restore the viewport**, and every pass here sets
one. The composite draws to the host's framebuffer and viewport, both captured
at the top of `ProcessOpenGL`.

**Every `ffglex::Scoped*` binding clears to 0 on exit — it does not restore.**
It puts back 0, not what it found. Every `Ensure()` runs before anything binds a
texture. `Buffer::Ensure` restores the framebuffer and texture bindings it
touched, which is one fewer thing an edit can undo by moving a line. Up to
v0.1.0 that 0 reached the host: the program and the vertex array came back as 0
whatever it had, and units 0 to 4 came back empty with unit 0 active.
`HostGLState` (below) now puts the host's own values back over all of it.

**An inactive integer sampler still has to point at an integer texture.** A
sampler the shader will not read on this pass is still validated, and `0` or a
float texture on an `isampler2D` makes the driver log about an incomplete
texture on every frame. Every unused sampler is pointed at a real integer
buffer.

**`texelFetch` out of range is undefined**, not clamped. Every fetch here clamps
its coordinate first; the coefficient buffers are padded to whole 8×8 blocks so
the column passes never reach past a real row.

**GLSL `%`, `/` and `>>` on negative ints.** `/` and `%` are undefined; `>>`'s
sign extension is not promised. `fd2( x )` computes `floor( x / 2 )` as
`( ( x + 65536 ) >> 1 ) - 32768`, on both sides of the mirror. The harness's
`blockCopy` divides only even numbers.

**The FFGL SDK's traps, all still live**: `FFGLScopedFBOBinding.h` is not in
the umbrella header; `SetParamInfo` clamps a `FF_TYPE_STANDARD` default into
0..1 before `SetParamRange` can widen it (integers are exempt, and Search Range,
GOP and Vector Hold are `FF_TYPE_INTEGER` with real ranges for that reason); a
TEXT parameter without a `SetTextParameter` override makes `FF_INSTANTIATE_GL`
fail for the whole plugin; `residual_core` is an OBJECT library because the
registration is a file-scope constructor nothing names.

**Timing on a shared machine.** Seven other plugin builds were running. A pass
that measured 23 ms measured 67 ms a minute later and 23 ms again after that.
Take several frames, take the stable ones, and do not read a single number.

### Resolume's habits, found for v0.1.1

Each was a real defect, and each has a check that fails on v0.1.0's code.

**Resolume draws the same instant several times** (the preview, the output,
thumbnails), SetTime restating the same time. A codec that steps per call codes
the same picture again as a P-frame: every draw flipped the references and moved
the GOP, Vector Hold, the Drop I latch and the onset counters, and the second
draw searched a frame against itself. `--repeats` saw 216 of 288 frames differ,
and the codec checks under `--repeat 3` failed `--vectors`, `--mosh`, `--gop`
and `--onset`. The fleet's guard (`kRepeatSeconds` 0.0005, `kMaxRepeats` 8): a
draw whose host time moved by less than 0.0005 (and not backwards) since the
last CODED draw, at the same picture size and with a reference to show, is a
repeat. It composites the last decoded frame (current Mix, Show Vectors and
Vector Scale; the block grid the vectors were found on, `blockSizeWas`) and
**returns before the controls are read, `ensureBuffers`, the search, the
decision and the readback.** Put any new per-frame work after the guard, or it
runs on every repeat. A repeat moves nothing, `drawTime` included, so a run of
tiny steps cannot creep into looking like a new instant; Refresh, a Drop I
selection and the spectrum wait for the next instant. More than 8 in a row is a
stopped clock, and every draw codes a frame again; a host that never calls
SetTime never repeats. The unit does not matter: a real frame moves a ms clock
by ~16 and a seconds one by ~0.016, both far past the threshold. The cost
falls with it: at 4K under three draws, 15.3 ms an instant against v0.1.0's
49.6.

**The host's GL state was reset, not restored, and some of it broke the codec.**
`HostGLState` (`source/GLState.h`) wraps InitGL (the quad's set-up zeroes the
vertex array and the array buffer) and ProcessOpenGL, and puts back on exit,
whichever way out: the viewport, program, vertex array, array buffer, pack and
unpack buffers, draw and read framebuffers, the active unit, the 2D textures on
units 0 to 4, and the blend, depth, cull and scissor enables. While coding it
switches off blending, the depth test, culling and the scissor, unbinds the
pixel pack and unpack buffers, and makes unit 0 active, because:

- **blending applies to a float target.** The two DCT intermediates are float
  targets; under a host's src-alpha blend the coefficients (written with alpha
  0) never changed from the clear, and every frame decoded to garbage. Integer
  targets ignore blending, which is why nothing else showed it;
- **a bound unpack buffer** turns every allocation's null pointer into an
  offset into the host's buffer, too small, so the texture is never allocated
  and every frame failed; **a bound pack buffer** sends the scene-cut readback
  into the host's buffer;
- a scissor clips every pass to the host's box, and culling the wrong face drops
  the quad.

`--glstate` hands over a "busy" and a "busiest" host (blending, a scissor,
culling, eight textures, a program, pixel buffers) and requires every state
back on every frame, through allocations and reallocations, and the busy
host's picture to be the quiet host's, bitwise. About thirty state queries a
call, against a frame of motion search.

**Over a keyed clip a mosh added light.** An effect's picture is premultiplied,
in and out, and alpha is not coded: the decoded frame carries the current
source's alpha. The old picture a mosh carries into a keyed clip's
transparency, or quantisation ringing past a key's edge, left colour above
alpha, which Resolume adds to whatever is under the layer (`--alpha`: worst
+70 codes). The composite now does `d.rgb = min( d.rgb, d.a )` on the decoded
texel, in integers, before the one conversion. Opaque output is byte-identical,
and `demo/plugin.js` carries the shader verbatim.

**A constructor must not shell out or touch the disk.** v0.1.0's `diag::init`
ran `mkdir -p` through `std::system()` in the constructor: 5.6 ms, and a quote
in the path ended the shell's quoting, so no folder and no log. Arena 7.29
deinitialises one instance on another thread while it constructs the next, and
deletes the SDK's prototype mid-instantiateGL behind a slow constructor.
`diag::init` now only marks the log wanted; the folder (mkdir(2) a level at a
time, never a shell), the file and the build line wait for the first line
logged, which is InitGL's. `--construct` spawns a fresh process
(`rstest --construct-probe DIR`, internal), because only the process's first
constructor shows the cost: 33 µs, against a 1 ms budget, with a plain path
and one with quotes in it. `installBundled` (the presets) is the one thing the
constructor does that touches the disk, and only inside Arena or Avenue; its
logger, `presetLog`, opens the log for its one line.

---

## Every numeric check, audited

The brief asked of every check: **would this still hold on a different
rasteriser, and at a different raster?** Last round four of six plugins in this
fleet shipped checks calibrated to this Mac's GPU that failed on a GPU-less CI
runner, and in all four cases the test was wrong.

The discipline here was to keep the sampler out of every claim. Every codec
read is a `texelFetch` from an integer texture and every codec write is an
integer, so there is no filtering and no float-to-fixed conversion to be
rasteriser-dependent. The one float path — the DCT — has a bound derived from
GLSL 4.10's precision requirements and the transform's orthonormality, printed
by `--transform` next to the observed error.

| Check | Assertion | Tolerance, and where it comes from | Rasteriser-independent? | Raster-independent? |
|---|---|---|---|---|
| `--transform` | YCoCg-R round-trips every 8-bit triple; `C·Cᵀ = I`; float round trip exact after rounding | **None** on the round trip (integer arithmetic); 1e-6 on orthonormality (float entries); the DCT bound is **derived** — 24 correctly-rounded ops per pass on values bounded by the L2 norm, four passes: 0.2546 codes against the 0.5 that rounding absorbs, observed 0.0002 | Yes — **no GL at all**. The one check a runner with no context can still run | No raster |
| `--vectors` | every interior textured block returns exactly `(2dx, 2dy)`; every flat block `(0, 0)`; a shift of R+1 is found by no block | **None — exact equality** on an integer. Interior means the reference region is inside the previous frame and the search neighbourhood (block ± (R + 8 + B/2)) touches neither the flat patch nor an edge; the count and the exclusion are printed per case | Yes. SAD on integer luma through `texelFetch`; the winner is an argmin under a total order | **320×180 and 640×360**, three block sizes, ranges 4 to 32, seven shifts including odd ones and ones on the range limit; 63 cases, 29,961 blocks judged, 15,259 excluded and said so |
| `--lossless` | decoded == source, RGB, every frame | **Zero.** YCoCg-R is reversible, and the DCT's error is under the bound, so the rounding lands on the residual exactly | Yes, given the derived bound — which is a statement about IEEE float and GLSL 4.10's precision rules, not about this GPU | **320×180 and 1280×720**, three block sizes, half-pel on and off, seven P-frames each; 49,766,400 samples |
| `--mosh` | decoded after a cut == `blockCopy( previous decoded, vectors )`, RGB | **Zero.** A whole-pel block copy is one integer fetch on both sides; the CPU copy is eleven lines. Asserted non-vacuous: the reference must be a picture | Yes | **320×180 and 640×360**, blocks 8, 16 and 32, a hard cut and an ordinary P-frame; 2,592,000 samples |
| `--gop` cadence | I-frames at exactly `0, G, 2G, …`; Drop I Next drops `{4}` and lands `{0, 8, 12}`; All lands `{0}`; Refresh under All lands `{0, 9}`; a cut at 8 lands `{0, 8}` | **Exact** frame indices from the plugin's own report | Yes — CPU logic, except the cut, which is a threshold on an integer SAD stated at 5.7 codes/pixel | 320×180 |
| `--gop` source-alone | two different histories, same source at the I-frame: identical decoded frames; the P-frame before differs | **Zero**, and the P-frame must differ so the claim is not vacuous | Yes | **320×180 and 640×360** |
| `--gop` intra | at Q 0 the I-frame is its source (**zero**); at Q 0.3 it matches a CPU double-precision transform | **One code value.** The GPU sums in float in one order, the CPU in double in another; they differ by less than the bound, so only a value within the bound of a `.5` can round differently. Observed worst: 1 | Yes | 320×180 |
| `--drift` | error against a ramping source is **exactly n** codes at frame n, strictly increasing, for 31 frames | **Zero**, and the 31 is derived: a flat block of value n has DC `8n`; at step 512 that quantises to zero while `8n < 256`, i.e. n ≤ 31 | Yes — the DC of a flat block is exact and the comparison is `floor( 8n / 512 + 0.5 )` | **320×180 and 640×360** |
| `--resize` | after 320×180 → 400×200 under Drop I = All and gain 0, frame 6 is intra, 7–9 are predicted, and every pixel is the picture | **Zero** | Yes | The check IS a raster change |
| `--onset` | onsets at exactly `{14}`, dropped at `{16}`, I-frames at `{0, 4, 8, 12, 20}` | **Exact** frame indices | Yes — no GL in the detector | 320×180 (the picture is irrelevant) |
| `--repeats` (v0.1.1) | an instant drawn two or three times is the instant drawn once: every frame, and every I-frame, drop and onset, in a seconds clock and a ms one; a stopped clock repeats draws 1–8 and then codes; a host with no SetTime codes every draw | **Zero**, byte for byte: 0 of 288 frames (v0.1.0's code: 216 of 288) | Yes — the guard is on host time, not pixels | 320×180; two cases (the codec, On Onset), 36 frames each |
| `--glstate` (v0.1.1) | a busy and a busiest host get every state back on every frame, through allocations and reallocations, and the same output and decoded frames as a quiet host | **Exact**: state is equal or it is not; the pictures **bitwise**. On v0.1.0's code blending wrecked the DCT targets and a bound unpack buffer failed every frame | This driver only; state restoration is API, not raster | 320×180, 14 frames, Block Size changed mid-run |
| `--construct` (v0.1.1) | the process's first constructor under 1 ms; no log folder until the first line, which lands after the build line; with quotes in the path too | a fresh process each (`--construct-probe`); measured 33 µs (v0.1.0: 5.6 ms) | No GL | No raster |
| `--alpha` (v0.1.1) | on a premultiplied keyed clip no channel exceeds its alpha and the output's alpha is the source's (a mosh, the defaults at the key's edge, a mosh at Mix 0.5); an opaque clip is the decoded frame | **Zero** past alpha (v0.1.0's code: worst +70); one code on the opaque clip, the conversion's | Yes — integer clamp before the one conversion | 320×180; 3 cases, and 30 opaque frames |
| `--repeat 3` (verify.sh, ctest `repeat3`) | `--vectors --lossless --mosh --gop --drift --resize --onset` with every instant drawn three times | as each check: 283 of 283 assertions | as each check | as each check |
| `--negative` | eight perturbations, asserted to FAIL | n/a | Yes | 320×180 |
| `--bench` | — | **Not pass/fail.** No threshold is worth asserting on somebody else's GPU | — | — |

### The negative controls

`rstest --negative` perturbs the model or the expectation by an amount a real
defect would produce and asserts the relevant check rejects it:

1. **no tie-break** (`SetTieBreakForTest(false)`) — on a wholly flat frame, 240
   of 240 blocks return a non-zero vector; `--vectors` would reject them
2. **open-loop prediction** (`SetOpenLoopForTest(true)`, predict from the
   previous *source*) — the drift error is 1 code at every frame and never
   grows; `--drift` rejects it. This is the spec's headline negative control
   and it is exactly the distinction "closed-loop" names
3. **an unprimed detector** (`Onset::SetPrimedForTest(false)`) — fires on frame
   0 as well as at the hit, and drops the I-frame at 4 as well as 16; `--onset`
   rejects it
4. **vectors one pixel out**, judged by `--mosh`'s block copy — 160,228 of
   172,800 samples differ at 320×180 once the reference is a real picture
5. **Q 0.3 judged as lossless** — 119,937 samples differ, worst 14 codes
6. **two histories at a P-frame** — 158,906 samples differ; the source-alone
   claim is not vacuous
7. **a shift of (3, −2) judged as (4, −2)** — 180 of 180 interior blocks "wrong"
8. **no repeat guard** (`SetRepeatGuardForTest(false)`, v0.1.1: every draw a new
   frame, as before) drawn three times an instant — 36 of 36 frames differ, worst
   115 codes, and the I-frames move; `--repeats` rejects it

All eight reject. If one stops rejecting, the check it belongs to has gone soft.
`--glstate`, `--construct` and `--alpha` have none of their own: they were each
run against v0.1.0's code, where they fail (the numbers in the table).

### One thing checked by breaking the plugin

A check that runs a *copy* of the code proves nothing about what ships. One
character of the shipped predict shader — `ivec2 base = p + whole;` to
`p - whole` — was changed, confirmed present in the harness binary with
`strings`, and run: **`--mosh` fails in all six cases**, 2,243,063 of 2,592,000
samples differing. `--lossless`, `--vectors` and `--gop` pass under the same
mutation, and correctly: a residual at Q 0 corrects any prediction whatever,
the vectors never touch the predict pass, and an I-frame has no prediction
under it. That is the shape of a good mutation: one check names the term it
depends on and the others do not. Reverted; nothing left behind.

### What the audit changed

- **`--vectors` had the sign backwards** (see the decision) and, once fixed,
  found the coarse search unreliable on odd shifts. Both of those were in the
  plugin's favour and the harness's disfavour, and the second one was a real
  weakness the 2× coarse window fixed.
- **`--gop` found the I-frames a frame late.** The counter now starts at 1.
- **`--mosh` was vacuous** under the first version's gain-scaled I-frames; the
  negative control found it, I-frames now reconstruct at unity, and the check
  asserts its reference is a picture.
- **`--resize` was black** for the same reason and became the second witness.
- **The scene-cut threshold** sat exactly on the default (11.31 codes/pixel
  against a measured 11.3) in one mosh case; the checks that depend on the
  detector now state their threshold rather than inherit a default.
- **A check that ran under the wrong file** — the reverted-by-`git checkout`
  episode — produced a linker error, not a wrong pass, which is the good
  outcome of that mistake.

### What this audit does NOT cover

- **Nothing here has run on a GPU-less rasteriser.** The CI workflow is written
  and will do exactly that; there is no repo for it to run in yet. The argument
  above is that none of these checks *can* depend on the rasteriser; it is an
  argument, not a measurement, and the first CI run is what turns it into one.
  `--transform` is the exception and needs no GL at all.
- **Nothing here has run on Intel.** `lipo` says both slices are there; only
  arm64 has executed.
- **The DCT bound assumes correctly-rounded add and multiply.** GLSL 4.10 §4.5.1
  requires it; a driver that does not honour it would show up as a `--lossless`
  failure, which is the right place.

---

## What is genuinely verified, and what is assumed

**Verified, by measurement, on this machine (Apple M4 Max, macOS 26.4,
`4.1 Metal - 90.5`), `tools/verify.sh` on 2026-09-23:**

- **296 assertions**, all passing, across nine check suites; the headline numbers
  are in the table above and the script prints them on every run. v0.1.1's run
  (2026-11-29): **325** across thirteen suites (`--repeats`, `--glstate`,
  `--construct` and `--alpha` added), 8 of 8 negatives rejected, and **283** more
  in the `repeat 3` step, with the rest of `tools/verify.sh` passing.
- **YCoCg-R is reversible for all 16,777,216 RGB triples**, and the DCT round
  trip's observed error (0.0002 codes) sits inside its derived bound (0.2546).
- **The motion search is exact where it can be**: 0 of 29,961 interior blocks
  wrong across 63 cases at two rasters, three block sizes and seven shifts;
  every flat block (0, 0); a shift one past the range never found.
- **Q 0 is lossless, bitwise**: 0 of 49,766,400 samples.
- **The mosh is a block copy, bitwise**: 0 of 2,592,000 samples across six
  cases, and the negative control shows the comparison sees one pixel.
- **I-frames land where the GOP says and are functions of the source alone**,
  bitwise, at two rasters; Drop I, Refresh and the scene-cut detector do what
  their names say.
- **Closed-loop drift is exactly n codes at frame n for 31 frames**, and open
  loop is not.
- **A resize restarts with an I-frame and never shows a cleared reference.**
- **The primed detector fires once, at the hit**, and the I-frame after it is
  the one dropped.
- **No dead controls.** All **14** sweepable controls measurably change the
  picture (`tools/sweep.py`); Refresh and Audio are proven by `--gop` and
  `--onset` instead, and the sweep says so.
- **24 shaders compile** through glslc, including the motion pair in all six
  block/pad variants.
- **The build is universal and exports `plugMain`** — `lipo` reports
  `x86_64 arm64`, `nm -gU` finds `_plugMain`; the plist names the binary; the
  release job's `codesign` succeeds on a copy.
- **It registers, instantiates and renders 120 frames in a real FFGL host** —
  `oxbow selftest`, which also confirms `SW Residual`, `RS01`, effect.
- **The render cost** (`rstest --bench --frames 60`, after a 20-frame warm-up,
  `glFinish` on both sides, moving content so the search has work):

  | | ms/frame, defaults | without the readback | % of a 60 fps frame |
  | --- | --- | --- | --- |
  | 1280×720 | 5.1 | 3.7 | 31% |
  | 1920×1080 | 6.1 | 5.0 | 36% |
  | 3840×2160 | 14.0 | 13.2 | 84% |

  Defaults are 16-pixel blocks, ±16 search, three pyramid levels, half-pel off;
  half-pel on adds about 0.3 ms at 1080p and 1 ms at 4K. The most expensive
  setting — 8-pixel blocks at ±32, which is sixteen 9×9 chunk passes at the
  coarsest level — runs at about 50 ms a frame at *every* raster, which says
  the cost there is per pass, not per pixel, and is an open question below.
  Motion search is the whole cost: the DCT and the composite together are under
  half a millisecond at 720p and about 4 ms at 4K. Under `--bench --repeat 3`
  (v0.1.1), 4K costs 15.3 ms an instant: one coded frame and two composites,
  where v0.1.0 coded all three for 49.6.
- **Added for v0.1.1, on macOS:** loaded in Arena 7.29, and every one of the six
  Arena presets is listed and recalls exactly through the REST API
  (`arena_presets.py check`). Each was drawn there as a still on a test picture
  (`arena_presets.py shots`); none was checked moving, and a still has no motion
  or cut for a mosh to show.

**Assumed, or not yet done:**

- **v0.1.1 in Resolume on macOS: only the presets.** The repeat guard,
  `HostGLState`, the alpha clamp and the quiet constructor are proven by the
  harness against what Arena 7.29 does, not watched in Arena. v0.1.1 on Windows:
  loads, registers and renders in Arena 7.27.1 on win-lab (Mesa llvmpipe) with every control as declared, and all 6 presets are listed and recall exactly; its one failed check, Block Size, is the gate's still picture (no motion for the blocks to follow, as with Search Range).
- **v0.1.0 was never loaded into Resolume on macOS.** On Windows, v0.1.0's CI build passed
  the fleet Arena gate 8 of 9 in Arena 7.27.1 on llvmpipe (2026-09-23): it loads,
  registers as `SW Residual` / `RS01` / effect, all 22 host controls match the
  declaration, it renders and the log is clean. The ninth, controls, read Search
  Range, Half Pel, Scene Cut, Scene Threshold and Drop I dead: the gate holds a
  still picture, and a motion search and a scene-cut detector have nothing to
  find in one. `tools/sweep.py` feeds moving pictures and cuts and proves them
  live. Everything else here was compiled, rendered and measured offline against
  the real plugin class in a headless CGL context, plus one load in the fleet's
  own `oxbow` host. How the parameters *present* on macOS — four groups, two
  dropdowns, three integer sliders, a button and an audio picker — is untested, and so is what Resolume does with
  an FFT buffer parameter on a plugin that also declares `SetTimeSupported`.
- **Never run on Intel.** CI runs all fourteen ctest entries (the thirteen
  check suites and `repeat3`) and the sweep on GitHub's GPU-less macOS runner,
  on Apple's software rasteriser, and they pass there (2026-11-30, 5db472b);
  the plugin also rendered on llvmpipe in the Arena gate. The rasteriser draws
  on one core, so one entry at a time took about 46 minutes on the 2026-11-29
  runner and hit the step's 40-minute cap inside `repeat3` with nothing
  failed. CI now runs them with `ctest --parallel` at the core count, `repeat3`
  first (a COST in CMakeLists): 27 minutes, `repeat3` 1,624 s of it, each
  entry 1.4 to 2.1 times slower than alone. `repeat3` costs what the seven
  codec checks cost at one draw, because a repeated draw is the repeat guard's
  composite and nothing else (on this Mac's software renderer: 271 s at three
  draws, 291 s at one).
- **Resolume's 64 spectrum bins have never been measured.** The onset detector
  sums positive flux over all of them, so it does not depend on which bin is
  which — but its floor and margin were tuned on a synthetic spectrum and will
  need a session in Arena to judge.
- **The scene-cut threshold's default (11.3 codes/pixel) is a guess** informed
  by synthetic textures that leave 11–17 after motion compensation across an
  unrelated cut. Real footage has more contrast and will probably want it
  lower; the control is there.
- **The 2× coarse window is judged on synthetic textures.** On real footage a
  hierarchical search is a heuristic and can still pick a wrong local minimum;
  that is a property of every encoder, and a datamosh does not mind.
- **No 4:2:0, no Preset control, no OFX.** See the decisions above. The six
  presets are Resolume's menu only; no other host sees them. The browser demo's
  CPU half is a hand port that only a reader checks.

---

## Open design questions

- **Why does the 8-block ±32 search cost ~50 ms at every raster?** Sixteen chunk
  passes plus sixteen selects at the coarsest level, and the time does not
  scale with pixels. Either per-pass overhead in Apple's GL is around 1.5 ms
  for these viewport sizes or something in the chunk merge is serialising. A
  fourth pyramid level for 8-pixel blocks (a 2×2 cell with a 4-pad, or a fixed
  4×4 coarse cell on a different grid) would cut the chunk count to one; it
  was not tried.
- **Is the remaining ~2.5 ms per level at 720p real work?** 90,000 threads × 256
  taps × 2 integer fetches per level. That is ~18 G fetches/s, well under what
  the GPU can do; the clamp per fetch and the `usampler2D` path are suspects,
  and an R8 unorm pyramid read with `texelFetch` (still exact: `k/255` rounds
  back to `k`) is the experiment to run.
- **Chroma at 4:2:0.** The look wants it; losslessness at Q 0 would then have
  to be stated as "luma lossless, chroma to the upsampler" or Q 0 would have to
  bypass the subsampling.
- **Should the scene-cut detector see held frames?** It cannot without a fresh
  SAD, which is a fresh search. A cheap zero-vector SAD on held frames would
  answer it at a fraction of the cost.
- **A Preset control.** "Classic mosh", "Bloom", "Blocks" would be three rows in
  a table, and they bring the whole host-echo mechanism with them (tinsel's
  AGENTS.md). v0.1.1 sidestepped it: its six presets are Resolume's own menu,
  plain control values with no control of ours to echo. A Preset control would
  only be worth it for other hosts.

---

## Arena-native presets (v0.1.1)

Six presets in Resolume's own preset menu, written by the fleet kit
(`~/Projects/infrastructure/stoatworks-backend/resolume-presets/`): Classic
Mosh, Bloom, Slow Heal, Crushed, Melt and Mosh on the Beat. There is no Preset
control, so every one is Arena-only and none sets a control of ours to echo.
Ledger key `RS01`.

- **`presets/arena.json` is written by hand.** Each preset names only what it
  changes; `build` gives every other control outside `keep` its default, so a
  preset is the whole look, not a delta on whatever was there. Values are host
  units: 0..1 for the standard sliders (Residual Gain 0.05 is a gain of 0.1,
  Vector Scale 0.375 is 1.5×, Q 0.85 a step of about 223, Scene Threshold 0.4
  is 8.0 codes), the real count for the integers (GOP, Vector Hold), and
  choices by option NAME (`"Drop I": "All"`, `"Block Size": "32"`), looked up
  in `presets/arena-schema.json`, never by position.
- **Then `python3 ~/Projects/infrastructure/stoatworks-backend/resolume-presets/arena_presets.py build <worktree>`**
  writes `presets/arena/Video Effects/SW Residual/*.xml`, which
  `cmake/ArenaPresets.cmake` (`arena_presets_embed(residual_core … RS01)` in
  CMakeLists.txt) compiles in. Commit both the JSON and the XML: the plugin's
  build needs nothing but CMake. verify.sh's "Arena presets" step runs
  `build . --check` and fails on stale XML; it skips loudly when the kit is
  missing (`ARENA_PRESETS_KIT` overrides the path).
- **`keep` (no preset touches them):** Search Range (a cost as much as a look),
  Audio (what is routed in), Show Vectors (a diagnostic overlay), Mix, and
  Arena's Opacity. Refresh is an event and the About block is text and
  buttons: never carried.
- **Mosh on the Beat needs Audio routed**, and Audio is kept, so the preset
  cannot route it; the guide says so. None of the six uses Drop I = Next,
  which arms on selection and would spend itself on whatever I-frame came
  first after the recall.
- **Names are file names.** Arena lists a preset by its file name and drops
  commas from it; `build` refuses one.
- **Against a running Arena:** `harvest` rewrites `presets/arena-schema.json`
  (redo it when a control changes); `check` and `shots` need Arena restarted
  on the new build, because it reads the preset folder once, at startup.
- **The install:** the constructor calls `installBundled` once per process,
  only inside Arena or Avenue. It replaces only a preset it wrote and the user
  hasn't edited, and never deletes one, so a renamed or dropped preset stays
  on users' disks: keep the names stable. `STOATWORKS_ARENA_PRESETS=off` stops
  it. `source/ArenaPresets.{h,cpp}` and `cmake/ArenaPresets.cmake` are vendored
  by the kit's `sync.sh`: fix the master, never here.
- In Arena 7.29 on macOS all six were listed and recalled exactly
  (`arena_presets.py check`) and drawn as stills on a test picture
  (`arena_presets.py shots`), never watched moving. A still says almost nothing
  about a codec: no motion, no cut. v0.1.1 on Windows: loads, registers and renders in Arena 7.27.1 on win-lab (Mesa llvmpipe) with every control as declared, and all 6 presets are listed and recall exactly; its one failed check, Block Size, is the gate's still picture (no motion for the blocks to follow, as with Search Range).

---

## Siblings

`Diag` is tinsel's, by way of photofinish. The harness rig, the sweep and
`verify.sh` are photofinish's shape. The onset detector is macroblock's design.
`PassBuffer` was deliberately not copied — see `Buffer.h`. The block-grid
identity across pyramid levels (`ceil( ceil( W / 2^l ) / ( B / 2^l ) ) ==
ceil( W / B )`) is what lets one vector texture shape serve every level, and
is the closest thing here to macroblock's "the lattice must partition the
axis". Cross-cutting fleet knowledge lives in
[fleet-notes](https://github.com/stoatworks-labs/fleet-notes).

## The browser demo, 2026-09-24

- **The whole codec runs in the page.** Every pass, every frame, from the plugin's
  own GLSL: copy, luma, the four-level luma pyramid, the chunked SAD and select
  at every level with the half-pel refinement, the SAD sum and its synchronous
  readback, predict, the four DCT passes and the composite — twenty-three programs,
  six motion variants each of SAD and select among them. Integer textures work in WebGL2
  exactly as the plugin uses them (RGBA8UI, R8UI, RGBA32I, R32I, R32UI, all
  renderable), so nothing had to be approximated. The CPU half — `decideIntra`, the
  Drop I latch, Vector Hold, the chunk/ping-pong schedule, the conversions — is a
  port that only a reader checks.
- **Two sampler bindings differ, and no pixel can.** The plugin binds something to
  every sampler on every pass, and twice that something is the pass's own render
  target: `Coarse` at the coarsest level of a 32-pixel block (`vectors[min(l+1,3)]`
  is `vectors[3]`, which is the target), and `Previous` on the first chunk of a
  half-pel level-0 search (the target is the scratch buffer, and so is the
  fallback). Desktop GL tolerates a feedback loop the shader never samples; WebGL2
  rejects the draw with INVALID_OPERATION and the frame silently loses a pass. The
  page binds a 1×1 RGBA32I dummy in exactly those cases (`safe()` in plugin.js).
  Both are behind `HasCoarse == 0` / `HasPrevious == 0`, so the shader never reads
  it. Checked headless at Block Size 32 with Half Pel on: no WebGL warnings.
- **The page makes its own cuts.** A datamosh is what a decoder does at a cut, and
  none of the kit's generated clips cut. So by default the page swaps the input for
  colour bars every other three seconds — its own switch, disclosed in the banner,
  the disclosure and the transport, and off under Cuts = "Only when you change the
  clip". The alternative, inventing a cut inside a generated clip, would have been
  the same intervention hidden inside the source.
- **Drop I lists On Onset, and nothing arms it.** The plugin declares it, so the
  page does; the audio side is absent and the option behaves as Off.
- **Refresh is a toggle the renderer releases; Search Range, GOP and Vector Hold
  are sliders** over their integer ranges.
- **The readout line under the picture is the page's**: frame type, mean SAD,
  counts of I-frames, dropped I-frames and detected scene cuts. It reads the port's
  own decisions and draws nothing into the picture.
- Verified 2026-09-24 in headless Chrome (Metal): renders, no console errors and no
  WebGL warnings at Block Size 16 and 32, Half Pel on and off; with Drop I All and
  Residual Gain 0 the mosh holds the old picture across the cut, and moving Mix or
  Show Vectors with the transport paused changes the picture.
- **v0.1.1:** the composite's alpha clamp is in the shader text, so
  `demo/plugin.js` carries it verbatim and `check_shaders.py` holds it there. The
  page has no repeat guard, and not the Arena presets (they are Resolume's menu,
  not a control).
