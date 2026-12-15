# STATUS

**Goal:** more PSP games at 960x544 in Adrenaline on the owner's Vita, by improving GePatch v0.2.

**Stage:** dev1 written and unit-tested on the host; not built yet (toolchain install waiting on the owner's approval), so not tested on the Vita.

**Last change (2026-12-16), dev1:**
1. Ported gepatch-movie 1.0.0's cutscene fallback (MPEG CSC hooks → PSP framebuffer during video) onto v0.2; L-at-boot skip kept.
2. Viewport scale/center, screen offset, both scissor corners and both region corners scaled ×2 instead of forced full screen; re-sent lists detected (see AGENTS.md).
3. Log `ms0:/ge_patch_dev.txt`: game ID, missing hooks, first-seen screen values, render targets and their IGNORED state, render-target textures (dropped draws), video transitions, periodic stats.
4. Modern PSPDEV fixes (`sceGuStart` int, `void *` syscall patching, `FindProc` alias); hooks skipped if a function isn't found.

**Next:** install a toolchain → build → owner tests dev1 on the target games → read the log.

**Open threads:**
- [owner] Adrenaline version and 3-5 games with symptoms: still not given, so the logging is generic, not game-specific.
- Known: framebuffer tracking reads ptr 0 when a list is re-sent (upstream rewrites FRAMEBUFPTR in place), so render-target detection is unreliable for static lists. Candidate fix: put the original FRAMEBUFPTR in the patch table as well.
- Later steps from the analysis: copy the frame only at sceDisplaySetFrameBuf for games that flip regularly; copy through-mode vertices instead of the in-place marker (fails for 10/20-byte layouts).

**Updated:** 2026-12-16
