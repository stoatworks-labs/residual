# Residual user guide

Residual is datamosh for [Resolume](https://resolume.com) Arena and Avenue, built as a working
video codec in an FFGL effect. It runs the clip through a small encoder and decoder of its own (a
block-matching motion search, a prediction from the decoder's own last frame, a quantised 8×8 DCT
residual and a GOP) and gives you controls that break one stage of that loop at a time.

So it doesn't paint a glitch over the clip. Every datamosh look is one of those breaks, which
means the thing goes wrong properly.

![Sixteen frames after a hard cut with Drop I on All and Residual Gain at zero: the old scene's texture and its yellow disc, block-copied along by the new scene's motion vectors](hero.png)

*The repo's demo card through the plugin, rendered by the offline harness rather than captured
from Resolume. The card cut to a different scene sixteen frames earlier. With the I-frame dropped
and nothing added back, the decoder's been moving the old picture along the new picture's
motion ever since.*

> **Before you rely on this:** this is **v0.1.1**, and still early days. The codec is measured
> rather than asserted, by a harness that drives the real plugin class, and most of the claims are
> bitwise: with the I-frame dropped and the residual at zero, the decoded frame after a hard cut
> **is** the previous decoded frame block-copied by the vectors the search found, with 0 of 2,592,000
> samples differing across six cases at two resolutions; at Q 0 the codec is lossless, 0 of
> 49,766,400 samples differing; a picture moved by (dx, dy) returns exactly (dx, dy) from every
> one of 29,961 interior blocks; closed-loop drift grows by exactly one code value a frame for 31
> frames; and eight faults put in on purpose are shown to make those checks fail. Every frame
> drawn three times, as Resolume draws it, gives the same pictures as drawn once. All 14
> controls that act on the picture are shown to change it. In Resolume on macOS, v0.1.1 has only
> had its presets checked: in Arena 7.29 all six are listed and each recalls exactly through
> Arena's REST API, and each was drawn there as a still on a test picture, never watched moving.
> Beyond that, the one host it's run in is the fleet's own test host, `oxbow`, for 120 frames.
> On Windows, a build of v0.1.0 loads, registers and renders in Resolume Arena 7.27.1, with every control matching what the plugin declares, on software rendering, so that says nothing about a GPU. Five controls that need motion or a scene cut to act on (Search Range, Half Pel, Scene Cut, Scene Threshold and Drop I) couldn't be shown moving there on a still picture.
> v0.1.1 on Windows: loads, registers and renders in Arena 7.27.1 on win-lab (Mesa llvmpipe) with every control as declared, and all 6 presets are listed and recall exactly; its one failed check, Block Size, is the gate's still picture (no motion for the blocks to follow, as with Search Range).
> Try it on a spare layer before you put it in a show.
>
> This codebase was created with AI assistance, directed and reviewed by a human author.

---

## Installing

Every download has one effect in it, **SW Residual**. Drop it into Resolume's effects folder and
restart Resolume:

```
macOS    ~/Documents/Resolume Arena/Extra Effects/
Windows  %USERPROFILE%\Documents\Resolume Arena\Extra Effects\
```

Avenue uses the same layout under its own folder name. The effect then turns up in the effects
browser as **SW Residual**.

The macOS download is a universal build (Apple silicon and Intel), as a `.dmg` or a `.zip`. It's
**Developer ID-signed and notarised**, so the bundle just loads. The
Windows download is an x64 installer or a `.zip`. It isn't code-signed, so the installer trips
SmartScreen once: **More info** → **Run anyway**.

---

## A decoder doing its job with the wrong information

A compressed video is mostly not pictures. Every so often there's an **I-frame**, a whole
picture coded on its own. Every frame in between is a **P-frame**: a set of motion vectors that
say "this block of the picture came from over there in the last frame", and a **residual**, the
small correction for whatever the vectors got wrong. A decoder rebuilds each P-frame by moving
blocks of *the last frame it decoded* and adding the correction.

Datamosh is what happens when one of those terms goes missing. Nothing in the decoder is broken.
It does what it always does, just with the wrong information:

- **No I-frame at a cut.** The decoder never gets the new scene's picture, so it carries on
  moving blocks of the *old* picture around, with the *new* scene's motion. That's the
  classic mosh.
- **No residual.** Nothing ever corrects the prediction, so whatever's on screen just flows
  wherever the vectors say.
- **The same vectors again and again.** The pixels keep travelling the way they were going.
  That's the bloom.

Residual is that decoder, with the encoder in front of it, and the controls are the codec's own
controls with one of them set to a value no encoder in its right mind would choose. **The motion
always comes from the clip** (the encoder searches your clip's frames against each other) and
it's always applied to **the decoder's picture**. That split is what makes the effect.

---

## Start here

Put SW Residual **on a layer** (not on a clip) with something moving in it, and leave every control
alone. The defaults are an honest codec at a moderate quantiser: 16-pixel blocks, a ±16 pixel
search, an I-frame every 30 frames and at every scene cut, and the residual added back in full.
It looks like the clip, very slightly compressed. **Nothing moshes until you break something.**

Why the layer? An effect on a clip belongs to that clip, so the next clip you trigger arrives
with its own copy of the effect and nothing for it to predict from. On the layer, the effect sees
the cut.

Then, in this order:

1. **Drop I → All, Residual Gain → 0.** Now trigger a different clip on the layer. The old
   picture stays on screen and starts moving with the new clip's motion.
2. **Refresh.** One clean I-frame, right now, whatever Drop I says. It's the clean-up button.
   Press it, cut again, and the mosh starts over from the new picture.
3. **Vector Hold → 30, Vector Scale up.** The bloom: one frame's motion applied again and again,
   and stretched.
4. **Put Residual Gain back to 0.5, then raise Q.** A working codec again, but a coarse one:
   blocks, and a picture that slowly loses itself between I-frames.

![A zooming fractal on the left; on the right the same frame through the plugin, fifty frames after a cut from colour bars under Drop I = All and Residual Gain 0: the bars smeared outward along the zoom](cut.png)

*Left, the source fifty frames after a hard cut from colour bars to a zooming fractal. Right, the
same frame through the plugin with Drop I on All and Residual Gain at zero from just before the
cut. The decoder never saw the fractal; it's been moving the colour bars along the fractal's
zoom ever since. Rendered through the harness's `--pipe` mode from ffmpeg's own test sources
rather than captured from Resolume.*

---

## Time is counted in frames

A frame here is **one rendered frame of your composition**. The GOP, Vector Hold and the onset
detector all count frames and never read a clock, the way a codec does. So a GOP of 30 is half a
second at 60 fps and a whole second at 30 fps, and a Vector Hold of 30 lasts twice as long at
30 fps as at 60.

The codec keeps state from one frame to the next (the last decoded picture is the next frame's
reference), and every new frame of the composition moves it on one step.

Resolume draws each frame more than once, for its preview, its output and its thumbnails, all
at the same time. Before v0.1.1 every one of those draws coded a new frame: the GOP, Vector Hold,
Drop I's latch and the onset detector ran two or three times as fast, a held vector field moved
the picture that many times a frame, and the preview and the output disagreed. From v0.1.1 only
the first draw of a frame codes anything. The others show the frame already decoded, so the
counts above are your composition's frames again, and the preview and the output agree. Mix and
Show Vectors still act at once on every draw; Refresh, a new Drop I choice and the audio wait
for the next frame.

---

## The Encoder group

The codec as an encoder would build it. These decide what the motion is and when a clean picture
arrives.

**Block Size:** 8, 16 or 32 pixels; 16 by default. The size of the blocks the motion search
moves. The residual is always coded in 8×8 blocks whatever this says, as in every codec from
MPEG-1 to H.264. Smaller blocks follow motion more finely and cost more: 8-pixel blocks at a wide
search are the most expensive thing the plugin can do (see Performance). Larger blocks move the
picture in bigger slabs.

**Search Range:** ±1 to ±32 pixels; 16 by default. The furthest a block can be found to have
moved in one frame. The search is hierarchical: it looks across the whole range on a small copy of
the picture and refines on each larger copy, so a wide range is cheaper than it sounds. Motion
faster than the range isn't found; the block takes the best match within it instead, which under
a mosh is just a different wrong answer.

**Half Pel:** off by default. Refines every vector to half a pixel, the way MPEG codecs do.
A half-pixel copy is the rounded average of two or four neighbouring pixels, so a mosh carried
for many frames under Half Pel softens as it travels.

**GOP:** 1 to 250 frames; 30 by default. An I-frame every this many frames. GOP 1 makes every
frame an I-frame, which is a codec with no prediction in it and nothing to mosh (unless Drop I
drops them). A long GOP lets
drift build up between clean pictures.

**Scene Cut:** on by default. Inserts an I-frame where the picture changes more than motion can
explain, as encoders do. This is the I-frame the classic mosh drops: with Scene Cut on and Drop I
on Off, a cut to a different clip is clean.

**Scene Threshold:** how different a frame has to be, *after* the motion has been accounted
for, to count as a cut: 2 to 64 code values per pixel of luma, on a logarithmic slider. The
default, halfway, is 11.3. Lower it to catch softer cuts; raise it if ordinary fast motion is
triggering I-frames. The default was judged on synthetic pictures, and real footage may want it
lower.

The cut detector only judges frames whose motion was freshly searched. While Vector Hold is
reusing old vectors it has nothing current to judge by, so a cut that lands during a hold isn't
seen.

---

## The Residual group

What's added back to the prediction: the correction.

**Q:** the quantiser for luma. **0 is a true bypass**: the correction isn't even rounded and
the codec is lossless. Above zero, the quantiser step runs from 2 to 512, doubling every eighth
of the slider; the default, 0.3, is a step of about 10.6. Higher Q throws more of each correction
away: flat 8×8 blocks, colour banding, and a closed loop that slowly loses the picture between
I-frames and snaps back at each one.

**Residual Gain:** what the correction is multiplied by before it's added back, 0 to 2. **Half
way is exactly 1.0**, the honest setting and the default. At 0 nothing ever corrects the
prediction and the picture is pure motion. In between, each P-frame fixes only part of what the
prediction got wrong: at 0.25 on the slider (a gain of 0.5) whatever the vectors miss halves
every frame, so a mosh heals over a handful of frames instead of snapping clean. Above half way
it over-corrects (what was wrong comes out wrong the other way), and at the top the error flips
sign every frame and never shrinks, which reads as shimmer on every moving edge.

**I-frames always reconstruct at full strength whatever Residual Gain says**, so Refresh and an
arriving I-frame always give you a picture, even at gain 0.

**Chroma Q:** the same quantiser for the colour-difference channels (the codec works in Y, Co,
Cg, a reversible integer form of luma and two colour differences); 0.4 by default, a step of
about 18.4. Raise it on its own for colour that smears and blocks while the detail holds. The
colour is coded at full resolution, not the quarter resolution most codecs use, so the
chroma-block look of a real H.264 mosh isn't here yet.

---

## The Mosh group

The breaks.

**Drop I:** which I-frames the decoder never receives.

| Drop I | What it does |
| --- | --- |
| **Off** | The default. Every I-frame arrives. |
| **Next** | The next I-frame that would have arrived — from the GOP or a scene cut — is dropped, once. Choosing Next arms it; it is spent when it drops one. Choose it again to re-arm. |
| **All** | No I-frame from the GOP or a scene cut ever arrives. The classic mosh, held for as long as you like. |
| **On Onset** | Every audio onset on the Audio input arms the same one-shot latch as Next. A hit just before a cut moshes the cut. |

Three pictures are never dropped: the very first frame, the frame after the composition changes
resolution (there's nothing left to predict from), and a Refresh. A dropped I-frame still ends
its GOP (the encoder made it, the decoder just never saw it), so the next one comes a GOP later,
as in the real thing.

For a mosh on a particular cut, **All** is the dependable choice. **Next** drops the *next*
I-frame, and if the GOP delivers one before your cut, that's the one it spends.

**Vector Hold:** 1 to 60 frames; 1 by default. One frame's motion vectors are reused for this
many frames before the next search. At 1 the vectors are fresh every frame. Held higher under
Drop I All and Residual Gain 0, the picture keeps flowing in the direction it was going: the
bloom. The motion search is skipped on held frames, so a hold is cheaper too.

![Sixty frames in, with Vector Hold at 30 and Vector Scale at 2: the disc drawn out into a long bloom to the left](bloom.png)

*Vector Hold at 30 frames and Vector Scale at 2×, on the demo card, through the harness. The
estimator found the disc moving once; the decoder's been applying that motion, doubled, ever
since.*

**Vector Scale:** what every vector is multiplied by before the blocks are moved, 0 to 4×. **A
quarter of the way along is exactly 1.0**, the default. Above it everything travels further than
it did in the clip; at 0 nothing moves at all and the decoder just holds the old picture where it
is. The scaled vector is rounded to the nearest half pixel, so a scaled vector can land between
pixels and average them even with Half Pel off. It can't reverse the motion.

**Refresh:** a button. The next frame is an I-frame, whatever Drop I says, reconstructed in full
even at Residual Gain 0. Use it to clean up a mosh, or to reset the reference just before a cut
so the mosh starts from exactly the picture you want.

**Audio:** Resolume's audio-source picker, for Drop I = On Onset and nothing else. The plugin
reads the spectrum Resolume sends every frame (it asks for 64 bands) and looks for onsets: a sudden rise across
the spectrum, judged against a running average of about the last second at 60 fps. A steady loud
signal isn't an onset; a hit on top of it is. After an onset, another can't fire until five
frames later. The detector is primed with the first spectrum it ever sees, so loading the
effect isn't a hit, and it never resets, so retriggering a clip isn't a hit either. Its
thresholds were tuned on a synthetic spectrum and haven't been judged against real music in
Arena.

---

## The View group

**Show Vectors:** off by default. Draws the motion over the picture: a white dot at the centre
of every block and a green line from it along the block's vector, drawn at Vector Scale. A vector
points to **where the block came from**, which is the codec convention, so the lines point
against the motion you see on screen. Held vectors are drawn as held. The overlay is drawn on the
output whatever Mix says.

**Mix:** the decoded picture against the untouched clip; 1 by default. Zero is the clip as it
arrived. The codec keeps running underneath whatever Mix says, so bringing Mix back up shows the
mosh as it's been all along rather than a fresh start. Alpha isn't coded: the output carries the
clip's own alpha at every setting. From v0.1.1 no colour is let past that alpha, so on a keyed
clip the old picture a mosh carries into the transparent part stays transparent. Before, it came
through as colour added to the layers beneath. Opaque clips come out exactly as before.

---

## Presets in Resolume's preset menu

From v0.1.1, Resolume's own preset menu, the dropdown at the top of the effect's panel, has six
for SW Residual. The plugin has no Preset control, so all six are Arena-only:

- **Classic Mosh**: **Drop I** on All and **Residual Gain** at 0, the rest at the defaults. At a
  cut the old picture carries on, moved by the new clip's motion.
- **Bloom**: Classic Mosh with **Vector Hold** at 30 frames and **Vector Scale** at 2×. One
  frame's motion, doubled, applied again and again: the bloom in the picture above.
- **Slow Heal**: Drop I on All with Residual Gain just above zero (0.05 on the slider, a gain of
  0.1). The mosh takes hold at a cut and then heals a little every frame instead of snapping
  clean.
- **Crushed**: an honest codec (Drop I Off, a gain of 1.0) at a brutal quantiser: **Q** 0.85
  and **Chroma Q** 0.9 (steps of about 223 and 294), 32-pixel blocks and a **GOP** of 120. Big
  flat blocks, banded colour, and a picture that drifts away between I-frames and snaps back at
  each one.
- **Melt**: Classic Mosh with **Half Pel** on, Vector Hold at 8 and Vector Scale at 1.5×. Every
  half-pixel copy averages its neighbours, so the carried picture softens as it travels.
- **Mosh on the Beat**: Drop I on On Onset, Residual Gain 0.1 on the slider (a gain of 0.2), a
  GOP of 60 and **Scene Threshold** at 8 code values a pixel (the default is 11.3), so softer
  cuts count. A hit arms a drop, the next I-frame after it never arrives, and the small gain
  heals the mosh over the following frames. Pick a source in **Audio** first: the preset leaves
  it alone.

Each one puts every control it doesn't name back to its default, apart from the five it leaves
alone (below). The moshes show best at a cut, so put the effect on the layer and trigger another
clip (see Start here).

There's nothing to install. The first time Arena or Avenue loads Residual, it writes them into
`Documents/Resolume Arena/Presets/Video Effects/SW Residual/` (Avenue's own folders in Avenue)
before Resolume reads that folder, so they're there on the first launch. Loaded anywhere but
Resolume, it writes nothing.

No preset touches **Search Range**, **Audio**, **Show Vectors**, **Mix** or Resolume's own
Opacity: how wide the search is (a cost as much as a look), what's routed in, whether the overlay
is showing and how you're mixing it. **Refresh** is a button and isn't stored.

Residual only replaces a preset it wrote and you haven't changed: edit one and yours stays,
delete one and it stays gone. Delete the `SW Residual` folder to get them all back, or set the
environment variable `STOATWORKS_ARENA_PRESETS=off` to stop it writing anything.

---

## How it works

Once a frame:

1. **Copy** the clip's frame exactly into an 8-bit integer texture and take the codec's own luma
   from it, then build a small pyramid of half-size copies.
2. **Search.** Unless Vector Hold is reusing old vectors, find, for every block, where in the
   clip's *previous* frame it came from: across the whole range on the smallest copy, then
   refining on each larger one, keeping the offset whose sum of absolute differences is lowest.
   Ties go to the shorter vector, so a flat area moves by exactly nothing. Half Pel refines to
   half a pixel.
3. **Decide I or P** from the GOP, the scene-cut measure, Refresh and Drop I.
4. **Predict**: the decoder's own *last decoded frame*, block-copied by the vectors (scaled by
   Vector Scale).
5. **Correct**: the clip minus the prediction, in Y/Co/Cg, through an 8×8 DCT, quantised at Q and
   Chroma Q, back again, multiplied by Residual Gain and added to the prediction. On an I-frame
   there's no prediction and the whole picture is coded this way. The result is the decoded
   frame, and the next frame's reference.
6. **Composite** the decoded frame against the clip at Mix, with the vectors over it if asked.
   A repeated draw of the same frame does only this step.

Everything the decoder keeps is an integer, read back with no filtering, and the colour transform
is exactly reversible for every 8-bit colour. That's what lets Q 0 be lossless rather than
nearly so, and it's why the harness can say the mosh *is* a block copy rather than looks like
one.

---

## Performance

Measured by the offline harness on an M4 Max at the defaults (16-pixel blocks, ±16 search, Half
Pel off), with moving content so the search has work to do:

| | ms/frame | % of a 60 fps frame | GPU memory |
| --- | --- | --- | --- |
| 1280×720 | 5.1 | 31% | about 52 MB |
| 1920×1080 | 6.1 | 36% | about 117 MB |
| 3840×2160 | 14.0 | 84% | about 466 MB |

The memory column is worked out from the buffers the plugin allocates, not measured. About 1 ms
of each frame is one small read back from the GPU for the scene-cut decision, which makes the CPU
wait for the motion search to finish. Half Pel adds about 0.3 ms at 1080p and 1 ms at 4K.

**The motion search is the whole cost**, and it grows with the search. **8-pixel blocks with a
±32 search run at about 50 ms a frame at every resolution, which isn't a setting for a show.**
Held frames under Vector Hold skip the search.

Those are one draw a frame. Resolume draws each frame two or three times (see Time is counted in
frames), and from v0.1.1 only the first draw codes; the others only show the decoded picture
again. Measured by the harness at 4K with three draws a frame: 15.3 ms a frame, where v0.1.0
coded all three for 49.6 ms. Nothing was timed inside Resolume, and nothing was timed on
Windows.

---

## If it looks wrong

**Nothing seems to happen.** That's the default: an honest codec looks like the clip. Break
something (Drop I on All and Residual Gain at 0), then cut. Check Mix.

**A cut to another clip is clean even with Drop I on All.** The effect's on the clip rather
than the layer, so the new clip brought its own fresh copy of the effect. Move it to the layer.

**The mosh stops moving and just sits there.** The motion comes from the clip. On a still clip,
or a still moment, every vector is zero and the old picture holds still. Vector Scale at 0 does
the same.

**The mosh cleans itself up after a moment.** An I-frame arrived: Drop I is on Next and has spent
itself, or on Off. Or Residual Gain is above 0, and the correction is healing the picture a
little every frame, which is also a look.

**Drop I is on Next and the cut was clean anyway.** Next drops the *next* I-frame, and the GOP
delivered one before your cut. Choose Next again just before the cut, or use All.

**The picture snapped clean on its own, once.** The composition's resolution changed. The frame
after a resize is always an I-frame, because the reference picture no longer exists at the new
size.

**On Onset never drops anything.** Pick a source in Audio. The detector looks for a sudden rise,
so a sustained level doesn't fire. And the onset only arms the latch: a dropped I-frame needs an
I-frame to drop, from the GOP or a scene cut.

**Blocky, smeary colour when you didn't ask for it.** Q or Chroma Q is high.

**Frame rate drops.** Block Size 8 with a wide Search Range. Go to 16-pixel blocks or narrow the
search.

**The GOP or Vector Hold runs fast, or the preview and the output disagree.** From v0.1.1 they
shouldn't. Resolume draws each frame again for the preview, the output and its thumbnails, and
each of those used to code a frame of its own. A repeated draw now changes nothing. If you still
see it, it's a bug worth reporting, with the host and version.

**A moshed keyed clip shows colour where it should be see-through.** From v0.1.1 it shouldn't:
no colour is let past the clip's alpha. Before, the old picture a mosh carried into the
transparent part was added to the layers beneath.

**The effect does nothing at all.** A shader that won't compile looks just like that, and
the actual message is in the log:

```
macOS    ~/Library/Logs/residual/residual.YYYY-MM-DD.log
Windows  %LOCALAPPDATA%\residual\logs\residual.YYYY-MM-DD.log
```

It records the GL vendor and version at load, which shader failed if one did, every resize, and
at frame 60 the host's clock, how many draws so far were repeats, the block grid and the
scene-cut measure. From v0.1.1 it also says when it wrote or updated presets in Resolume's
folder. The folder and the file are made with the first line logged, and on macOS a quote in
your home folder's name no longer stops the log being written.

Before v0.1.1, a host that left some of its own graphics state set when it called the effect
could also make it do nothing, or turn every frame to garbage: blending left on spoiled the
codec's coding, and a bound pixel buffer made every frame fail. From v0.1.1 Residual sets that
state aside while it codes and hands it all back as it found it.

---

## Known limits

- **In Resolume on macOS only the presets have been checked**: in Arena 7.29 all six are listed,
  recalled exactly and drawn as stills through its REST API. Nobody has driven the controls by
  hand in a host or watched it moving there, so how the four groups, the dropdowns, the button
  and the audio picker present in the inspector is untested, and v0.1.1's fixes are proven by
  the harness, not in Resolume. v0.1.1 on Windows: loads, registers and renders in Arena 7.27.1 on win-lab (Mesa llvmpipe) with every control as declared, and all 6 presets are listed and recall exactly; its one failed check, Block Size, is the gate's still picture (no motion for the blocks to follow, as with Search Range).
- **Colour is coded at full resolution**, not the 4:2:0 real codecs use, so the chroma-block look
  of an H.264 mosh isn't here yet.
- **No B-frames, no deblocking filter, no rate control**, on purpose: a mosh doesn't need
  them.
- **The scene-cut threshold's default and the onset detector's thresholds were tuned on synthetic
  material.** Real footage and real music may want the threshold lower.
- **The cut detector is blind during a Vector Hold.**
- **Alpha isn't coded.** The output carries the clip's alpha, and from v0.1.1 no colour past it.
- **8-pixel blocks with a wide search are expensive**: about 50 ms a frame.
- **Never run on Intel**, although the macOS build contains an Intel slice. Without a GPU it's
  run only in automated checks and the Windows check above, never for a show.
- **No Preset control**: the six presets live in Resolume's own menu (see Presets in Resolume's
  preset menu), so other hosts don't get them. No OpenFX version.
- **There's a browser demo** at [residual-demo.stoatworks-labs.com](https://residual-demo.stoatworks-labs.com).
  It's a port to a web page, not the plugin: the shaders run in WebGL2 and any CPU
  half is rewritten in JavaScript. The page lists what it doesn't reproduce.

---

## About

The last group, **About**, has the plugin's name, version, licence and maker, and buttons
that open this user guide, the project page, the source on GitHub and the support page in your
browser.

## Reporting something

[github.com/stoatworks-labs/residual/issues](https://github.com/stoatworks-labs/residual/issues).
A screenshot, the Drop I, Residual Gain, Block Size and Search Range settings, and the
composition's resolution and frame rate are usually enough. If the effect did nothing, attach the
log.
