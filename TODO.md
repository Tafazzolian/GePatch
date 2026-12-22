dev30 tested 2026-12-23 (STATUS Next 3 "dev30 result"): the X1 census costs 12-20 ms per frame in Ridge Racers races, so X1 as designed is a no-go; Ridge Racers' holes are not yet tied to a triangle class (census flaw in the near-plane classes). The Vita runs dev30; its no-button boot is dev29.
X1 parked by the owner 2026-12-23 (see-through stays a known limit). dev29 is the stable release (GitHub `dev29`; fallbacks `dev28`, `dev25`) and runs on the Vita again (reinstalled 2026-12-23, read back).
dev31 installed on the Vita 2026-12-23 (commit d1adf27, sha256 580cd4e2…6317, read back), test owed. The device log has 19398 lines, so dev31 starts at line 19399. dev31 = K3: Killzone frame-time timers, measurement only (nothing on screen changes). No button = dev29. How to read it: STATUS Next 3 "Killzone fps, K3 plan".
[owner] Test (~5 minutes):
1. Killzone, no button: play 1 minute in the fog level.
2. Killzone with **D-pad Down+Left** held at launch: 1 minute at the same spot. Does it feel the same as step 1?
3. Ridge Racers with **D-pad Down+Left**: one race (known ~55-fps reference).
Then tell me; I pull the log over FTP.

[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
