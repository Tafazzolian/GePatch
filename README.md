# GePatch, native-resolution dev fork

A hobby fork of [TheOfficialFloW's GePatch](https://github.com/TheOfficialFloW/GePatch) (v0.2), the [Adrenaline](https://github.com/TheOfficialFloW/Adrenaline) plugin that renders PSP games at the PS Vita's native 960x544 instead of 480x272. The goal: more games that look right and run smoothly at native resolution, on Adrenaline 8 (isage's fork, 8.0.2).

Test games so far: **Ridge Racers** (UCES-00002), **Killzone: Liberation** (UCUS-98646) and **LocoRoco** (UCES-00304, a control game that already worked upstream).

## How we work

- One person owns the Vita and plays; an AI coding agent (Claude Code) reads the code, builds the plugin and reads the results. Nothing can be tested off the device, so every change is a numbered dev build (`dev1` … `dev31`) installed on the Vita over VitaShell's FTP, with the previous build backed up first.
- Each build carries **diagnostics**: a log on the memory card (`ux0:pspemu/ge_patch_dev.txt`: frame rate, time spent walking the game's GE lists, drop counters, first-seen render targets and textures), frame captures (every draw of one frame) and, since dev23, screenshots of what the plugin shows. After a test the agent copies them back and reads them next to the tester's notes.
- **Experiments go on boot buttons**, never silently into the default: holding a D-pad direction when a game starts picks the variant, so the default behaviour of games that already work stays as it was (rule since dev7: Killzone and LocoRoco must play as well as on `good-dev7`).
- The tester decides each step: the agent writes the result of a build and proposes the next options with odds and risks; the next build contains only what was approved.
- Everything lives in plain Markdown in this repo, so any person or agent can continue:
  - [`STATUS.md`](STATUS.md): stage, what each build changed, every test result, options, open threads;
  - [`TODO.md`](TODO.md): the current test plan;
  - [`AGENTS.md`](AGENTS.md): build and test rules, memory map, and every design decision with its reason and the rejected alternatives.

## What changed so far (branch `dev`; `master` is upstream v0.2)

- Viewport, offset, scissor and region words are scaled ×2 instead of forced to full screen (split screen, letterboxing and 3D windows keep their size); re-sent display lists are recognised so nothing is scaled twice.
- Cutscenes: the movie fix from gepatch-movie (sceMpegbase hooks) plus a GE state restore after a movie.
- Ridge Racers (its default boot, also D-pad Down for any game): the car's environment-map reflection works again (the map is drawn at PSP size in VRAM and copied to RAM by the GE), the HUD is fixed (2D re-doubling guard, palettes from dropped targets), one frame copy per frame, and the nitro passes that read stale memory are dropped. Races run at ~50-58 fps, against ~30 with upstream.
- Killzone and LocoRoco get the same set without a button since dev25 (one frame copy per frame instead of one per list).
- Known limit: near road and walls can turn see-through, because the GE discards triangles with a vertex outside its 4096-pixel drawing space, and doubling the picture halves the room around the screen. LocoRoco's background can lose big triangles at the camera's far edges for the same reason; since dev28 its default keeps the screen centred in that space (Y pivot 2048), which makes it rarer (being tested).

## Build and install

- Ready-made: the latest stable build is the [`dev29` release](https://github.com/Tafazzolian/GePatch/releases/tag/dev29) (the prx tested on the device, with install steps and known limits). Newer `dev` builds are experiments until the tester confirms them.
- `./build.sh` runs the host unit tests (`make test`) and builds `ge_patch_dev.prx` with [PSPDEV](https://github.com/pspdev/pspdev) (native if `psp-config` is on `PATH`, else the pinned Docker image).
- Copy `ge_patch_dev.prx` to `ux0:pspemu/seplugins/` and enable it per game in `ux0:pspemu/seplugins/plugins.txt` (Adrenaline 8 ignores game.txt); see [`vita/plugins.txt`](vita/plugins.txt). Keep Adrenaline's "Force high memory layout" off: the plugin uses the RAM at `0x0A000000`.

## Buttons

At launch (hold until the game starts): **L** = no plugins (Adrenaline) · **D-pad Up** = upstream mode · **D-pad Down** = the experimental set (the three test games get it without a button) · **Down+Left / Down+Right** = the current build's variants, if any (see `STATUS.md`) · **Left** = reference boot, nothing patched · **Right** = the old default (dev7 rules) · **□** = no log.

In a game: **R+△** = screenshot (`ux0:pspemu/ge_patch_shot_*.bin`, turned into PNG by `tools/shot2png.py`) · **L+R** = frame capture (Ridge Racers only).

## Credits and license

GePatch is by [TheOfficialFloW](https://github.com/TheOfficialFloW) (Andy Nguyen); the movie fix comes from [gepatch-movie](https://github.com/Startupingarage/gepatch-movie). This fork stays under the GPL v2 ([`LICENSE.TXT`](LICENSE.TXT), with the PSPSDK notice).

The original README, with its compatibility list and changelog: [TheOfficialFloW/GePatch](https://github.com/TheOfficialFloW/GePatch).
