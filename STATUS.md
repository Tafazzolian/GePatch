# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Owner runs **Adrenaline 7**. Test games: Ridge Racers (UCES-00002), Killzone: Liberation (UCUS-98646, the .cso), LocoRoco (UCES-00304, a control game that worked on upstream).

**Stage:** dev6 confirmed working (owner, 2026-12-16; log `../vita-logs/2026-12-16e`). Ridge Racers: attract movie plays, menus and race full screen at native resolution; only the incomplete car model remains, which original v0.2 has too. Killzone and LocoRoco unchanged (healthy). The log shows one `movie restore 15 regs` after the attract movie (psm 565, region/scissor 959x543, zbuf width 960).

**Cause and fix (confirmed):** GE registers persist across lists. The video fallback (from gepatch-movie, its `main.c:328`) skips patching during a movie and 1 s after, so Ridge Racers' pixel format and drawing region stayed at raw PSP values. dev6's `restoreGeState` re-sends the last patched words before the first list after the movie. Rejected alternatives: see the dev6 commit fe33f0b.

**Boot buttons (dev6):** L off · R upstream screen and no drop rules · □ no log · △ no video fallback · ○ video detect-only. On Adrenaline 8, R at launch boots BOOT.BIN and L skips all plugins, so move R mode to another button before upgrading.

**Next (decided by the owner):**
1. Adrenaline upgrade question (owner asked 2026-12-16): the Vita runs FloW's v7.0 (param.sfo APP_VER 00.00; sce_module: adrenaline_kernel 3887 B, adrenaline_user 235890 B). Recommendation given: upgrade to isage v8.0.2 (Adrenaline.vpk 512,233 B) now that dev6 is a good checkpoint, back up sce_module first, then re-test the three games + XMB. Awaiting the owner's go. Impact: plugins.txt replaces game.txt/VSH.TXT (Recovery → Advanced → Import classic plugins), per-title-ID plugin lines, GePatch incompatible with Force High Memory, Pentazemin hooks mpegbase CSC itself (check for clashes with our movie hooks), R-button clash.
2. Ridge Racers' incomplete car model (also in upstream v0.2): likely a render-target or depth issue (race logs show nopfb 5-19k per 5 s = draws dropped for ignored render targets, e.g. fb 088000/256 fmt 3, 15b500/256, 1fc000/64).
3. Killzone intro decoder, Killzone fps, XMB retest.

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

**Updated:** 2026-12-16 (dev6 confirmed; v8 question open)
