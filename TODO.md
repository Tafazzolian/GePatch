# TODO

**[owner] Test dev13** (installed 2026-12-17; dev12 backup `../vita-backup/2026-12-17-dev12/`):
1. Ridge Racers with **D-pad Left** held at launch: the game should look exactly like an L boot (PSP resolution, healthy car). Race for at least 30 s. One screenshot behind your car is enough.
2. Ridge Racers with **D-pad Down** held: race again for at least 30 s on the same track if you can, so both env maps show the same place. A screenshot behind your car.
3. Say "done": the agent fetches `ge_patch_dev.txt`, `ge_patch_envmap_ref.bin` (Left), `ge_patch_envmap.bin` (Down) and the screenshots over FTP.

How to read it (agent): `python3 tools/envmap.py <bin> <bmp> [565|5551]`, then `sips -s format png`. Compare the reference map with experiment A's (both as 565): same kind of picture = the env pass draws it right and the car reads it wrongly (next: with Down keep the game's own main-buffer format 5551, STATUS Next 1); different = experiment A's env pass draws it wrong (depth/state). Check the log for `Left held, reference boot` and `envref` lines (a changing sum means the map is redrawn).

[owner] Still open: does the default boot feel laggy in races? (Log: same ~29.8 fps in every build.)
[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
