# TODO

**[owner] Test dev12** (installed 2026-12-17; dev11 backup `../vita-backup/2026-12-17-dev11/`):
1. Ridge Racers with **D-pad Down** held at launch: a race of at least 30 s (the env-map file and the order log need it). Screenshots behind your car (start line, mid-race) and one with opponents. Check: green/yellow spots gone? a thin black strip at the very bottom is expected.
2. Ridge Racers without buttons: unchanged from before (black cars).
3. Optional: LocoRoco or Killzone with Down: should run like a normal boot except the black bottom strip.
4. Say "done": the agent fetches `ge_patch_dev.txt`, `ge_patch_dev_rt_*.txt`, `ge_patch_envmap.bin` and the screenshots over FTP.

How to read it (agent): convert `ge_patch_envmap.bin` with `python3 tools/envmap.py <bin> <bmp>` (then `sips -s format png`) and look at the env map: a clean picture of the surroundings → any remaining spots come from sampling; green/yellow noise inside the map → the env pass itself (depth sharing, state). `order:` lines: is the env target (`T1fe000/64`) drawn before the main scene's clear (`C5`/`C7` on target 0 or 44000)? That decides option 2's design.

[owner] Still open: does the default boot feel laggy in races? (Log: same ~29 fps in every build.)
[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
