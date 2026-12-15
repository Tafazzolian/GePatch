# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Test games: Ridge Racers (UCES-00002), Killzone: Liberation (UCUS-98646, the .cso), LocoRoco (UCES-00304, a control game that worked on upstream).

**Stage:** [owner] dev7 + isage Adrenaline 8.0.2 installed on the Vita (2026-12-16), **untested**: reboot the Vita, then re-test. dev6 was confirmed on FloW's Adrenaline 7.0 the same day (log `../vita-logs/2026-12-16e`): Ridge Racers full screen at native resolution (movie, menus, race), only the incomplete car model left (original v0.2 has it too); Killzone and LocoRoco healthy.

**Last change (2026-12-16):**
- Adrenaline 7.0 → 8.0.2 by the official update path (`../Adrenaline/readme.md:47`): the 4 files of the release VPK's `sce_module` copied to `ux0:app/PSPEMUCFW/sce_module` (VPK sha256 85d553f8…450d, matches GitHub's digest). eboot.bin, flash0-3 and the taiHEN config untouched (the kernel plugin path stays the same).
- Plugins: `vita/plugins.txt` uploaded as `ux0:pspemu/seplugins/plugins.txt`. GePatch dev only for the three title IDs, XMB off, npdrm_free off (v8 has its own NoDRM engine; the two would hook the same calls), nploader dropped (the file was never there). game.txt/VSH.TXT left in place for a rollback (v8 ignores them).
- dev7 = dev6 with upstream mode moved from R to **D-pad Up** (v8: R at launch execs BOOT.BIN, L skips all plugins, SELECT opens the VSH menu in the XMB).
- Backup of everything touched: `../vita-backup/2026-12-16-adrenaline7/` (sce_module, eboot.bin/pbp, adrenaline.bin, flash1/2, sce_sys, all of seplugins incl. the dev6 prx, ur0:tai/config.txt).

**Boot buttons (dev7):** L = no plugins at all (Adrenaline 8 itself, so GePatch logs nothing) · D-pad Up = upstream screen and no drop rules · □ no log · △ no video fallback · ○ video detect-only. R = Adrenaline 8 boots BOOT.BIN, not ours.

**Next (decided by the owner):**
1. [owner] Reboot the Vita, start Adrenaline, check the version in the XMB/recovery, then re-test Ridge Racers, Killzone, LocoRoco (and once with D-pad Up held), send `ux0:pspemu/ge_patch_dev.txt`. Check that `Force high memory layout` stays off in the recovery menu. Adrenaline settings may come back odd: v8.0.2 migrates only 7.1.7 configs (`user/main.c:649`), the 7.0 `adrenaline.bin` is read as is.
2. Ridge Racers' incomplete car model (also in upstream v0.2): likely a render-target or depth issue (race logs show nopfb 5-19k per 5 s = draws dropped for ignored render targets, e.g. fb 088000/256 fmt 3, 15b500/256, 1fc000/64).
3. Killzone intro decoder, Killzone fps, XMB retest.

**Rollback to 7.0:** upload the 4 files from `../vita-backup/2026-12-16-adrenaline7/ux0/app/PSPEMUCFW/sce_module/` back to `ux0:app/PSPEMUCFW/sce_module/` (and `flash1/config.adrenaline`, `adrenaline.bin` if v8 changed them), reboot. game.txt/VSH.TXT are still there; dev7 works on 7.0 too (R mode is now D-pad Up).

**Cause and fix of the dev5 Ridge Racers bug (confirmed):** GE registers persist across lists. The video fallback (from gepatch-movie, its `main.c:328`) skips patching during a movie and 1 s after, so Ridge Racers' pixel format and drawing region stayed at raw PSP values. dev6's `restoreGeState` re-sends the last patched words before the first list after the movie. Rejected alternatives: see the dev6 commit fe33f0b.

**Open threads:**
- Adrenaline 8 memory (checked at tag v8.0.2): by default p2 = 24 MB and p11 = 16 MB, so p11 is `0x0A000000-0x0AFFFFFF`, exactly GePatch's unallocated RAM. systemctrl's user allocations come from the top (`malloc.c`, PSP_SMEM_High); user-mode plugins load into p11 (`executable_patch.c:199`), i.e. at its bottom = GePatch's fake VRAM. None is enabled now (GePatch is a kernel module); any user-mode game plugin added later can corrupt or be corrupted.
- Pentazemin's own mpegbase CSC hooks (`cef/core/pentazemin/src/mpegbase_patch.c`) exist only after v8.0.2 (repo HEAD), not in the installed release. Check for clashes with our movie hooks when upgrading past 8.0.2.
- Ridge Racers off-screen pass: candidate = recognise display buffers (sceDisplaySetFrameBuf addresses) and drop draws to other 512-wide targets whose region is smaller than the screen. Rejected dropping all non-display targets: engines that draw the scene off-screen and composite it would go black.
- Experiment worth one build: Sony's GE emulator may accept render targets in main RAM (the FRAMEBUFWIDTH high byte is the address high byte, like textures). If so, off-screen passes could render at PSP res into fake VRAM and effects would come back.
- XMB: plugins.txt has `vsh, …ge_patch_dev.prx, off` (rolled back after dev3). dev4 should fix the icons; the wave tearing may be upstream behaviour (copies on every list, no flip hook in the XMB). The owner has to opt in again.
- Killzone fps: measure. Candidates: per-command table lookups (~18k screen words/s) and in-hook logging. Compare a log-free build.
- Killzone intro video: find its decoder in the dev3 module log, then hook it like mpegbase.
- Patch-table evictions are high in Killzone (~12k per 5 s at 18k screen words/s). No double scaling seen yet (no doubled originals in the log). Grow the table if it shows up.
- Owner's original (pre-GePatch) config: `../vita-backup/2026-12-16/`.
- Known gap: a game that copies an already-patched list to a new address gets it scaled twice.
- Later steps: copy the frame only at sceDisplaySetFrameBuf when the game flips regularly; copy through-mode vertices instead of the in-place marker (fails for 10/20-byte layouts).

**Updated:** 2026-12-16 (Adrenaline 8.0.2 + dev7 installed, awaiting test)
