dev28 tested 2026-12-23 (log + owner + 4 shots; `../vita-logs/2026-12-23b/`, STATUS Next 3 "dev28 result") and published as the stable GitHub release. Still installed on the Vita. The device log has 17146 lines, so the next build starts at line 17147.

[owner] Optional test, ~45 min, low risk: Divi-0's NativeRes v0.4.0 on the Vita with GePatch off for the three games; checklist with backups and rollback in `docs/adrenaline-native-res-review.md` section 6 (note game fps, 1% low, PSVshell's ARM clock, photos).
[owner] Read the two investigation reports when they land: `docs/x1-guardband-clipping.md` (software clipping for the see-through, Fable spike) and `docs/adrenaline-native-res-review.md` (Divi-0's Adrenaline-side renderer); then decide dev29 (measurement build for X1, trying adrenaline-native-res on the Vita, or neither).
[owner] Next Ridge Racers run (N4): hold L+R during nitro when the dark flicker shows (frame capture).
[owner] dev28 is now the stable release (GitHub `dev28`); fallback `dev25`.

[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
