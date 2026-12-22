dev27 built and **installed** 2026-12-22 (read back, sha256 d5903715…4619; dev26 backed up to `../vita-backup/2026-12-22-dev26/`). [agent] After the test: copy `ux0:pspemu/ge_patch_dev.txt` (dev27 starts at line 14764), new `ux0:pspemu/ge_patch_shot_*.bin` (convert with `tools/shot2png.py`) into `../vita-logs/<date>/`; read them with STATUS Next 3 "dev27".

[owner] dev27 test, one run. Hold the button(s) from launching the game until it starts. **R+△** (hold R, tap △) the moment a background part vanishes, and note where on screen it was (top, bottom, sides).
1. LocoRoco, the level where the background vanished, ~3 minutes on each boot: **no button**, then **D-pad Right**, then **Down+Left** (↙), then **Down+Right** (↘). Per boot: did the background vanish, how often?
2. Killzone, the fog level, ~1 minute at the same spot with **D-pad Left** (nothing patched, PSP resolution), then ~1 minute with **no button**: fps feel on each.
3. Optional: Ridge Racers, one race with no button: same as dev26?
Also: how often did the background vanish in dev26 (once in a few minutes, or less)?

[owner] R2 (publish dev26 as the new stable release) waits for the owner's go; dev27 adds only diagnostics and variants on button boots, so dev26 stays the candidate.
[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
