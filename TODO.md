dev21 built and **installed** 2026-12-18 (read back, sha256 44fd213d…c0bb; dev20 backed up to `../vita-backup/2026-12-18-dev20/`). [agent] After the test: copy `ux0:pspemu/ge_patch_dev.txt` (dev21 starts at line 8644), the capture files `ux0:pspemu/ge_patch_frame_UCES-00002*_lr*.txt` and the screenshots into `../vita-logs/<date>/`; read them with STATUS Next 3 "dev21".

[owner] dev21 test (hold the button(s) at launch until the game starts; about 2 minutes of racing each, same track):
1. Ridge Racers, **no button**: painted car, working HUD, smooth (like dev19's Down)? During the race, while **nitro** is on, press and hold **L+R together** for a second; release; do it again in a later nitro (up to 3 times).
2. Ridge Racers, **Down+Left** (↙): see-through road/walls less than in 1? Anything near the camera missing (your car, close walls), anything drawn in the wrong order?
3. Optional: Killzone or LocoRoco, no button, ~1 minute: still unchanged?

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
