# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Owner runs **Adrenaline 7**. Test games: Ridge Racers (UCES-00002), Killzone: Liberation (UCUS-98646, the .cso), LocoRoco (UCES-00304, a control game that worked on upstream).

**Stage:** bisecting Ridge Racers inside dev5 (installed 2026-12-16; game.txt: ge_patch_dev 1, ge_patch_up 0, ge_patch 0; VSH.TXT: ge_patch_dev 0).

**Bisect so far:**
- Owner's original v0.2 binary: race full screen at 2x with the old glitches (baseline).
- `ge_patch_up` = upstream v0.2 source built with our GCC 15.2 (worktree `../GePatch-upstream-build`, branch `upstream-gcc15`): **same as baseline** (owner, 2026-12-16). So the toolchain is not the cause.
- dev3/dev4 in normal mode and in R mode (upstream screen handling, no drop rules): the race renders 1x in the top-left quarter. So the cause is something dev keeps in R mode: log I/O inside GE hooks (prime suspect: dev2 froze at race start during a burst of ~100 texture log lines), the video fallback (MPEG hooks, native_frame_ready gating, display hook), or the small extras (stats, module-start handler, 68 KB .bss).

**dev5 bisect buttons (held at game boot, combinable):** L = plugin off · R = upstream screen + no drop rules · □ = no logging after the startup line · △ = no video fallback (no MPEG hooks, upstream display hook). The startup log line records the mode.

**Next:** owner runs Ridge Racers races: (1) R+□, (2) R+△, (3) □ alone. Interpretation:
- R+□ fixes it → logging. Move the log out of the GE hooks: an in-memory ring buffer flushed from the display hook, or a low-priority thread.
- R+△ fixes it → the video fallback. Find which part (gating vs hooks).
- Neither fixes it → R+□+△; if that's still broken, it's the extras or structure (compare against ge_patch_up).
- □ alone shows whether the scaled viewport mode works for Ridge Racers once the culprit is gone.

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

**Updated:** 2026-12-16 (after the ge_patch_up test)
