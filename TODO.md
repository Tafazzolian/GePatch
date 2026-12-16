# TODO

[owner] dev8 (3cee2f6, sha256 af0b61a8…722c) installed 2026-12-17 as `ux0:pspemu/seplugins/ge_patch_dev.prx` (verified by download). dev7 backup: `../vita-backup/2026-12-16-dev7/ge_patch_dev.prx`.

Test (Ridge Racers, no buttons at launch):
1. One race of 60 s or more, chase camera, photo with the car on screen; stay in the race 10 s after the photo (the dump is written every 10 s).
2. Optional reference: the same view with L held at launch (no plugins), a photo of the correct car.
3. Leave VitaShell FTP open (ftp://192.168.1.4:1337) so the agent fetches `ux0:pspemu/ge_patch_dev.txt` and `ux0:pspemu/ge_patch_dev_rt_UCES-00002.txt` into `../vita-logs/<date>/`.
Expected: the game runs as on dev7 (same picture, black car); the dev8 section of the log starts with `GePatchDev dev8 loaded … log+rt on`. If that line is missing or the game hangs at boot, reinstall the dev7 backup.
Reading the result: STATUS.md Next 1.
