# X1: software guard-band clipping, feasibility and design spike

Agent report, 2026-12-23. Spike only: no code, no build, nothing on the Vita. It answers STATUS Next 3 "dev29 options" (X1). Read it with `docs/adrenaline-native-res-review.md` (same day), which covers the one fix outside GePatch.

Sources:
- repo: `AGENTS.md` (Decisions, Memory map), `STATUS.md` (dev17-dev28 results), `main.c` (`patchGeList`, the PRIM case, `envCopySwap`, `getVertexInfo`, `AdvanceVerts`), `scale.h`, and `tools/stackframes.sh` run on the dev28 ELF;
- device logs in `../vita-logs/` (outside the repo);
- PPSSPP master at commit facf1f401c5f (2026-12-22);
- pspautotests `tests/gpu/clipping/guardband`, whose expected output was recorded on a real PSP.

## Verdict

- **Go, gated: measurement first.** No cheaper complete fix exists inside GePatch (section 2). X1 is feasible in principle. Its cost, though, depends on numbers nobody has measured: 3D vertices per frame and the emulated cost per vertex. And Ridge Racers is already CPU-bound. Build dev29 first (section 6). It changes nothing on screen, confirms the discard rule with a one-time GE probe, and measures the numbers that decide X1. Build the clipper only if dev29 passes the thresholds in section 6.3.
- **Order.** The owner's NativeRes test comes first (review, section 6). If NativeRes renders Ridge Racers right at ≥ 45 fps, X1 is moot for that game. LocoRoco may still need X1, because NativeRes is reported broken there. GePatch must be back on for the three games before dev29 can be tested.
- **Odds** that most of Ridge Racers' see-through goes away at ≥ ~45 fps in races: **~25%** now (range 15-35%), over **5-8 builds** including dev29. After a good dev29, ~50%; after a bad one, ≤ 10% (stop there).
- **Cost** per frame in a race: ~3 ms central with per-draw pruning (range 1-13 ms); ~6.5 ms with brute force (2-21 ms). Ridge Racers' measured slack in dev28 race windows is 1.0-6.6 ms per frame (median ~5). Brute force is not viable.

## 1. The discard rule

### 1.1 Real PSP and PPSSPP

**Real PSP** (pspautotests `gpu/clipping/guardband`, libGu default: offset 1808/1912, viewport centre 2048/2048):
- A triangle with one vertex 1 px outside the 4096×4096 drawing space (x or y = −1 or 4097) draws nothing. Vertices exactly on the edge draw.
- The X/Y result is the same with the clip-enable bit (cmd 0x1C, `GU_CLIP_PLANES`) on or off.
- A vertex beyond the near or far plane drops the triangle only with 0x1C off. With 0x1C on, the triangle draws: clipped at the near plane, clamped at the far plane.
- In that test's labels, "clipped" means `GU_CLIP_PLANES` *disabled*.

**PPSSPP** follows those tests and its own newer hardware probes (`GPU/Software/TransformUnit.cpp` `ClipToScreenInternal`, `GPU/Software/Clipper.cpp` `ProcessTriangle`):
- **Per vertex:** the range flag is set on the viewport output (`x/w·scale + centre`), **before OFFSET is subtracted**. A vertex is out if x or y falls outside [0, 4095 + 15.5/16].
- **0x1C on:** a vertex beyond the near plane (z < −w) is **exempt, even for x and y**. z is clamped, not checked.
- **0x1C off:** z must lie in [0, 65536), a vertex with w ≤ 0 culls the triangle, and there is no near clipping.
- **Per triangle:** one non-exempt out-of-range vertex drops the **whole** triangle. Otherwise, a triangle crossing the near plane is clipped there, in the GE's own split order (probes exp43/44). Each sub-triangle with an out-of-range *new* vertex is then dropped.
- **Through mode (2D):** no check. **3D rectangles and lines:** dropped whole by the same rule (`GPU/Common/SoftwareTransformCommon.cpp`).
- **BOUNDINGBOX** tests against OFFSET + scissor/region (`GPU/Common/DrawEngineCommon.cpp`). That is a visibility test, not the 4096 range.
- **Precedent for X1:** PPSSPP's hardware backends repeat this on the CPU when the host GPU can't (`DrawEngineCommon::ClipCullPrims`): near clipping plus range culling of decoded vertices.

### 1.2 Our results against that model

