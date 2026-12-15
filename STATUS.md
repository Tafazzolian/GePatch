# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Owner runs **Adrenaline 7**. Test games: Ridge Racers (UCES-00002), Killzone: Liberation (UCUS-98646, the .cso), LocoRoco (UCES-00304, a control game that worked on upstream).

**Stage:** bisecting Ridge Racers. The Vita runs `ge_patch_up.prx` = unmodified upstream v0.2 rebuilt with our PSPDEV (GCC 15.2); worktree `../GePatch-upstream-build`, branch `upstream-gcc15`. game.txt: ge_patch 0, ge_patch_dev 0, ge_patch_up 1. VSH.TXT: ge_patch_dev 0.

**dev4 results (owner, 2026-12-16; log in `../vita-logs/2026-12-16c/`):** Killzone, LocoRoco and the XMB (dev3 in VSH, before rollback) are healthy with dev4. Ridge Racers is still broken: the race renders 1x in the top-left quarter, **also in R/upstream mode**. Only L (plugin off) works. No video switching during the race (log). The owner's working `ge_patch.prx` (backup in `../vita-backup/2026-12-16/`) is genuine v0.2: L-bypass import, no DrawSync NID, 14,350 bytes. Our rebuild of the same source is 11,206 bytes.

**Next:** owner races in Ridge Racers with ge_patch_up.
- **Broken** → the toolchain is the cause (GCC 15 codegen or UB in upstream code). Try `-O2 -fno-strict-aliasing`, then the gepatch-movie Docker digest (v20261001), then older flags; diff behaviour, then rebuild dev on the good settings.
- **Works** → the cause is in the dev changes that remain in R mode: in-hook log I/O (timing), video gating (native_frame_ready), the module-start handler, extra stats. Bisect by switching them off (e.g. a dev build with logging compiled out).
Restore after the test: game.txt ge_patch_up 0, ge_patch_dev 1.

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

**Updated:** 2026-12-16 (after dev4 test)
