# Review: adrenaline-native-res (NativeRes) vs GePatch

Reviewed 2026-12-23. Target: <https://github.com/Divi-0/adrenaline-native-res> ("NativeRes"), commit `208faf7` (2026-12-18), latest release v0.4.0. A shallow clone sits next to this repo in `../adrenaline-native-res` (read-only reference).

Citation shorthands:

- `NR/<path>:<lines>`: NativeRes at commit 208faf7, `https://github.com/Divi-0/adrenaline-native-res/blob/208faf7f632d17cb45814ae21928ed42ae6c40ed/<path>`
- `ADR@v8.0.2/<path>:<lines>`: isage/Adrenaline at tag v8.0.2, `https://github.com/isage/Adrenaline/blob/v8.0.2/<path>`
- `STATUS.md` / `AGENTS.md`: this repo. STATUS.md was being edited while this was written, so line numbers can be off by one or two; the section names are given too.

Tags: **[V]** = verified in code, the GitHub API or issues; **[A]** = assumption or estimate.

## Verdict

NativeRes is a different kind of project from GePatch. It leaves the game's display lists and Sony's emulation untouched. A Vita-side taiHEN plugin reads the same lists and draws each frame a second time with the Vita GPU (GXM) at 960x544, then shows that picture instead of Sony's. By design it avoids GePatch's 4096-px discard and its 2 MB VRAM limit, and it moves the list walk off the emulated PSP CPU. It fits isage Adrenaline 8.0.2 and has no kernel plugin. But it is young (v0.4.0, six listed games), heavy 3D is its weak spot (God of War: 6 of 30 fps), and one of our three test games, LocoRoco, was reported broken.

**Recommendation:** have the owner run v0.4.0 once on the three test games with GePatch switched off for them (option a, about 45 minutes, low risk). Report the results upstream as issues. Don't fork it, and don't write our own Adrenaline-side renderer. Keep GePatch as the default for the three games until NativeRes clearly beats it on one of them.

## 1. What it does technically

- **Two parts, one install.** [V] A Vita user plugin `adrenaline-native-res.suprx`, loaded by taiHEN under `*PSPEMUCFW`, so it runs only in Adrenaline's process (NR/README.md:43-58, NR/vita/src/plugin.rs:1-17). At start it writes its PSP side, `seplugins/nativeres.prx`, and adds `game, ms0:/seplugins/nativeres.prx, on` to `plugins.txt`, which loads it for **every** PSP game (NR/core/src/psp_copy.rs:539-544, NR/vita/src/psp_plugin.rs:1-10).
- **The PSP side observes only.** [V] It is a PSP kernel module that hooks sceGeListEnQueue/EnQueueHead/UpdateStallAddr, sceDisplaySetFrameBuf, the GE syncs and save/restore context the way GePatch does (syscall pointer by NID). Each hook calls the original unchanged and writes an event into a shared ring (NR/psp/src/main.rs:1-19, :44-55). One exception: at the game's GE sync it may **wait for the Vita side** to finish reading the lists, at most `SYNC_TIMEOUT_US` = 50 ms, and after a timeout it stops waiting until the Vita side catches up (NR/psp/src/main.rs:409-438, NR/core/src/event_ring.rs:171, NR/core/src/psp_copy.rs:225-229). On request it also copies VRAM blocks for the Vita side.
- **The Vita side is a full GE-to-GXM renderer.** [V] It is written in Rust: 107k lines across `core/` (GE semantics after PPSSPP, tested on the PC) and `vita/` (GXM). It reads PSP RAM through ScePspemu's own address converter, walks the lists on Vita ARM threads, decodes vertices and textures, and draws into one 960x544 render target per PSP framebuffer (NR/vita/src/lib.rs:1-30, NR/vita/src/targets.rs:1-30). Colour is 32-bit, not RGB565 (NR/README.md:35).
- **How the picture reaches the screen.** [V] It hooks **AdrenalineUser's imports** (sceGxmBeginScene/EndScene/Draw/SetFragmentTexture, DisplayQueueAddEntry, sceDmacMemcpy, sceCompatLCDCSync, sceCompatInterrupt) and a few of ScePspemu's imports. Adrenaline's own display loop then draws NativeRes's target where it would draw Sony's 480x272 picture (NR/vita/src/display_hooks.rs:1-40, :812-848). Its options are injected into Adrenaline's Settings menu (NR/vita/src/menu.rs:1-30). It also routes AdrenalineUser's file I/O through a bounce buffer (NR/vita/src/io_hooks.rs:1-11).
- **Sony's emulation is not replaced or hooked.** [V] "NativeRes leaves that emulation untouched and draws every frame a second time" (NR/README.md:17-20). Sony's GE emulation still renders every frame at 480x272. NativeRes's picture replaces it on screen. Movies (frames the CPU drew) show Sony's picture, scaled (NR/README.md:36).
- **Adrenaline is not modified.** [V] It started as a fork of Adrenaline: code comments mention "the fork" at NR/vita/src/adrenaline.rs:54, NR/vita/src/io_hooks.rs:10, NR/vita/src/plugin.rs:11 and NR/vita/src/arenas.rs:40. It is now a plugin for stock Adrenaline 8 (NR/README.md:38, NR/vita/src/menu.rs:1-3).