| Result | Fits the model? |
|---|---|
| Y pivot 3048 shrinks Ridge Racers' slab (dev17); 3500 cuts the sky (dev19) | Yes. This is the strongest evidence. The pivot only changes where the screen sits in the 4096 space; no pixel moves. So Sony's emulator applies a range check before OFFSET, as the PSP does. |
| LocoRoco: straight-edged white wedges at the camera's far edges, rarer with pivot 2048 (dev27-28) | Yes. Whole big triangles go missing, and how often follows the room left in the space. |
| The see-through flickers faster with speed | Yes. Vertices cross the edge from frame to frame. |
| Near plane ×3 / ×10: no visible change (dev20-21) | Fits only if the offending vertices lie beyond 900 / 3000 units, i.e. sideways overflow, which a near push never touches. Otherwise Sony's emulator has no near exemption. Undecided. |
| Near ×30: the menu car is clipped; Ridge Racers' lower half turns see-through (dev23) | This proves the push reached the GE. The bigger see-through is the near plane removing the near road, which happens with or without the exemption. So this test can't decide the exemption, and STATUS's "no PPSSPP-style exemption, ~90%" overstates it. |

**Conclusion:** **~95%** that the see-through and the wedges are this discard. Whether Sony's emulator exempts vertices beyond the near plane is **~50/50**. That question matters only for triangles that cross the near plane (section 3.4).

### 1.3 Cheap confirmation on the device

1. **GE probe** (dev29, one boot, ~1 ms, no screen change). Draw a dozen test triangles with known positions into a scratch target in p11 and read the pixels back. One log line settles the rule, the exact edge, the exemption and our matrix conventions (section 6.1).
2. **Census** (dev29), in Ridge Racers' races:
   - Triangles out of range at 2x but in range at 1x must be > 0 in frames that show see-through, and ~0 in menus.
   - Triangles out of range at 1x must be ~0, because the game's own geometry fits the PSP. If not, our transform is wrong.

## 2. Cheaper alternatives

All were checked. None is a complete fix inside GePatch.

| Idea | Decision | Reason |
|---|---|---|
| BOUNDINGBOX / BJUMP | Rejected as a fix; counted in dev29 | It tests visibility against the scissor box, not "all vertices in range", and can only branch, so it can't save a triangle. If Ridge Racers issues it before objects, its 8 corners give free per-object bounds for pruning. |
| Clip/cull bits | Rejected | Turning 0x1C off adds a z-range check and culls w ≤ 0, which is worse. Cull face is unrelated. |
| Near-plane push | Closed (dev20-24) | No visible effect at ×3/×10, and it can't help sideways overflow. |
| Scale the projection instead of the viewport | Rejected | The check is on screen coordinates. Any 2x picture puts 2x coordinates into the same 4096 space: same numbers, same discards. |
| Tile the screen (2-4 passes, shifted windows + scissor) | Rejected | A triangle draws in a pass only if all three vertices fit that pass's window. So tiling can't save a triangle wider than 4096 2x-px (2048 PSP px), while the PSP allowed 4096 PSP px. The side room grows only from 784 to ~904 PSP px, and those draws cost the GE twice the vertex work. |
| Render at-risk draws at 1x and composite | Rejected | The near road and walls interleave in depth with the car, so compositing would need depth. |
| Convert at-risk draws to through mode (2D, transformed on the CPU) | Rejected | Loses perspective-correct texturing on exactly the big near triangles, plus fog, lighting and texgen. |
| Render at 1.5x | Rejected | 1125 PSP px of side room instead of 784, so discards remain. It also needs a GE upscale to 960x544: a softer picture and more GE work. |
| **X1a: per-draw window placement**: shift the viewport centre and OFFSET per at-risk draw, as the Y pivot does for the whole frame | **Measured in dev29; possible cheaper partial step** | Needs no clipper and no vertex output, and works with any vertex format. It still needs X1's per-vertex detection and list patching. It saves only draws whose whole screen box fits 2048 PSP px per axis: a wall on one side, yes; a road spanning both sides, no. Worth it only if dev29 shows ≥ 80% of at-risk triangles in such draws. |
| Patch the range check in Sony's emulator (Vita side, offset hooks like `../Adrenaline/user/main.c`) | Not now | Zero CPU cost if found. But it means reverse-engineering closed ScePspemu code per firmware (the check may sit in a GPU shader) and a Vita toolchain. ≤ 15% for this project. |
| NativeRes (separate Vita-side renderer) | Being tested by the owner | Avoids the discard by design (see the review). It is not a GePatch change. |

## 3. X1 design sketch

### 3.1 Pipeline, per 3D draw inside the walker

1. **Track** the state the GE will use:
   - world, view and projection matrices;
   - the viewport words as written (after scaling);
   - clip enable, VTYPE, VADDR/IADDR (advanced after every PRIM, 3D included), BASE, OFFSETADDR and CALL depth.
