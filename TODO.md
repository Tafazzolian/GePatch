dev30 tested 2026-12-23 (STATUS Next 3 "dev30 result"): the X1 census costs 12-20 ms per frame in Ridge Racers races, so X1 as designed is a no-go; Ridge Racers' holes are not yet tied to a triangle class (census flaw in the near-plane classes). The Vita runs dev30; its no-button boot is dev29.
[owner] X1: park it and keep the see-through as a known limit (recommended), or one more measurement build (dev31) to see whether a targeted fix could work (odds of a shipped fix ~15%)?
[owner] dev29 is now the stable release (GitHub `dev29`); fallbacks `dev28`, `dev25`. Optional: put dev29 back on the Vita (backup in `../vita-backup/2026-12-23-dev29/`), because dev30's census code only runs on ↙/↘.

[owner] Optional: which of Adrenaline's built-in filters (Sharp bilinear, Advanced AA, Scale2x; Ridge Racers with L held) looked best, and how far from GePatch's picture?

[owner] Stable fallback: GitHub release `dev25` (same prx in `../vita-backup/2026-12-19-dev25/`); older fallback tag `good-dev7`.

[owner] If the "GPU crash" at Adrenaline start comes back: try with PSVshell's Adrenaline profile set back to default (it reads as ARM 500 MHz); GePatch is not loaded at that point.
[owner] Optional: LocoRoco Left, and Killzone Left in the same mission as the dev17 Right/Down boots (fps table).
[owner] Filters (STATUS Open threads): try Adrenaline 8's built-in filters first (Sharp bilinear, Advanced AA, Scale2x) on Ridge Racers with an L boot; a new filter is a separate Vita-side project.
