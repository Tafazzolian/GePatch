dev26 built and **installed** 2026-12-19 (read back, sha256 c39b0c3d…c355; dev25 backed up to `../vita-backup/2026-12-19-dev25/`). [agent] After the test: copy `ux0:pspemu/ge_patch_dev.txt` (dev26 starts at line 13813), new `ux0:pspemu/ge_patch_shot_*.bin` (convert with `tools/shot2png.py`), any new `ge_patch_frame_*` files into `../vita-logs/<date>/`; read them with STATUS Next 3 "dev26".

[owner] dev26 test (no button; same track or place as for dev25; R+△ = screenshot of anything odd):
1. Ridge Racers, ~2 minutes of racing on the dev25 track: fewer moments at half speed than dev25, or the same? Anything that looks different from dev25 (it should look identical)? Optional: hold L+R once during the race (one capture file, `_lr1`).
2. Killzone, ~1-2 minutes: as in dev25, nothing missing?
3. LocoRoco, ~1-2 minutes: as in dev25?
Still owed from dev25 (answer with this round): Killzone and LocoRoco with no button as smooth as dev24's Down? Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
