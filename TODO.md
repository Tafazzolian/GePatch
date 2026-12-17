dev17 installed 2026-12-17, untested (STATUS Last change). Send back `ux0:pspemu/ge_patch_dev.txt` plus photos; one boot per line below, about 1 min each.

[owner] dev17 test (boot button held at launch until the game starts):
1. Ridge Racers, D-pad **Down**: photo at the start line (compare `../vita-logs/2026-12-17l/173228.jpg`, slab from y≈395) and 2-3 in the race. Look for: the orange slab lower, smaller or gone; anything missing at the **top** of the screen (sky, bridge towers, roofs, tunnel ceilings); HUD and car as in dev16.
2. Ridge Racers, D-pad **Right** (new: PSP res, looks like a Left boot): one race minute. Should look like a normal PSP-res game; garbage on screen = a write I missed (say so).
3. Ridge Racers, D-pad **Up** or no button: one race minute (for the `walk` line at native res).
4. Killzone, **Right** and **Down**, about 1 min in a mission each; LocoRoco **Down** 1 min. Down: anything missing near the top of the screen?
5. Optional: LocoRoco Left, Killzone Left (completes the fps table).

How to read it (agent): the boot line says `Right held, dry walk` or `y pivot 3048`; `stats … flips=` per 5 s (×0.2 = fps) Right vs Left vs Up; `walk t=… per flip a+b us, max c us` (walker + cache flush per frame; 16 700 us = one frame at 60).

[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
[owner] Optional: an L-boot (no plugins) photo of the player car's rear window at the same spot as `152959.jpg`, to check whether dev14's noisy reflection is just the native resolution.
[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
