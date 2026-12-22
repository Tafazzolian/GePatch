dev29 installed on the Vita 2026-12-23 (commit 04deb7b, sha256 2f6d405f…9eef, read back), test owed. The device log has 17503 lines, so dev29 starts at line 17504. dev29 = N5: Ridge Racers' nitro dark flicker fix. NativeRes is rolled back and GePatch is on again for the three games. How to read it: STATUS Next 3 "dev29".

[owner] Test (~10 minutes):
1. Reboot the Vita first (NativeRes's taiHEN line was removed; it only goes away after a reboot).
2. Ridge Racers, no button: a race with several nitros, also in heavy stretches where the frame rate drops. Is the dark flicker gone? If it still shows, hold L+R during it (frame capture).
3. Killzone and LocoRoco, no button, a minute each: should be exactly as dev28.
Send back `ux0:pspemu/ge_patch_dev.txt` and any new `ge_patch_frame_*`/`ge_patch_shot_*` files.

[owner] X1 (software clipping, `docs/x1-guardband-clipping.md` §7), after the NativeRes test: (1) still wanted for Ridge Racers, LocoRoco, or neither? (2) OK to use RAM 0x0A600000-0x0A7FFFFF for data the GE reads (extends the p11 rule in AGENTS)? (3) dev29 boots as in §6.1 (no button = dev28, ↙ GE probe + census, ↘ census every 8th frame)?
[owner] N5 (nitro flicker fix, STATUS Next 3 "dev28 nitro captures"): go for dev29?
[owner] dev28 is now the stable release (GitHub `dev28`); fallback `dev25`.

[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
