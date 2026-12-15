# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Owner runs **Adrenaline 7**. Test games: Ridge Racers (UCES-00002), Killzone: Liberation (UCUS-98646, the .cso), LocoRoco (UCES-00304, a control game that worked on upstream).

**Stage:** dev4 installed on the Vita for games only (2026-12-16). VSH.TXT entry set back to 0 (dev3 broke the XMB). Waiting for the owner's test.

**dev3 results (owner, 2026-12-16; log + screenshots in `../vita-logs/2026-12-16b/`):**
- LocoRoco: fully fixed (fixed-pivot center).
- Killzone: good in-game, "a bit low fps". No upstream baseline to compare: upstream was all noise.
- Ridge Racers: the race renders at 1x into the top-left quarter (HUD too), with black and streaks elsewhere (shot `df-...011853`); no freeze this time. R held looked the same (R only turned off the drop rules then); L held (plugin off) runs fine at PSP res. Upstream (Dec 15) drew the race full screen at 2x. So the suspect is dev1's viewport/scissor scaling: upstream forced every pass to full screen.
- XMB (dev3 in VSH): icons vanished (the VRAM rule dropped the XMB's icon textures at 0x0411xxxx, which sit over GePatch's depth buffer but survive because the XMB never writes depth); the wave was torn and colour-shifted. The XMB never calls the display hook each frame; frames reach the screen through the per-list copies.

**Last change, dev4:** R held at game boot = "upstream mode" (forced full-screen viewport/offset/scissor/region exactly as v0.2, no drop rules; video fallback and log stay). Drop rules off automatically in the XMB (apitype >= 0x200).

**Next:** owner runs Ridge Racers twice: normal, and with R held. If R fixes it, the scaling is the culprit: find the Ridge Racers pass that needs full screen. Candidates: a 1x composite or copy pass, or a pass whose list is re-sent with values the table mis-classifies. An option: per-game upstream mode by disc ID (UCES-00002). Then retest the XMB with dev4 (VSH.TXT entry back to 1) if the owner wants.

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

**Updated:** 2026-12-16 (after dev3 test)