In short, it is a Vita user plugin plus an observe-only PSP kernel plugin. It does not work like GePatch, which rewrites the lists, and it does not swap out Sony's GE emulation, which keeps running in full.

## 2. State

- **Activity.** [V] One author with 315 commits from 2026-11-16 to 2026-12-18, 3 to 21 a day. Code comments go back to 2026-10-30, so earlier work happened privately. The author develops with Claude (NR/README.md:141). A private "development build with its own tools" plugs in through `ext` (NR/vita/src/ext.rs:1-8). Last push 2026-12-18; 47 stars, 2 forks.
- **Releases.** [V] v0.1.0 (11-16), v0.2.0 (11-20), v0.2.1 (11-22), v0.3.0 (11-28) and v0.4.0 (12-18). v0.4.0 is a single `adrenaline-native-res.suprx` of 834,293 bytes with no checksum file; only v0.1.0 shipped SHA256SUMS. CI builds releases from tags (NR/.github/workflows/release.yml).
- **Games listed** [V] (NR/site/data.js:18-23; shown fps of the game's own rate):

  | Game | Status | fps | 1% low |
  |---|---|---|---|
  | Final Fantasy (ULES00986) | tested | 58/60 | 34 |
  | MTX Mototrax | tested | 30/30 | 23 |
  | Need for Speed Underground Rivals | tested | 30/30 | 18 |
  | Monster Hunter Freedom | optimized | 30/30 | 22 |
  | Kenka Bancho | partial | 30/30 | 14 |
  | God of War: Chains of Olympus | **broken** | **6/30** | 3 |

  Ridge Racers and Killzone are not listed.
- **Issues** [V]:
  - #1 (closed): settings entry missing on isage v8.0.2; fixed in v0.2.1 within a day.
  - #2 (open): Persona 2 flicker, Phantasy Star Portable 2 black screen, blank PSP save menu, Kenka Bancho combat freezes.
  - #3 (open, 2026-12-17): MediEvil and Darkstalkers go black, Gran Turismo stays on a static image, and **"LocoRoco: the game is normal, but only the 'hair' of yellow ball is shown"**. The author added these to the backlog. Probably tested on v0.3.0, and v0.4.0's changes don't mention LocoRoco [A].
  - #4 (closed): a third party plans a GE-to-GXM layer in their own fork. The author's reply gives real limits: the plugin has **0-86 KiB of spare memory**; "GE filter everywhere took Need for Speed from 11 to 7 fps"; exact blends cost God of War +17 ms.
- **The author's stated limits** [V]: "Still in Development … Other games may show wrong pictures or run slower than without it; heavy 3D scenes can drop below the game's own frame rate. Back up your saves." (NR/README.md:8-11). "NativeRes doesn't make a game faster" (NR/README.md:40-41). Off-screen buffers are drawn at PSP resolution only, at most 480x272, up to 6, and only once a frame samples them, because "Main memory has no room for more 960x544 targets" (NR/vita/src/targets.rs:21-29, NR/core/src/offscreen.rs:11-30).

## 3. Compatibility with isage Adrenaline 8.0.2

- **Target.** [V] Built for "Adrenaline 8 (isage), stock" (NR/README.md:38, :45-46) and tested on firmware 3.65 with Enso. The two reporters in #1 and #2 ran it on isage **v8.0.2**.
- **The code matches the v8.0.2 tag** [V]:
  - The ScePspemu offsets 0x6364/0x6490 (NR/vita/src/adrenaline.rs:103-107) are the ones Adrenaline uses itself, with no firmware switch (ADR@v8.0.2/user/main.c:124-125).
  - The `SceAdrenaline` field offsets match ADR@v8.0.2/adrenaline_vita.h (savestate_mode … printbuf[1024], app_type).
  - The `AdrenalineConfig` byte layout matches ADR@v8.0.2/user/main.h (u8 graphics_filtering at +8, ms_location at +11).
  - The menu entry is found by pattern, with a special path for the v8.0.2 release, which has no blank line under Graphics Filtering (NR/vita/src/menu.rs:11-22).
  - The hooks are import hooks by NID.
- **Firmware.** [A] It should work on every firmware 8.0.2 supports, because it uses only what Adrenaline itself uses. Only 3.65 was tested by the author, and the owner's firmware isn't recorded in our notes.
- **Install** (NR/README.md:43-66):
  1. Copy the suprx to `ur0:tai/adrenaline-native-res.suprx`.
  2. Add it under `*PSPEMUCFW` in `ur0:tai/config.txt`, or in `ux0:tai/config.txt` if that file exists.
  3. Reboot and start Adrenaline. The plugin writes `nativeres.prx` and its `plugins.txt` line itself.
  4. Pick Sharp or Soft 2D in the first game.
  5. Optional settings go in `ux0:data/nativeres/config.txt`; `gamefps=1` shows game fps, drawn and held frames. Each start writes `ux0:data/nativeres/log.txt`.
- **Risk** [V unless marked]:
  - No `*KERNEL` Vita plugin, and nothing loads at boot.
  - A crash stays inside Adrenaline (`*PSPEMUCFW`), so the XMB and VitaShell still work. **Soft-brick risk ≈ nil** [A], apart from a malformed `config.txt` edit, which a backup covers.
  - Known past failures: ux0 file access "wedged for every process" twice during soak tests, fixed on 2026-11-09 with the bounce buffer, which needs a reboot when it happens (NR/vita/src/io_hooks.rs:6-11); a crash at Adrenaline's start was being bisected (`startskip=`, NR/vita/src/plugin.rs:18-19).
  - "Back up your saves."
  - Savestates hold the PSP-side code (NR/README.md:67-68). Don't load old savestates, especially ones made under GePatch, which carry GePatch.
- **Clashes with our setup:**
  - **GePatch.** [A, high confidence] Both hook the same GE syscalls. With both on, NativeRes would record GePatch's rewritten lists. The three GePatch lines in `plugins.txt` must be `off` during the test.
  - **PSVshell.** [V for NativeRes's side] NativeRes resets the ARM clock to 444 MHz every 50 ms whenever it differs; `armclock=` accepts only 111-444 (NR/vita/src/options.rs:54, :188-190, NR/core/src/options.rs:61). The owner's PSVshell profile for Adrenaline asks for 500 MHz (STATUS.md:397, "Open threads", Adrenaline v8 features). Which one wins depends on PSVshell [A]. Watch PSVshell's overlay.
  - **Graphics Filtering.** [V] While the renderer is on, Graphics Filtering is forced to Bilinear in memory only; the saved setting is kept (NR/vita/src/menu.rs:23-29). Settings bytes 34-35 of `adrenaline.bin`, padding in Adrenaline's struct, store NativeRes's switches (NR/vita/src/adrenaline.rs:27-35).
- **Rollback** (NR/README.md:96-100):
  1. Remove the config line and reboot.
  2. Delete the suprx, `ux0:data/nativeres/`, `seplugins/nativeres.prx` and **its `plugins.txt` line**. Leaving that line would keep the observe-only PSP side loaded next to GePatch in every game.
  3. Set the GePatch lines back to `on`.

## 4. GePatch's limits

| Limit (GePatch) | NativeRes | |
|---|---|---|
| **1. 4096-px discard doubled at 2x** (STATUS.md:385, :390, "Open threads"; AGENTS.md:37, near-plane push rejected) | **Avoided by design.** The lists are not scaled, so its emulated discard tests the game's own 1x viewport: a triangle is dropped only where the real PSP drops it (NR/core/src/near_cut.rs:1-31, :60-89). The rule itself comes from PPSSPP's hardware tests (12.4 fixed point, 0 to 4095+15.5/16), which confirms GePatch can't avoid it without its own clipping. | [V] code; [A] that Ridge Racers' road and LocoRoco's background then render right |
| **2. 2 MB real VRAM** (STATUS.md:400, :406, "Open threads") | **Avoided, with another cap.** Targets live in Vita memory. Off-screen effects get CDRAM targets at **PSP resolution**, up to 6, keeping 2 MiB of CDRAM free for Sony's emulator. The new cap is Adrenaline's process memory: "0-86 KiB spare" (#4). | [V] |
| **3. CPU cost of walking lists** (STATUS.md:386: Killzone ~30, 37-45 at PSP res; Ridge Racers ~55) | **Moved, and bigger.** The walk runs natively on Vita cores 0-2 (core 3 is refused to apps, NR/vita/src/threads.rs:27-30), not on the emulated MIPS in the game's thread. But NativeRes does much more per draw: decode, transform, textures and GXM. A slow walk stalls the game up to 50 ms per sync; slow drawing drops shown frames instead. | [V] design; [A] numbers |

**Expected performance** [A]:

- The design ceiling is the game's own PSP-res speed, because Sony still renders at 1x. That ceiling is higher than GePatch's for Killzone (37-45 vs ~30) and equal for Ridge Racers (60).
- Whether the Vita side keeps up is the open question. Its evidence: 30 fps games at 30, Final Fantasy at 58/60, God of War at 6/30, and NFS was GPU-bound at ~11 before v0.4.0 (NR/core/src/feedback.rs:9-13).
- Guesses:
  - **Ridge Racers** (60 fps racer, untested): 35-60 shown, with game-specific glitches likely. A racing game (NFS) needed a per-game near-cut quirk (NR/core/src/game_quirks.rs:80-85).
  - **Killzone** (heavy 3D, God of War class): likely 10-25 shown.
  - **LocoRoco**: likely broken as reported in #3.

## 5. Options

| Option | Effort | Odds | Risks |
|---|---|---|---|
| **(a) Owner tries v0.4.0** on the three games, GePatch `off` for them | Owner ~45 min; us ~15 min for a checklist | Installs and runs on 8.0.2: **~80%**. At least one test game looks right and plays at or above GePatch's speed: **~25%**. Per game: Ridge Racers ~20%, LocoRoco ~15%, Killzone ~10%. Useful upstream reports either way: ~95%. | Low: Adrenaline crash or hang means reboot and remove the line; save data (back up); ARM clock vs PSVshell; don't load GePatch-era savestates |
| **(b) Contribute to it or fork it** | Weeks to months. Rust nightly (tier-3 `build-std`), 107k lines, fast-moving single author with a private dev build. Frame dumps for the PC replay tool need an `ext` extension the public plugin lacks (NR/vita/src/ext.rs:53-58, NR/replay/src/main.rs:1-4). Toolchain: Docker image of vitasdk:minimal (~243 MiB compressed) + pspdev (168 MiB compressed, **x86_64 only**, so amd64 emulation on this arm64 Mac) + Rust stable + nightly with rust-src. Estimated **2-3 GB** on disk [A]. Not installed. A fork's GitHub Actions can build the plugin without a local toolchain (NR/.github/workflows/release.yml:1-4, `workflow_dispatch`). | Merged per-game code fix in 4 weeks: **~15%**. Issues with logs, fps overlay and photos: cheap and likely acted on; the author fixed #1 in a day and Kenka Bancho by the next release. | Wasted work on a codebase that changes daily; licence: GPL-3.0 |
| **(c) Take ideas into GePatch** | Low (read) to high (build) | Measurable win: **~15%** | NativeRes is GPL-3.0 and GePatch carries a PSPSDK BSD-style notice, so take ideas, not code, unless relicensing is fine. Ideas: (1) its near-cut confirms the discard is GE behaviour, which lowers our hope for X1 (software clipping in emulated MIPS needs new vertex memory every frame); (2) its observe-and-wait ring (bounded 50 ms) is the pattern for moving GePatch's **walker to a Vita-side ARM thread**: medium-high effort, needs vitasdk, cuts only the walker share (~4 ms/frame in Killzone per STATUS.md:386), and does nothing for limits 1 and 2; (3) off-screen targets made only when sampled; (4) shown-vs-game fps and 1% low diagnostics. |
| **(d) Modify Adrenaline / our own Adrenaline-side renderer** | Months | Reaching NativeRes's current state as a hobby: **<5%** | NativeRes is what the owner has in mind, minus the fork: it began as an Adrenaline fork and became a plugin for stock Adrenaline. Neither form touches Sony's GE emulation, which is closed firmware (ScePspemu). Writing our own would repeat 6-8 weeks of near full-time AI-assisted work (107k lines with PC replay regression tests) without that author's tooling. |

## 6. Recommendation and first step

1. **Do (a) now, before the dev29 X1 software-clipping spike** (STATUS.md:390). X1 is GePatch's only remaining fix for limit 1, which NativeRes avoids by design. One evening of testing tells whether that spike is worth it for Ridge Racers.
2. Report results as NativeRes issues: title ID, log.txt, `gamefps=1` numbers, photos. That is the useful kind of contribution (b-lite).
3. Keep GePatch as the default for the three games, and close (d).

**First step (owner, on the Vita; the agent doesn't touch it):**

1. Back up `ur0:tai/config.txt`, `seplugins/plugins.txt`, `ux0:data/PSPEMUCFW/adrenaline.bin` and the three games' save data.
2. In `plugins.txt`, set the three GePatch lines to `off`.
3. Download v0.4.0's suprx (size must be 834,293 bytes). Copy it to `ur0:tai/adrenaline-native-res.suprx`. Add `*PSPEMUCFW` and that path to `ur0:tai/config.txt`, after checking that no `ux0:tai/config.txt` exists.
4. Create `ux0:data/nativeres/config.txt` with `gamefps=1`.
5. Reboot and start Adrenaline. Check that `ux0:data/nativeres/log.txt` ends without `ERROR`.
6. Boot each game fresh (no savestates) and pick Sharp. Play the GePatch test spots: Ridge Racers' race and nitro, Killzone's fog level, LocoRoco's first level. Note game fps, drawn and 1% low from the overlay, check PSVshell's ARM clock, and take photos.
7. Roll back as in section 3.
