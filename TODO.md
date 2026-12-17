dev18 built 2026-12-17, **not installed** (Vita offline; STATUS Stage). [agent] Install: back up the Vita's `ux0:pspemu/seplugins/ge_patch_dev.prx` (dev17, sha256 bdafea85…0dff) to `../vita-backup/2026-12-17-dev17/`, upload dev18, read it back (sha256 35157816…c8de). Send back `ux0:pspemu/ge_patch_dev.txt` plus photos.

[owner] dev18 test (boot button held at launch until the game starts), about 1 min of racing/play each:
1. Ridge Racers, D-pad **Down**: same as dev17 (HUD, slab as small as in dev17); fps should be at least dev17's.
2. Ridge Racers, **no button**: the fps and wait reference for Down.
3. Ridge Racers, D-pad **Left**: the wait timer at PSP res.
4. LocoRoco, D-pad **Down** (owed since dev17): anything missing near the top?

How to read it (agent): STATUS Next 3 "dev18"; lines `wait t=… per flip v+g us` (every boot), `dev16 … copy skips=` (Down), `stats … copies= flips=`.

[owner] Still owed from the dev17 plan: LocoRoco with D-pad **Down**, about 1 min: anything missing near the top of the screen? (Needed before Down's Y pivot can become a default anywhere.) Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] The Vita's PS+START screenshots of the dev17 boots came out black (also happened 3 times before); if it happens again, a phone photo of the screen works.

[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
[owner] Optional: an L-boot (no plugins) photo of the player car's rear window at the same spot as `152959.jpg`, to check whether dev14's noisy reflection is just the native resolution.
[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
