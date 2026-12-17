dev22 built and **installed** 2026-12-18 (read back, sha256 8ddc10a6…38cc; dev21 backed up to `../vita-backup/2026-12-18-dev21/`). [agent] After the test: copy `ux0:pspemu/ge_patch_dev.txt` (dev22 starts at line 9370), any new `ux0:pspemu/ge_patch_frame_UCES-00002*` files and the screenshots (`ux0:/picture/SCREENSHOT/<dir>/`, newest dirs) into `../vita-logs/<date>/`; read them with STATUS Next 3 "dev22".

[owner] dev22 test (hold the button(s) at launch until the game starts; about 2 minutes of racing each, same track, use nitro several times):
1. Ridge Racers, **no button**: during nitro, is the dark flashing gone? (Expected: the picture stays normal, without the real game's bright filter.) Any freeze of a few seconds when the race starts?
2. Ridge Racers, **Down+Right** (↘): during nitro, a bright filter like the real game (L boot), without flashing or garbage? Does nitro feel slower (frame drops) than in 1? If it looks wrong, hold **L+R** during nitro once (frame capture).
3. Optional: Killzone or LocoRoco, no button, ~1 minute: still unchanged? (dev22 changes nothing there.)

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
