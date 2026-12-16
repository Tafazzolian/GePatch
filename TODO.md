# TODO

[owner] Test dev9 (car-draw diagnostics, log only; 59fafc4, installed 2026-12-17; dev8 backup `../vita-backup/2026-12-17-dev8/`):
1. Ridge Racers, boot with no buttons held: first log line must read `GePatchDev dev9 loaded … log+rt on`.
2. Start a race; stay in it at least 60 s with opponents in view (the race intro counts too). Take one screenshot in the race.
3. Quit, then send back `ux0:pspemu/ge_patch_dev_rt_UCES-00002.txt` and `ux0:pspemu/ge_patch_dev.txt` (or leave FTP open).
Expected: same picture as dev8 (black bodies); only the dump file grows (new tables at its end). Report any hitch every ~10 s or slowdown.
