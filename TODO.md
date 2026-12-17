**dev15 crashed Adrenaline on its first boot (2026-12-17); dev14 is back on the Vita** (STATUS Next 3, "dev15 result"). The dev15 test plan below is on hold until a dev15b is approved and built.

[owner] Recovery:
1. Restart the Vita completely (hold Power → Restart, or Power Off and on). If your setup needs it, re-enable HENkaku first.
2. Start Adrenaline. Does it reach the XMB?
3. Launch Ridge Racers with no button held for about 30 s (dev14). Does it boot?
4. If step 2 still fails after a restart, it is not GePatch (GePatch isn't loaded in the XMB). Tell the agent before changing anything (Adrenaline 8's install files were unchanged by the crash, checked 2026-12-17).
[owner] Decide: build dev15b (STATUS Next 3 proposal)?

---

[owner] How to test dev15 (STATUS Last change, Next 3):
1. Ridge Racers, normal launch (no button): one race. Photos at about 0'05"-0'10" and at about 0'30". Keep racing for at least 1 minute after the race starts (the one-frame capture runs once, about 35 s after the race scene begins).
2. Ridge Racers, **D-pad Down** held at launch: the same race, photos at the same moments. If the composite is the cause, the orange slab and the boxed POSITION panel are gone here but not in step 1; the soft glow (bloom) goes too. The car stays painted as in dev14.
3. LocoRoco and Killzone: a minute each with a normal launch and with D-pad Down. Anything worse than dev7 (missing graphics, slowdowns)? (Owner's rule: their good state must stay.)
4. Send `ux0:pspemu/ge_patch_dev.txt`, `ge_patch_frame_UCES-00002.txt`, `ge_patch_frame_UCES-00002_down.txt`, `ge_patch_glow.bin`, `ge_patch_glow_down.bin`, `ge_patch_dev_rt_UCES-00002.txt` (all in `ux0:pspemu/`) and the photos.

How to read it: log `capture t=… draws= records= lost=` (lost > 0: the frame had more than 740 recorded entries); `inh=` in the Down boot's stats lines should be about 1 per frame (≈1755 per 60 s) in races and 0 in LocoRoco/Killzone; `glow … sum=…*` means `0a088000` changes, i.e. something writes it. In the frame file, find the draws whose `box … -> …` covers the slab/box areas of the photos (native px; PSP px ×2), and which draws after `C2` use `st=1`, `ab=1` with dst-alpha factors (bm src/dst nibble 4/5 = DST_ALPHA) or `am`/`rgbm` masks (the missing HUD).

[owner] Optional: an L-boot (no plugins) photo of the player car's rear window at the same spot as `152959.jpg`, to check whether dev14's noisy reflection is just the native resolution.
[owner] Still open: does the default boot feel laggy in races? (Log: same ~29.8 fps in every build.)
[owner] Optional: whether to try a Vita-side CPU overclock plugin (STATUS.md Open threads).
