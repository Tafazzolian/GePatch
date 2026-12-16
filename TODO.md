# TODO

[owner] dev8 (3cee2f6, sha256 af0b61a8…722c) built, not installed (Vita offline 2026-12-16). Install: open VitaShell FTP, then upload `ge_patch_dev.prx` to `ux0:pspemu/seplugins/` (back up the device's dev7 prx first to `../vita-backup/2026-12-16-dev7/`).

Test (Ridge Racers, no buttons at launch):
1. One race of 60 s or more, chase camera, photo with the car on screen; stay in the race 10 s after the photo (the dump is written every 10 s).
2. Optional reference: the same view with L held at launch (no plugins), a photo of the correct car.
3. Send back `ux0:pspemu/ge_patch_dev.txt` and `ux0:pspemu/ge_patch_dev_rt_UCES-00002.txt` (or leave FTP open).
Expected: the game runs as on dev7 (same picture, black car); the log's first line says `dev8 loaded … log+rt on`.
