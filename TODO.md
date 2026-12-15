# TODO

## [owner] Awaiting test: Adrenaline 8.0.2 + GePatch dev7 (installed 2026-12-16)

Reboot the Vita first (the new Adrenaline kernel module loads at boot).

1. Adrenaline 8 itself: the bubble starts, the XMB shows 8.0.2 (System Settings or recovery), your screen/scale settings are sane (fix them in Adrenaline settings if not; backup in `../vita-backup/2026-12-16-adrenaline7/`). In the recovery menu `Force high memory layout` must be off.
2. Plugins from `plugins.txt`: Ridge Racers, Killzone, LocoRoco each load GePatch (the log `ux0:pspemu/ge_patch_dev.txt` shows `GePatchDev dev7 loaded` for each). Other games no longer load GePatch at all.
3. Ridge Racers: attract movie, menus and race full screen as on dev6 (car model still incomplete, known).
4. Killzone and LocoRoco: as healthy as on dev6.
5. D-pad Up held at launch (after pressing ×): log says `screen upstream(up)`, the game looks like upstream v0.2. R held now makes Adrenaline boot BOOT.BIN; L held disables all plugins (no GePatch log line).
6. Any PSN (EBOOT.PBP) game you play: still starts with Adrenaline's built-in NoDRM (npdrm_free is off in plugins.txt).

Send back `ux0:pspemu/ge_patch_dev.txt` and photos of anything wrong.
