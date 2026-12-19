dev25 built and **installed** 2026-12-19 (read back, sha256 4242c259…76e5; dev24 backed up to `../vita-backup/2026-12-19-dev24/`). [agent] After the test: copy `ux0:pspemu/ge_patch_dev.txt` (dev25 starts at line 12469), new `ux0:pspemu/ge_patch_shot_*.bin` (convert with `tools/shot2png.py`), any new `ge_patch_frame_*` files into `../vita-logs/<date>/`; read them with STATUS Next 3 "dev25".

[owner] dev25 test (no button unless said; same track or place each time; R+△ = screenshot):
1. Ridge Racers, ~2 minutes of racing: fewer moments where it drops to half speed than in dev24? Anything new broken?
2. Killzone, ~2 minutes, **no button**: as smooth as dev24 with Down? Anything missing? Then ~1 minute with **D-pad Right** (the old behaviour) at the same place for comparison.
3. LocoRoco, ~2 minutes, **no button**: as smooth as dev24 with Down? Then ~1 minute with **D-pad Right**.
4. Optional, 10 minutes: Ridge Racers with **L** held (no GePatch, PSP resolution), Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x): which looks best, and how far from GePatch's picture is it?

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
