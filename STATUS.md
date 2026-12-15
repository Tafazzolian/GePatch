# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Owner runs **Adrenaline 7**. Test games: Ridge Racers (UCES-00002), Killzone: Liberation (UCUS-98646, the .cso), LocoRoco (UCES-00304, a control game that worked on upstream).

**Stage:** dev3 installed on the Vita over FTP (2026-12-16), enabled in game.txt **and VSH.TXT** (XMB, owner allowed it once cutscenes worked). Waiting for the owner's test.

**dev2 results (owner, 2026-12-16; log in `../vita-logs/2026-12-16/`, screenshots in `shots/`):**
- Cutscenes play now (video fallback works: RR log shows video-begin/idle), except Killzone's intro. No mpegbase hooks were installed in Killzone, so it uses another decoder.
- Killzone almost perfect in-game, thanks to the real-VRAM texture rule: the game hardcodes 0x04xxxxxx (display buffer 0x04000000, textures 0x04044000/0x04144000).
- Ridge Racers worse: menus broken, race start froze. Cause of the menus: dev2's persistent full-size render-target registry. RR decodes video into 0x0A088000 (8888) and then reuses that memory for menu textures, which got dropped. Freeze cause unknown.
- LocoRoco blank except text: dev1 bug. The center pivot came from the latest offset, and libGu's init list sets offset 0, so the center scaled 2048 → 4096 and the 3D landed off-screen.

**Last change, dev3:** center/offset scaled around a fixed pivot of 2048 (order-independent, regression test added); registry back to upstream (per list, 0x400 bytes); dev2's original-word recovery for FRAMEBUFPTR/FORMAT removed (our written ptr 0 is also a normal game value, so it misread double buffers); log of started module names (first 48). Kept: real-VRAM texture rule and VRAM transfer rule (R at boot = off).

**Next:** owner tests dev3 (TODO.md), then Claude fetches the log over FTP and analyses it. If RR still freezes, ask for an R-held run to separate the VRAM rule from dev1 scaling.

**Open threads:**
- Ridge Racers off-screen pass: candidate dev3 = recognise display buffers (sceDisplaySetFrameBuf addresses) and drop draws to other 512-wide targets whose region is smaller than the screen. Rejected dropping all non-display targets: engines that draw the scene off-screen and composite it would go black.
- Experiment worth one build: Sony's GE emulator may accept render targets in main RAM (the FRAMEBUFWIDTH high byte is the address high byte, like textures). If so, off-screen passes could render at PSP res into fake VRAM and effects would come back.
- XMB: dev3 is enabled in VSH.TXT (2026-12-16). If the XMB breaks: hold L while Adrenaline starts, or set the line to 0 with VitaShell. The owner said "the XMB runs at high res" before VSH.TXT had GePatch; unclear what they saw.
- Killzone intro video: find its decoder in the dev3 module log, then hook it like mpegbase.
- Patch-table evictions are high in Killzone (~12k per 5 s at 18k screen words/s). No double scaling seen yet (no doubled originals in the log). Grow the table if it shows up.
- game.txt enables `nploader.prx`, which is not in seplugins (harmless, fails to load). Owner's original config: `~/Documents/Personal/gepatch/vita-backup/2026-12-16/`.
- Adrenaline 8 partition-11 risk, see AGENTS.md (not relevant on the owner's v7).
- Known gap: a game that copies an already-patched list to a new address gets it scaled twice.
- Later steps: copy the frame only at sceDisplaySetFrameBuf when the game flips regularly; copy through-mode vertices instead of the in-place marker (fails for 10/20-byte layouts).

**Updated:** 2026-12-16 (after dev2 test)
