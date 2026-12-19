dev24 built and **installed** 2026-12-19 (read back, sha256 fdf78555…a5f0; dev23, never run, backed up to `../vita-backup/2026-12-19-dev23/`). [agent] After the test: copy `ux0:pspemu/ge_patch_dev.txt` (dev24 starts at line 10309), new `ux0:pspemu/ge_patch_shot_*.bin` (convert with `tools/shot2png.py`), any new `ge_patch_frame_*` files and Vita screenshots into `../vita-logs/<date>/`; read them with STATUS Next 3 "dev23" and "dev24".

[owner] dev24 test (hold the button(s) at launch until the game starts; same track each time; **R+△** = screenshot: hold R, press △; take 2-3 where the road or a wall turns see-through):
1. Ridge Racers, **no button**, ~2 minutes: does the game feel smoother (no small hitch every few seconds)? Any freeze at the race start? Nitro as in dev22 (no flashing)?
2. Ridge Racers, **Down+Left** (↙), ~1 minute: does anything near the camera look broken (the car or the close road vanishing, cut, or drawn through each other)? Is the see-through road/wall less, the same, or more than in 1? Screenshots at the same spots as in 1.
3. Ridge Racers, **Down+Right** (↘), ~2 minutes, same track: nothing should look different from 1 (it is a speed measurement).
4. Killzone and LocoRoco, each **no button** ~1 minute, then **Down** ~1 minute at the same place: is Down smoother? Anything missing or flickering with Down (HUD, menus, layers)? One R+△ screenshot per boot.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
