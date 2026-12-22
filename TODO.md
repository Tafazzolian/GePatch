dev28 tested 2026-12-23 (log + owner + 4 shots; `../vita-logs/2026-12-23b/`, STATUS Next 3 "dev28 result") and published as the stable GitHub release. Still installed on the Vita. The device log has 17146 lines, so the next build starts at line 17147.

[owner] NativeRes test (installed 2026-12-23; GePatch is OFF for the three games until rollback):
1. Reboot the Vita, start Adrenaline. Pick Sharp (or Soft 2D) when it asks in the first game.
2. Boot each game fresh, no savestates (especially none made under GePatch): Ridge Racers (a race and nitro), Killzone (the fog level), LocoRoco (the vanish level). Note the fps overlay (game fps, drawn, 1% low), whether the see-through road, the vanishing background and the nitro look right, and PSVshell's ARM clock (NativeRes forces 444 MHz). Photos with a phone (Vita screenshots can come out black).
3. If file access hangs (a known NativeRes issue), reboot. Then tell the agent: it reads `ux0:data/nativeres/log.txt` and rolls back over FTP (remove the config line, delete the suprx, `ux0:data/nativeres/`, `seplugins/nativeres.prx` and its plugins.txt line, GePatch lines back on), unless NativeRes is the better choice.
[owner] Read the two investigation reports when they land: `docs/x1-guardband-clipping.md` (software clipping for the see-through, Fable spike) and `docs/adrenaline-native-res-review.md` (Divi-0's Adrenaline-side renderer); then decide dev29 (measurement build for X1, trying adrenaline-native-res on the Vita, or neither).
[owner] N5 (nitro flicker fix, STATUS Next 3 "dev28 nitro captures"): go for dev29?
[owner] dev28 is now the stable release (GitHub `dev28`); fallback `dev25`.

[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