2. **Detect.** Transform positions, give each vertex an outcode and enumerate the triangles. A draw is *affected* if any of its triangles is not trivially safe.
3. **Rebuild** affected draws only. Trivially safe triangles are copied raw, the rest are clipped on the CPU, and out-of-view ones are left out. The output is one non-indexed triangle list in our buffer.
4. **Patch** the list. The movable word before the PRIM and the PRIM itself become `BASE` + `CALL` to a sublist. The sublist replays the moved word, draws our list instead of the original PRIM, and restores VTYPE/VADDR/IADDR/BASE.

### 3.2 New walker state

- **Matrix shadows:** world (12 floats), view (12) and projection (16), plus the index registers set by the *NUMBER* commands. The data words are float24 (`data << 8`).
  - Layout as PPSSPP's `Vec3ByMatrix43` / `Vec4ByMatrix44` (column-major); the probe validates it.
  - They must persist across lists: `resetGeState()` clears `state` at every EnQueue, but the GE keeps its registers.
  - Races carry ~700-1275 matrix words per frame, at ~+0.05 µs each.
- **Viewport as the GE sees it:** after each viewport word, store `*current & 0xffffff`. This also covers re-sent lists, whose words are already scaled.
- **Combined test matrix,** rebuilt lazily when a matrix or the viewport changes. With A = P·V·W (4×4), the rows are R_X = sx·A0 + cx·A3, R_Y = sy·A1 + cy·A3, R_N = A2 + A3 and R_W = A3. Per vertex (x, y, z, 1) this gives X_h, Y_h, Z_n and W.
- **Clip enable (0x1C):** read it from `ge_shadow`, not `state.ge_cmd` (hot-loop rule).
- **VADDR advance:** run `AdvanceVerts` after 3D PRIMs too (today only 2D ones advance), with a one-entry vertex-size cache per VTYPE. In dev29 keep this in a census-only copy, so the 2D path's state stays exactly as in dev28.

### 3.3 Detection

**Outcode bits per vertex.** A vertex in front of the near plane (Z_n ≥ 0, W > ε) gets two range tests:
- the 2x window: m·W ≤ X_h ≤ (4096 − m)·W, and the same for Y;
- the PSP's own window: −K·W ≤ X_h < (8192 − K)·W, with K the axis's pivot, because X_2x = 2·X_1x − K.

One transform serves both threshold sets.

**Triangle classes:**
- **Trivially safe:** all vertices in front and inside the 2x window with a 4 px margin.
- **Invisible:** all three vertices outside the same plane.
- **At-risk:** everything else.

**What native would draw decides what X1 outputs:**
- A triangle with an in-front vertex outside the 1x window is dropped, because native drops it too.
- Near-crossing triangles follow the probe's answer:
  - with the exemption, keep the near-clipped pieces whose near-plane points are in the 1x window;
  - without it, drop the triangle if a vertex beyond the near plane is outside the 1x window.

**Two levels,** because brute force may cost more than the slack (section 4):
1. **Per draw:** a bounding sphere in object space, cached per (VADDR, count, VTYPE) with a 3-word signature of the vertex data. Transform the centre and test the near plane and the 4 guard planes, with the radius scaled by each plane's normal length. Far draws, which are most of them, stop here. dev29 measures how many would.
2. **Per vertex:** only for draws that fail level 1.

**Arithmetic:** the FPU first, since it works in any thread. Use the VFPU only if the hook thread has the VFPU attribute (0x4000; dev29 logs it). The hook runs inside the game's syscall, so it must save and restore the VFPU registers it uses.

