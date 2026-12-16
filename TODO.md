# TODO

**[owner] Test dev11 on Ridge Racers** (installed 2026-12-17; dev10 backup `../vita-backup/2026-12-17-dev10/`):
1. Hold **D-pad Down** while launching Ridge Racers. Car select, then a race: screenshots at the start line, mid-race close behind your car, and one with opponents' cars in view.
2. Look for: car colours (red/livery with reflections, not black or magenta); any depth problem (scenery or cars drawn through each other, flicker, holes) anywhere on screen; anything odd in the top-left corner.
3. Send back `ux0:pspemu/ge_patch_dev.txt`, `ux0:pspemu/ge_patch_dev_rt_UCES-00002.txt` and the screenshots (or just say "done": the agent fetches them over FTP).
4. [owner] Still open from dev10: does the default boot feel laggy in races? (Log: same ~29.6 fps as dev8/dev9.)

How to read it (agent):
- `refl=` thousands per 5 s, `map=0/32 … changed`, `retex` > 0 at first → the reflection reads the live env map. Cars painted correctly → fix works; next: decide whether depth move + env rule become the default boot (rule is specific to target `1fe000/64`), then check Killzone/LocoRoco with Down to be sure the depth move is harmless.
- Magenta cars again + `map=32/32` → env pass not drawing into 0x1FE000 (check `env draw`/`3d=`).
- Broken depth across the screen (only with Down) → the GE wants the depth buffer 8 KB-aligned; alternative: move the colour buffer instead, or render the env map into the color buffer's tail.
- `vramtex` > 0 with wrong textures on screen → a texture inherited our 0x04 high byte; fix by restoring the game's high byte at the next TEXADDR0 without a TEXBUFWIDTH0.
- Freeze → boot without Down, report.

[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
