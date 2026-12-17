dev20 built and **installed** 2026-12-18 (read back, sha256 3457aaf4…af7c; dev19 backed up to `../vita-backup/2026-12-18-dev19/`). [agent] After the test: copy `ux0:pspemu/ge_patch_dev.txt` (dev20 starts at line 7411) and the screenshots into `../vita-logs/<date>/`; read it with STATUS Next 3 "dev20".

[owner] dev20 test. Hold the button(s) at launch until the game starts. Ridge Racers boots on the **same track**, about **2 minutes of racing** each:
1. Ridge Racers, **no button**: should now look and run like dev19's Down (painted car, HUD, ~58 fps most of the race).
2. Ridge Racers, **Down+Left** (↙): is the see-through road/walls less or gone? Is anything near the camera missing (your car, close walls), or are objects drawn in front of/behind each other wrongly?
3. Ridge Racers, **Down+Right** (↘): smoother than 1, especially in the intro and heavy stretches? Anything broken?
4. Killzone or LocoRoco, **no button**, about 1 minute: unchanged from before (they must not get the Down set).
5. Optional: Ridge Racers with **L held** (no plugins), use nitro: does the dark flashing happen in the real game too?

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
