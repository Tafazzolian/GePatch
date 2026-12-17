dev16 installed 2026-12-17 (sha256 7b67c8ee…f379), untested. Changes and reasons: STATUS "Last change" and Next 3 "dev16 plan". Rollback: upload `../vita-backup/2026-12-17-dev15c/ge_patch_dev.prx` (sha256 ad2da754…1bac) to `ux0:pspemu/seplugins/`.

[owner] Test dev16 (boot buttons are held at launch; no button = default boot):
1. **Ridge Racers, D-pad Down**, race at least 1 min (the one-frame capture is taken ~35 s after the first race frame). Photograph the screen at the spots of `165730` (dev15c, `../vita-logs/2026-12-17k/`). Expected: no boxed POSITION panel, no big number box; the labels, digits, tachometer and track map are back; the orange band is gone. Car painted as before.
2. **LocoRoco and Killzone, D-pad Down**, 1-2 min each including a menu and in-game HUD. The guard runs in every game with Down: look for any HUD element or text that is now half-size or sits in the top-left quarter (a photo if so). No crash expected.
3. **Frame-rate measurement** (STATUS Open threads): for each of the three games, three boots with ~1 min at the same spot (Ridge Racers: the same race and lap; LocoRoco: the same level; Killzone: the same mission): **D-pad Left** (game at PSP res, nothing patched, flips counted), **no button**, **D-pad Up**. Note which spot you used.
4. Send back `ux0:pspemu/ge_patch_dev.txt`, `ux0:pspemu/ge_patch_frame_UCES-00002_down.txt` (and the `_down` files of the other two games if they appear), plus the photos.

How to read it (agent):
- `dev16 t=… 2d guard: doubled= left= evict=; clut drops=` (Down only): Ridge Racers `left` > 0 = the guard is catching repeated draws; `clut drops` ~8 per frame (≈1200 per 5 s at 30 fps) = the palette theory is right; `evict` should stay near 0. LocoRoco/Killzone: `clut drops=0` expected.
- `clut 0a15b500 loaded from IGNORED target 0a15b500: its palette draws are dropped` once = the band's palette found. If instead the log names another address, or none: the capture's ` clut=` on draws 708-715 says where their palette comes from.
- Capture `_down`: draws like old 741-743 / 749-752 marked ` guard` with the same box before and after; old 708-715 as `dclt`.
- Band still there but `clut drops` > 0 → the band is another draw: find it in the capture. Boxes still there with `left=0` → the guard misses them (different vertex addresses per pass? check the boxes).
- Frame rate: compare `flips=` per 60 s, Left vs default vs Up, per game.

[owner] Optional: an L-boot (no plugins) photo of the player car's rear window at the same spot as `152959.jpg`, to check whether dev14's noisy reflection is just the native resolution.
[owner] Still open: does the default boot feel laggy in races? (Log: same ~29.8 fps in every build; the measurement above answers it better.)
[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
