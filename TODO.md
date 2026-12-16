# TODO

**[owner] Test dev10 on Ridge Racers** (installed 2026-12-17; dev9 backup `../vita-backup/2026-12-17-dev9/`):
1. Hold **D-pad Down** while launching Ridge Racers (keep holding until the game's first screen). Go to car select (car should be red as before), then a race; take screenshots at the start line and mid-race, ideally one close behind your car.
2. Then once without any button (default boot): check races no longer lag (dev9 tables are compiled out) and nothing else changed.
3. Send back `ux0:pspemu/ge_patch_dev.txt`, `ux0:pspemu/ge_patch_dev_rt_UCES-00002.txt` and the screenshots.

How to read it (agent):
- `envram … ram=0/32 … changed` (RAM sums change, tail stays 32/32 magenta) → the GE renders into main RAM. Then: car painted → env pass was the missing paint (fix found; next is making it the default and checking the other games); car still black → paint theory wrong, but main-RAM targets work (big for other off-screen effects); go to STATUS option B.
- `ram=32/32` and `tail` changes → the GE ignores the address high byte (rendered into real VRAM); expect magenta car reflections. Fallback in STATUS Next 1 (render into the native buffer, block-transfer to RAM).
- Both stay 32/32 with `3d=` > 0 → env draws are not landing anywhere: check the `env draw` line (want scale 32/-32, centre 32/32, scissor2 63,63).
- `after env` line not 480/-272, 480/272, 959,543, or the race shows only in the top-left quarter → main pass's screen words were walked while the env target was current (order problem); needs the pending-words fix-up.
- Game freezes when the race starts → GE emulator rejects a RAM target; boot without Down.

[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