**Skipped and counted in v1:**
- through mode; 0x1C off;
- weights (skinning isn't linear in the weights); morph count > 1;
- rectangles, lines and points; Bezier/spline; PRIM type 7;
- count > 4096;
- PSP-res passes (env target);
- unknown VADDR (set in an earlier list);
- vertex or index addresses outside RAM/VRAM (a bad read in kernel mode crashes).

### 3.4 Replace, don't add (decision)

**Decision:** rebuild the whole affected draw and drop the original PRIM. Everything we then hand the GE is trivially safe under *any* version of the rule, and nothing is drawn twice.

**Rejected for v1:** keeping the original PRIM and adding only the clipped pieces. It copies less, but it relies on Sony dropping exactly the triangles we predict, including the near-clipping split (PPSSPP exp43/44). A mismatch draws blended triangles twice, and ~29% of Ridge Racers' main-format draws have blending on. Revisit once the probe has pinned the rule, if dev30 shows the copying costs too much.

**Later (v2):** draw safe runs straight from the game's buffer as sub-strips via VADDR/IADDR offsets, so only clipped triangles are copied. Odd-start strips need a CULL flip or a single list triangle.

### 3.5 Vertex formats (from the logs)

Ridge Racers' kept 3D draws (`../vita-logs/2026-12-17b/ge_patch_dev_rt_UCES-00002.txt`, "kept 3D draws per vertex type", t = 31-73 s):

| vt | Position | UV | Colour | Normal | Size | Draws | Notes |
|---|---|---|---|---|---|---|---|
| 00019f | float | float | 8888 | none | 24 B | 632,483 | Main scene: lit, textured, 29% blended |
| 000142 | s16 | s16 | none | s16 | 16 B | 143,267 | Lit, textured |
| 000102 | s16 | s16 | none | none | 10 B | 97,887 | Unlit, blended |
| 000100 | s16 | none | none | none | 6 B | 72,097 | Untextured, blended |
| 000143 | s16 | float | none | s16 | 20 B | 11,823 | |
| 000080, 00011e, 000183 | s8 / s16 / float | | | | | < 700 | |

All are non-indexed, with no weights and no morph. The frame captures show only strips (`p4`) among the 3D draws they record; the main scene's primitive types aren't logged yet. LocoRoco's 3D formats aren't in any log (only its 2D `80011c`); dev29 logs them.

**Support order:**
1. `00019f`: positions are read as floats, no decoding.
2. The s16 formats: positions /32768 in 3D mode, as in PPSSPP's decoder.
3. Whatever dev29 shows for LocoRoco.

**One generic decoder/encoder:** decode to floats, interpolate, then re-encode in the **original** format (round integers, repack colours). VTYPE then changes only in its index bits. A re-encoded clip vertex is a convex mix of two originals, so it always fits the format's range.

**Rejected:** converting positions to float. 8/16-bit UVs and positions are normalised differently per format, and VTYPE changes add risk.

### 3.6 Primitives and indices

- **Output** is always a triangle list: `PRIM` type 3, with the original VTYPE minus its `IDX` bits.
- **Triangle order:**
  - Lists: (v3i, v3i+1, v3i+2).
  - Strips: triangle i is (vi, vi+1, vi+2) for even i and (vi+1, vi, vi+2) for odd i. This keeps the facing the GE gives odd strip triangles (PPSSPP flips the cull test for them, exp45). It also keeps the newest vertex last, which is the provoking vertex for flat shading.
  - Fans: (v0, vi, vi+1).
- **Indexed draws (8/16-bit):** read positions through the index buffer. The output is non-indexed, so the sublist sets IADDR to IADDR + count·index size and leaves VADDR as it was.
- **Flat shading (SHADEMODE):** every vertex of a clipped piece gets the provoking vertex's colour.

### 3.7 Clipper

- **Algorithm:** Sutherland-Hodgman on (X_h, Y_h, Z_n, W).
  - Clip against the near plane first (Z_n ≥ δ·W), then against the four guard planes at a 16 px margin (m·W ≤ X_h ≤ (4096 − m)·W).
  - Output vertices therefore land at least 16 px inside the window, which absorbs float24 matrices and Sony's own rounding.
  - Up to 8 polygon vertices, fanned into triangles.
- **Barycentric weights:** carry (b0, b1, b2) through the clipper instead of all attributes, and decode/encode attributes once per output vertex. This is exact, because everything is linear in object space; for the same reason, interpolated UVs stay perspective-correct.
- **Shared edges:** compute each edge intersection with its endpoints in a fixed order (lower vertex index first), so two triangles sharing an edge get the same new vertex.
- **Visible accuracy:**
  - Original edges stay exact. New edges lie on the guard band, 784 PSP px off screen in X.
  - For lit draws with normals, lighting is computed at the new vertices instead of interpolated. The difference sits far off screen.

### 3.8 List patching

- **Existing pattern** (`envCopySwap` in `main.c`):
  - two adjacent words, both walked in this call and so still ahead of the GE, become `BASE(our nibble)` + `CALL`;
  - OFFSETADDR must be 0, because CALL and VADDR add it;
  - CALL depth must be ≤ 1 before ours;
  - writes go through `PUT`.
- **X1 group:** the movable word before the first PRIM, plus any PRIMs directly after it (consecutive draws from one buffer), become `BASE`, `CALL`, then NOPs.
  - *Movable* means any word except control flow (JUMP/BJUMP/CALL/RET/END/FINISH/SIGNAL), ORIGIN (PC-relative), or a word we already replaced.
- **Sublist for one affected PRIM** (~12-16 words):

```
BASE  <BASE before the moved word>   ; the moved word may be VADDR/IADDR
<moved word>
[VTYPE <original minus IDX bits>]    ; only for indexed draws
BASE  0x0A0000                        ; our buffer in p11
VADDR <our list>
PRIM  TRIANGLES, n                    ; replaces the original PRIM
[VTYPE <original>]                    ; only for indexed draws
BASE  <nibble of the game's VADDR>
VADDR <game's VADDR + count*size>     ; what the original PRIM leaves (non-indexed); unchanged VADDR if indexed
[BASE/IADDR <game's IADDR + count*index size>]   ; only for indexed draws
BASE  <game's BASE after the group>
RET
```

- Unaffected PRIMs in a group are replayed unchanged.
- **Skipped and counted:**
  - OFFSETADDR ≠ 0;
  - depth ≥ 2;
  - a PRIM that starts a walk segment: its previous word may already have run, and Ridge Racers updates the stall ~15 times per frame;
  - a previous word that isn't movable.

### 3.9 Memory

- **GE-read data (sublists and vertex output) must live in p11: 0x0A600000-0x0A7FFFFF (2 MB).** This is upstream's `VERTICES_BUFFER`, `#define`d in `main.c` but unused by dev.
  - Layout: per-site sublist slots (e.g. 512 sites × 3 × 64 words = 384 KB) and four per-frame vertex arenas of 256 KB.
  - **Needs the owner's OK** to extend the AGENTS exception ("lists the GE runs stay in p11") to GE-read vertex data and sublists in that range.
  - dev29 checks with canaries that nothing else writes there.
- **CPU-only state goes in the module's `.bss`:** site table (~8 KB), matrix shadows, scratch (≤ 4 KB), and a sphere cache (≤ 32 KB, only if level 1 pays off).
- **Rejected:** sublists or vertices in `.bss`. Whether the GE can read kernel RAM is untested, and a failed CALL hangs it. It would allow one-word CALL patches when the game's BASE nibble is 8, which isn't worth the risk now.
- **Cached writes are fine:** every walk ends with `sceKernelDcacheWritebackInvalidateAll` before the GE is let past the stall.

### 3.10 Static and re-walked lists, instances

- **Invariant: every word the GE can reach through our CALLs is a valid command at all times.** Stale vertex data may draw a wrong triangle for a frame; a stale or half-written sublist could hang the GE.
- **Site table** (address → original words, slot, last frame). A site that already holds our `BASE` + `CALL` (target inside our pool) is a static list, or one the game didn't rebuild. Then:
  1. Re-classify with this frame's matrices.
  2. Write a fresh sublist into the site's next slot (3 rotating slots).
  3. Swap the CALL word in one aligned store.

  If the draw is safe this frame, point the CALL at a plain replay sublist.
- **Never write the two original words back.** Between the two stores, the GE could run `BASE(ours)` followed by the game's PRIM without its VADDR.
- **Lists the walker skips** (video playback, walker stack overflow) can run stale sites. Slots are never reused for another site while the table holds them, so the GE sees an old but well-formed sublist.
- **Vertex arenas** rotate every 4 frames, which assumes the GE runs at most 1 frame behind. Ridge Racers syncs every frame: there are GE-sync waits in every window.
- **Instances** (one static site walked several times per frame with different matrices):
  - If the GE runs each stall segment before the next walk, each instance gets its own sublist.
  - If the GE lags, the last walk wins, and earlier instances may lose triangles for that frame. That is today's see-through, not a hang.
  - dev29 counts such sites. If they're common, patch at the caller later (copy the CALLed sublist per instance).
- **Copied lists:** if a game copies a patched static list, the walker finds our CALL at an unknown address. The original words are recovered through the slot → site mapping.
- **LocoRoco needs this from the start:** it re-sends static lists (dev28: ~14 re-sent screen words per frame against ~4 scaled).

### 3.11 Vertex data not written yet

- **Stall lists (Ridge Racers):** the game must write the data before moving the stall past the PRIM, because the GE may run it at once. `sceGuGetMemory` data sits in the list before the PRIM.
- **Complete lists (LocoRoco: 3 per frame, no stall updates):** the data is written before EnQueue, unless the game races its own GE, which would be a bug on a real PSP too.
- The walker reads through the cache, so it sees the game's newest writes whether or not the game flushed.
- dev29 still measures it: it re-checksums up to 8 at-risk draws' data at the next flip and counts changes (`late`).

### 3.12 Kernel stack (632-byte rule)

- **Budget:** on the dev28 ELF (`tools/stackframes.sh`), `sceGeListUpdateStallAddrPatched` (80 B) + `patchGeList` (216 B) take 296 B before any callee. X1's call chain from the PRIM case therefore gets ≤ 336 B.
- **Plan:** `x1Draw` (≤ 96 B) → `x1Outcodes` (leaf, ≤ 48 B) or `x1Clip` (≤ 96 B) → `x1Emit` (leaf, ≤ 48 B). The worst chain is ~240 B.
- **All arrays static:** outcodes (≤ 4 KB), polygon buffers, decoded vertices and sublist assembly. Logging goes in its own `noinline` helper.
- **GE probe:** runs from the EnQueue hook (40 B) and keeps its 2 KB GE context buffer static.
- Check with `tools/stackframes.sh` after every build.

### 3.13 Off-device tests

The detector, clipper, decoders/encoders, triangle enumeration and sublist builder are pure functions. Put them in a header like `scale.h` and run them under `make test` on the host, covering:
- PPSSPP's rule as the reference;
- the guardband test's numbers (offset 1808/1912, edges at 0/4096);
- round trips for every format;
- the invariant that every output vertex sits inside the window minus the margin;
- strip and fan winding.

This is the main defence against GE hangs, since nothing else can be tested off the device.

**Licence:** PPSSPP is GPL-2.0-or-later, so its clipper and decoder logic can be adapted into GePatch (GPL v2 per `LICENSE.TXT`) with attribution. NativeRes is GPL-3.0, so it can only lend ideas.

## 4. Cost estimate (Ridge Racers race, per frame)

**Measured** (`../vita-logs/2026-12-23b/dev28.txt`, no-button boot, race windows t = 49-109 s):

| Measure | Value |
|---|---|
| fps | 56-59 |
| Walker | 4.7-8.1 ms on 8.3-17.5k words (0.47-0.57 µs per word); the 2D and screen-word sections are ~1.5 ms of it |
| 3D draws | ~880-1740 (prims minus 2D and dropped) |
| Matrix words | 700-1275 |
| Slack (vblank wait + GE-sync wait) | 1.0-6.6 ms, median ~5 |
| Stall updates | ~15 |

LocoRoco, same log: 3 complete lists, ~420-880 draws, walker 2.5-4.3 ms (0.32-0.38 µs per word), 59.6 fps.

**Assumed** (dev29 measures every one of these):

| Symbol | Meaning | Central | Range | Basis |
|---|---|---|---|---|
| V | 3D vertices per frame | 15k | 8-30k | ~9-17 per draw; typical PSP racer |
| c_v | Outcode per vertex, FPU, emulated | 0.3 µs | 0.15-0.5 | Here a list word (~25 instructions, 1 load) costs ~0.4-0.5 µs. An outcode is ~45 FPU instructions + 3 loads (~16 with the VFPU) |
| c_d | Per 3D draw: VADDR advance, gating, dirty check | 0.45 µs | 0.3-0.6 | ~1 list word |
| c_s | Level-1 sphere test, including the cache lookup | 0.6 µs | 0.4-1.0 | ~1.5 list words |
| f | Share of vertices in draws failing level 1 | 10% | 5-30% | Near road and walls only |
| T | At-risk triangles | 60 | 20-200 | Unknown |
| c_t | Clip + encode per at-risk triangle | 8 µs | 5-15 | ~4 new vertices × ~12 floats, 5 planes |
| D | Affected draws | 25 | 10-60 | Unknown |
| c_r | Full-copy rebuild per affected draw (~40 vertices → ~110 list vertices × 24 B) | 20 µs | 15-30 | ~700 word stores |

| Part | Central | Range |
|---|---|---|
| Matrix tracking + ~80 test-matrix rebuilds | 0.3 ms | 0.2-0.5 |
| Detection, brute force (V·c_v + N·c_d) | 5.1 ms | 1.5-16 |
| Detection, pruned (N·(c_d + c_s) + f·V·c_v) | 1.8 ms | 0.7-7 |
| Clipping (T·c_t) | 0.5 ms | 0.1-3 |
| Rebuild + sublist + patch (D·(c_r + 3 µs)) | 0.6 ms | 0.2-2 |
| **Total, pruned** | **~3.2 ms** | 1.2-13 |
| **Total, brute force** | **~6.5 ms** | 2-21 |

What the numbers mean:
- **Pruned X1** at ~3 ms fits the median slack, so races stay at ~50-58 fps. In the heaviest windows (t = 49-54 s, slack 1.0-1.7 ms) they drop to ~35-45 fps.
- **Brute force** exceeds the slack in most windows: ~30-40 fps with vsync.
- So X1 is viable only with pruning, unless dev29 measures c_v·V ≤ ~2.5 ms.
- If more room is needed, F4 (skip unchanged sublists, ≤ 1.5 ms) could buy it; it was rejected before as not worth it.
- Sony's GE gets a few hundred extra vertices per frame: negligible.

## 5. Odds, builds, risks

**Odds:** ~25% (range 15-35%) that most of Ridge Racers' see-through goes away at ≥ ~45 fps in races. The factors, which are partly correlated:
- the rule holds as described: ~95%;
- detection fits the budget: ~55%;
- the at-risk draws are patchable (movable previous word, depth, offsets, static sites): ~80%;
- no GE hangs left after debugging: ~75%;
- the output is visually right: ~80%;
- fps holds, given the budget: ~80%.

LocoRoco alone: ~35-40%. Its CPU has more room, but v1 would already need static sites and formats we haven't seen.

**Builds: 5-8**, each one tested on the device:

| Build | Content |
|---|---|
| dev29 | Probe + census; nothing on screen |
| dev30 | Production detection (matrix tracking, level-1 pruning, maybe the VFPU), measuring the real cost; still nothing on screen |
| dev31 | Clipper + rebuild for `00019f`, fresh lists only, Ridge Racers only, behind a boot button |
| dev32 | Static sites and instances; the s16 formats |
| dev33 | LocoRoco formats; default-on decision |
| +1-3 | Fix builds: expect at least one GE hang during development |

**Main risks:**
- **fps:** the game is CPU-bound, and X1 adds work on the same thread, before the GE is let past the stall.
- **GE hangs:** a wrong BASE/OFFSETADDR at a patched pair, CALL depth, a torn sublist, VADDR/IADDR restored wrong, or a stale site after an unwalked execution. Mitigations: the invariant in 3.10, host tests, the skip rules and boot-button gating.
- **Crashes:** the kernel stack; reading bad vertex or index addresses in kernel mode; using the VFPU in a thread without the attribute (hence the FPU by default).
- **Visual:** classification mismatches near the edges (margins); flat shading and winding; lighting at new vertices.
- **p11 collisions** with other plugins or Inferno's cache (dev29's canaries).
- **Wasted effort** if NativeRes works for Ridge Racers.

