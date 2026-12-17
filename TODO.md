[owner] Test dev14 (installed 2026-12-17; STATUS.md Last change). Ridge Racers only, **D-pad Down** held at launch:
1. Play one race for at least a minute (several 10-s dumps). Photograph the player car at the start line and in the race, as before.
2. Car colour says what happened: **cyan** = no copy ever ran; **magenta** = copies run, but the env pass never drew; **the surroundings** (sky/trees, like the Left reference) = the copy works; with **green/yellow specks** = the copy carries the depth-like data too.
3. If the game freezes on entering the race: the GE hung on our CALL. Close it, note it; the log still has the `envcopy` lines.
4. Send `ux0:pspemu/ge_patch_dev.txt`, `ge_patch_envmap.bin`, `ge_patch_envmap_ram.bin`, `ge_patch_envmap_pre.bin` (all in `ux0:pspemu/`) and the photos.

dev13's D-pad Left reference boot is unchanged and stays the clean baseline.

[owner] Still open: does the default boot feel laggy in races? (Log: same ~29.8 fps in every build.)
[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
