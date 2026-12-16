# GePatch dev fork: agent notes

Personal hobby fork of TheOfficialFloW/GePatch (GPL v2) for the owner's PS Vita (Adrenaline). Global rules: `~/Documents/Personal/AGENTS.md`. No HQ/INBOX notes for this one (owner's decision for home-folder side tasks).

- `master` = upstream v0.2 + "Add button bypass" (untouched). Work happens on `dev`; `git diff master` is the whole change. No remote of our own yet: commit, don't push.
- Neighbours in `~/Documents/Personal/gepatch/`: `gepatch-movie/` (cutscene fork, ported here), `Adrenaline/` (isage's v8, for reference: it reads `DRAW_NATIVE` and shows `0x0A400000`).

## Build and test
- `./build.sh`: runs `make test` (host unit tests for `scale.h`), then builds `ge_patch_dev.prx` with native PSPDEV (`psp-config` on PATH, `$PSPDEV`, or `~/Documents/Personal/shared/toolchain/pspdev`), else Docker with the pinned amd64 image.
- PSPDEV gets `systemctrl.h` and `-lpspsystemctrl_kernel` from its `psp-cfw-sdk` package (ARK's SDK): `sctrlHENPatchSyscall(void *, void *)`, `sctrlHENFindFunction` (aliased to `FindProc`).
- Nothing can be tested off the device. The owner sends back `ux0:pspemu/ge_patch_dev.txt` (appended across games) plus photos.
- Device: isage Adrenaline 8.0.2 since 2026-12-16 (FloW 7.0 before; backup `../vita-backup/2026-12-16-adrenaline7/`). VitaShell FTP at `ftp://192.168.1.4:1337` when the owner has it open (the address comes from DHCP: .5 until 2026-12-16, .4 since; ask if it doesn't answer); the owner allows installing plugins over it. VitaShell resolves paths against the current directory: use `/ux0:/…` in a client that CWDs (curl URLs `ftp://host:1337/ux0:/…` work). Install = upload `ge_patch_dev.prx` to `ux0:pspemu/seplugins/`; plugins are enabled in `vita/plugins.txt` (copy of the device's `ux0:pspemu/seplugins/plugins.txt`; keep both in step). Adrenaline 8 ignores game.txt/VSH.TXT, and an `EPIplugins.txt` there would take precedence over plugins.txt.

## Memory map (PSP RAM; "Force high memory layout" must be off)
`0x0A000000` fake VRAM (4 MB, handed to the game) · `0x0A400000` native display buffer (Adrenaline reads it) · `0x0A600000` unused (upstream VERTICES_BUFFER) · `0x0A800000` copy list. None of it is allocated: upstream just writes there.
- On isage's Adrenaline 8 that RAM is partition 11 (starts at `0x0A000000` with 24 MB user RAM; v8.0.2 default p2 24 MB + p11 16 MB, `systemctrl/src/main.c:294`). "Try Extra RAM" loads userland plugins at its bottom; Inferno's ISO cache and systemctrl's malloc allocate from its top. So other game plugins can collide with GePatch there; that's an upstream risk, not new. New state therefore goes in the module's own memory (the patch table is a 64 KB `.bss` array), never in that RAM.

## Decisions
- Viewport/offset/scissor/region are scaled ×2 (`scale.h`), not forced to full screen as upstream did, because forcing breaks split screen, letterboxing and 3D windows. The pivot is fixed at 2048, so the libGu default comes out the same as upstream's hardcoded values. Rejected an offset-dependent pivot: it made center scaling depend on command order (LocoRoco broke, dev2).
- Re-sent lists: a 4096-entry table (LRU eviction over 8 probes) keyed by list address stores the word we wrote; if the address still holds it, the list wasn't rebuilt, so it isn't scaled again. Rejected address-only tracking because most games rebuild lists in the same buffers every frame. Rejected markers in spare bits because float24 viewport words have none, and Sony's GE emulator's handling of OFFSET bits 16-23 is unknown.
- Texture-from-render-target check stays upstream's (per list, first 0x400 bytes). Rejected a persistent whole-target registry because games reuse render-target memory for textures (Ridge Racers' menus, dev2). Rejected recovering original framebuffer words through the patch table because the written value (ptr 0) is also a normal game value.
- Boot buttons (read once in `module_start`): upstream mode is D-pad Up (dev7), because on Adrenaline 8 R at launch execs BOOT.BIN and L skips all plugins; rejected SELECT (opens v8's VSH menu in the XMB) and × (the launch button). L stays as GePatch's off switch for Adrenaline 7.
- Logging is synchronous and capped (400 lines, first-seen values only, stats every 5 s, then every 60 s). Rejected a logging thread: it adds a thread to every game for little gain.