## 6. dev29: measurement build (nothing changes on screen)

### 6.1 What it does

| Boot | Behaviour |
|---|---|
| No button | Unchanged from dev28, so the stable release stays as published |
| ↘ (Down+Right) | **Census on every 8th frame**: representative numbers, at most one slow frame in 8 |
| ↙ (Down+Left) | **GE probe once at the first EnQueue**, then **census on every frame**: the fps cost of brute-force detection, as the owner feels it |

The boot assignments are the owner's choice. ↙ and ↘ are free:
- ↙ meant pivot 2048, which is LocoRoco's default since dev28.
- ↘ meant victims left as is, ruled out in dev27.

**GE probe**

Sequence:
1. `sceGeDrawSync`, then `sceGeSaveContext`.
2. Enqueue a list from p11 that draws ~12 one-colour triangles.
3. `sceGeListSync`.
4. Read one pixel per cell through an uncached mirror, as the existing code does.
5. `sceGeRestoreContext`.

Setup: each triangle is scissored to its own 4×4 cell of a 64×16, 16-bit target at 0x0A780000. World and view are identity. The projection makes w = z, so each vertex's w is chosen by its z. Vertices are float positions + 8888 colour; depth test is off.

Tests:

| Test | Setup | PPSSPP predicts |
|---|---|---|
| P0 | All vertices in range | Drawn |
| P1 / P2 | One vertex at drawing x = 4196 / −100 | Dropped. P1 drawn would mean the check comes after OFFSET |
| P3 | One vertex at y = 4196 | Dropped |
| P4a / P4b | One vertex at x = 4095.5 / 4096.5 | Locates the exact edge |
| P5 | 0x1C on; one vertex beyond the near plane (w > 0) with x out of range | Drawn (exemption) |
| P6 | As P5, with w < 0 | Drawn (exemption) |
| P7 | 0x1C on; a near-crossing triangle whose near-plane points are out of range | Clipped piece dropped |
| P8 | 0x1C off; a vertex with screen z < 0 | Dropped |
| P9 | 3D rectangle with an out-of-range corner | Dropped |

