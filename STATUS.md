# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2. Owner runs **Adrenaline 7**. First targets: **Ridge Racers** and **Killzone: Liberation** (`ux0:pspemu/ISO/KillzoneLiberation.www.download.ir.cso`; Ridge Racers is probably `UCES00304.iso`, unverified, the log prints the ID).

**Stage:** dev2 built and installed on the Vita over FTP (2026-12-16), waiting for the owner's test. dev1 was never run on the device.

**Last change (2026-12-16), dev2 on top of dev1:**
1. The patch table also keeps the original FRAMEBUFPTR/WIDTH/PIXFORMAT words, so re-sent lists no longer report render target 0.
2. Fixes, on by default and off when R is held at game boot: (a) drop draws whose texture is in real VRAM (native buffers live there); (b) the render-target registry persists across lists and covers the whole target (pitch × 272 × bpp), not 0x400 bytes; (c) drop block transfers into real VRAM; a copy made from a render target counts as a render target.
3. Log adds: display buffers, textures in (fake) VRAM, block transfers, fixes on/off.

**Owner's symptoms (screenshots on ~/Desktop, 2026-12-15, upstream ge_patch):**
- Ridge Racers: menus and the 3D car in menus are fine. In a race: the car body is black and partly missing, and a band at the bottom-left (y 345-544, x 0-945) shows a second, darker sky/scene. Likely an off-screen render pass (reflection/env map) drawn into the shared native buffer, while the car's layer that samples it gets dropped. dev2 does not target this yet; first read the log (framebuf/display buffer lines).
- Killzone: the title screen is right in the left half (x < 480), with noise over it; the right half is pure noise. Suspects: textures or block transfers in real VRAM, or a post-process quad sampling a render target beyond upstream's 0x400-byte check. dev2's fixes target exactly these.

**Next:** owner plays both games with dev2 (normal, then R held at boot), then Claude fetches `ux0:pspemu/ge_patch_dev.txt` over FTP (`ftp://192.168.1.5:1337/ux0:/pspemu/ge_patch_dev.txt`, VitaShell FTP must be on) and picks dev3 from it.

**Open threads:**
- Ridge Racers off-screen pass: candidate dev3 = recognise display buffers (sceDisplaySetFrameBuf addresses) and drop draws to other 512-wide targets whose region is smaller than the screen. Rejected dropping all non-display targets: engines that draw the scene off-screen and composite it would go black.
- Experiment worth one build: Sony's GE emulator may accept render targets in main RAM (the FRAMEBUFWIDTH high byte is the address high byte, like textures). If so, off-screen passes could render at PSP res into fake VRAM and effects would come back.
- XMB: the owner allows GePatch in VSH.TXT once the video fix works. Wait until a game cutscene is confirmed with dev2; L held at Adrenaline/XMB boot skips the plugin if the XMB breaks.
- game.txt enables `nploader.prx`, which is not in seplugins (harmless, fails to load). Owner's original config: `~/Documents/Personal/gepatch/vita-backup/2026-12-16/`.
- Adrenaline 8 partition-11 risk, see AGENTS.md (not relevant on the owner's v7).
- Known gap: a game that copies an already-patched list to a new address gets it scaled twice.
- Later steps: copy the frame only at sceDisplaySetFrameBuf when the game flips regularly; copy through-mode vertices instead of the in-place marker (fails for 10/20-byte layouts).

**Updated:** 2026-12-16
