dev28 installed on the Vita 2026-12-23 (commit 1679434, sha256 ab78ba72…de36, read back from the Vita), test owed. The device log has 15970 lines, so dev28 starts at line 15971. dev28 = L1 (LocoRoco's no-button boot keeps Y pivot 2048, like dev27's ↙) + S1 (R+△ polled every 2nd flip, so a quick tap is caught). How to read it: STATUS Next 3 "dev28".

[owner] Test (one run, ~10 minutes):
1. LocoRoco, **no button**, the level where the background vanished, ~3 minutes, moving the camera to its far edges. Compare with dev27: how often did it vanish (no button on dev27 = the old rate; ↙ on dev27 = what L1 should give)? On a vanish, tap R+△ once, quickly (S1 check).
2. LocoRoco, **D-pad Down** held at launch (pivot 3048 = dev27's no button), same spot, ~2 minutes, for the A/B. Skip it if step 1 is clearly better than dev27's no button.
3. Ridge Racers and Killzone, **no button**, a minute each: nothing should change (both keep pivot 3048). One quick R+△ tap in each.
Send back `ux0:pspemu/ge_patch_dev.txt` and the new `ux0:pspemu/ge_patch_shot_*.bin` files.
[owner] After the test: R2, publish dev28 as the new stable release (recommended if LocoRoco is at least as good as dev27's ↙ and nothing else got worse), or keep dev25.

[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