Log line: `x1probe P0=1 P1=0 …` plus the raw pixel words.

**Census** (a read-only helper called from the PRIM case's 3D branch)

- It tracks matrices and the viewport as in 3.2, and transforms every vertex of every eligible 3D draw with the FPU.
- Triangle classes:
  - **S:** safe.
  - **O:** invisible.
  - **A:** all vertices in front, out of the 2x window, inside the 1x window. This is X1's main target.
  - **A1:** out of the 1x window too; should be ~0.
  - **N0:** crosses the near plane, all vertices in range.
  - **NB:** crosses the near plane; a vertex beyond it is out of the 2x window.
  - **NC:** crosses the near plane; its near-plane points are out of the 2x window.
- Per draw, it also computes:
  - what level-1 pruning would have done, using an object-space sphere from the same pass;
  - whether the draw's data matched last time (a signature per VADDR, 256-entry table).
- Canaries: one word every 64 KB over 0x0A600000-0x0A7FFFFF (outside the probe's area), written at boot and checked at each report.

### 6.2 What to log

Everything stays within the 600-line cap and uses the Down set's line buffering.

| Line | Content |
|---|---|
| `x1 t= 5s fr= d3= v3= tri= S= O= A= A1= N0= NB= NC= rd= us= usv= prune= pv= stat=` | Averages per sampled frame. `d3`/`v3`: 3D draws and vertices; `rd`: draws with A/NB/NC; `us`: census µs per sampled frame; `usv`: µs per vertex; `prune`: draws level 1 would stop; `pv`: vertices left for level 2; `stat`: draws whose data matched last time |
| `x1d t= 5s rd= ok= prev:vaddr/iaddr/vtype/prim/other/ctl= seg= offs= depth2= dyn= piv= inst= late= bbox= bjump= skip:thr/clipoff/wgt/morph/rect/line/patch/count/addr/vaddr?=` | Patchability and skip reasons for at-risk draws. `ok`: groupable as in 3.8; `seg`: PRIM first in its walk segment; `dyn`: vertex data inside the current list; `piv`: union box ≤ 2048 PSP px per axis (X1a); `inst`: site walked more than once in a frame; `late`: data changed by the next flip |
| `x1fmt vt= p= draws= A= NB= NC=` | First-seen (VTYPE, prim) pairs among 3D draws, at-risk ones first (≤ 16 lines) |
| `x1ex site= vt= p= n= tri= cls= X= Y= W= dep= prev=` | Up to 24 example at-risk triangles, with the 2x drawing-space coordinates of their 3 vertices |
| `x1shot t= A= rd= box=` | At every R+△ shot: the last sampled frame's counts and up to 8 on-screen boxes (PSP px) of A/NB/NC triangles, to lay over the shot |
| `x1probe …` (↙), `x1can ok\|changed at …`, `x1thr id= attr= vfpu=` | Probe result, canary check, and the first-seen hook threads |

### 6.3 How to read it

| Question | Read | Go | Stop or change course |
|---|---|---|---|
| Rule | `x1probe` | P0 drawn, P1-P3 dropped | P1-P3 drawn: the theory is wrong, and X1 is dead |
| Exemption | P5/P6 | Drawn: Sony = PPSSPP | Dropped: X1 clips at the near plane itself (already in the design); set the native-rule flag to match |
| Does the theory explain the see-through? | A (+NB/NC) per frame vs the shots | > 0 in see-through frames, with boxes over the see-through; ~0 in menus; A1 ~0 | A ~0 while see-through shows: stop. A1 ≫ 0: fix the transform first |
| Brute-force cost | `us` (↘), fps (↙) | ≤ 2.5 ms: no pruning needed | > 2.5 ms: level 1 is needed |
| Pruning | `prune`, `pv`, `stat` | Projected cost N·0.6 µs + pv·usv ≤ 2.5 ms, with most data static | > 4 ms even pruned: no-go for Ridge Racers |
| Patchability | `ok/rd`, `offs`, `depth2`, `seg` | ≥ 85% | < 60%: needs caller-side copies; reconsider |
| Cheaper X1a | `piv/rd` | ≥ 80%: try X1a first | Otherwise, the clipper |
| Formats | `x1fmt` | Write the encoders in order of A counts | |
| Static sites | `inst`, depth, `dyn` | Few instances: v1 as designed | Many: patch at the caller first |
| p11 | `x1can` | ok | changed: move the buffers, ask the owner |

**Owner run** (~15 minutes):
1. Ridge Racers ↘: one race, R+△ on the see-through.
2. Ridge Racers ↙: probe, one race; note the smoothness.
3. LocoRoco ↘: a level with wedges, R+△ on one.

**Implementation notes for dev29:**
- Per-draw code goes inside the PRIM case's `do { } while (0)` (hot-loop rule).
- No list writes at all, so `PUT` isn't needed.
- FPU only.
- Check the stack frames.
- Host tests for the transform and the classes, using the guardband numbers.

## 7. Questions for the owner

1. After the NativeRes test: is X1 still wanted for Ridge Racers, LocoRoco, or neither?
2. Is it OK to use 0x0A600000-0x0A7FFFFF for GE-read data? That extends the AGENTS p11 exception.
3. Is the dev29 boot assignment in 6.1 fine?
