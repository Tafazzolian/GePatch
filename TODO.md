dev30 installed on the Vita 2026-12-23 (commit c384441, sha256 6e9e5d1a…cbcb, read back), test owed. The device log has 18483 lines, so dev30 starts at line 18484. dev30 = the X1 census for Ridge Racers' see-through road: it only measures, nothing on screen changes. No button = dev29. How to read it: STATUS Next 3 "dev30".

[owner] Test (~15 minutes):
1. Ridge Racers with **D-pad Down+Right** held at launch: one race. Press R+△ several times when the road or walls turn see-through (and once on a clean stretch).
2. Ridge Racers with **D-pad Down+Left**: one race. Is it smoother, the same, or slower than with no button? (This boot measures every frame, so a slowdown here is expected and is the number we want.)
3. LocoRoco with **D-pad Down+Right**: a level where the background vanishes; R+△ on a vanish.
Send back `ux0:pspemu/ge_patch_dev.txt` and the new `ge_patch_shot_*.bin` files.
[owner] R2: publish dev29 (nitro fix) as the new stable release? (recommended: tested, the no-button boot of dev30 is the same)
[owner] N5 (nitro flicker fix, STATUS Next 3 "dev28 nitro captures"): go for dev29?
[owner] dev28 is now the stable release (GitHub `dev28`); fallback `dev25`.

[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
