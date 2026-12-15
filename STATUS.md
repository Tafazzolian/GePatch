# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Owner runs **Adrenaline 7**. Test games: Ridge Racers (UCES-00002), Killzone: Liberation (UCUS-98646, the .cso), LocoRoco (UCES-00304, a control game that worked on upstream).

**Stage:** dev6 installed 2026-12-16 (game.txt: ge_patch_dev 1, ge_patch_up 0, ge_patch 0; VSH.TXT: ge_patch_dev 0). Awaiting the owner's Ridge Racers test.

**Ridge Racers bisect (owner, 2026-12-16; logs `../vita-logs/2026-12-16c`, `-16d`):** original v0.2 binary = baseline (full screen, old glitches). Upstream v0.2 built with our GCC 15 = baseline, so the toolchain is cleared. dev5 R+□ = corner, R+△ = full screen (only the old incomplete-car glitch), □ = corner. **Culprit: the video fallback** (inherited from gepatch-movie, its `main.c:328`).

**Cause (inferred from logs and screenshots, not yet confirmed on device):** GE registers persist from one list to the next. The fallback skips patching every list while a video plays, plus 1 s after. Ridge Racers re-sends its pixel format and drawing region around the attract video (it sends no screen commands per frame in 2D menus: `screen=0` in the stats), so after the video the GPU keeps the raw 5551 format and 480x272 clip. Everything after the first video is then clipped to the top-left quarter: dev3 screenshots `df-…011853` (race) and `gb-…011828` (menu, also colour-shifted). Upstream patches those lists.

**dev6 fix:** patchGeList records the last patched word of every command. On the first sceGeListEnQueue after a skipped (video) list, `restoreGeState` enqueues a small list at `RENDER_LIST+0x400` re-sending the patched pixel format, fb/depth pointers and widths, region, scissor, viewport and offset. Logged as `movie restore N regs: …` (first 4 times). Rejected scanning the skipped lists read-only (17 rewrite sites and duplicated jump logic). Rejected patching during the video, because sprite-drawn videos would then land in the native buffer while the PSP buffer is shown. Boot buttons: L off · R upstream screen and no drop rules · □ no log · △ no video fallback · ○ video detected but never switched or skipped.

**Next:** owner tests dev6 Ridge Racers, normal boot: menus after the attract video and a race. Full screen → confirm Killzone/LocoRoco unchanged, then re-check that intro videos still play. Still corner → ○ boot (if ○ fixes it, the skip causes it and the restore misses a register: check the `movie restore` line). Then: Killzone intro decoder, Killzone fps, XMB retest.

**Open threads:**
- Ridge Racers off-screen pass: candidate dev3 = recognise display buffers (sceDisplaySetFrameBuf addresses) and drop draws to other 512-wide targets whose region is smaller than the screen. Rejected dropping all non-display targets: engines that draw the scene off-screen and composite it would go black.
- Experiment worth one build: Sony's GE emulator may accept render targets in main RAM (the FRAMEBUFWIDTH high byte is the address high byte, like textures). If so, off-screen passes could render at PSP res into fake VRAM and effects would come back.
- XMB: VSH.TXT has `ge_patch_dev.prx 0` (rolled back after dev3). dev4 should fix the icons; the wave tearing may be upstream behaviour (copies on every list, no flip hook in the XMB). The owner has to opt in again.
- Killzone fps: measure. Candidates: per-command table lookups (~18k screen words/s) and in-hook logging. Compare a log-free build.
- Killzone intro video: find its decoder in the dev3 module log, then hook it like mpegbase.
- Patch-table evictions are high in Killzone (~12k per 5 s at 18k screen words/s). No double scaling seen yet (no doubled originals in the log). Grow the table if it shows up.
- game.txt enables `nploader.prx`, which is not in seplugins (harmless, fails to load). Owner's original config: `~/Documents/Personal/gepatch/vita-backup/2026-12-16/`.
- Adrenaline 8 partition-11 risk, see AGENTS.md (not relevant on the owner's v7).
- Known gap: a game that copies an already-patched list to a new address gets it scaled twice.
- Later steps: copy the frame only at sceDisplaySetFrameBuf when the game flips regularly; copy through-mode vertices instead of the in-place marker (fails for 10/20-byte layouts).

**Updated:** 2026-12-16 (dev6 installed)
