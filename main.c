#include <pspsdk.h>
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspge.h>
#include <pspgu.h>

#include <stdio.h>
#include <string.h>

#include <pspinit.h>

#include <systemctrl.h>

// The PSPDEV psp-cfw-sdk systemctrl.h names it sctrlHENFindFunction.
#ifndef FindProc
#define FindProc sctrlHENFindFunction
#endif

#include "ge_constants.h"
#include "scale.h"
#include "x1.h"

// Development build: own module name, file name and log, so it can sit
// next to the original ge_patch.prx (enable only one of them).
PSP_MODULE_INFO("GePatchDev", 0x1007, 1, 0);
#define GEPATCH_DEV_VERSION "dev31"

#define DRAW_NATIVE 0xABCDEF00

#define PITCH 960
#define WIDTH 960
#define HEIGHT 544
#define PIXELFORMAT GE_FORMAT_565

#define FAKE_VRAM 0x0A000000
#define DISPLAY_BUFFER 0x0A400000
#define VERTICES_BUFFER 0x0A600000
#define RENDER_LIST 0x0A800000

#define VRAM_DRAW_BUFFER_OFFSET 0x04000000
#define VRAM_DEPTH_BUFFER_OFFSET 0x04100000
#define VRAM_1KB 0x041ff000

// Every line opens, appends and closes the file, so lines are capped per
// session to keep memory-card writes out of most frames.
#define LOG_PATH "ms0:/ge_patch_dev.txt"
#define LOG_MAX_LINES 600 // dev19: 5-s stats for 3 minutes

static int log_lines_left = LOG_MAX_LINES;

// dev23 (Q1, the Down set): each card write costs ~30 ms (dev22 result), so
// lines collect in RAM and go out in one open/append/close at each 5-s
// report, at the first flip, or when the buffer is 3/4 full. A crash loses
// the last <= 5 s of lines. Other boots write every line directly (dev7 rule).
static int log_buffered = 0;
static char log_buf[4096];
static u32 log_len = 0;

static u32 log_write_us, log_write_n; // dev31 (K3): card write time, every boot
static __attribute__((noinline)) void logWrite(const char *msg, u32 len) {
  int k1 = pspSdkSetK1(0);
  u32 t0 = sceKernelGetSystemTimeLow();
  SceUID fd = sceIoOpen(LOG_PATH, PSP_O_WRONLY | PSP_O_CREAT, 0777);

  if (fd >= 0) {
    sceIoLseek(fd, 0, PSP_SEEK_END);
    sceIoWrite(fd, msg, len);
    sceIoClose(fd);
  }
  log_write_us += sceKernelGetSystemTimeLow() - t0;
  log_write_n++;
  pspSdkSetK1(k1);
}

static __attribute__((noinline)) void logFlush(void) {
  if (log_len) {
    logWrite(log_buf, log_len);
    log_len = 0;
  }
}

void logmsg(const char *msg) {
  u32 len = strlen(msg);

  if (!log_buffered) {
    logWrite(msg, len);
    return;
  }
  if (log_len + len > sizeof(log_buf))
    logFlush();
  if (len > sizeof(log_buf)) {
    logWrite(msg, len);
    return;
  }
  memcpy(log_buf + log_len, msg, len);
  log_len += len;
  if (log_len > sizeof(log_buf) * 3 / 4)
    logFlush();
}

// One shared line buffer, not 200 bytes on the caller's stack (dev15c): the
// hooks run on the game thread's kernel stack, and dev15's bigger flip-hook
// frame (696 bytes vs 632 in dev9, the largest that booted) crashed Ridge
// Racers at its first flip. Two threads logging at once can garble a line;
// snprintf is bounded, so nothing worse.
static char log_msg[200];
#define log(...) \
do { \
  if (log_lines_left > 0) { \
    log_lines_left--; \
    snprintf(log_msg, sizeof(log_msg), __VA_ARGS__); \
    logmsg(log_msg); \
    if (log_lines_left == 0) { \
      logmsg("log line limit reached\n"); \
      logFlush(); \
    } \
  } \
} while (0)

// Log a value only the first time it is seen (bounded set per kind).
#define SEEN_MAX 48
typedef struct {
  u32 value[SEEN_MAX];
  u32 count;
  u32 dropped;
} SeenSet;

static int firstSeen(SeenSet *set, u32 value) {
  u32 i;
  for (i = 0; i < set->count; i++) {
    if (set->value[i] == value)
      return 0;
  }
  if (set->count < SEEN_MAX) {
    set->value[set->count++] = value;
    return 1;
  }
  set->dropped++;
  return 0;
}

static SeenSet seen_screen, seen_framebuf, seen_fbtex, seen_tex, seen_xfer, seen_display;

// Hold D-pad Up at game boot for "upstream mode": viewport/offset/scissor/region
// forced to full screen exactly as GePatch v0.2 did, and no drop rules.
// The video fallback and logging stay. For A/B tests without reinstalling.
// Not R (dev4-dev6): on Adrenaline 8, R at launch makes the CFW boot BOOT.BIN,
// and L skips all plugins; SELECT opens its VSH menu in the XMB.
static int fixes_enabled = 1;
static int upstream_screen = 0;
// Bisect switches (dev5), buttons held at game boot:
//   SQUARE   = no logging after the startup line (no file I/O in GE hooks)
//   TRIANGLE = no video fallback (no MPEG hooks, display hook as upstream)
static int video_fallback = 1;
//   CIRCLE   = detect video but never switch the display (log only)
static int video_switch = 1;

// ---- Experiment A (hold D-pad Down at boot; dev10, reworked in dev11) ----
// Ridge Racers renders a 64x64 565 environment map at VRAM offset 0x1fe000
// every frame and the car's reflection pass (projection mapping) samples
// it; GePatch dropped both (the target is not 512/960 wide, and real VRAM
// is full of the native buffers), so race cars show only their dark base
// pass. dev10 proved the reflection pass is the cars' paint (livery came
// back) and that the GE ignores the FRAMEBUFWIDTH high byte: render
// targets can't be in RAM, the env map was drawn into real VRAM 0x041fe000.
// dev11 moved the native depth buffer 4 KB down to make room: the emulator
// seems to align it to 8 KB (depth over the colour buffer's last rows: a
// noisy line and slowdowns in LocoRoco/Killzone), and cars got green/yellow
// artifacts. dev12, with Down held: depth stays at 0x04100000; the env map
// is drawn at PSP resolution at the game's own offset 0x1FE000, which
// overlaps only the depth buffer's last rows (row 541 from x=832 on), and
// every scaled pass is limited to native rows 0-540 (ENV_MAX_Y), so nothing
// writes depth there; the bottom 3 rows of the screen stay black. dev13
// showed depth-like data (native pitch) overwriting the map in VRAM. dev14:
// the GE copies the map to RAM right after the env pass (envCopySwap) and
// the reflection samples that copy at 0x0A1fe000, where the game's texture
// words point (dev11/12's retarget to VRAM is gone). Default boot
// unchanged. Off in upstream mode and in the XMB.
static int env_ram = 0;
#define ENV_FBP 0x1fe000 // target offset as the game sets it (dev8/dev9 dumps)
#define ENV_W 64
#define ENV_BYTES (ENV_W * 64 * 2)
#define ENV_RAM_ADDR (FAKE_VRAM | ENV_FBP)   // where the game's texture words point
#define ENV_VRAM_ADDR (0x04000000 | ENV_FBP) // where the GE draws it
#define ENV_MAX_Y 540 // last native row scaled passes may touch with experiment A
#define ENV_PATTERN 0xF81FF81F // magenta in 565: shows up if the env pass never draws
#define ENV_CYAN 0x07FF07FF    // cyan in 565, in the RAM copies: shows up if no copy runs
// dev14 sublists (BASE+CALL targets) and the pre-env copy, next to the
// restore list in p11: the GE is proven to run lists there (copy and
// restore lists), unlike kernel RAM (AGENTS.md memory map).
#define ENVCOPY_POOL (RENDER_LIST + 0x800) // ENVCOPY_MAX sublists of 64 bytes
#define ENVCOPY_WORDS 16
#define ENVCOPY_MAX 16
#define ENV_PRE_ADDR (RENDER_LIST + 0xC00) // 8 KB: the map before the env pass
// Reasons a target switch was not swapped (envCopySwap).
#define ESK_GAP 0   // FRAMEBUFPTR/WIDTH not adjacent
#define ESK_SPLIT 1 // pair split over stall updates: the GE may have run its first word
#define ESK_OFFSET 2 // OFFSETADDR set (CALL adds it)
#define ESK_DEPTH 3  // already 2 CALLs deep (the GE keeps 2 return addresses)
#define ESK_FULL 4   // sublist pool full
#define ESK_STACK 5  // walker stack full
#define ESK_N 6
// Native depth buffer (ZBUFPTR is rewritten to it; dev11 moved it, dev12 not).
static u32 depth_base = VRAM_DEPTH_BUFFER_OFFSET;
// Last native row of scaled scissor/region corners.
static u32 max_row = HEIGHT - 1;
// dev17 (Down): pivot of the Y centre/offset words (scale.h PIVOT_Y_DOWN):
// the native screen sits higher in the 4096-px drawing space, more room
// below it (guard-band theory for Ridge Racers' orange slab).
static int pivot_y = PIVOT;
static int rr_default = 0;   // dev21 (R1b): Ridge Racers (UCES-00002) got the Down set without a button
static int rr_pending = 0;   // ...decided at the first list (disc0 isn't readable in module_start)
// dev22 (N3a/N3b, Down set): Ridge Racers' nitro filter is 8 full-screen 2D
// passes that sample the other display buffer (the previous frame). At native
// res that buffer is stale fake VRAM, so N3a drops the passes; N3b (Down+Right)
// fills the buffer with a 2:1 downscale of the previous native frame (the
// display copy) and keeps them. STATUS Next 3 "dev21 result".
// dev23: N3b removed (its CPU fill cost 23.6 ms per nitro frame and showed
// black frames, dev22 result); the passes are always dropped (N3a).
static u32 disp_addr[2];                  // the last two distinct buffers flipped
static u32 flip_serial;                   // flips since boot
static u32 last_flip_us;                  // dev24 (C1): time of the last flip
static int copy_qid = -1;                 // queue id of the last frame copy
// dev25: the near-plane push (G2d) and the timer switch (Q2) are gone
// (dev24 result); Down+Left and Down+Right are plain Down.
static int old_default = 0; // dev25 (P2): D-pad Right = the dev7 rules, no Down set

// dev17: D-pad Right = dry walk, the frame-rate split (STATUS Next 3). The
// GE hooks walk every list with the default rules, but nothing is written
// (list words, vertices) and nothing is copied; the game keeps real VRAM,
// so it runs at PSP res. Real-VRAM addresses are read as fake VRAM, so the
// decisions (and their counters) match a default boot. Every write into a
// game list goes through PUT.
static int dry_walk = 0;
static const char *boot_kind = "none"; // dev23: in screenshot names
static volatile u32 dry_sum; // keeps the dry vertex reads
#define PUT(p, v) do { if (!dry_walk) *(p) = (v); } while (0)

static u32 dryAddr(u32 a) {
  return dry_walk && (a & 0x0f000000) == 0x04000000 ? FAKE_VRAM | (a & 0x1fffff) : a;
}

// dev12: order of render-target switches, clears and flips over two frames
// of a race, for the copy-to-RAM alternative (does the env pass come before
// the main scene's clear?). 0 idle, 1 armed (starts at the next flip),
// 2 recording, 3 done.
#define ORD_MAX 60
static struct {
  u32 a; // (type << 24) | value: 'T' target offset, 'C' clear flags, 'F' flip
  u32 b; // (width << 16) | draws walked since the previous event
} ord[ORD_MAX];
static u32 ord_n, ord_state, ord_draws, ord_flips;
// Env target is the current render target (GE register: persists across lists).
static int env_now = 0;
// Set when the target switches from env to another; the next draw logs its state.
static int env_left = 0;
// OFFSETX/Y: the game's value and the word the GE holds (1/16 pixel).
static u32 ofs_game[2], ofs_cur[2];
static struct {
  u32 filled;       // magenta written into the VRAM env map once
  u32 draws3d, draws2d; // draws to the env target since the last report
  u32 sampled;      // kept draws sampling 0x0A1fe000, the RAM copy (reflection pass)
  u32 env_reports;  // reports with env draws (arms the order log at 2)
  u32 vramtex;      // kept textured draws reading real VRAM
  u32 last_sum, last_ram, last_pre;
  u32 swaps[2];     // [0] pre, [1] post: pairs swapped for BASE+CALL since the last report
  u32 runs[2];      // sublist calls walked (new swaps and re-walked static lists)
  u32 skips[ESK_N]; // switches not swapped, since boot
  u32 skips_logged; // bitmask (reason * 2 + post): first one of each logged
  u32 first_logged; // bitmask (post): first swap logged
} envs;
static SeenSet seen_envdraw, seen_envscreen;

// Last framebuffer pixel format the game set (original, before rewrite).
static u32 game_fb_format = GE_FORMAT_565;

// Render targets seen in the current list: start address and the bytes
// treated as "inside" (0x400, as upstream). dev2 kept them across lists and
// over the whole target; Ridge Racers reuses render-target memory for
// textures, so that dropped its menus.
#define FBREG_MAX 32
static struct {
  u32 addr;
  u32 size;
  u32 ignored; // dev15: last switch to it was an IGNORED target
} fbreg[FBREG_MAX];
static u32 fbreg_count;

// Real VRAM holds GePatch's native color and depth buffers. Default boot:
// color 0x000000-0x0FF000, depth 0x100000-0x1FF000 (so this bound also
// covers 4 KB of free space and misses depth's last 4 KB; STATUS Open
// threads). Experiment A: depth 0x0FF000-0x1FE000, the bound is exact and
// 0x1FE000-0x200000 holds the env map. Anything the game reads from or
// copies into the rest is garbage or corrupts the native picture. Covers
// the VRAM mirrors too.
static int inNativeVram(u32 addr) {
  return (addr & 0x0f000000) == 0x04000000 && (addr & 0x1fffff) < 0x1fe000;
}

// Counters for the periodic "stats" line; reset after each report.
static struct {
  u32 lists;      // sceGeListEnQueue calls
  u32 heads;      // sceGeListEnQueueHead calls
  u32 stalls;     // stall updates that were patched
  u32 prims;      // PRIM/BEZIER/SPLINE seen
  u32 nop_fb;     // draws dropped: render target width not 512/960
  u32 nop_tex;    // draws dropped: texture is another render target
  u32 nop_inh;    // dev15, of nop_tex: texture inherited across a target switch
  u32 through;    // through-mode (2D) PRIMs, vertices doubled in place
  u32 screen;     // viewport/offset/scissor/region words scaled
  u32 resent;     // ...left alone because the list was re-sent unchanged
  u32 evict;      // patch-table evictions (risk of double scaling)
  u32 copies;     // native frame copies queued
  u32 flips;      // sceDisplaySetFrameBuf calls
  u32 overflow;   // CALL stack overflows (sub-list skipped)
  u32 nop_clut;   // dev16 (Down): draws dropped, palette from an IGNORED target
  u32 v2d_dbl;    // dev16 (Down): 2D draws doubled with the guard on
  u32 v2d_skip;   // ...left alone: positions we doubled already
  u32 v2d_evict;  // ...guard-table evictions (a static buffer may get doubled again)
  u32 walks;      // dev17 (S1): walker calls timed
  u32 walk_us;    // ...time in the walker, cache flush excluded
  u32 flush_us;   // ...time in its cache flush after each walk
  u32 walk_max;   // ...largest walker + flush time between two flips
  u32 copy_skips; // dev18 (B1, Down): EnQueue copies skipped, nothing drawn since the last copy
  u32 nop_disp;   // dev22 (N3a): previous-frame passes dropped
  u32 vbl_us;     // dev18 (S2): time in sceDisplayWaitVblank*
  u32 vbl_calls;
  u32 sync_us;    // ...time in sceGeDrawSync/sceGeListSync
  u32 sync_calls;
  u32 words;      // dev19 (D1): list words walked
  u32 mtx_words;  // ...of them matrix data (bone/world/view/proj/tgen)
  u32 tex_words;  // ...texture address/width words (render-target checks)
  u32 t2d_us;     // ...time in 2D (through-mode) draws: guard, doubling
  u32 scr_us;     // ...time in screen words (viewport/offset/region/scissor)
} stats;

// dev19 (D1): timed walker sections. dev26 (W1): each section is closed at
// the end of its own case (2D draw: after the PRIM case's do-while, which
// every exit leaves), not by a check at every list word.
// Statics, not locals: the walker's stack frame stays as it was.
static u32 sec_t0;
static int sec_kind; // 0 none, 1 2D draw, 2 screen word

static __attribute__((noinline)) void secClose(void) {
  u32 dt = sceKernelGetSystemTimeLow() - sec_t0;
  if (sec_kind == 1)
    stats.t2d_us += dt;
  else
    stats.scr_us += dt;
  sec_kind = 0;
}

static __attribute__((noinline)) void secOpen(int kind) {
  sec_kind = kind;
  sec_t0 = sceKernelGetSystemTimeLow();
}


static u32 walk_frame_us; // walker + flush time since the last flip

// ---- dev8: render-target diagnostics (log only, no behaviour change) ----
// STATUS.md Next 1: Ridge Racers' car body renders black. Theory: the car
// samples an off-screen render target whose draws GePatch drops, either in
// the same list (draw dropped by ignore_texture) or in an earlier one (draw
// kept, reads never-written fake VRAM). Records, per distinct key, every
// dropped draw (target, texture) and every kept textured draw that samples
// a render target seen earlier this session or uses environment/projection
// mapping. The table is rewritten to RT_LOG_PREFIX<game id>.txt every 10 s
// while it changes. Nothing here feeds back into the drop rules.

#define RT_LOG_PREFIX "ms0:/ge_patch_dev_rt_"

static int diag_enabled = 1; // off with SQUARE: no recording, no dump file
// dev8 render-target tables (rt_seen, fbmap, diag) and their dump file:
// compiled out since dev15b to cut the module's memory (dev15 crashed at
// boot, STATUS Next 3; the frame capture supersedes them). 1 brings them back.
#define RT_DIAG 0
static char game_id[11];
static u32 diag_t0;

// GE registers as last walked, never cleared (the GE keeps them across
// lists; state.ge_cmd is cleared for every list).
static u32 ge_shadow[256];

static u32 diagNow(void) {
  return (sceKernelGetSystemTimeLow() - diag_t0) / 1000000U;
}


// Original framebuffer words per FRAMEBUFWIDTH word address. A re-sent list
// holds our rewritten words (ptr 0, width 0 or 960), so without this every
// re-sent target would log as 000000/0.
#define FBMAP_SIZE 128
static struct {
  u32 addr, written, fbp, fbw, fmt;
} fbmap[FBMAP_SIZE];

// Words patchGeList leaves in a list: width 960 (drawn) or 0 (ignored),
// high byte 0x04. A game's own FBW never has width 0 or 960.
static int fbwLooksPatched(u32 fbw) {
  u32 v = fbw & 0xffffff;
  return v == ((VRAM_DRAW_BUFFER_OFFSET >> 24) << 16) ||
         v == (((VRAM_DRAW_BUFFER_OFFSET >> 24) << 16) | 960);
}

#define TGT_IGNORED 1
#define TGT_RAM 8     // experiment A: env target in real VRAM at PSP res
#define TGT_RESENT 2  // re-sent list, original words from fbmap
#define TGT_UNKNOWN 4 // re-sent list, original no longer in fbmap

// Current render target; persists across lists like the GE register.
static struct {
  u32 off, width, fmt, flags;
} cur_tgt = { 0, 0, 0, TGT_UNKNOWN };

// Every render target seen this session (VRAM offset, width, format).
#define RT_MAX 32
typedef struct {
  u32 off, width, fmt, ignored, pairs, first_s, last_s;
} RtEntry;
static RtEntry rt_seen[RT_MAX];
static u32 rt_count, rt_full, rt_gen;

// ignored: TGT_IGNORED and/or TGT_RAM bits, accumulated per target.
static void rtNote(u32 off, u32 width, u32 fmt, int ignored, u32 now) {
  u32 i;
  RtEntry *e;
  for (i = 0; i < rt_count; i++) {
    e = &rt_seen[i];
    if (e->off == off && e->width == width && e->fmt == fmt) {
      e->pairs++;
      e->last_s = now;
      e->ignored |= ignored;
      return;
    }
  }
  if (rt_count == RT_MAX) {
    rt_full++;
    return;
  }
  e = &rt_seen[rt_count++];
  e->off = off;
  e->width = width;
  e->fmt = fmt;
  e->ignored = ignored;
  e->pairs = 1;
  e->first_s = e->last_s = now;
  rt_gen++;
}

// Called when a FRAMEBUFPTR/FRAMEBUFWIDTH pair is complete, after
// patchGeList has written its final words.
// tflags: 0 (drawn), TGT_IGNORED or TGT_RAM.
static void diagTarget(u32 fbp, u32 fbw, u32 *fbw_addr, int tflags) {
  u32 slot = ((u32)fbw_addr >> 2) & (FBMAP_SIZE - 1);
  u32 fmt = game_fb_format;
  u32 flags = tflags;

  if (!RT_DIAG || !diag_enabled)
    return;

  if (fbmap[slot].addr == (u32)fbw_addr && fbmap[slot].written == fbw) {
    fbp = fbmap[slot].fbp;
    fbw = fbmap[slot].fbw;
    fmt = fbmap[slot].fmt;
    flags |= TGT_RESENT;
  } else if (fbwLooksPatched(fbw)) {
    cur_tgt.off = 0xffffff;
    cur_tgt.width = fbw & 0xffff;
    cur_tgt.fmt = 0;
    cur_tgt.flags = flags | TGT_UNKNOWN;
    return;
  } else {
    fbmap[slot].addr = (u32)fbw_addr;
    fbmap[slot].fbp = fbp;
    fbmap[slot].fbw = fbw;
    fbmap[slot].fmt = fmt;
  }
  fbmap[slot].written = *fbw_addr;

  cur_tgt.off = fbp & 0xffffff;
  cur_tgt.width = fbw & 0xffff;
  cur_tgt.fmt = fmt;
  cur_tgt.flags = flags;
  rtNote(cur_tgt.off, cur_tgt.width, fmt, tflags, diagNow());
}

// Registry target holding a texture address (fake or real VRAM), with the
// offset into it. Target height is unknown: 272 lines are assumed, so a
// large offset can be an ordinary texture stored after a small target.
static int rtFind(u32 tex, u32 *delta) {
  static u32 cached_tex = 0xffffffff, cached_gen = 0xffffffff, cached_delta;
  static int cached = -1;
  u32 off, i;
  int best = -1;

  if (tex == cached_tex && rt_gen == cached_gen) {
    *delta = cached_delta;
    return cached;
  }

  if ((tex & 0x0fc00000) == FAKE_VRAM)
    off = tex & 0x3fffff;
  else if ((tex & 0x0f000000) == 0x04000000)
    off = tex & 0x1fffff;
  else
    off = 0xffffffff;

  if (off != 0xffffffff) {
    for (i = 0; i < rt_count; i++) {
      u32 w = rt_seen[i].width ? rt_seen[i].width : 512;
      u32 size = w * (rt_seen[i].fmt == GE_FORMAT_8888 ? 4 : 2) * 272;
      if (off >= rt_seen[i].off && off < rt_seen[i].off + size &&
          (best < 0 || rt_seen[i].off > rt_seen[best].off))
        best = i;
    }
  }

  cached_tex = tex;
  cached_gen = rt_gen;
  cached = best;
  cached_delta = best >= 0 ? off - rt_seen[best].off : 0;
  *delta = cached_delta;
  return best;
}

// A texture that really reads a render target starts at it or has the same
// row stride in bytes (counted in nibbles: CLUT4 is half a byte per texel).
// Filters out textures uploaded after a target and inside the 272-line guess.
static int rtSampled(int r, u32 delta, u32 bufw, u32 tfmt) {
  static const u8 tex_nibbles[8] = { 4, 4, 4, 8, 1, 2, 4, 8 };
  if (r < 0)
    return 0;
  if (delta == 0)
    return 1;
  return tfmt < 8 &&
         bufw * tex_nibbles[tfmt] == rt_seen[r].width * (rt_seen[r].fmt == GE_FORMAT_8888 ? 8 : 4);
}

enum { DK_DROP_FB, DK_DROP_TEX, DK_KEPT_RT, DK_KEPT_MAP, DK_KEPT };

#define DIAG_MAX 96
typedef struct {
  // key
  u32 tgt_off, tex;
  u16 tgt_width, bufw;
  u8 kind, tgt_fmt, tfmt, tmode, through;
  // last seen
  u8 tgt_flags;
  s8 rt_idx;
  u32 rt_delta, texsize, texfunc, blend, vtype;
  u32 count, first_s, last_s;
} DiagEntry;
static DiagEntry diag[DIAG_MAX];
static u32 diag_count, diag_full, diag_dirty;
static int diag_last = -1;

static int diagMatch(const DiagEntry *e, const DiagEntry *k) {
  return e->kind == k->kind && e->tgt_off == k->tgt_off && e->tgt_width == k->tgt_width &&
         e->tgt_fmt == k->tgt_fmt && e->tex == k->tex && e->bufw == k->bufw &&
         e->tfmt == k->tfmt && e->tmode == k->tmode && e->through == k->through;
}

// dev9 car tables: compiled out since dev10, because the per-draw table and
// its ~40 KB dump every 10 s made races lag. Set to 1 to bring them back.
#define CAR_DIAG 0
static void carDraw(void); // dev9, below

// kind: DK_DROP_FB / DK_DROP_TEX for a dropped draw, DK_KEPT for one that is
// drawn (recorded only if it samples a known target or uses env/proj mapping).
// Every kept 3D draw also goes to carDraw.
static void diagDraw(int kind) {
  DiagEntry k;
  DiagEntry *e = NULL;
  u32 tme, tex = 0, bufw = 0, tfmt = 0, tmode = 0, delta = 0, i;
  int r = -1;

  if (!RT_DIAG || !diag_enabled)
    return;

  if (CAR_DIAG && kind == DK_KEPT && !(ge_shadow[GE_CMD_VERTEXTYPE] & GE_VTYPE_THROUGH_MASK))
    carDraw();

  tme = ge_shadow[GE_CMD_TEXTUREMAPENABLE] & 1;
  if (tme) {
    tex = ((ge_shadow[GE_CMD_TEXBUFWIDTH0] & 0x0f0000) << 8) | (ge_shadow[GE_CMD_TEXADDR0] & 0xffffff);
    bufw = ge_shadow[GE_CMD_TEXBUFWIDTH0] & 0xffff;
    tfmt = ge_shadow[GE_CMD_TEXFORMAT] & 0xf;
    tmode = ge_shadow[GE_CMD_TEXMAPMODE] & 3;
    r = rtFind(tex, &delta);
  }

  if (kind == DK_KEPT) {
    int sampled = tme && rtSampled(r, delta, bufw, tfmt);
    if (!tme || (!sampled && tmode == 0))
      return;
    kind = sampled ? DK_KEPT_RT : DK_KEPT_MAP;
  }

  k.kind = kind;
  k.tgt_off = cur_tgt.off;
  k.tgt_width = cur_tgt.width;
  k.tgt_fmt = cur_tgt.fmt;
  k.tex = tex;
  k.bufw = bufw;
  k.tfmt = tfmt;
  k.tmode = tmode;
  k.through = (ge_shadow[GE_CMD_VERTEXTYPE] & GE_VTYPE_THROUGH_MASK) != 0;

  if (diag_last >= 0 && diagMatch(&diag[diag_last], &k)) {
    e = &diag[diag_last];
  } else {
    for (i = 0; i < diag_count; i++) {
      if (diagMatch(&diag[i], &k)) {
        e = &diag[i];
        diag_last = i;
        break;
      }
    }
  }

  if (!e) {
    if (diag_count == DIAG_MAX) {
      diag_full++;
      return;
    }
    diag_last = diag_count;
    e = &diag[diag_count++];
    *e = k;
    e->count = 0;
    e->first_s = diagNow();
  }

  e->count++;
  e->last_s = diagNow();
  e->tgt_flags = cur_tgt.flags;
  e->rt_idx = r;
  e->rt_delta = delta;
  e->texsize = ge_shadow[GE_CMD_TEXSIZE0];
  e->texfunc = ge_shadow[GE_CMD_TEXFUNC];
  e->blend = ((ge_shadow[GE_CMD_ALPHABLENDENABLE] & 1) << 28) |
             ((ge_shadow[GE_CMD_LIGHTINGENABLE] & 1) << 24) | (ge_shadow[GE_CMD_BLENDMODE] & 0xffffff);
  e->vtype = ge_shadow[GE_CMD_VERTEXTYPE];
  diag_dirty = 1;
}

// ---- dev9: car-draw diagnostics (log only, no behaviour change) ----
// Compiled out since dev10 (CAR_DIAG, defined with the dev8 code above).

// dev8 showed the black car body is not a dropped draw or an empty render
// target: the body pass is kept and still comes out black. Records every
// kept 3D draw whose vertex type has normals (car meshes use vt=0x142; the
// scenery's 0x19f has none) with the state that can turn a textured, lit
// mesh black: texture and CLUT contents (sampled: all zero or not), texfunc,
// blend with FIX colours, material/ambient/light colours, depth, stencil,
// alpha test and masks (the native buffer is 565, so stencil and
// destination alpha of a 5551 game are gone). Plus a census of all kept 3D
// draws per vertex type, in case the body pass has no normals.

// CLUT as last loaded (LOADCLUT copies it on chip; CLUTADDR may change after).
static u32 car_clut_addr, car_clut_blocks;

static void diagClutLoad(u32 data) {
  car_clut_addr = ((ge_shadow[GE_CMD_CLUTADDRUPPER] & 0x0f0000) << 8) |
                  (ge_shadow[GE_CMD_CLUTADDR] & 0xffffff);
  car_clut_blocks = data & 0x3f;
}

// Registers snapshotted per draw; ST_CLUT/ST_CLUTBLK are appended after them.
static const u8 car_cmds[] = {
  GE_CMD_TEXSIZE0, GE_CMD_TEXMODE, GE_CMD_CLUTFORMAT, GE_CMD_TEXENVCOLOR,        // 0-3
  GE_CMD_TEXLEVEL, GE_CMD_TEXFILTER, GE_CMD_BLENDFIXEDA, GE_CMD_BLENDFIXEDB,     // 4-7
  GE_CMD_MATERIALUPDATE, GE_CMD_MATERIALEMISSIVE, GE_CMD_MATERIALAMBIENT,        // 8-10
  GE_CMD_MATERIALALPHA, GE_CMD_MATERIALDIFFUSE, GE_CMD_MATERIALSPECULAR,         // 11-13
  GE_CMD_AMBIENTCOLOR, GE_CMD_AMBIENTALPHA, GE_CMD_LIGHTMODE,                    // 14-16
  GE_CMD_LIGHTENABLE0, GE_CMD_LIGHTENABLE1, GE_CMD_LIGHTENABLE2, GE_CMD_LIGHTENABLE3, // 17-20
  GE_CMD_LDC0, GE_CMD_LDC1, GE_CMD_LDC2, GE_CMD_LDC3,                            // 21-24
  GE_CMD_ZTESTENABLE, GE_CMD_ZTEST, GE_CMD_ZWRITEDISABLE, GE_CMD_MINZ, GE_CMD_MAXZ, // 25-29
  GE_CMD_CULLFACEENABLE, GE_CMD_CULL,                                            // 30-31
  GE_CMD_STENCILTESTENABLE, GE_CMD_STENCILTEST, GE_CMD_STENCILOP,                // 32-34
  GE_CMD_ALPHATESTENABLE, GE_CMD_ALPHATEST, GE_CMD_MASKRGB, GE_CMD_MASKALPHA,    // 35-38
  GE_CMD_LOGICOPENABLE, GE_CMD_LOGICOP, GE_CMD_FOGENABLE, GE_CMD_COLORTESTENABLE, // 39-42
};
#define ST_CMDS (sizeof(car_cmds))
#define ST_CLUT ST_CMDS
#define ST_CLUTBLK (ST_CMDS + 1)
#define ST_N (ST_CMDS + 2)

#define PROBE_ZERO 1 // a sample read all zero
#define PROBE_DATA 2 // a sample read non-zero data
#define PROBE_BAD 4  // address outside RAM/VRAM, not read

#define CAR_MAX 96
typedef struct {
  // key (target address left out: display buffers alternate every frame)
  u32 vtype, tex, texfunc, blend;
  u16 bufw;
  u8 tfmt, tmode, tme, lit, fbfmt;
  // last seen
  u8 tex_probe, clut_probe;
  u32 tgt_off, tgt_width, tgt_flags;
  u32 tex_w[2], clut_w[2];
  u32 st[ST_N];
  u32 varies[2]; // bit per st[] field: value changed between draws
  u32 count, first_s, last_s, probe_s;
} CarEntry;
static CarEntry car[CAR_MAX];
static u32 car_count, car_full;
static int car_last = -1;

// Kept 3D draws per vertex type.
#define VTC_MAX 32
static struct {
  u32 vtype, n, lit, tme, ab, first_s, last_s, last_tex;
} vtc[VTC_MAX];
static u32 vtc_count, vtc_full;

// Reads 32 words spread over [addr, addr+bytes) through the uncached mirror
// (what the GE sees). Returns PROBE_ZERO, PROBE_DATA or PROBE_BAD; w[0..1]
// get the first two words.
static int probeMem(u32 addr, u32 bytes, u32 *w) {
  u32 a = addr & 0x0fffffff, base, limit, step, i, any = 0;

  if ((a & 0x0f000000) == 0x04000000) {
    a &= 0x1fffff;
    base = 0x44000000;
    limit = 0x200000;
  } else if (a >= 0x08400000 && a < 0x0B000000) {
    base = 0x40000000;
    limit = 0x0B000000;
  } else {
    return PROBE_BAD;
  }
  a &= ~3u;
  if (bytes < 8)
    bytes = 8;
  if (bytes > limit - a)
    bytes = limit - a;
  if (bytes < 8)
    return PROBE_BAD;

  w[0] = *(volatile u32 *)(base | a);
  w[1] = *(volatile u32 *)(base | (a + 4));
  any = w[0] | w[1];
  step = (bytes / 32) & ~3u;
  if (step < 4)
    step = 4;
  for (i = 0; i < 32 && i * step + 4 <= bytes; i++)
    any |= *(volatile u32 *)(base | (a + i * step));
  return any ? PROBE_DATA : PROBE_ZERO;
}

static void vtcNote(u32 vtype, u32 tme, u32 lit, u32 ab, u32 tex, u32 now) {
  static int last = -1;
  u32 i;
  int hit = -1;

  if (last >= 0 && vtc[last].vtype == vtype) {
    hit = last;
  } else {
    for (i = 0; i < vtc_count; i++) {
      if (vtc[i].vtype == vtype) {
        hit = i;
        break;
      }
    }
  }
  if (hit < 0) {
    if (vtc_count == VTC_MAX) {
      vtc_full++;
      return;
    }
    hit = vtc_count++;
    vtc[hit].vtype = vtype;
    vtc[hit].first_s = now;
  }
  last = hit;
  vtc[hit].n++;
  vtc[hit].lit += lit;
  vtc[hit].tme += tme;
  vtc[hit].ab += ab;
  vtc[hit].last_s = now;
  if (tme)
    vtc[hit].last_tex = tex;
}

// Called for every kept 3D (non-through) draw.
static void carDraw(void) {
  static const u8 tex_nibbles[11] = { 4, 4, 4, 8, 1, 2, 4, 8, 1, 2, 2 };
  CarEntry k, *e = NULL;
  u32 vtype = ge_shadow[GE_CMD_VERTEXTYPE] & 0xffffff;
  u32 now = diagNow(), i, st[ST_N];

  k.vtype = vtype;
  k.tme = ge_shadow[GE_CMD_TEXTUREMAPENABLE] & 1;
  k.lit = ge_shadow[GE_CMD_LIGHTINGENABLE] & 1;
  k.blend = ((ge_shadow[GE_CMD_ALPHABLENDENABLE] & 1) << 28) | (ge_shadow[GE_CMD_BLENDMODE] & 0xffffff);
  if (k.tme) {
    k.tex = ((ge_shadow[GE_CMD_TEXBUFWIDTH0] & 0x0f0000) << 8) | (ge_shadow[GE_CMD_TEXADDR0] & 0xffffff);
    k.bufw = ge_shadow[GE_CMD_TEXBUFWIDTH0] & 0xffff;
    k.tfmt = ge_shadow[GE_CMD_TEXFORMAT] & 0xf;
    k.tmode = ge_shadow[GE_CMD_TEXMAPMODE] & 3;
    k.texfunc = ge_shadow[GE_CMD_TEXFUNC] & 0xffffff;
  } else {
    k.tex = 0;
    k.bufw = 0;
    k.tfmt = 0;
    k.tmode = 0;
    k.texfunc = 0;
  }
  k.fbfmt = game_fb_format;

  vtcNote(vtype, k.tme, k.lit, k.blend >> 28, k.tex, now);

  if ((vtype & GE_VTYPE_NRM_MASK) == GE_VTYPE_NRM_NONE)
    return;

  if (car_last >= 0) {
    CarEntry *c = &car[car_last];
    if (c->vtype == k.vtype && c->tex == k.tex && c->texfunc == k.texfunc && c->blend == k.blend &&
        c->bufw == k.bufw && c->tfmt == k.tfmt && c->tmode == k.tmode && c->tme == k.tme &&
        c->lit == k.lit && c->fbfmt == k.fbfmt)
      e = c;
  }
  if (!e) {
    for (i = 0; i < car_count; i++) {
      CarEntry *c = &car[i];
      if (c->vtype == k.vtype && c->tex == k.tex && c->texfunc == k.texfunc && c->blend == k.blend &&
          c->bufw == k.bufw && c->tfmt == k.tfmt && c->tmode == k.tmode && c->tme == k.tme &&
          c->lit == k.lit && c->fbfmt == k.fbfmt) {
        e = c;
        car_last = i;
        break;
      }
    }
  }

  for (i = 0; i < ST_CMDS; i++)
    st[i] = ge_shadow[car_cmds[i]] & 0xffffff;
  st[ST_CLUT] = car_clut_addr;
  st[ST_CLUTBLK] = car_clut_blocks;

  if (!e) {
    if (car_count == CAR_MAX) {
      car_full++;
      return;
    }
    car_last = car_count;
    e = &car[car_count++];
    memset(e, 0, sizeof(*e));
    e->vtype = k.vtype;
    e->tex = k.tex;
    e->texfunc = k.texfunc;
    e->blend = k.blend;
    e->bufw = k.bufw;
    e->tfmt = k.tfmt;
    e->tmode = k.tmode;
    e->tme = k.tme;
    e->lit = k.lit;
    e->fbfmt = k.fbfmt;
    e->first_s = now;
    e->probe_s = now - 1; // probe on the first draw
    memcpy(e->st, st, sizeof(st));
  } else {
    for (i = 0; i < ST_N; i++)
      if (e->st[i] != st[i]) {
        e->varies[i >> 5] |= 1u << (i & 31);
        e->st[i] = st[i];
      }
  }

  e->count++;
  e->last_s = now;
  e->tgt_off = cur_tgt.off;
  e->tgt_width = cur_tgt.width;
  e->tgt_flags = cur_tgt.flags;

  // Contents at most once per second per key (uncached reads are slow).
  if (e->probe_s != now) {
    e->probe_s = now;
    if (e->tme) {
      u32 tsz = st[0];
      u32 h = 1u << ((tsz >> 8) & 0xf);
      u32 bw = e->bufw ? e->bufw : (1u << (tsz & 0xf));
      u32 nib = e->tfmt < 11 ? tex_nibbles[e->tfmt] : 4;
      u32 bytes = bw * h * nib / 2;
      if (bytes > 0x100000)
        bytes = 0x100000;
      e->tex_probe |= probeMem(e->tex, bytes, e->tex_w);
      if (e->tfmt >= 4 && e->tfmt <= 7) {
        if (st[ST_CLUTBLK])
          e->clut_probe |= probeMem(st[ST_CLUT], st[ST_CLUTBLK] * 32, e->clut_w);
        else
          e->clut_probe |= PROBE_ZERO; // LOADCLUT of 0 blocks: nothing loaded
      }
    }
  }
  diag_dirty = 1;
}

// Dump file writer: one open/close per dump, written in 8 KB chunks.
static char dump_buf[8192];
static u32 dump_len;
static SceUID dump_fd = -1;

static void dumpFlush(void) {
  if (dump_fd >= 0 && dump_len)
    sceIoWrite(dump_fd, dump_buf, dump_len);
  dump_len = 0;
}

static void dumpAppend(const char *s) {
  u32 n = strlen(s);
  if (dump_len + n > sizeof(dump_buf))
    dumpFlush();
  memcpy(dump_buf + dump_len, s, n);
  dump_len += n;
}

#define dumpf(...) \
do { \
  char line_[200]; \
  snprintf(line_, sizeof(line_), __VA_ARGS__); \
  dumpAppend(line_); \
} while (0)

// Appends " name=value" for car[]'s st[i], '*' if it changed between draws.
static char *carFld(char *p, char *end, const CarEntry *e, u32 i, const char *name, int digits) {
  int n;
  if (p >= end - 1)
    return p;
  n = snprintf(p, end - p, " %s=%0*x%s", name, digits, (unsigned int)e->st[i],
               (e->varies[i >> 5] & (1u << (i & 31))) ? "*" : "");
  if (n < 0)
    return p;
  return n < end - p ? p + n : end - 1;
}

static const char *probeName(u32 p) {
  static const char *const names[8] = { "unread", "ZERO", "data", "ZERO+data", "bad-addr",
                                        "bad+ZERO", "bad+data", "bad+ZERO+data" };
  return names[p & 7];
}

static void carDump(void) {
  static const char *const map_names[] = { "uv", "proj", "env", "m3" };
  char line[400], *p, *end = line + sizeof(line);
  u32 i;
#define CAT(...) \
  do { \
    if (p < end - 1) { \
      int n_ = snprintf(p, end - p, __VA_ARGS__); \
      if (n_ > 0) \
        p += n_ < end - p ? n_ : end - 1 - p; \
    } \
  } while (0)

  dumpf("\nkept 3D draws per vertex type (%u types, %u not recorded):\n", (unsigned int)vtc_count,
        (unsigned int)vtc_full);
  for (i = 0; i < vtc_count; i++)
    dumpf("  vt=%06x nrm=%u n=%u lit=%u tex=%u ab=%u last-tex=%08x t=%u-%u\n", (unsigned int)vtc[i].vtype,
          (unsigned int)((vtc[i].vtype & GE_VTYPE_NRM_MASK) >> GE_VTYPE_NRM_SHIFT), (unsigned int)vtc[i].n,
          (unsigned int)vtc[i].lit, (unsigned int)vtc[i].tme, (unsigned int)vtc[i].ab,
          (unsigned int)vtc[i].last_tex, (unsigned int)vtc[i].first_s, (unsigned int)vtc[i].last_s);

  dumpf("\nkept 3D draws with normals (%u keys, %u not recorded):\n", (unsigned int)car_count,
        (unsigned int)car_full);
  for (i = 0; i < car_count; i++) {
    const CarEntry *e = &car[i];
    const u32 *st = e->st;

    p = line;
    if (e->tme)
      CAT("  #%u vt=%06x tex=%08x/%u/f%u %ux%u map=%s tf=%06x", (unsigned int)i,
                    (unsigned int)e->vtype, (unsigned int)e->tex, (unsigned int)e->bufw,
                    (unsigned int)e->tfmt, 1u << (st[0] & 0xf), 1u << ((st[0] >> 8) & 0xf),
                    map_names[e->tmode], (unsigned int)e->texfunc);
    else
      CAT("  #%u vt=%06x untextured", (unsigned int)i, (unsigned int)e->vtype);
    if (e->tgt_flags & TGT_UNKNOWN)
      CAT(" ab=%u bm=%06x lt=%u fb=f%u tgt=lost/%u n=%u t=%u-%u\n",
                    (unsigned int)(e->blend >> 28), (unsigned int)(e->blend & 0xffffff), (unsigned int)e->lit,
                    (unsigned int)e->fbfmt, (unsigned int)e->tgt_width, (unsigned int)e->count,
                    (unsigned int)e->first_s, (unsigned int)e->last_s);
    else
      CAT(" ab=%u bm=%06x lt=%u fb=f%u tgt=%06x/%u%s n=%u t=%u-%u\n",
                    (unsigned int)(e->blend >> 28), (unsigned int)(e->blend & 0xffffff), (unsigned int)e->lit,
                    (unsigned int)e->fbfmt, (unsigned int)e->tgt_off, (unsigned int)e->tgt_width,
                    (e->tgt_flags & TGT_RESENT) ? "r" : "", (unsigned int)e->count,
                    (unsigned int)e->first_s, (unsigned int)e->last_s);
    dumpAppend(line);

    p = line;
    if (e->tme)
      CAT("     texdata=%s(%08x %08x)", probeName(e->tex_probe), (unsigned int)e->tex_w[0],
          (unsigned int)e->tex_w[1]);
    else
      CAT("    ");
    if (e->tme && e->tfmt >= 4 && e->tfmt <= 7) {
      p = carFld(p, end, e, ST_CLUT, "clut", 8);
      p = carFld(p, end, e, ST_CLUTBLK, "blk", 2);
      CAT(" clutdata=%s(%08x %08x)", probeName(e->clut_probe),
                    (unsigned int)e->clut_w[0], (unsigned int)e->clut_w[1]);
      p = carFld(p, end, e, 2, "cf", 6);
    }
    p = carFld(p, end, e, 1, "tmode", 6);
    p = carFld(p, end, e, 4, "tlev", 6);
    p = carFld(p, end, e, 5, "tfilt", 4);
    p = carFld(p, end, e, 3, "tenv", 6);
    p = carFld(p, end, e, 6, "fixA", 6);
    p = carFld(p, end, e, 7, "fixB", 6);
    CAT("\n");
    dumpAppend(line);

    p = line;
    CAT("     mat");
    p = carFld(p, end, e, 8, "upd", 1);
    p = carFld(p, end, e, 9, "em", 6);
    p = carFld(p, end, e, 10, "am", 6);
    p = carFld(p, end, e, 11, "a", 2);
    p = carFld(p, end, e, 12, "di", 6);
    p = carFld(p, end, e, 13, "sp", 6);
    p = carFld(p, end, e, 14, "amb", 6);
    p = carFld(p, end, e, 15, "a", 2);
    p = carFld(p, end, e, 16, "lmode", 1);
    p = carFld(p, end, e, 17, "l0", 1);
    p = carFld(p, end, e, 21, "ldc0", 6);
    p = carFld(p, end, e, 18, "l1", 1);
    p = carFld(p, end, e, 22, "ldc1", 6);
    p = carFld(p, end, e, 19, "l2", 1);
    p = carFld(p, end, e, 23, "ldc2", 6);
    p = carFld(p, end, e, 20, "l3", 1);
    p = carFld(p, end, e, 24, "ldc3", 6);
    CAT("\n");
    dumpAppend(line);

    p = line;
    CAT("     depth");
    p = carFld(p, end, e, 25, "zt", 1);
    p = carFld(p, end, e, 26, "zf", 1);
    p = carFld(p, end, e, 27, "zwoff", 1);
    p = carFld(p, end, e, 28, "minz", 4);
    p = carFld(p, end, e, 29, "maxz", 4);
    p = carFld(p, end, e, 30, "cull", 1);
    p = carFld(p, end, e, 31, "cw", 1);
    p = carFld(p, end, e, 32, "sten", 1);
    p = carFld(p, end, e, 33, "stest", 6);
    p = carFld(p, end, e, 34, "sop", 6);
    p = carFld(p, end, e, 35, "at", 1);
    p = carFld(p, end, e, 36, "atest", 6);
    p = carFld(p, end, e, 37, "mrgb", 6);
    p = carFld(p, end, e, 38, "ma", 2);
    p = carFld(p, end, e, 39, "lop", 1);
    p = carFld(p, end, e, 40, "lopf", 1);
    p = carFld(p, end, e, 41, "fog", 1);
    p = carFld(p, end, e, 42, "ct", 1);
    CAT("\n");
    dumpAppend(line);
  }
#undef CAT
}

static __attribute__((noinline)) void diagDump(void) {
  static const char *const kind_names[] = { "drop-fb ", "drop-tex", "kept-rt ", "kept-map" };
  static const char *const map_names[] = { "uv", "proj", "env", "m3" };
  static u32 last_dump = 0;
  static int dump_logged = 0;
  char path[64];
  u32 now = sceKernelGetSystemTimeLow(), i;
  int k1;

  if (!RT_DIAG || !diag_enabled || !diag_dirty || (u32)(now - last_dump) < 10000000U)
    return;
  last_dump = now;
  diag_dirty = 0;

  snprintf(path, sizeof(path), "%s%s.txt", RT_LOG_PREFIX, game_id[0] ? game_id : "unknown");

  k1 = pspSdkSetK1(0);
  dump_fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
  if (dump_fd >= 0) {
    dump_len = 0;
    dumpf("GePatchDev %s render-target dump, game %s, t=%us (rewritten every 10 s while it changes)\n",
          GEPATCH_DEV_VERSION, game_id[0] ? game_id : "?", (unsigned int)diagNow());
    dumpf("fb fmt 0=565 1=5551 2=4444 3=8888; tex fmt adds 4=clut4 5=clut8 6=clut16 7=clut32 8-10=dxt\n");
    dumpf("drop-fb: dropped, draws to an ignored target. drop-tex: dropped, samples a target of the same list.\n");
    dumpf("kept-rt: drawn, samples a target seen before (at its start or with its row stride).\n");
    dumpf("in=target+offset: texture lies in that target (272 lines assumed, so drop-* may be loose).\n");
    dumpf("kept-map: drawn, env/proj texture mapping. tgt lost=original word lost, r=from a re-sent list.\n");
    dumpf("ab=blend on, lt=lighting, bm=blendmode, tf=texfunc, vt=vertex type, n=draws, t=first-last s\n");
    dumpf("VRAM(env): D-pad Down, target drawn at psp res into real VRAM 041fe000.\n");
    if (CAR_DIAG) {
      dumpf("dev9 tables at the end. texdata/clutdata: 32 words sampled at most once a second, ZERO=all zero,\n");
      dumpf("  first two words in brackets. *=changed between draws of that key (last value shown).\n");
      dumpf("  fb=game pixel format at the draw. zf: 0 never 1 always 2 eq 3 ne 4 lt 5 le 6 gt 7 ge.\n");
    }
    dumpf("\ntargets (%u, %u not recorded):\n", (unsigned int)rt_count, (unsigned int)rt_full);
    for (i = 0; i < rt_count; i++) {
      RtEntry *e = &rt_seen[i];
      dumpf("  %06x/%u/f%u %s pairs=%u t=%u-%u\n", (unsigned int)e->off, (unsigned int)e->width,
            (unsigned int)e->fmt,
            (e->ignored & TGT_RAM) ? ((e->ignored & TGT_IGNORED) ? "VRAM(env)+IGNORED" : "VRAM(env)")
                                   : e->ignored ? "IGNORED" : "drawn",
            (unsigned int)e->pairs,
            (unsigned int)e->first_s, (unsigned int)e->last_s);
    }
    dumpf("\ndraws (%u keys, %u not recorded):\n", (unsigned int)diag_count, (unsigned int)diag_full);
    for (i = 0; i < diag_count; i++) {
      DiagEntry *e = &diag[i];
      char tgt[24], in[24];
      if (e->tgt_flags & TGT_UNKNOWN)
        snprintf(tgt, sizeof(tgt), "lost/%u", (unsigned int)e->tgt_width);
      else
        snprintf(tgt, sizeof(tgt), "%06x/%u/f%u%s", (unsigned int)e->tgt_off,
                 (unsigned int)e->tgt_width, (unsigned int)e->tgt_fmt,
                 (e->tgt_flags & TGT_RESENT) ? "r" : "");
      if (e->rt_idx >= 0)
        snprintf(in, sizeof(in), " in=%06x+%x", (unsigned int)rt_seen[(int)e->rt_idx].off,
                 (unsigned int)e->rt_delta);
      else
        in[0] = 0;
      if (e->tex)
        dumpf("  %s tgt=%s tex=%08x/%u/f%u %ux%u map=%s%s %s", kind_names[e->kind], tgt,
              (unsigned int)e->tex, (unsigned int)e->bufw, (unsigned int)e->tfmt,
              1u << (e->texsize & 0xf), 1u << ((e->texsize >> 8) & 0xf), map_names[e->tmode], in,
              e->through ? "2d" : "3d");
      else
        dumpf("  %s tgt=%s untextured %s", kind_names[e->kind], tgt, e->through ? "2d" : "3d");
      dumpf(" tf=%06x ab=%u lt=%u bm=%06x vt=%06x n=%u t=%u-%u\n", (unsigned int)e->texfunc,
            (unsigned int)(e->blend >> 28), (unsigned int)((e->blend >> 24) & 1),
            (unsigned int)(e->blend & 0xffffff), (unsigned int)e->vtype, (unsigned int)e->count,
            (unsigned int)e->first_s, (unsigned int)e->last_s);
    }
    if (CAR_DIAG)
      carDump();
    dumpFlush();
    sceIoClose(dump_fd);
    dump_fd = -1;
  }
  pspSdkSetK1(k1);

  if (!dump_logged) {
    dump_logged = 1;
    log("rt dump -> %s\n", path);
  }
}

int checkAddress(u32 addr) {
  addr &= 0x0fffffff;
  if (addr >= 0x08400000 && addr < 0x0A400000)
    return 0;
  if (addr >= 0x04000000 && addr < 0x04200000) {
    // log("vram address: %08x\n", addr);
    return -1;
  }
  log("invalid address: %08x\n", (unsigned int)addr);
  return -1;
}

static const u8 tcsize[4] = { 0, 2, 4, 8 }, tcalign[4] = { 0, 1, 2, 4 };
static const u8 colsize[8] = { 0, 0, 0, 0, 2, 2, 2, 4 }, colalign[8] = { 0, 0, 0, 0, 2, 2, 2, 4 };
static const u8 nrmsize[4] = { 0, 3, 6, 12 }, nrmalign[4] = { 0, 1, 2, 4 };
static const u8 possize[4] = { 3, 3, 6, 12 }, posalign[4] = { 1, 1, 2, 4 };
static const u8 wtsize[4] = { 0, 1, 2, 4 }, wtalign[4] = { 0, 1, 2, 4 };

#define ALIGN(x, align) (((x) + ((align) - 1)) & ~((align) - 1))

void getVertexInfo(u32 op, u8 *vertex_size, u8 *pos_off, u8 *visit_off) {
  int tc = (op & GE_VTYPE_TC_MASK) >> GE_VTYPE_TC_SHIFT;
  int col = (op & GE_VTYPE_COL_MASK) >> GE_VTYPE_COL_SHIFT;
  int nrm = (op & GE_VTYPE_NRM_MASK) >> GE_VTYPE_NRM_SHIFT;
  int pos = (op & GE_VTYPE_POS_MASK) >> GE_VTYPE_POS_SHIFT;
  int weight = (op & GE_VTYPE_WEIGHT_MASK) >> GE_VTYPE_WEIGHT_SHIFT;
  int weightCount = ((op & GE_VTYPE_WEIGHTCOUNT_MASK) >> GE_VTYPE_WEIGHTCOUNT_SHIFT) + 1;
  int morphCount = ((op & GE_VTYPE_MORPHCOUNT_MASK) >> GE_VTYPE_MORPHCOUNT_SHIFT) + 1;

  u8 biggest = 0;
  u8 size = 0;
  u8 aligned_size = 0;
  // u8 weightoff = 0, tcoff = 0, coloff = 0, nrmoff = 0;
  u8 posoff = 0;
  u8 visitoff = 0;

  if (weight) {
    // size = ALIGN(size, wtalign[weight]);
    // weightoff = size;
    size += wtsize[weight] * weightCount;
    if (wtalign[weight] > biggest)
      biggest = wtalign[weight];
  }

  if (tc) {
    aligned_size = ALIGN(size, tcalign[tc]);
    if (!visitoff && aligned_size != size)
      visitoff = size;
    size = aligned_size;
    // tcoff = size;
    size += tcsize[tc];
    if (tcalign[tc] > biggest)
      biggest = tcalign[tc];
  }

  if (col) {
    aligned_size = ALIGN(size, colalign[col]);
    if (!visitoff && aligned_size != size)
      visitoff = size;
    size = aligned_size;
    // coloff = size;
    size += colsize[col];
    if (colalign[col] > biggest)
      biggest = colalign[col];
  }

  if (nrm) {
    aligned_size = ALIGN(size, nrmalign[nrm]);
    if (!visitoff && aligned_size != size)
      visitoff = size;
    size = aligned_size;
    // nrmoff = size;
    size += nrmsize[nrm];
    if (nrmalign[nrm] > biggest)
      biggest = nrmalign[nrm];
  }

  if (pos) {
    aligned_size = ALIGN(size, posalign[pos]);
    if (!visitoff && aligned_size != size)
      visitoff = size;
    size = aligned_size;
    posoff = size;
    size += possize[pos];
    if (posalign[pos] > biggest)
      biggest = posalign[pos];
  }

  aligned_size = ALIGN(size, biggest);
  if (!visitoff && aligned_size != size)
    visitoff = size;
  size = aligned_size;
  size *= morphCount;

  *vertex_size = size;
  *pos_off = posoff;
  *visit_off = visitoff;
}

void GetIndexBounds(const void *inds, int count, u32 vertType, u16 *indexLowerBound, u16 *indexUpperBound) {
  int i;
  int lowerBound = 0x7FFFFFFF;
  int upperBound = 0;
  u32 idx = vertType & GE_VTYPE_IDX_MASK;
  if (idx == GE_VTYPE_IDX_8BIT) {
    const u8 *ind8 = (const u8 *)inds;
    for (i = 0; i < count; i++) {
      u8 value = ind8[i];
      if (value > upperBound)
        upperBound = value;
      if (value < lowerBound)
        lowerBound = value;
    }
  } else if (idx == GE_VTYPE_IDX_16BIT) {
    const u16 *ind16 = (const u16 *)inds;
    for (i = 0; i < count; i++) {
      u16 value = ind16[i];
      if (value > upperBound)
        upperBound = value;
      if (value < lowerBound)
        lowerBound = value;
    }
  } else if (idx == GE_VTYPE_IDX_32BIT) {
    const u32 *ind32 = (const u32 *)inds;
    for (i = 0; i < count; i++) {
      u16 value = (u16)ind32[i];
      if (value > upperBound)
        upperBound = value;
      if (value < lowerBound)
        lowerBound = value;
    }
  } else {
    lowerBound = 0;
    upperBound = count - 1;
  }
  *indexLowerBound = (u16)lowerBound;
  *indexUpperBound = (u16)upperBound;
}

typedef struct {
  u32 *list;
  u32 base;
  u32 offset;
  u32 hw; // GE CALL depth before this entry (dev14)
} StackEntry;

typedef struct {
  u32 ge_cmd[0x100];

  u32 texbufptr[8];
  u32 texbufwidth[8];
  u32 *texbufwidth_addr[8];
  u32 framebufptr;
  u32 framebufwidth;
  u32 *framebufptr_addr;
  u32 *framebufwidth_addr;
  u32 framebufptr_walk; // walk_id when the word was walked (dev14)
  u32 framebufwidth_walk;
  u32 framebuf;

  u32 base;
  u32 offset;
  u32 address;

  u32 index_addr;
  u32 vertex_addr;
  u32 vertex_type;

  u32 ignore_framebuf;
  u32 ignore_texture;
  u32 ignore_inherited; // dev15: ignore_texture set by inhCheck
  u32 ignore_clut;      // dev16: last LOADCLUT read an IGNORED target (Down only)
  u32 tex_disp;         // dev22: the texture is the other display buffer (its address), Down set only

  u32 has_draws;

  StackEntry stack[64];
  u32 curr_stack;
  u32 hw_depth; // CALL entries on the stack (SIGNAL calls not counted)

} GeState;

static GeState state;

// ---- Video fallback (ported from Startupingarage/gepatch-movie 1.0.0) ----
// Sony's MPEG colour conversion writes video frames into the game's PSP-res
// framebuffer, which GePatch never shows. While frames are converted, show
// Adrenaline's normal PSP framebuffer and stop rewriting lists; after one
// second without a converted frame, native rendering resumes.

static volatile int native_frame_ready = 0;
// dev18 (B1, Down): a draw was walked since the last frame copy.
static volatile int drawn_since_copy = 0;
static volatile int video_active = 0;
static volatile unsigned int video_last_frame = 0;

static int videoPlaybackActive(void) {
  // Only the hooked MPEG colour-conversion calls are detected; other codecs
  // (software decoders, PMF players drawing with the GE) are not.
  if (video_active && (unsigned int)(sceKernelGetSystemTimeLow() - video_last_frame) >= 1000000U) {
    video_active = 0;
    log("movie video-idle\n");
  }
  return video_active;
}

static void videoFrameConverted(void *address, int width) {
  if (!video_switch) {
    static int noted = 0;
    if (!noted) {
      noted = 1;
      log("movie video seen, display switch OFF (circle) buf=%08x\n", (unsigned int)address);
    }
    return;
  }
  if (!video_active)
    log("movie video-begin buf=%08x width=%d\n", (unsigned int)address, width);
  video_last_frame = sceKernelGetSystemTimeLow();
  video_active = 1;
  native_frame_ready = 0;
  *(volatile u32 *)DRAW_NATIVE = 0;
}

// ---- Screen-space scaling (viewport, offset, scissor, region) ----

// In the module's own (kernel) memory: 4096 * 16 bytes = 64 KB. Not in the
// unallocated RAM above 0x0A000000 like GePatch's buffers, because on
// Adrenaline 8 that RAM is partition 11, which Inferno's ISO cache and
// systemctrl allocate from the top.
static PatchEntry patch_table[PATCH_TABLE_SIZE];
static unsigned int patch_clock = 0; // +1 per enqueued list

// dev16 (D-pad Down only): 2D vertices doubled once (scale.h, vertSum).
// 1024 * 12 bytes = 12 KB, module memory like patch_table. noinline keeps
// the walker's kernel-stack frame as it was (AGENTS.md Decisions).
static VertEntry vert_table[VERT_TABLE_SIZE];

// dev17 (Right): the dry walk reads a 2D draw's positions instead of doubling.
static __attribute__((noinline)) void dryVertRead(u32 addr, u32 n, u32 stride, int pos_size) {
  dry_sum ^= vertSum((const void *)addr, n, stride, pos_size);
}

static __attribute__((noinline)) int vertGuardSeen(u32 addr, u32 n, u32 stride, int pos_size) {
  return vertSeen(vert_table, addr, vertSum((const void *)addr, n, stride, pos_size), patch_clock);
}

static __attribute__((noinline)) void vertGuardStore(u32 addr, u32 n, u32 stride, int pos_size) {
  stats.v2d_dbl++;
  if (vertStore(vert_table, addr, vertSum((const void *)addr, n, stride, pos_size), patch_clock))
    stats.v2d_evict++;
}

// GePatch v0.2's handling (upstream main.c:703-734): every pass full screen.
static void upstreamScreenCommand(u32 *list, u32 cmd, u32 data) {
  union {
    float f;
    unsigned int i;
  } t;

  switch (cmd) {
    case GE_CMD_VIEWPORTXSCALE:
      t.f = ((data << 8) >> 31) ? -(WIDTH / 2) : (WIDTH / 2);
      *list = (cmd << 24) | (t.i >> 8);
      break;
    case GE_CMD_VIEWPORTYSCALE:
      t.f = ((data << 8) >> 31) ? -(HEIGHT / 2) : (HEIGHT / 2);
      *list = (cmd << 24) | (t.i >> 8);
      break;
    case GE_CMD_VIEWPORTXCENTER:
    case GE_CMD_VIEWPORTYCENTER:
      t.f = 2048;
      *list = (cmd << 24) | (t.i >> 8);
      break;
    case GE_CMD_OFFSETX:
      *list = (cmd << 24) | ((2048 - (WIDTH / 2)) << 4);
      break;
    case GE_CMD_OFFSETY:
      *list = (cmd << 24) | ((2048 - (HEIGHT / 2)) << 4);
      break;
    case GE_CMD_REGION2:
    case GE_CMD_SCISSOR2:
      *list = (cmd << 24) | ((HEIGHT - 1) << 10) | (WIDTH - 1);
      break;
    default: // REGION1/SCISSOR1 untouched, as upstream
      break;
  }
}

// dev27: the first patch-table victim hits of a boot (scale.h): a word we
// scaled, whose entry was evicted, came back in an unchanged list.
static __attribute__((noinline)) void victimLog(u32 *list, unsigned int word, int result) {
  static int n = 0;
  if (n >= 12)
    return;
  n++;
  log("dev27 t=%u victim %d: list %08x word %08x %s\n", (unsigned int)diagNow(), n, (unsigned int)list, word,
      result == SCREEN_RESENT ? "left as is (Down+Right)" : "scaled again");
}

static void patchScreenCommand(u32 *list, u32 cmd, u32 data) {
  unsigned int word = *list;

  if (upstream_screen) {
    upstreamScreenCommand(list, cmd, data);
    return;
  }

  unsigned int new_word;
  int result;
  int axis = cmd == GE_CMD_OFFSETX ? 0 : cmd == GE_CMD_OFFSETY ? 1 : -1;

  if (env_now) {
    // dev10: PSP-res pass. Words as the game set them; centres shifted
    // for the scaled offset it inherits (scale.h, pspResScreenWord).
    int y = cmd == GE_CMD_VIEWPORTYCENTER;
    result = pspResScreenWord(patch_table, patch_clock, (u32)list, word, ofs_game[y], ofs_cur[y],
                              &new_word);
    if (axis >= 0)
      ofs_game[axis] = ofs_cur[axis] = data & 0xffff;
    if (result != SCREEN_RESENT) {
      PUT(list, new_word);
      stats.screen++;
    }
    if (firstSeen(&seen_envscreen, word))
      log("screen env cmd=%02x %06x -> %06x\n", (unsigned int)cmd, (unsigned int)data,
          (unsigned int)(*list & 0xffffff));
    return;
  }

  if (env_ram && axis >= 0)
    ofs_game[axis] = screenOriginal(patch_table, (u32)list, word) & 0xffff;
  unsigned int vhits = screen_victim_hits;
  result = scaleScreenWordPivot(patch_table, patch_clock, (u32)list, word, max_row, pivot_y, &new_word);
  if (screen_victim_hits != vhits)
    victimLog(list, word, result);
  if (env_ram && axis >= 0)
    ofs_cur[axis] = new_word & 0xffff;

  if (result == SCREEN_RESENT) {
    stats.resent++;
    return;
  }

  PUT(list, new_word);
  stats.screen++;
  if (result == SCREEN_EVICTED)
    stats.evict++;

  if (firstSeen(&seen_screen, word)) {
    int unusual = (cmd == GE_CMD_OFFSETX || cmd == GE_CMD_OFFSETY) &&
                  offsetIsUnusualK(data & 0xffff, cmd == GE_CMD_OFFSETX ? PSP_W : PSP_H,
                                   cmd == GE_CMD_OFFSETY ? pivot_y : PIVOT);
    log("screen cmd=%02x %06x -> %06x%s\n", (unsigned int)cmd, (unsigned int)data,
        (unsigned int)(new_word & 0xffffff), unusual ? " (unusual offset: not exact)" : "");
  }
}

void resetGeState() {
  memset(&state, 0, sizeof(GeState));
  fbreg_count = 0;
}

int push(StackEntry *data) {
  if (state.curr_stack < (sizeof(state.stack) / sizeof(StackEntry))) {
    memcpy(&state.stack[state.curr_stack++], data, sizeof(StackEntry));
    return 0;
  }

  return -1;
}

StackEntry *pop() {
  if (state.curr_stack > 0)
    return &state.stack[--state.curr_stack];
  return NULL;
}

int findFramebuf(u32 framebuf) {
  u32 i;
  for (i = 0; i < fbreg_count; i++) {
    if (framebuf >= fbreg[i].addr && framebuf < fbreg[i].addr + fbreg[i].size)
      return i;
  }

  return -1;
}

int insertFramebuf(u32 framebuf, u32 size) {
  int res = findFramebuf(framebuf);
  if (res >= 0) {
    if (fbreg[res].addr == framebuf && size > fbreg[res].size)
      fbreg[res].size = size;
    return res;
  }

  if (fbreg_count < FBREG_MAX) {
    fbreg[fbreg_count].addr = framebuf;
    fbreg[fbreg_count].size = size;
    return fbreg_count++;
  }

  return -1;
}

void AdvanceVerts(int count, int vertex_size) {
  if ((state.vertex_type & GE_VTYPE_IDX_MASK) != GE_VTYPE_IDX_NONE) {
    int index_shift = ((state.vertex_type & GE_VTYPE_IDX_MASK) >> GE_VTYPE_IDX_SHIFT) - 1;
    state.index_addr += count << index_shift;
  } else {
    state.vertex_addr += count * vertex_size;
  }
}

// ---- GE state restore after a video (dev6) ----
// GE registers persist from one list to the next. While a video plays,
// lists are not patched, so state the game sets then keeps its raw PSP
// value afterwards. Ridge Racers re-sends its pixel format and drawing
// region around the attract video and not again: everything after it was
// clipped to 480x272 (top-left quarter) in 5551. Upstream patches those
// lists. Fix: remember the last patched word of every command, and in
// front of the first list after the video re-send the registers
// patchGeList rewrites.
static const u8 restore_cmds[] = {
  GE_CMD_FRAMEBUFPIXFORMAT, GE_CMD_FRAMEBUFPTR, GE_CMD_FRAMEBUFWIDTH,
  GE_CMD_ZBUFPTR, GE_CMD_ZBUFWIDTH, GE_CMD_REGION1, GE_CMD_REGION2,
  GE_CMD_SCISSOR1, GE_CMD_SCISSOR2, GE_CMD_VIEWPORTXSCALE, GE_CMD_VIEWPORTYSCALE,
  GE_CMD_VIEWPORTXCENTER, GE_CMD_VIEWPORTYCENTER, GE_CMD_OFFSETX, GE_CMD_OFFSETY,
};
int (* _sceGeListEnQueue)(const void *list, void *stall, int cbid, PspGeListArgs *arg);
static u32 last_patched_word[256]; // 0 = never seen (cmd byte is in the word)
static volatile int restore_pending = 0;
#define RESTORE_LIST (RENDER_LIST + 0x400)

static void restoreGeState(void) {
  static int restores_logged = 0;
  u32 *out = (u32 *)(RESTORE_LIST | 0xA0000000);
  unsigned int i;
  int n = 0;

  restore_pending = 0;
  if (!_sceGeListEnQueue)
    return;
  for (i = 0; i < sizeof(restore_cmds); i++) {
    u32 word = last_patched_word[restore_cmds[i]];
    if (word)
      out[n++] = word;
  }
  if (restores_logged < 4) {
    restores_logged++;
    log("movie restore %d regs: psm=%08x region2=%08x scissor2=%08x zbufw=%08x\n", n,
        (unsigned int)last_patched_word[GE_CMD_FRAMEBUFPIXFORMAT],
        (unsigned int)last_patched_word[GE_CMD_REGION2],
        (unsigned int)last_patched_word[GE_CMD_SCISSOR2],
        (unsigned int)last_patched_word[GE_CMD_ZBUFWIDTH]);
  }
  if (!n)
    return;
  out[n++] = GE_CMD_FINISH << 24;
  out[n++] = GE_CMD_END << 24;
  _sceGeListEnQueue((void *)RESTORE_LIST, NULL, -1, NULL);
}

// ---- dev10 experiment A helpers ----

// First env target seen: fill the VRAM env map with magenta, so a pass that
// never draws shows as magenta reflections (and as map=32/32 in envReport).
static void envFill(void) {
  u32 i;
  if (envs.filled)
    return;
  envs.filled = 1;
  for (i = 0; i < ENV_BYTES; i += 4) {
    *(volatile u32 *)((ENV_VRAM_ADDR | 0x40000000) + i) = ENV_PATTERN;
    *(volatile u32 *)((ENV_RAM_ADDR | 0x40000000) + i) = ENV_CYAN;
    *(volatile u32 *)((ENV_PRE_ADDR | 0x40000000) + i) = ENV_CYAN;
  }
  log("envmap t=%u: first env target; VRAM 041fe000 magenta, RAM copies %08x/%08x cyan, rows 0-%u\n",
      (unsigned int)diagNow(), (unsigned int)ENV_RAM_ADDR, (unsigned int)ENV_PRE_ADDR,
      (unsigned int)max_row);
}

// ---- dev14: GE copy of the env map to RAM ----
// dev13: the map the env pass draws in VRAM gets overwritten by depth-like
// data. At the switch away from the env target (post) the walker swaps
// that FRAMEBUFPTR/WIDTH pair for BASE + CALL to a sublist of ours: block
// transfer VRAM 0x041fe000 -> RAM 0x0A1fe000 (where the game's texture
// words point), TEXSYNC, TEXFLUSH, the pair as rewritten, the game's BASE
// (CALL does not save it), RET. At the switch to the env target (pre) the
// same copies the map as it is before the env pass to ENV_PRE_ADDR (for
// diagnostics). Static lists keep the swap: a re-walk follows the CALL and
// handles the pair inside the sublist. Sublists are never evicted.
static u32 walk_id;         // +1 per patchGeList call
static u32 envcopy_count;   // sublists in the pool

static int inEnvCopyPool(u32 addr) {
  addr &= 0x0fffffff;
  return addr >= ENVCOPY_POOL && addr < ENVCOPY_POOL + ENVCOPY_MAX * ENVCOPY_WORDS * 4;
}

// Sublist word 2 is TRANSFERDST: post copies to the game's address.
static int envCopyIsPost(u32 *sub) {
  return (sub[2] & 0xffffff) == (ENV_RAM_ADDR & 0xffffff);
}

static void envSkip(int post, int reason, u32 *fbp_addr, u32 *fbw_addr) {
  static const char *const why[ESK_N] = {
    "pair not adjacent", "pair split over stall updates", "OFFSETADDR set",
    "already 2 CALLs deep", "sublist pool full", "walker stack full",
  };
  u32 bit = 1U << (reason * 2 + post);

  envs.skips[reason]++;
  if (envs.skips_logged & bit)
    return;
  envs.skips_logged |= bit;
  log("envcopy t=%u %s NOT swapped: %s (fbp at %08x, fbw at %08x, offset %x, depth %u)\n",
      (unsigned int)diagNow(), post ? "post" : "pre", why[reason], (unsigned int)fbp_addr,
      (unsigned int)fbw_addr, (unsigned int)state.offset, (unsigned int)state.hw_depth);
}

// Called at the second word of a pair that switches to (post=0) or away
// from (post=1) the env target, after both words were rewritten. Returns
// the sublist the walker must continue in (its CALL already pushed), or
// NULL if the pair stays as it is.
static u32 *envCopySwap(int post, u32 *current, u32 *fbp_addr, u32 *fbw_addr, u32 fbp_walk,
                        u32 fbw_walk) {
  u32 *lo = fbp_addr < fbw_addr ? fbp_addr : fbw_addr;
  u32 *hi = fbp_addr < fbw_addr ? fbw_addr : fbp_addr;
  u32 dst = post ? ENV_RAM_ADDR : ENV_PRE_ADDR;
  u32 sub[ENVCOPY_WORDS], *entry = NULL, i, n = 0;
  StackEntry e;

  if (inEnvCopyPool((u32)lo))
    return NULL; // the pair inside one of our sublists: a re-walk
  if (hi != lo + 1 || current != hi) {
    envSkip(post, ESK_GAP, fbp_addr, fbw_addr);
    return NULL;
  }
  if (fbp_walk != walk_id || fbw_walk != walk_id) {
    envSkip(post, ESK_SPLIT, fbp_addr, fbw_addr);
    return NULL;
  }
  if (state.offset) {
    envSkip(post, ESK_OFFSET, fbp_addr, fbw_addr);
    return NULL;
  }
  if (state.hw_depth > 1) {
    envSkip(post, ESK_DEPTH, fbp_addr, fbw_addr);
    return NULL;
  }

  sub[n++] = (GE_CMD_TRANSFERSRC << 24) | (ENV_VRAM_ADDR & 0xffffff);
  sub[n++] = (GE_CMD_TRANSFERSRCW << 24) | ((ENV_VRAM_ADDR >> 24) << 16) | ENV_W;
  sub[n++] = (GE_CMD_TRANSFERDST << 24) | (dst & 0xffffff);
  sub[n++] = (GE_CMD_TRANSFERDSTW << 24) | ((dst >> 24) << 16) | ENV_W;
  sub[n++] = GE_CMD_TRANSFERSRCPOS << 24;
  sub[n++] = GE_CMD_TRANSFERDSTPOS << 24;
  sub[n++] = (GE_CMD_TRANSFERSIZE << 24) | ((64 - 1) << 10) | (ENV_W - 1);
  sub[n++] = GE_CMD_TRANSFERSTART << 24; // 16-bit pixels
  sub[n++] = GE_CMD_TEXSYNC << 24;       // wait for the copy
  sub[n++] = GE_CMD_TEXFLUSH << 24;      // drop cached texels of the old copy
  sub[n++] = *lo;
  sub[n++] = *hi;
  sub[n++] = (GE_CMD_BASE << 24) | (ge_shadow[GE_CMD_BASE] & 0xffffff);
  sub[n++] = GE_CMD_RET << 24;
  while (n < ENVCOPY_WORDS)
    sub[n++] = GE_CMD_NOP << 24;

  for (i = 0; i < envcopy_count; i++) {
    if (memcmp((u32 *)(ENVCOPY_POOL | 0xA0000000) + i * ENVCOPY_WORDS, sub, sizeof(sub)) == 0) {
      entry = (u32 *)ENVCOPY_POOL + i * ENVCOPY_WORDS;
      break;
    }
  }
  if (!entry) {
    if (envcopy_count >= ENVCOPY_MAX) {
      envSkip(post, ESK_FULL, fbp_addr, fbw_addr);
      return NULL;
    }
    memcpy((u32 *)(ENVCOPY_POOL | 0xA0000000) + envcopy_count * ENVCOPY_WORDS, sub, sizeof(sub));
    entry = (u32 *)ENVCOPY_POOL + envcopy_count * ENVCOPY_WORDS;
    envcopy_count++;
  }

  e.list = current;
  e.base = state.base;
  e.offset = state.offset;
  e.hw = state.hw_depth;
  if (push(&e) != 0) {
    envSkip(post, ESK_STACK, fbp_addr, fbw_addr);
    return NULL;
  }
  // Both slots are still ahead of the GE (walked in this call).
  *lo = (GE_CMD_BASE << 24) | (((u32)entry >> 8) & 0x0f0000);
  *hi = (GE_CMD_CALL << 24) | ((u32)entry & 0xffffff);
  state.hw_depth++;
  envs.swaps[post]++;
  envs.runs[post]++;
  if (!(envs.first_logged & (1U << post))) {
    envs.first_logged |= 1U << post;
    log("envcopy t=%u first %s swap at %08x: pair %08x %08x base %06x depth %u/%u -> %08x (%u)\n",
        (unsigned int)diagNow(), post ? "post" : "pre", (unsigned int)lo, (unsigned int)sub[10],
        (unsigned int)sub[11], (unsigned int)(sub[12] & 0xffffff), (unsigned int)(state.hw_depth - 1),
        (unsigned int)(state.curr_stack - 1), (unsigned int)entry, (unsigned int)envcopy_count);
  }
  return entry;
}

// Viewport/scissor the GE holds now, as PSP-style pixels.
static void envLogState(const char *what) {
  u32 s2 = last_patched_word[GE_CMD_SCISSOR2] & 0xffffff;
  u32 vxs = last_patched_word[GE_CMD_VIEWPORTXSCALE] & 0xffffff;
  u32 vys = last_patched_word[GE_CMD_VIEWPORTYSCALE] & 0xffffff;
  u32 vxc = last_patched_word[GE_CMD_VIEWPORTXCENTER] & 0xffffff;
  u32 vyc = last_patched_word[GE_CMD_VIEWPORTYCENTER] & 0xffffff;
  u32 ox = last_patched_word[GE_CMD_OFFSETX] & 0xffff;
  u32 oy = last_patched_word[GE_CMD_OFFSETY] & 0xffff;
  u32 key = s2 ^ (vxs << 1) ^ (vys << 2) ^ (vxc << 3) ^ (vyc << 4) ^ (ox << 5) ^ (oy << 6) ^
            ((u32)what[0] << 24);

  if (!firstSeen(&seen_envdraw, key))
    return;
  log("%s t=%u: vp scale %d/%d centre %d/%d scissor2 %u,%u\n", what, (unsigned int)diagNow(),
      (int)f24ToFloat(vxs), (int)f24ToFloat(vys), (int)(f24ToFloat(vxc) - ox / 16.0f),
      (int)(f24ToFloat(vyc) - oy / 16.0f), (unsigned int)(s2 & 0x3ff),
      (unsigned int)((s2 >> 10) & 0x3ff));
}

// Every kept PRIM while env_ram is on.
static void envDraw(void) {
  int through = (state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH;

  if (env_now) {
    if (through) {
      envs.draws2d++;
    } else {
      envs.draws3d++;
      envLogState("env draw"); // want: scale 32/-32, centre 32/32, scissor 63,63
    }
    return;
  }
  if (env_left) {
    env_left = 0;
    envLogState("after env"); // want the main pass: 480/-272, 480/272, 959,543
  }
  if (ge_shadow[GE_CMD_TEXTUREMAPENABLE] & 1) {
    // The address the GE uses: the words as written (ours where rewritten).
    u32 tex = ((last_patched_word[GE_CMD_TEXBUFWIDTH0] & 0x0f0000) << 8) |
              (last_patched_word[GE_CMD_TEXADDR0] & 0xffffff);
    if (tex == ENV_RAM_ADDR) {
      envs.sampled++;
    } else if ((tex & 0x0f000000) == 0x04000000) {
      // A texture in real VRAM the game addresses itself (none expected).
      envs.vramtex++;
      if (firstSeen(&seen_fbtex, tex ^ 0x80000000))
        log("envmap: kept draw reads real VRAM %08x\n", (unsigned int)tex);
    }
  }
}

// 32 words on a diagonal over the 8 KB map (uncached): how many still hold
// the fill pattern, and a checksum.
static u32 envSample(u32 addr, u32 pattern, u32 *fill) {
  u32 i, w, sum = 0;
  *fill = 0;
  if (!envs.filled)
    return 0;
  for (i = 0; i < 32; i++) {
    w = *(volatile u32 *)((addr | 0x40000000) + i * 252);
    *fill += w == pattern;
    sum = ((sum << 1) | (sum >> 31)) ^ w;
  }
  return sum;
}

// With the stats line: draws to and from the env map, swaps and sublist
// runs (pre/post), and per map (VRAM: magenta left; RAM copies: cyan left)
// whether it changed since the last report.
static void envReport(void) {
  u32 vf, rf, pf, vs, rs, ps;

  if (!env_ram)
    return;
  vs = envSample(ENV_VRAM_ADDR, ENV_PATTERN, &vf);
  rs = envSample(ENV_RAM_ADDR, ENV_CYAN, &rf);
  ps = envSample(ENV_PRE_ADDR, ENV_CYAN, &pf);
  log("envmap t=%u 3d=%u 2d=%u refl=%u vtex=%u swap=%u/%u run=%u/%u map=%u %08x%s ram=%u %08x%s "
      "pre=%u %08x%s\n",
      (unsigned int)diagNow(), (unsigned int)envs.draws3d, (unsigned int)envs.draws2d,
      (unsigned int)envs.sampled, (unsigned int)envs.vramtex, (unsigned int)envs.swaps[0],
      (unsigned int)envs.swaps[1], (unsigned int)envs.runs[0], (unsigned int)envs.runs[1],
      (unsigned int)vf, (unsigned int)vs, envs.filled && vs != envs.last_sum ? "*" : "",
      (unsigned int)rf, (unsigned int)rs, envs.filled && rs != envs.last_ram ? "*" : "",
      (unsigned int)pf, (unsigned int)ps, envs.filled && ps != envs.last_pre ? "*" : "");
  if (envs.skips_logged)
    log("envcopy skips gap=%u split=%u offset=%u depth=%u full=%u stack=%u pool=%u\n",
        (unsigned int)envs.skips[ESK_GAP], (unsigned int)envs.skips[ESK_SPLIT],
        (unsigned int)envs.skips[ESK_OFFSET], (unsigned int)envs.skips[ESK_DEPTH],
        (unsigned int)envs.skips[ESK_FULL], (unsigned int)envs.skips[ESK_STACK],
        (unsigned int)envcopy_count);
  envs.last_sum = vs;
  envs.last_ram = rs;
  envs.last_pre = ps;
  if (envs.draws3d && ++envs.env_reports == 2 && ord_state == 0)
    ord_state = 1;
  envs.draws3d = envs.draws2d = envs.sampled = envs.vramtex = 0;
  envs.swaps[0] = envs.swaps[1] = envs.runs[0] = envs.runs[1] = 0;
}

static void ordNote(u32 type, u32 value, u32 width) {
  if (ord_state != 2 || ord_n >= ORD_MAX)
    return;
  ord[ord_n].a = (type << 24) | (value & 0xffffff);
  ord[ord_n].b = (width << 16) | (ord_draws & 0xffff);
  ord_draws = 0;
  ord_n++;
}

// "d<draws> T<offset>/<width>" target switch, "C<flags>" clear (1 colour,
// 2 alpha/stencil, 4 depth), "F" flip; d = draws walked before the event.
static __attribute__((noinline)) void ordFlush(void) {
  char line[180];
  u32 i, len = 0;
  for (i = 0; i < ord_n; i++) {
    u32 t = ord[i].a >> 24, v = ord[i].a & 0xffffff, d = ord[i].b & 0xffff;
    if (len == 0)
      len = snprintf(line, sizeof(line), "order:");
    if (t == 'T')
      len += snprintf(line + len, sizeof(line) - len, " d%u T%x/%u", (unsigned int)d,
                      (unsigned int)v, (unsigned int)(ord[i].b >> 16));
    else if (t == 'C')
      len += snprintf(line + len, sizeof(line) - len, " d%u C%x", (unsigned int)d, (unsigned int)v);
    else
      len += snprintf(line + len, sizeof(line) - len, " d%u F", (unsigned int)d);
    if (len > 130 || i == ord_n - 1) {
      log("%s\n", line);
      len = 0;
    }
  }
}

// ---- dev15: one-frame draw capture and the glow texture (STATUS Next 3) ----
// Ridge Racers' glow/HUD ghost: which draws make the orange slab, the boxed
// POSITION panel and the missing HUD. At the flip after L+R (dev21; the
// automatic capture 35 s after the first draw to an IGNORED target was
// removed in dev26, A1: its diagnosis is finished), one frame is recorded: every
// target switch and clear, every 2D draw, and every draw after the first
// alpha/stencil-only clear (C2), except (dev15b, to save memory) kept 3D
// draws before the first switch to an IGNORED target after C2 (the main
// scene): of those only the ones using stencil, a dst-alpha blend factor,
// a colour/alpha mask or a logic op, at most CAP_SPECIAL_MAX (the rest are
// counted as skipped). 2D draws carry their vertex box before and
// after this walk's scaling (in place, so "after" is what the GE draws).
// Written at the next flip to CAP_PREFIX<game id>.txt. Log only; nothing
// here feeds the drop rules. dev16: records carry the last loaded palette
// (CLUT) address of palette textures and mark 2D draws the re-doubling
// guard left alone; dev15's glow texture tracker is gone (it picked the
// luminance target, not the composite's texture).
#define CAP_PREFIX "ms0:/ge_patch_frame_"
#define CAP_WORDS 12
#define CAP_MAX 360 // 16.9 KB (dev15b: 400 x 11 words; dev15c captures used ~200)
#define CAP_SPECIAL_MAX 64
#define CAP_GUARD (1u << 25) // in r[6]: dev16 guard skipped the doubling
enum { CK_KEPT, CK_DROP_FB, CK_DROP_TEX, CK_DROP_INH, CK_TARGET, CK_CLEAR, CK_DROP_CLUT, CK_DROP_DISP };
static u32 cap_buf[CAP_MAX][CAP_WORDS];
static u32 cap_state, cap_n, cap_lost, cap_draws, cap_c2, cap_seen, cap_arm_t;
static int cap_lr, cap_lr_held; // dev21 (N2): L+R captures taken, L+R held at the last poll
static u32 cap_post, cap_special, cap_skipped; // dev15b filter, see above
static int cap_open = -1; // record whose box is read again after scaling
static u32 cap_vaddr, cap_vtype, cap_lower, cap_upper;
static u32 clut_loaded; // address of the last LOADCLUT (dev16)

// dev16 (D-pad Down only, set at LOADCLUT): the texture is palette-indexed
// (CLUT4/8/16/32) and its palette was loaded from an IGNORED target of this
// list, which nothing draws at native res: stale memory. Ridge Racers'
// orange band (STATUS Next 3): a 256x1 8888 strip (0x400 bytes = a 256-entry
// palette) drawn into 15b500, then CLUT8 texture 15b900 drawn 8 times.
static int clutDrop(void) {
  u32 fmt = ge_shadow[GE_CMD_TEXFORMAT] & 0xf;
  return state.ignore_clut && (ge_shadow[GE_CMD_TEXTUREMAPENABLE] & 1) && fmt >= 4 && fmt <= 7;
}

// Dropped draws are never read by the walker: only touch RAM/VRAM.
static int capAddrOk(u32 a) {
  a &= 0x0fffffff;
  return (a >= 0x08000000 && a < 0x0C000000) || (a >= 0x04000000 && a < 0x04200000);
}

static void capBox(u32 *bx, u32 *by) {
  u8 vsize = 0, pos_off = 0, visit_off = 0;
  int ps = possize[(cap_vtype & GE_VTYPE_POS_MASK) >> GE_VTYPE_POS_SHIFT] / 3;
  int x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
  u32 i;

  getVertexInfo(cap_vtype, &vsize, &pos_off, &visit_off);
  if (!capAddrOk(cap_vaddr) || !capAddrOk(cap_vaddr + (cap_lower + 512) * vsize))
    vsize = 0;
  for (i = cap_lower; vsize && i < cap_upper && i < cap_lower + 512; i++) {
    u32 a = cap_vaddr + i * vsize + pos_off;
    int x, y;
    if (ps == 2) {
      x = *(short *)a;
      y = *(short *)(a + 2);
    } else if (ps == 4) {
      union { u32 i; float f; } u;
      u.i = *(u32 *)a;
      x = u.f > 32000.0f ? 32000 : u.f < -32000.0f ? -32000 : (int)u.f;
      u.i = *(u32 *)(a + 4);
      y = u.f > 32000.0f ? 32000 : u.f < -32000.0f ? -32000 : (int)u.f;
    } else {
      x = *(signed char *)a;
      y = *(signed char *)(a + 1);
    }
    if (x < x0) x0 = x;
    if (x > x1) x1 = x;
    if (y < y0) y0 = y;
    if (y > y1) y1 = y;
  }
  if (x0 > x1)
    x0 = x1 = y0 = y1 = 0;
  *bx = (x0 & 0xffff) | ((u32)x1 << 16);
  *by = (y0 & 0xffff) | ((u32)y1 << 16);
}

static void capClose(void) {
  capBox(&cap_buf[cap_open][9], &cap_buf[cap_open][10]);
  cap_open = -1;
}

static void capMark(u32 kind, u32 a, u32 b) {
  u32 *r;
  if (cap_n >= CAP_MAX) {
    cap_lost++;
    return;
  }
  r = cap_buf[cap_n++];
  memset(r, 0, CAP_WORDS * 4);
  r[0] = kind | (cap_draws << 16);
  r[1] = a;
  r[2] = b;
}

// Called for every PRIM of the captured frame, before the drop check.
static void capDraw(u32 data) {
  u32 *r, kind, tme, through = (state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH;

  cap_draws++;
  if (!through && !cap_c2)
    return;
  if (cap_n >= CAP_MAX) {
    cap_lost++;
    return;
  }
  tme = ge_shadow[GE_CMD_TEXTUREMAPENABLE] & 1;
  if (state.tex_disp && !state.ignore_framebuf && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE] && through)
    kind = CK_DROP_DISP; // dev22
  else if (state.ignore_framebuf)
    kind = CK_DROP_FB;
  else if (state.ignore_texture && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE])
    kind = state.ignore_inherited ? CK_DROP_INH : CK_DROP_TEX;
  else if (clutDrop())
    kind = CK_DROP_CLUT;
  else
    kind = CK_KEPT;
  if (!through && !cap_post && kind == CK_KEPT) {
    u32 bm = ge_shadow[GE_CMD_BLENDMODE], sf = bm & 0xf, df = (bm >> 4) & 0xf;
    // Blend factors 4/5/8/9 read destination alpha (src and dst alike).
    int dsta = (ge_shadow[GE_CMD_ALPHABLENDENABLE] & 1) &&
               (sf == 4 || sf == 5 || sf == 8 || sf == 9 || df == 4 || df == 5 || df == 8 || df == 9);
    if (!(dsta || (ge_shadow[GE_CMD_STENCILTESTENABLE] & 1) || (ge_shadow[GE_CMD_LOGICOPENABLE] & 1) ||
          (ge_shadow[GE_CMD_MASKALPHA] & 0xff) || (ge_shadow[GE_CMD_MASKRGB] & 0xffffff)) ||
        cap_special >= CAP_SPECIAL_MAX) {
      cap_skipped++;
      return;
    }
    cap_special++;
  }
  r = cap_buf[cap_n];
  memset(r, 0, CAP_WORDS * 4);
  r[0] = kind | (through << 3) | (((data >> 16) & 7) << 4) | (tme << 7) |
         ((ge_shadow[GE_CMD_ALPHABLENDENABLE] & 1) << 8) | ((ge_shadow[GE_CMD_ALPHATESTENABLE] & 1) << 9) |
         ((ge_shadow[GE_CMD_STENCILTESTENABLE] & 1) << 10) | ((ge_shadow[GE_CMD_ZTESTENABLE] & 1) << 11) |
         ((ge_shadow[GE_CMD_ZWRITEDISABLE] & 1) << 12) | (cap_c2 << 13) | ((env_now & 1) << 14) |
         ((ge_shadow[GE_CMD_LOGICOPENABLE] & 1) << 15) | (((cap_draws - 1) & 0xffff) << 16);
  r[1] = (data & 0xffff) | ((ge_shadow[GE_CMD_TEXBUFWIDTH0] & 0x7ff) << 16) |
         ((ge_shadow[GE_CMD_TEXFORMAT] & 0xf) << 27) | (((ge_shadow[GE_CMD_TEXFUNC] >> 8) & 1) << 31);
  r[2] = tme ? (((ge_shadow[GE_CMD_TEXBUFWIDTH0] & 0x0f0000) << 8) | (ge_shadow[GE_CMD_TEXADDR0] & 0xffffff)) : 0;
  r[3] = (ge_shadow[GE_CMD_TEXSIZE0] & 0xf) | (((ge_shadow[GE_CMD_TEXSIZE0] >> 8) & 0xf) << 4) |
         ((ge_shadow[GE_CMD_TEXFUNC] & 7) << 8) | (((ge_shadow[GE_CMD_TEXFUNC] >> 16) & 1) << 11) |
         ((ge_shadow[GE_CMD_ALPHATEST] & 7) << 12) | (((ge_shadow[GE_CMD_ALPHATEST] >> 8) & 0xff) << 16) |
         ((ge_shadow[GE_CMD_ZTEST] & 7) << 24) | ((ge_shadow[GE_CMD_STENCILTEST] & 7) << 27);
  r[4] = (ge_shadow[GE_CMD_BLENDMODE] & 0xfff) | (((ge_shadow[GE_CMD_STENCILTEST] >> 8) & 0xff) << 12) |
         ((ge_shadow[GE_CMD_STENCILOP] & 7) << 20) | (((ge_shadow[GE_CMD_STENCILOP] >> 8) & 7) << 23) |
         (((ge_shadow[GE_CMD_STENCILOP] >> 16) & 7) << 26);
  r[5] = (ge_shadow[GE_CMD_BLENDFIXEDA] & 0xffffff) | ((ge_shadow[GE_CMD_MASKALPHA] & 0xff) << 24);
  r[6] = (ge_shadow[GE_CMD_BLENDFIXEDB] & 0xffffff) | ((ge_shadow[GE_CMD_MASKRGB] & 0xffffff) ? 1u << 24 : 0);
  if (tme && (ge_shadow[GE_CMD_TEXFORMAT] & 0xf) >= 4 && (ge_shadow[GE_CMD_TEXFORMAT] & 0xf) <= 7)
    r[11] = clut_loaded | 1; // bit 0 = palette texture (CLUT addresses are 16-byte aligned)
  if (through) {
    u16 lo = 0, up = data & 0xffff;
    if ((state.vertex_type & GE_VTYPE_IDX_MASK) != GE_VTYPE_IDX_NONE) {
      if (capAddrOk(state.index_addr) && capAddrOk(state.index_addr + (data & 0xffff) * 2)) {
        GetIndexBounds((void *)state.index_addr, data & 0xffff, state.vertex_type, &lo, &up);
        up += 1;
      } else {
        up = 0; // no box
      }
    }
    cap_vaddr = state.vertex_addr;
    cap_vtype = state.vertex_type;
    cap_lower = lo;
    cap_upper = up;
    capBox(&r[7], &r[8]);
    cap_open = cap_n;
  }
  cap_n++;
}

// At a switch to a kept target: does the current texture, set before the
// switch, start an IGNORED target of this list? Then nothing at native res
// ever drew it (the glow composite samples the blur passes' texture without
// re-sending it, so the texture-word check never runs). Drops only with
// D-pad Down.
static void inhCheck(void) {
  u32 tex = ((ge_shadow[GE_CMD_TEXBUFWIDTH0] & 0x0f0000) << 8) | (ge_shadow[GE_CMD_TEXADDR0] & 0xffffff);
  int f;

  if (tex == state.framebuf)
    return;
  f = findFramebuf(tex);
  if (f < 0 || fbreg[f].addr != tex || !fbreg[f].ignored)
    return;
  if (!env_ram)
    return;
  state.ignore_texture = 1;
  state.ignore_inherited = 1;
  if (firstSeen(&seen_fbtex, tex ^ 0x40000000))
    log("texture %08x inherited across a target switch from an ignored target: its draws are dropped\n",
        (unsigned int)tex);
}

static __attribute__((noinline)) void capWrite(void) {
  static const char *const kn[8] = { "kept", "dfb ", "dtex", "dinh", "?", "?", "dclt", "ddsp" };
  char path[64];
  u32 i, len = 0;
  SceUID fd;
  int k1;

  // Down boots get their own files, so an A/B pair survives.
  snprintf(path, sizeof(path), "%s%s%s%s.txt", CAP_PREFIX, game_id[0] ? game_id : "unknown",
           env_ram ? "_down" : "", cap_lr == 1 ? "_lr1" : cap_lr == 2 ? "_lr2" : cap_lr == 3 ? "_lr3" : "");
  k1 = pspSdkSetK1(0);
  fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
  if (fd >= 0) {
    len = snprintf(dump_buf, sizeof(dump_buf),
                   "GePatchDev %s frame capture, game %s, t=%u, %s boot: %u draws in the frame, %u records, "
                   "%u lost, %u scene 3D draws skipped (%u special kept)\n"
                   "Records: target switches (T), clears (C flags: 1 colour 2 alpha/stencil 4 depth), every 2D "
                   "draw, every draw after the first C2 except main-scene 3D draws (kept, before the first switch "
                   "to an IGNORED target after C2) without stencil, dst-alpha blend, masks or logic op.\n"
                   "<draw#> <kept|dfb drop: ignored target|dtex drop: target texture|dinh drop: inherited target "
                   "texture|dclt drop: palette from an ignored target|ddsp drop: previous display buffer (dev22)> 2d/3d p<prim> n<verts> tex=<addr>/<bufw> f<fmt> <w>x<h> tf=<func>[a=rgba][x2] "
                   "ab=<on> bm=<eq dst src> fa/fb=<fix> at=<on>:<func>/<ref> zt=<on>:<func> zw=<writes> "
                   "st=<on>:<func>/<ref> op=<fail zfail zpass> am=<alpha mask> rgbm=<rgb mask set> lo=<logic op> "
                   "[env] box=<x0,y0-x1,y1 before scaling> -> <after> [guard: left alone, doubled already] "
                   "[clut=<last palette loaded; palette textures only>]\n",
                   GEPATCH_DEV_VERSION, game_id[0] ? game_id : "?", (unsigned int)diagNow(),
                   env_ram ? "Down (composite drop, 2d guard, clut drop)" : "default", (unsigned int)cap_draws,
                   (unsigned int)cap_n, (unsigned int)cap_lost, (unsigned int)cap_skipped,
                   (unsigned int)cap_special);
    for (i = 0; i < cap_n; i++) {
      u32 *r = cap_buf[i], k = r[0] & 7;
      if (len > sizeof(dump_buf) - 400) {
        sceIoWrite(fd, dump_buf, len);
        len = 0;
      }
      if (k == CK_TARGET)
        len += snprintf(dump_buf + len, sizeof(dump_buf) - len, "     T %06x/%u %s (after draw %u)\n",
                        (unsigned int)r[1], (unsigned int)(r[2] & 0xffff),
                        (r[2] >> 17) & 1 ? "env" : (r[2] >> 16) & 1 ? "IGNORED" : "drawn",
                        (unsigned int)(r[0] >> 16));
      else if (k == CK_CLEAR)
        len += snprintf(dump_buf + len, sizeof(dump_buf) - len, "     C%x (after draw %u)\n",
                        (unsigned int)r[1], (unsigned int)(r[0] >> 16));
      else
        len += snprintf(dump_buf + len, sizeof(dump_buf) - len,
                        "%4u %s %s p%u n%u tex=%08x/%u f%u %ux%u tf=%u%s%s ab=%u bm=%03x fa=%06x fb=%06x "
                        "at=%u:%u/%02x zt=%u:%u zw=%u st=%u:%u/%02x op=%u%u%u am=%02x rgbm=%u lo=%u%s "
                        "box=%d,%d-%d,%d -> %d,%d-%d,%d",
                        (unsigned int)(r[0] >> 16), kn[k], (r[0] >> 3) & 1 ? "2d" : "3d",
                        (unsigned int)((r[0] >> 4) & 7), (unsigned int)(r[1] & 0xffff), (unsigned int)r[2],
                        (unsigned int)((r[1] >> 16) & 0x7ff), (unsigned int)((r[1] >> 27) & 0xf),
                        1u << (r[3] & 0xf), 1u << ((r[3] >> 4) & 0xf), (unsigned int)((r[3] >> 8) & 7),
                        r[1] >> 31 ? " a=rgba" : "", (r[3] >> 11) & 1 ? " x2" : "",
                        (unsigned int)((r[0] >> 8) & 1), (unsigned int)(r[4] & 0xfff),
                        (unsigned int)(r[5] & 0xffffff), (unsigned int)(r[6] & 0xffffff),
                        (unsigned int)((r[0] >> 9) & 1), (unsigned int)((r[3] >> 12) & 7),
                        (unsigned int)((r[3] >> 16) & 0xff), (unsigned int)((r[0] >> 11) & 1),
                        (unsigned int)((r[3] >> 24) & 7), (unsigned int)!((r[0] >> 12) & 1),
                        (unsigned int)((r[0] >> 10) & 1), (unsigned int)((r[3] >> 27) & 7),
                        (unsigned int)((r[4] >> 12) & 0xff), (unsigned int)((r[4] >> 20) & 7),
                        (unsigned int)((r[4] >> 23) & 7), (unsigned int)((r[4] >> 26) & 7),
                        (unsigned int)(r[5] >> 24), (unsigned int)((r[6] >> 24) & 1),
                        (unsigned int)((r[0] >> 15) & 1), (r[0] >> 14) & 1 ? " env" : "",
                        (short)(r[7] & 0xffff), (short)(r[8] & 0xffff), (short)(r[7] >> 16),
                        (short)(r[8] >> 16), (short)(r[9] & 0xffff), (short)(r[10] & 0xffff),
                        (short)(r[9] >> 16), (short)(r[10] >> 16));
      if (k != CK_TARGET && k != CK_CLEAR) {
        if (r[6] & CAP_GUARD)
          len += snprintf(dump_buf + len, sizeof(dump_buf) - len, " guard");
        if (r[11])
          len += snprintf(dump_buf + len, sizeof(dump_buf) - len, " clut=%08x", (unsigned int)(r[11] & ~1u));
        len += snprintf(dump_buf + len, sizeof(dump_buf) - len, "\n");
      }
    }
    sceIoWrite(fd, dump_buf, len);
    sceIoClose(fd);
  }
  pspSdkSetK1(k1);
  log("capture t=%u draws=%u records=%u lost=%u skipped=%u special=%u -> %s%s\n",
      (unsigned int)diagNow(), (unsigned int)cap_draws, (unsigned int)cap_n, (unsigned int)cap_lost,
      (unsigned int)cap_skipped, (unsigned int)cap_special, path, fd >= 0 ? "" : " (write failed)");
}

// At every flip: arm, close and write the capture.
// dev21 (N2): L+R held during a race captures the next frame (up to 3 per
// boot, released in between), e.g. during Ridge Racers' nitro bloom.
// Checked every 8th flip; files ..._lr1.txt to _lr3.txt.

// dev25 (P4): frame captures only in Ridge Racers: LocoRoco jumps with L+R,
// and the Down set is now every test game's default. dev26 (A1): L+R only.
static __attribute__((noinline)) int capGame(void) {
  return game_id[0] && strcmp(game_id, "UCES-00002") == 0;
}

static __attribute__((noinline)) int lrHeld(void) {
  SceCtrlData pad;
  int k1 = pspSdkSetK1(0);
  int r = sceCtrlPeekBufferPositive(&pad, 1);
  pspSdkSetK1(k1);
  return r > 0 && (pad.Buttons & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) ==
                      (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER);
}

static void capFlip(void) {
  static u32 polls;
  if (!diag_enabled)
    return;
  if (env_ram && capGame() && cap_state != 1 && cap_lr < 3 && (++polls & 7) == 0) {
    int held = lrHeld();
    if (held && !cap_lr_held) {
      cap_lr++;
      cap_state = 0;
      cap_seen = 1;
      cap_arm_t = diagNow();
    }
    cap_lr_held = held;
  }
  if (cap_state == 0 && cap_seen && (int)(diagNow() - cap_arm_t) >= 0) {
    cap_state = 1;
    cap_n = cap_lost = cap_draws = cap_c2 = cap_post = cap_special = cap_skipped = 0;
    cap_open = -1;
  } else if (cap_state == 1) {
    if (cap_open >= 0)
      capClose();
    cap_state = 2;
    capWrite();
  }
}

static int (*_sceGeListSync)(int, int); // defined with the wait-timer hooks

// dev29 (N5): the first time the walker keeps the game's target at the
// native pair inside an env-copy sublist.
static __attribute__((noinline)) void n5Note(u32 kept) {
  static int logged = 0;

  if (!logged) {
    logged = 1;
    log("dev29 t=%u native pair in env-copy sublist: target kept at %08x (N5)\n", (unsigned int)diagNow(),
        (unsigned int)kept);
  }
}

// dev22 (N3a): a pass sampling the previous display buffer is dropped
// (dev23: N3b's fill removed). Returns 0 = drop.
static __attribute__((noinline)) int dispPass(u32 a) {
  static int logged = 0;

  if (!logged) {
    logged = 1;
    log("dev22 t=%u texture %08x is the previous display buffer: passes dropped (N3a)\n", (unsigned int)diagNow(),
        (unsigned int)a);
  }
  return 0;
}

// ---- dev30: X1 census (measurement only; docs/x1-guardband-clipping.md 6) ----
// D-pad Down+Left: every frame; Down+Right: every 8th frame. Transforms the
// vertices of every eligible 3D draw on the CPU (x1.h) and counts its
// triangles by class. Reads the game's vertices and the GE state the walker
// already tracks (last_patched_word = the words the GE executes); writes
// nothing into lists or p11. Logs only from the flip hook: the 5-s reports,
// R+TRIANGLE shots and a one-time format table. The walker does not advance
// the vertex address after 3D draws (state.vertex_addr), so the census keeps
// its own copies, set at VADDR/IADDR and advanced in sampled frames.
#define X1_CACHE 512 // vertices transformed per draw (16 bytes each)
#define X1_FMT 16
#define X1_EX_MAX 24
#define X1_BOX 8
enum { X1K_ENV, X1K_LINE, X1K_RECT, X1K_WGT, X1K_MORPH, X1K_COUNT, X1K_ADDR, X1K_N };
typedef struct {
  u32 d3, v3, tri, cls[X1_NCLS], rd, us, skip[X1K_N];
} X1Count; // all u32: added as an array
typedef struct {
  u32 vt, prim, draws, a, nb, nc;
} X1Fmt;
static int x1_mode;   // 0 off, 1 every frame (Down+Left), 8 every 8th frame (Down+Right)
static int x1_sample; // census in the current frame
static float x1_world[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
static float x1_view[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
static float x1_proj[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
static u32 x1_wi, x1_vi, x1_pi;
static int x1_dirty = 1;
static float x1_m[16];
static u32 x1_va, x1_ia;
static X1View x1_v;
static X1Clip x1_cache[X1_CACHE];
static X1Count x1_fr, x1_win;
static u32 x1_win_frames, x1_last_cls[X1_NCLS], x1_last_rd;
static float x1_box[X1_BOX][4], x1_last_box[X1_BOX][4];
static int x1_nbox, x1_last_nbox;
static X1Fmt x1_fmt[X1_FMT];
static int x1_fmt_logged, x1_ex_n, x1_ex_have;
static u32 x1_ex[16]; // site, vt, prim, count, triangle, class, X0-2, Y0-2, W0-2 (x1000)
static char x1_line[200];
static const char *const x1_cls_name[X1_NCLS] = { "S", "O", "A", "A1", "N0", "NB", "NC" };

static void x1Mtx(u32 cmd, u32 data) {
  float f = f24ToFloat(data);

  switch (cmd) {
    case GE_CMD_WORLDMATRIXNUMBER:
      x1_wi = data & 15;
      break;
    case GE_CMD_WORLDMATRIXDATA:
      if (x1_wi < 12)
        x1_world[x1_wi] = f;
      x1_wi = (x1_wi + 1) & 15;
      x1_dirty = 1;
      break;
    case GE_CMD_VIEWMATRIXNUMBER:
      x1_vi = data & 15;
      break;
    case GE_CMD_VIEWMATRIXDATA:
      if (x1_vi < 12)
        x1_view[x1_vi] = f;
      x1_vi = (x1_vi + 1) & 15;
      x1_dirty = 1;
      break;
    case GE_CMD_PROJMATRIXNUMBER:
      x1_pi = data & 15;
      break;
    case GE_CMD_PROJMATRIXDATA:
      x1_proj[x1_pi & 15] = f;
      x1_pi = (x1_pi + 1) & 15;
      x1_dirty = 1;
      break;
    default:
      break;
  }
}

static int x1AddrOk(u32 a, u32 len) {
  u32 e = a + len;
  return e >= a && ((a >= 0x08000000 && e <= 0x0B000000) || (a >= 0x04000000 && e <= 0x04200000));
}

static void x1Advance(u32 count, u32 vsize) {
  u32 idx = (state.vertex_type & GE_VTYPE_IDX_MASK) >> GE_VTYPE_IDX_SHIFT;
  if (idx)
    x1_ia += count << (idx - 1);
  else
    x1_va += count * vsize;
}

static u32 x1Index(u32 idx, u32 i) {
  if (idx == 1)
    return ((u8 *)x1_ia)[i];
  if (idx == 2)
    return ((u16 *)x1_ia)[i];
  return ((u32 *)x1_ia)[i] & 0xffff;
}

static void x1ViewSet(void) {
  x1_v.sx = f24ToFloat(last_patched_word[GE_CMD_VIEWPORTXSCALE] & 0xffffff);
  x1_v.sy = f24ToFloat(last_patched_word[GE_CMD_VIEWPORTYSCALE] & 0xffffff);
  x1_v.cx = f24ToFloat(last_patched_word[GE_CMD_VIEWPORTXCENTER] & 0xffffff);
  x1_v.cy = f24ToFloat(last_patched_word[GE_CMD_VIEWPORTYCENTER] & 0xffffff);
  x1_v.offx = (float)(last_patched_word[GE_CMD_OFFSETX] & 0xffff) * (1.0f / 16.0f);
  x1_v.offy = (float)(last_patched_word[GE_CMD_OFFSETY] & 0xffff) * (1.0f / 16.0f);
  x1_v.pivx = (float)PIVOT;
  x1_v.pivy = (float)pivot_y;
  x1_v.scrw = (float)WIDTH;
  x1_v.scrh = (float)HEIGHT;
}

static void x1Example(u32 *site, u32 vt, u32 prim, u32 count, u32 tri, int c, const X1Clip *p0, const X1Clip *p1,
                      const X1Clip *p2) {
  const X1Clip *p[3];
  int k;

  p[0] = p0, p[1] = p1, p[2] = p2;
  x1_ex[0] = (u32)site, x1_ex[1] = vt, x1_ex[2] = prim, x1_ex[3] = count, x1_ex[4] = tri, x1_ex[5] = (u32)c;
  for (k = 0; k < 3; k++) {
    float dx = -99999.0f, dy = -99999.0f;
    if (p[k]->w > 0.0f)
      x1Draw2(&x1_v, p[k]->x, p[k]->y, p[k]->w, &dx, &dy);
    x1_ex[6 + k] = (u32)(int)dx;
    x1_ex[9 + k] = (u32)(int)dy;
    x1_ex[12 + k] = (u32)(int)(p[k]->w * 1000.0f);
  }
  x1_ex_have = 1;
}

static __attribute__((noinline)) void x1Draw(u32 *site, u32 data) {
  u32 vt = state.vertex_type, count = data & 0xffff, prim = (data >> 16) & 7;
  u32 idx = (vt & GE_VTYPE_IDX_MASK) >> GE_VTYPE_IDX_SHIFT, pos, i, n, ntri, na = 0, nnb = 0, nnc = 0;
  u8 vsize = 0, posoff = 0, visit = 0;
  u16 lower = 0, upper = 0;
  int k;

  getVertexInfo(vt, &vsize, &posoff, &visit);
  if (env_now) {
    x1_fr.skip[X1K_ENV]++;
    goto advance;
  }
  if (prim < GE_PRIM_TRIANGLES) {
    x1_fr.skip[X1K_LINE]++;
    goto advance;
  }
  if (prim > GE_PRIM_TRIANGLE_FAN) {
    x1_fr.skip[X1K_RECT]++;
    goto advance;
  }
  if (vt & GE_VTYPE_WEIGHT_MASK) {
    x1_fr.skip[X1K_WGT]++;
    goto advance;
  }
  if (vt & GE_VTYPE_MORPHCOUNT_MASK) {
    x1_fr.skip[X1K_MORPH]++;
    goto advance;
  }
  if (count < 3 || !vsize)
    goto advance;
  upper = count;
  if (idx) {
    if (!x1AddrOk(x1_ia, count << (idx - 1))) {
      x1_fr.skip[X1K_ADDR]++;
      goto advance;
    }
    GetIndexBounds((void *)x1_ia, count, vt, &lower, &upper);
    upper += 1;
  }
  if (upper <= lower)
    goto advance;
  if (upper - lower > X1_CACHE) {
    x1_fr.skip[X1K_COUNT]++;
    goto advance;
  }
  if (!x1AddrOk(x1_va + lower * vsize, (upper - lower) * vsize)) {
    x1_fr.skip[X1K_ADDR]++;
    goto advance;
  }
  if (x1_dirty) {
    x1Combine(x1_proj, x1_view, x1_world, x1_m);
    x1_dirty = 0;
  }
  x1ViewSet();
  pos = (vt & GE_VTYPE_POS_MASK) >> GE_VTYPE_POS_SHIFT;
  for (i = lower; i < upper; i++) {
    u32 a = x1_va + i * vsize + posoff;
    float px, py, pz;
    if (pos == 3) {
      px = ((float *)a)[0], py = ((float *)a)[1], pz = ((float *)a)[2];
    } else if (pos == 2) {
      px = ((s16 *)a)[0] * (1.0f / 32768.0f), py = ((s16 *)a)[1] * (1.0f / 32768.0f),
      pz = ((s16 *)a)[2] * (1.0f / 32768.0f);
    } else {
      px = ((s8 *)a)[0] * (1.0f / 128.0f), py = ((s8 *)a)[1] * (1.0f / 128.0f), pz = ((s8 *)a)[2] * (1.0f / 128.0f);
    }
    x1Transform(x1_m, px, py, pz, &x1_cache[i - lower]);
  }
  x1_fr.d3++;
  x1_fr.v3 += upper - lower;
  ntri = prim == GE_PRIM_TRIANGLES ? count / 3 : count - 2;
  for (n = 0; n < ntri; n++) {
    u32 i0, i1, i2;
    float box[4];
    int c;
    if (prim == GE_PRIM_TRIANGLES)
      i0 = 3 * n, i1 = i0 + 1, i2 = i0 + 2;
    else if (prim == GE_PRIM_TRIANGLE_STRIP)
      i0 = n, i1 = n + 1, i2 = n + 2;
    else
      i0 = 0, i1 = n + 1, i2 = n + 2;
    if (idx)
      i0 = x1Index(idx, i0), i1 = x1Index(idx, i1), i2 = x1Index(idx, i2);
    i0 -= lower, i1 -= lower, i2 -= lower;
    c = x1Classify(&x1_v, &x1_cache[i0], &x1_cache[i1], &x1_cache[i2], box);
    x1_fr.cls[c]++;
    if (c == X1_A || c == X1_NB || c == X1_NC) {
      if (c == X1_A)
        na++;
      else if (c == X1_NB)
        nnb++;
      else
        nnc++;
      if (x1_nbox < X1_BOX) {
        for (k = 0; k < 4; k++)
          x1_box[x1_nbox][k] = box[k];
        x1_nbox++;
      }
      if (!x1_ex_have && x1_ex_n < X1_EX_MAX)
        x1Example(site, vt, prim, count, n, c, &x1_cache[i0], &x1_cache[i1], &x1_cache[i2]);
    }
  }
  x1_fr.tri += ntri;
  if (na + nnb + nnc)
    x1_fr.rd++;
  for (k = 0; k < X1_FMT; k++)
    if (!x1_fmt[k].draws || (x1_fmt[k].vt == vt && x1_fmt[k].prim == prim))
      break;
  if (k < X1_FMT) {
    x1_fmt[k].vt = vt, x1_fmt[k].prim = prim;
    x1_fmt[k].draws++, x1_fmt[k].a += na, x1_fmt[k].nb += nnb, x1_fmt[k].nc += nnc;
  }
advance:
  x1Advance(count, vsize);
}

// From the PRIM case's closing section, in sampled frames.
static __attribute__((noinline)) void x1Prim(u32 *site, u32 data) {
  u32 t0;

  if ((*site >> 24) != GE_CMD_PRIM)
    return; // dropped (NOP): the GE won't advance either
  if ((state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH) {
    u8 vsize = 0, posoff = 0, visit = 0;
    getVertexInfo(state.vertex_type, &vsize, &posoff, &visit);
    x1Advance(data & 0xffff, vsize);
    return;
  }
  t0 = sceKernelGetSystemTimeLow();
  x1Draw(site, data);
  x1_fr.us += sceKernelGetSystemTimeLow() - t0;
}

// Every flip (flip hook): a sampled frame goes into the 5-s window.
static __attribute__((noinline)) void x1Flip(void) {
  int k;

  if (x1_sample) {
    u32 *w = (u32 *)&x1_win, *f = (u32 *)&x1_fr;
    for (k = 0; k < (int)(sizeof(X1Count) / 4); k++)
      w[k] += f[k];
    x1_win_frames++;
    for (k = 0; k < X1_NCLS; k++)
      x1_last_cls[k] = x1_fr.cls[k];
    x1_last_rd = x1_fr.rd;
    memcpy(x1_last_box, x1_box, sizeof(x1_box));
    x1_last_nbox = x1_nbox;
  }
  memset(&x1_fr, 0, sizeof(x1_fr));
  x1_nbox = 0;
  x1_sample = x1_mode == 1 || (x1_mode && flip_serial % x1_mode == 0);
}

static int x1Clamp(float f) {
  return f < -9999.0f ? -9999 : f > 9999.0f ? 9999 : (int)f;
}

static __attribute__((noinline)) void x1ExampleLog(void) {
  u32 *e = x1_ex;
  u32 len;

  snprintf(x1_line, sizeof(x1_line), "x1ex t=%u site=%08x vt=%06x p=%u n=%u i=%u c=%s", (unsigned int)diagNow(),
           (unsigned int)e[0], (unsigned int)e[1], (unsigned int)e[2], (unsigned int)e[3], (unsigned int)e[4],
           x1_cls_name[e[5] % X1_NCLS]);
  len = strlen(x1_line);
  snprintf(x1_line + len, sizeof(x1_line) - len, " X=%d,%d,%d Y=%d,%d,%d", (int)e[6], (int)e[7], (int)e[8], (int)e[9],
           (int)e[10], (int)e[11]);
  len = strlen(x1_line);
  snprintf(x1_line + len, sizeof(x1_line) - len, " W=%d,%d,%d\n", (int)e[12], (int)e[13], (int)e[14]);
  log("%s", x1_line);
  x1_ex_have = 0;
  x1_ex_n++;
}

// At each 5-s report (60-s after 3 minutes): window totals (divide by fr
// for per-frame values).
static __attribute__((noinline)) void x1Report(void) {
  X1Count *w = &x1_win;
  u32 t = diagNow(), f = x1_win_frames, k;

  if (f) {
    log("x1 t=%u fr=%u d3=%u v3=%u tri=%u us=%u usf=%u nsv=%u\n", (unsigned int)t, (unsigned int)f,
        (unsigned int)w->d3, (unsigned int)w->v3, (unsigned int)w->tri, (unsigned int)w->us,
        (unsigned int)(w->us / f), (unsigned int)(w->v3 ? (u32)((float)w->us * 1000.0f / (float)w->v3) : 0));
    log("x1c t=%u S=%u O=%u A=%u A1=%u N0=%u NB=%u NC=%u rd=%u\n", (unsigned int)t, (unsigned int)w->cls[X1_S],
        (unsigned int)w->cls[X1_O], (unsigned int)w->cls[X1_A], (unsigned int)w->cls[X1_A1],
        (unsigned int)w->cls[X1_N0], (unsigned int)w->cls[X1_NB], (unsigned int)w->cls[X1_NC], (unsigned int)w->rd);
    for (k = 0; k < X1K_N; k++)
      if (w->skip[k])
        break;
    if (k < X1K_N)
      log("x1skip t=%u env=%u line=%u rect=%u wgt=%u morph=%u count=%u addr=%u\n", (unsigned int)t,
          (unsigned int)w->skip[X1K_ENV], (unsigned int)w->skip[X1K_LINE], (unsigned int)w->skip[X1K_RECT],
          (unsigned int)w->skip[X1K_WGT], (unsigned int)w->skip[X1K_MORPH], (unsigned int)w->skip[X1K_COUNT],
          (unsigned int)w->skip[X1K_ADDR]);
  }
  if (x1_ex_have)
    x1ExampleLog();
  if (!x1_fmt_logged && t >= 150 && x1_fmt[0].draws) {
    x1_fmt_logged = 1;
    for (k = 0; k < X1_FMT && x1_fmt[k].draws; k++)
      log("x1fmt vt=%06x p=%u draws=%u A=%u NB=%u NC=%u\n", (unsigned int)x1_fmt[k].vt, (unsigned int)x1_fmt[k].prim,
          (unsigned int)x1_fmt[k].draws, (unsigned int)x1_fmt[k].a, (unsigned int)x1_fmt[k].nb,
          (unsigned int)x1_fmt[k].nc);
  }
  memset(&x1_win, 0, sizeof(x1_win));
  x1_win_frames = 0;
}

// At each R+TRIANGLE shot: the last sampled frame's at-risk triangles and up
// to 8 of their boxes (PSP px of the game's screen), to lay over the shot.
static __attribute__((noinline)) void x1Shot(void) {
  u32 len;
  int k;

  snprintf(x1_line, sizeof(x1_line), "x1shot t=%u A=%u NB=%u NC=%u rd=%u box=", (unsigned int)diagNow(),
           (unsigned int)x1_last_cls[X1_A], (unsigned int)x1_last_cls[X1_NB], (unsigned int)x1_last_cls[X1_NC],
           (unsigned int)x1_last_rd);
  for (k = 0; k < x1_last_nbox; k++) {
    len = strlen(x1_line);
    if (len > sizeof(x1_line) - 30)
      break;
    snprintf(x1_line + len, sizeof(x1_line) - len, "%d,%d-%d,%d ", x1Clamp(x1_last_box[k][0]),
             x1Clamp(x1_last_box[k][1]), x1Clamp(x1_last_box[k][2]), x1Clamp(x1_last_box[k][3]));
  }
  len = strlen(x1_line);
  x1_line[len] = '\n'; // len <= 196: room for the newline and the NUL
  x1_line[len + 1] = 0;
  log("%s", x1_line);
}

// TODO: when ignore_framebuf=1 or ignore_texture=1, dummy all non-control-flow instructions
void patchGeList(u32 *list, u32 *stall) {
  if (videoPlaybackActive()) {
    restore_pending = 1;
    sceKernelDcacheWritebackInvalidateAll();
    return;
  }

  union {
    float f;
    unsigned int i;
  } t;

  StackEntry *stack_entry;
  StackEntry stack_entry_buf;
  u32 walk_t0 = sceKernelGetSystemTimeLow();
  u32 words = 0; // dev26 (W1): added to stats.words once per walk

  walk_id++;
  for (; list && (!stall || (stall && list != stall)); list++) {
    // if (checkAddress((u32)list) < 0)
      // goto finish;

    u32 *current = list;
    u32 op = *list;

    // dev26 (W1): per-word work kept to the counter and one register store;
    // sections and the capture box close in their own cases, state.ge_cmd
    // is written only for the words read from it (case below).
    words++;
    u32 cmd = op >> 24;
    u32 data = op & 0xffffff;

    ge_shadow[cmd] = data;
    if (CAR_DIAG && cmd == GE_CMD_LOADCLUT)
      diagClutLoad(data);

    switch (cmd) {
      // Skip matrix data

      // case GE_CMD_BONEMATRIXNUMBER:
        // if (*(list+12) >> 24 == GE_CMD_BONEMATRIXDATA)
          // list += 12;
        // break;

      // case GE_CMD_WORLDMATRIXNUMBER:
        // if (*(list+12) >> 24 == GE_CMD_WORLDMATRIXDATA)
          // list += 12;
        // break;

      // case GE_CMD_VIEWMATRIXNUMBER:
        // if (*(list+12) >> 24 == GE_CMD_VIEWMATRIXDATA)
          // list += 12;
        // break;

      // case GE_CMD_TGENMATRIXNUMBER:
        // if (*(list+12) >> 24 == GE_CMD_TGENMATRIXDATA)
          // list += 12;
        // break;

      // case GE_CMD_PROJMATRIXNUMBER:
        // if (*(list+16) >> 24 == GE_CMD_PROJMATRIXDATA)
          // list += 16;
        // break;

      // dev30 (X1 census): matrix uploads tracked on census boots.
      case GE_CMD_WORLDMATRIXNUMBER:
      case GE_CMD_VIEWMATRIXNUMBER:
      case GE_CMD_PROJMATRIXNUMBER:
        if (x1_mode)
          x1Mtx(cmd, data);
        break;

      // dev19 (D1): matrix words counted (dev25: near-plane push removed).
      case GE_CMD_PROJMATRIXDATA:
      case GE_CMD_BONEMATRIXDATA:
      case GE_CMD_WORLDMATRIXDATA:
      case GE_CMD_VIEWMATRIXDATA:
      case GE_CMD_TGENMATRIXDATA:
        stats.mtx_words++;
        if (x1_mode)
          x1Mtx(cmd, data);
        break;

      // Handle control flow commands

      case GE_CMD_BASE:
        state.base = (data << 8) & 0x0f000000;
        break;

      case GE_CMD_OFFSETADDR:
        state.offset = data << 8;
        break;

      case GE_CMD_ORIGIN:
        state.offset = (u32)list;
        break;

      // TODO: need to save other states, too?
      case GE_CMD_CALL:
        state.address = ((state.base | data) + state.offset) & 0x0ffffffc;
        if (*(u32 *)(state.address) >> 24 == GE_CMD_BONEMATRIXDATA &&
            *(u32 *)(state.address+11*4) >> 24 == GE_CMD_BONEMATRIXDATA &&
            *(u32 *)(state.address+12*4) >> 24 == GE_CMD_RET) {
          break;
        }
        stack_entry = &stack_entry_buf;
        stack_entry->list = list;
        stack_entry->offset = state.offset;
        stack_entry->hw = state.hw_depth;
        if (push(stack_entry) == 0) {
          list = (u32 *)(state.address - 4);
          state.hw_depth++;
          if (env_ram && inEnvCopyPool(state.address))
            envs.runs[envCopyIsPost((u32 *)state.address)]++;
        } else {
          stats.overflow++;
        }
        break;

      // TODO: is it okay to always take the branch?
      case GE_CMD_BJUMP:
        state.address = ((state.base | data) + state.offset) & 0x0ffffffc;
        list = (u32 *)(state.address - 4);
        break;

      case GE_CMD_JUMP:
        state.address = ((state.base | data) + state.offset) & 0x0ffffffc;
        list = (u32 *)(state.address - 4);
        break;

      case GE_CMD_RET:
        // Ignore returns when the stack is empty
        stack_entry = pop();
        if (stack_entry) {
          list = stack_entry->list;
          state.offset = stack_entry->offset;
          state.hw_depth = stack_entry->hw;
        }
        break;

      case GE_CMD_END:
      {
        u32 prev = *(list-1);
        switch (prev >> 24) {
          case GE_CMD_SIGNAL:
          {
            u8 behaviour = (prev >> 16) & 0xff;
            u16 signal = prev & 0xffff;
            u16 enddata = data & 0xffff;
            u32 target;

            switch (behaviour) {
              case PSP_GE_SIGNAL_SYNC:
                list += 2;
                break;

              case PSP_GE_SIGNAL_JUMP:
                target = (((signal << 16) | enddata) & 0x0ffffffc);
                list = (u32 *)(target - 4);
                break;

              case PSP_GE_SIGNAL_CALL:
                target = (((signal << 16) | enddata) & 0x0ffffffc);
                stack_entry = &stack_entry_buf;
                stack_entry->list = list;
                stack_entry->base = state.base;
                stack_entry->offset = state.offset;
                stack_entry->hw = state.hw_depth;
                if (push(stack_entry) == 0)
                  list = (u32 *)(target - 4);
                break;

              case PSP_GE_SIGNAL_RET:
                // Ignore returns when the stack is empty
                stack_entry = pop();
                if (stack_entry) {
                  list = stack_entry->list;
                  state.base = stack_entry->base;
                  state.offset = stack_entry->offset;
                  state.hw_depth = stack_entry->hw;
                }
                break;

              default:
                break;
            }
            break;
          }

          case GE_CMD_FINISH:
            goto finish;

          default:
            break;
        }
        break;
      }

      // Patch vertices

      case GE_CMD_IADDR:
        state.index_addr = ((state.base | data) + state.offset) & 0x0fffffff;
        x1_ia = state.index_addr; // dev30: the census's copy
        break;

      case GE_CMD_VADDR:
        state.vertex_addr = ((state.base | data) + state.offset) & 0x0fffffff;
        x1_va = state.vertex_addr;
        break;

      case GE_CMD_VERTEXTYPE:
        state.vertex_type = data;
        break;

      case GE_CMD_BEZIER:
      case GE_CMD_SPLINE:
      {
        state.has_draws = 1;
        drawn_since_copy = 1;
        stats.prims++;

        if (state.ignore_framebuf || (state.ignore_texture && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE])) {
          if (state.ignore_framebuf)
            stats.nop_fb++;
          else
            stats.nop_tex++;
          diagDraw(state.ignore_framebuf ? DK_DROP_FB : DK_DROP_TEX);
          PUT(list, 0);
          break;
        }
        diagDraw(DK_KEPT);

        native_frame_ready = 1;

        if ((state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH) {
          u8 num_points_u = data & 0xff;
          u8 num_points_v = (data >> 8) & 0xff;

          u32 count = num_points_u * num_points_v;

          u8 vertex_size = 0, pos_off = 0, visit_off = 0;
          getVertexInfo(state.vertex_type, &vertex_size, &pos_off, &visit_off);

          AdvanceVerts(count, vertex_size);
        }

        break;
      }

      case GE_CMD_BOUNDINGBOX:
      {
        if (state.ignore_framebuf || (state.ignore_texture && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE]))
          break;

        if ((state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH) {
          u32 count = data;

          u8 vertex_size = 0, pos_off = 0, visit_off = 0;
          getVertexInfo(state.vertex_type, &vertex_size, &pos_off, &visit_off);

          AdvanceVerts(count, vertex_size);
        }

        break;
      }

      // dev26 (W1): every exit of the PRIM body leaves the do-while, so the
      // 2D section and the capture box (read after scaling) close once here.
      case GE_CMD_PRIM:
      do {
        state.has_draws = 1;
        drawn_since_copy = 1;
        if (ord_state == 2)
          ord_draws++;
        if (cap_state == 1)
          capDraw(data);

        // Dragon Ball Z Tenkaichi Tag Team uses the same GE list again,
        // therefore NOPing it makes character invisible.
        stats.prims++;

        // dev22 (N3a/N3b): a 2D pass sampling the other display buffer.
        int disp_keep = 0;
        if (state.tex_disp && !state.ignore_framebuf && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE] &&
            (state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH) {
          if (!dispPass(state.tex_disp)) {
            stats.nop_disp++;
            PUT(list, 0);
            break;
          }
          disp_keep = 1; // N3b: the buffer holds the previous frame; the dtex rule doesn't apply
        }

        if (state.ignore_framebuf || (!disp_keep && state.ignore_texture && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE])) {
          if (state.ignore_framebuf) {
            stats.nop_fb++;
          } else {
            stats.nop_tex++;
            if (state.ignore_inherited)
              stats.nop_inh++;
          }
          diagDraw(state.ignore_framebuf ? DK_DROP_FB : DK_DROP_TEX);
          PUT(list, 0);
          break;
        }
        if (clutDrop()) {
          stats.nop_clut++;
          PUT(list, 0);
          break;
        }
        diagDraw(DK_KEPT);
        if (env_ram)
          envDraw();

        if (data & 0xffff)
          native_frame_ready = 1;

        if ((state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH) {
          u16 count = data & 0xffff;

          secOpen(1);

          stats.through++;

          u8 vertex_size = 0, pos_off = 0, visit_off = 0;
          getVertexInfo(state.vertex_type, &vertex_size, &pos_off, &visit_off);

          // dev10: the env target is drawn at PSP size: 2D coordinates stay.
          if (env_now) {
            AdvanceVerts(count, vertex_size);
            break;
          }

          u16 lower = 0;
          u16 upper = count;
          if ((state.vertex_type & GE_VTYPE_IDX_MASK) != GE_VTYPE_IDX_NONE) {
            GetIndexBounds((void *)state.index_addr, count, state.vertex_type, &lower, &upper);
            upper += 1;
          }

          int pos = (state.vertex_type & GE_VTYPE_POS_MASK) >> GE_VTYPE_POS_SHIFT;
          int pos_size = possize[pos] / 3;

          // dev17 (Right): read every position once, write nothing.
          if (dry_walk) {
            if ((pos_size == 2 || pos_size == 4) && upper > lower)
              dryVertRead(state.vertex_addr + lower * vertex_size + pos_off, upper - lower, vertex_size,
                          pos_size);
            AdvanceVerts(count, vertex_size);
            break;
          }

          // dev16 (Down): positions this plugin doubled already (the same
          // sprite drawn again, a static buffer) are left alone (scale.h).
          u32 guard_addr = 0;
          if (env_ram && (pos_size == 2 || pos_size == 4) && upper > lower) {
            guard_addr = state.vertex_addr + lower * vertex_size + pos_off;
            if (vertGuardSeen(guard_addr, upper - lower, vertex_size, pos_size)) {
              stats.v2d_skip++;
              if (cap_open >= 0)
                cap_buf[cap_open][6] |= CAP_GUARD;
              AdvanceVerts(count, vertex_size);
              break;
            }
          }

          // TODO: we may patch the same vertex again and again...
          u8 decoded = 0, encoded = 0;
          u32 vertex_addr = state.vertex_addr + lower * vertex_size;
          int i;
          for (i = lower; i < upper; i++, vertex_addr += vertex_size) {
            int j;
            for (j = 0; j < 2; j++) {
              u32 addr = vertex_addr + pos_off + j * pos_size;
              switch (pos_size) {
                case 2:
                {
                  short val = *(short *)addr;
                  if (val != 0) {
                    // Decode and check if we already doubled at least one of the vertices
                    // If that's the case, let's assume all other vertices have been doubled, too
                    if (!decoded && visit_off && upper - i >= 2) {
                      if (*(u8 *)(vertex_addr + visit_off + 0 * vertex_size) == ((val >> 0) & 0xff) &&
                          *(u8 *)(vertex_addr + visit_off + 1 * vertex_size) == ((val >> 8) & 0xff)) {
                        goto exit_loop;
                      }
                      decoded = 1;
                    }

                    if (val == 480 || val == 960)
                      *(short *)addr = 960;
                    else if (val == 272 || val == 544)
                      *(short *)addr = 544;
                    else if (val > -2048 && val < 2048)
                      *(short *)addr *= 2;

                    // Encode that we already doubled one of the vertices
                    if (!encoded && visit_off && upper - i >= 2) {
                      val = *(short *)addr;
                      *(u8 *)(vertex_addr + visit_off + 0 * vertex_size) = (val >> 0) & 0xff;
                      *(u8 *)(vertex_addr + visit_off + 1 * vertex_size) = (val >> 8) & 0xff;
                      encoded = 1;
                    }
                  }
                  break;
                }

                case 4:
                {
                  t.i = *(u32 *)addr;
                  if (t.f != 0) {
                    // Decode and check if we already doubled at least one of the vertices
                    // If that's the case, let's assume all other vertices have been doubled, too
                    if (!decoded && visit_off && upper - i >= 4) {
                      if (*(u8 *)(vertex_addr + visit_off + 0 * vertex_size) == ((t.i >> 0) & 0xff) &&
                          *(u8 *)(vertex_addr + visit_off + 1 * vertex_size) == ((t.i >> 8) & 0xff) &&
                          *(u8 *)(vertex_addr + visit_off + 2 * vertex_size) == ((t.i >> 16) & 0xff) &&
                          *(u8 *)(vertex_addr + visit_off + 3 * vertex_size) == ((t.i >> 24) & 0xff)) {
                        goto exit_loop;
                      }
                      decoded = 1;
                    }

                    if (t.f == 480 || t.f == 960) {
                      t.f = 960;
                      *(u32 *)addr = t.i;
                    } else if (t.f == 272 || t.f == 544) {
                      t.f = 544;
                      *(u32 *)addr = t.i;
                    } else if (t.f > -2048 && t.f < 2048) {
                      t.f *= 2;
                      *(u32 *)addr = t.i;
                    }

                    // Encode that we already doubled one of the vertices
                    if (!encoded && visit_off && upper - i >= 4) {
                      *(u8 *)(vertex_addr + visit_off + 0 * vertex_size) = (t.i >> 0) & 0xff;
                      *(u8 *)(vertex_addr + visit_off + 1 * vertex_size) = (t.i >> 8) & 0xff;
                      *(u8 *)(vertex_addr + visit_off + 2 * vertex_size) = (t.i >> 16) & 0xff;
                      *(u8 *)(vertex_addr + visit_off + 3 * vertex_size) = (t.i >> 24) & 0xff;
                      encoded = 1;
                    }
                  }
                  break;
                }
              }
            }
          }

exit_loop:
          if (guard_addr)
            vertGuardStore(guard_addr, upper - lower, vertex_size, pos_size);
          AdvanceVerts(count, vertex_size);
        }

        break;
      } while (0);
        if (sec_kind)
          secClose();
        if (cap_open >= 0)
          capClose();
        if (x1_sample)
          x1Prim(list, data); // dev30: census boots only
        break;

      // dev26 (W1): the per-list copy (state.ge_cmd, cleared at every
      // EnQueue) is kept only for the words read from it.
      case GE_CMD_TEXTUREMAPENABLE:
      case GE_CMD_TEXFORMAT:
      case GE_CMD_TRANSFERSRC:
      case GE_CMD_TRANSFERSRCW:
      case GE_CMD_TRANSFERDST:
      case GE_CMD_TRANSFERDSTW:
      case GE_CMD_TRANSFERSIZE:
        state.ge_cmd[cmd] = data;
        break;

      // Patch GE commands

      // case GE_CMD_DITHERENABLE:
        // *list = (cmd << 24) | 1;
        // break;

      case GE_CMD_LOADCLUT:
      {
        // dev16: a palette read from a render target of this list.
        u32 clut = dryAddr(((ge_shadow[GE_CMD_CLUTADDRUPPER] & 0x0f0000) << 8) | (ge_shadow[GE_CMD_CLUTADDR] & 0xffffff));
        int f = (data & 0x3f) ? findFramebuf(clut) : -1;
        clut_loaded = clut;
        state.ignore_clut = env_ram && f >= 0 && fbreg[f].ignored && clut != state.framebuf;
        if (f >= 0 && firstSeen(&seen_fbtex, clut ^ 0x20000000))
          log("clut %08x loaded from %s target %08x%s\n", (unsigned int)clut,
              fbreg[f].ignored ? "IGNORED" : "drawn", (unsigned int)fbreg[f].addr,
              state.ignore_clut ? ": its palette draws are dropped" : "");
        break;
      }

      case GE_CMD_FRAMEBUFPIXFORMAT:
        // Reads back 565 when the list is re-sent (already rewritten).
        game_fb_format = data & 3;
        PUT(list, (cmd << 24) | PIXELFORMAT);
        break;

      case GE_CMD_FRAMEBUFPTR:
      case GE_CMD_FRAMEBUFWIDTH:
      {
        // dev2 recovered the original words through the patch table; that
        // misfires because the word written here (ptr 0) is also a normal
        // game value. Upstream behaviour: a re-sent list reads ptr 0.
        // Experiment A: the env target's words are written as soon as
        // they are walked (offset kept, high byte 0x04), so a pair split
        // over two stall chunks never runs with a wrong half; corrected
        // below if the pair turns out to be another target.
        if (cmd == GE_CMD_FRAMEBUFPTR) {
          if (!(env_ram && data == ENV_FBP))
            PUT(list, (cmd << 24) | (VRAM_DRAW_BUFFER_OFFSET & 0xffffff));
          state.framebufptr = op;
          state.framebufptr_addr = list;
          state.framebufptr_walk = walk_id;
        } else {
          u16 pitch = (op & 0xffff) != 512 ? (op & 0xffff) : 960;
          if (env_ram && pitch == ENV_W)
            PUT(list, (cmd << 24) | ((ENV_VRAM_ADDR >> 24) << 16) | ENV_W);
          else
            PUT(list, (cmd << 24) | ((VRAM_DRAW_BUFFER_OFFSET >> 24) << 16) | pitch);
          state.framebufwidth = op;
          state.framebufwidth_addr = list;
          state.framebufwidth_walk = walk_id;
        }

        if (state.framebufptr && state.framebufwidth) {
          u32 fbp = state.framebufptr & 0xffffff;
          // This allows more games to work, but causes weird triangles in Sonic.
          u32 pitch = state.framebufwidth & 0xffff;
          // Re-sent lists hold our words: offset 1fe000 and width 64 either way.
          int env = env_ram && fbp == ENV_FBP && pitch == ENV_W;
          int was_env = env_now;

          // dev29 (N5): GePatch's own native pair (offset 000000, width
          // 960), met again inside an env-copy sublist (envCopySwap copies
          // the rewritten pair there), reads as display buffer A whatever
          // the game's target is. Taking it made N3a keep Ridge Racers'
          // nitro passes in frames drawn into buffer B (dark flicker, dev28
          // nitro captures). Keep the game's own target instead.
          if (env_ram && inEnvCopyPool((u32)state.framebufptr_addr) && inEnvCopyPool((u32)state.framebufwidth_addr))
            n5Note(state.framebuf);
          else
            state.framebuf = FAKE_VRAM | fbp;

          if (env) {
            PUT(state.framebufptr_addr, (GE_CMD_FRAMEBUFPTR << 24) | ENV_FBP);
            PUT(state.framebufwidth_addr, (GE_CMD_FRAMEBUFWIDTH << 24) | ((ENV_VRAM_ADDR >> 24) << 16) | ENV_W);
            last_patched_word[GE_CMD_FRAMEBUFPTR] = *state.framebufptr_addr;
            last_patched_word[GE_CMD_FRAMEBUFWIDTH] = *state.framebufwidth_addr;
            state.ignore_framebuf = 0;
            envFill();
          } else {
            if (env_ram && fbp == ENV_FBP) {
              // Offset left at walk time, but the width says another target.
              PUT(state.framebufptr_addr, (GE_CMD_FRAMEBUFPTR << 24) | (VRAM_DRAW_BUFFER_OFFSET & 0xffffff));
              last_patched_word[GE_CMD_FRAMEBUFPTR] = *state.framebufptr_addr;
            }
            if (pitch == 512 || pitch == 960) {
              state.ignore_framebuf = 0;
            } else {
              PUT(state.framebufwidth_addr, (GE_CMD_FRAMEBUFWIDTH << 24) | ((VRAM_1KB >> 24) << 16) | 0);
              last_patched_word[GE_CMD_FRAMEBUFWIDTH] = *state.framebufwidth_addr;
              state.ignore_framebuf = 1;
            }
          }
          if (env_now && !env)
            env_left = 1;
          env_now = env;
          ordNote('T', fbp, pitch);

          if (firstSeen(&seen_framebuf, fbp ^ (pitch << 20)))
            log("framebuf ptr=%06x width=%u fmt=%u %s\n", (unsigned int)fbp, (unsigned int)pitch,
                (unsigned int)game_fb_format,
                env ? "VRAM 041fe000 (env, psp res)" : state.ignore_framebuf ? "IGNORED" : "drawn");

          // The env target is real now: draws sampling it are kept.
          if (!env) {
            int fi = insertFramebuf(state.framebuf, 0x400);
            if (fi >= 0 && fbreg[fi].addr == state.framebuf)
              fbreg[fi].ignored = state.ignore_framebuf;
            if (!state.ignore_framebuf)
              inhCheck();
          }
          if (cap_state == 1) {
            capMark(CK_TARGET, fbp, pitch | (state.ignore_framebuf << 16) | (env << 17));
            if (cap_c2 && state.ignore_framebuf)
              cap_post = 1;
          }
          diagTarget(state.framebufptr, state.framebufwidth, state.framebufwidth_addr,
                     env ? TGT_RAM : state.ignore_framebuf ? TGT_IGNORED : 0);

          state.framebufptr = 0;
          state.framebufwidth = 0;

          // dev14: copy the env map to RAM at the switch away from it
          // (post) and, for diagnostics, at the switch to it (pre). The
          // walker follows the new CALL at once, like a re-walk would.
          if (env_ram && was_env != env) {
            u32 *sub = envCopySwap(was_env, list, state.framebufptr_addr, state.framebufwidth_addr,
                                   state.framebufptr_walk, state.framebufwidth_walk);
            if (sub)
              list = sub - 1;
          }
        }

        break;
      }

      case GE_CMD_ZBUFPTR:
        PUT(list, (cmd << 24) | (depth_base & 0xffffff));
        break;

      case GE_CMD_ZBUFWIDTH:
        PUT(list, (cmd << 24) | ((depth_base >> 24) << 16) | PITCH);
        break;

      case GE_CMD_TEXADDR0:
      case GE_CMD_TEXADDR1:
      case GE_CMD_TEXADDR2:
      case GE_CMD_TEXADDR3:
      case GE_CMD_TEXADDR4:
      case GE_CMD_TEXADDR5:
      case GE_CMD_TEXADDR6:
      case GE_CMD_TEXADDR7:
      case GE_CMD_TEXBUFWIDTH0:
      case GE_CMD_TEXBUFWIDTH1:
      case GE_CMD_TEXBUFWIDTH2:
      case GE_CMD_TEXBUFWIDTH3:
      case GE_CMD_TEXBUFWIDTH4:
      case GE_CMD_TEXBUFWIDTH5:
      case GE_CMD_TEXBUFWIDTH6:
      case GE_CMD_TEXBUFWIDTH7:
      {
        int index;
        stats.tex_words++;
        if (cmd >= GE_CMD_TEXADDR0 && cmd <= GE_CMD_TEXADDR7) {
          index = cmd - GE_CMD_TEXADDR0;
          state.texbufptr[index] = op;
        } else {
          index = cmd - GE_CMD_TEXBUFWIDTH0;
          state.texbufwidth[index] = op;
          state.texbufwidth_addr[index] = list;
        }

        if (state.texbufptr[index] && state.texbufwidth[index]) {
          state.ignore_inherited = 0;
          u32 texaddr = dryAddr(((state.texbufwidth[index] & 0x0f0000) << 8) | (state.texbufptr[index] & 0xffffff));
          // dev22: the other display buffer, sampled by a pass (N3a/N3b decide at PRIM).
          if (index == 0)
            state.tex_disp = (env_ram && texaddr != state.framebuf &&
                              (texaddr == disp_addr[0] || texaddr == disp_addr[1])) ? texaddr : 0;
          if (env_ram && texaddr == ENV_RAM_ADDR) {
            // dev14: the reflection samples the RAM copy where the game's
            // words point (the env target is not in fbreg, so not dropped).
            state.ignore_texture = 0;
            if (firstSeen(&seen_fbtex, texaddr))
              log("texture %08x is the env map: reads the RAM copy\n", (unsigned int)texaddr);
          } else if (texaddr != state.framebuf && findFramebuf(texaddr) >= 0) {
            state.ignore_texture = 1;
            if (firstSeen(&seen_fbtex, texaddr))
              log("texture %08x is a render target: its draws are dropped\n", (unsigned int)texaddr);
          } else if (fixes_enabled && inNativeVram(texaddr)) {
            state.ignore_texture = 1;
            if (firstSeen(&seen_fbtex, texaddr))
              log("texture %08x is in real VRAM (native buffers): its draws are dropped\n",
                  (unsigned int)texaddr);
          } else {
            state.ignore_texture = 0;
            if (((texaddr & 0x0f000000) == 0x04000000 || (texaddr & 0x0fc00000) == FAKE_VRAM) &&
                firstSeen(&seen_tex, texaddr))
              log("texture %08x in (fake) VRAM, bufw=%u fmt=%u\n", (unsigned int)texaddr,
                  (unsigned int)(state.texbufwidth[index] & 0xffff),
                  (unsigned int)(state.ge_cmd[GE_CMD_TEXFORMAT] & 0xf));
          }

          state.texbufptr[index] = 0;
          state.texbufwidth[index] = 0;
        }

        break;
      }

      // Block transfers (GE memcpy between buffers).
      case GE_CMD_TRANSFERSTART:
      {
        u32 src = dryAddr(((state.ge_cmd[GE_CMD_TRANSFERSRCW] & 0xff0000) << 8) |
                          (state.ge_cmd[GE_CMD_TRANSFERSRC] & 0xffffff));
        u32 dst = dryAddr(((state.ge_cmd[GE_CMD_TRANSFERDSTW] & 0xff0000) << 8) |
                          (state.ge_cmd[GE_CMD_TRANSFERDST] & 0xffffff));
        u32 dstw = state.ge_cmd[GE_CMD_TRANSFERDSTW] & 0xffff;
        u32 w = (state.ge_cmd[GE_CMD_TRANSFERSIZE] & 0x3ff) + 1;
        u32 h = ((state.ge_cmd[GE_CMD_TRANSFERSIZE] >> 10) & 0x3ff) + 1;
        u32 bpp = (data & 1) ? 4 : 2;
        int from_target = findFramebuf(src) >= 0 || inNativeVram(src);
        int dropped = 0;

        if (fixes_enabled) {
          if (inNativeVram(dst)) {
            // Would overwrite the native color/depth buffers.
            PUT(list, 0);
            dropped = 1;
          } else if (from_target) {
            // A copy of a render target: the copy is garbage too, so treat
            // the destination as a render target for texture checks.
            insertFramebuf(dst, dstw * h * bpp);
          }
        }

        if (firstSeen(&seen_xfer, src ^ (dst << 1)))
          log("xfer src=%08x/%u dst=%08x/%u %ux%u bpp=%u%s%s\n", (unsigned int)src,
              (unsigned int)(state.ge_cmd[GE_CMD_TRANSFERSRCW] & 0xffff), (unsigned int)dst,
              (unsigned int)dstw, (unsigned int)w, (unsigned int)h, (unsigned int)bpp,
              from_target ? " from-target" : "", dropped ? " DROPPED" : "");
        break;
      }

      case GE_CMD_CLEARMODE:
        if (data & 1) {
          ordNote('C', (data >> 8) & 7, 0);
          if (cap_state == 1) {
            capMark(CK_CLEAR, (data >> 8) & 7, 0);
            if (((data >> 8) & 7) == 2)
              cap_c2 = 1;
          }
        }
        break;

      // Scale the game's own viewport, offset, scissor and region by 2
      // instead of forcing full screen; see scale.h.
      case GE_CMD_VIEWPORTXSCALE:
      case GE_CMD_VIEWPORTYSCALE:
      case GE_CMD_VIEWPORTXCENTER:
      case GE_CMD_VIEWPORTYCENTER:
      case GE_CMD_OFFSETX:
      case GE_CMD_OFFSETY:
      case GE_CMD_REGION1:
      case GE_CMD_REGION2:
      case GE_CMD_SCISSOR1:
      case GE_CMD_SCISSOR2:
        secOpen(2);
        patchScreenCommand(list, cmd, data);
        secClose(); // dev26 (W1)
        break;

      default:
        break;
    }

    if (list == current) // jumps move list; their target may be invalid
      last_patched_word[cmd] = *current;
  }

finish:
  stats.words += words;
  {
    u32 t1 = sceKernelGetSystemTimeLow(), t2;
    sceKernelDcacheWritebackInvalidateAll();
    t2 = sceKernelGetSystemTimeLow();
    stats.walks++;
    stats.walk_us += t1 - walk_t0;
    stats.flush_us += t2 - t1;
    walk_frame_us += t2 - walk_t0;
  }
}

void *(* _sceGeEdramGetAddr)(void);
unsigned int *(* _sceGeEdramGetSize)(void);
int (* _sceGeGetList)(int qid, void *list, int *flag);
int (* _sceGeListUpdateStallAddr)(int qid, void *stall);
int (* _sceGeListEnQueueHead)(const void *list, void *stall, int cbid, PspGeListArgs *arg);

int (* _sceDisplaySetFrameBuf)(void *topaddr, int bufferwidth, int pixelformat, int sync);

void *sceGeEdramGetAddrPatched(void) {
  return (void *)FAKE_VRAM;
}

unsigned int sceGeEdramGetSizePatched(void) {
  return 4 * 1024 * 1024;
}

// ---- dev31: K3, frame-time split (measurement only, D-pad Down+Left) ----
// STATUS Next 3 "Killzone fps, K3 plan". Times the original GE/display calls
// the hooks wrap (where the emulator could hold the game for its GPU), our
// own hook work (frame copy; card writes are timed in logWrite), the waits
// of the render thread (the one that submits GE lists), and peeks at the
// GE's state, which never block: sceGeDrawSync(1) at each submit and flip,
// sceGeListSync(qid, 1) at each stall update. Logged at the 5-s reports.
static int (*_sceGeDrawSync)(int);
#define K3S_N 6 // GE states: 0 done, 1 queued, 2 drawing, 3 stalling, 4 paused, 5 other
typedef struct {
  u32 enq_us, enq_n, stall_us, stall_n, dsp_us, dsp_n, own_enq_us, own_flip_us, copy_us, copy_n;
  u32 flag_us, flag_n, sema_us, sema_n, delay_us, delay_n, sleep_us, sleep_n;
  u32 ge_submit[K3S_N], ge_stall[K3S_N], ge_flip[K3S_N];
} K3Count;
static int k3_mode;
static K3Count k3;
static SceUID k3_thread = -1;
static u32 k3_enq_t0, k3_flip_t0;

static int k3State(int s) {
  return s >= 0 && s < K3S_N - 1 ? s : K3S_N - 1;
}

static __attribute__((noinline)) int k3EnQueue(int head, const void *list, void *stall, int cbid, PspGeListArgs *arg) {
  u32 t0 = sceKernelGetSystemTimeLow();
  int r;

  k3.own_enq_us += t0 - k3_enq_t0;
  k3_thread = sceKernelGetThreadId();
  if (_sceGeDrawSync)
    k3.ge_submit[k3State(_sceGeDrawSync(1))]++;
  t0 = sceKernelGetSystemTimeLow();
  r = head ? _sceGeListEnQueueHead(list, stall, cbid, arg) : _sceGeListEnQueue(list, stall, cbid, arg);
  k3.enq_us += sceKernelGetSystemTimeLow() - t0;
  k3.enq_n++;
  return r;
}

static __attribute__((noinline)) int k3Stall(int qid, void *stall) {
  u32 t0;
  int r;

  if (_sceGeListSync)
    k3.ge_stall[k3State(_sceGeListSync(qid, 1))]++;
  t0 = sceKernelGetSystemTimeLow();
  r = _sceGeListUpdateStallAddr(qid, stall);
  k3.stall_us += sceKernelGetSystemTimeLow() - t0;
  k3.stall_n++;
  return r;
}

static __attribute__((noinline)) int k3Display(void *topaddr, int bufferwidth, int pixelformat, int sync) {
  u32 t0 = sceKernelGetSystemTimeLow();
  int r;

  k3.own_flip_us += t0 - k3_flip_t0;
  if (_sceGeDrawSync)
    k3.ge_flip[k3State(_sceGeDrawSync(1))]++;
  t0 = sceKernelGetSystemTimeLow();
  r = _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
  k3.dsp_us += sceKernelGetSystemTimeLow() - t0;
  k3.dsp_n++;
  return r;
}

// Render-thread waits (installed on K3 boots only; other threads pay one
// thread-id compare). Leaf wrappers like the dev18 wait timers.
static int (*_sceKernelWaitEventFlag)(int, u32, u32, u32 *, SceUInt *);
static int (*_sceKernelWaitEventFlagCB)(int, u32, u32, u32 *, SceUInt *);
static int (*_sceKernelWaitSema)(SceUID, int, SceUInt *);
static int (*_sceKernelWaitSemaCB)(SceUID, int, SceUInt *);
static int (*_sceKernelDelayThread)(SceUInt);
static int (*_sceKernelDelayThreadCB)(SceUInt);
static int (*_sceKernelSleepThread)(void);
static int (*_sceKernelSleepThreadCB)(void);
#define K3_WAIT(us, n, call)                   \
  if (sceKernelGetThreadId() != k3_thread)     \
    return call;                               \
  {                                            \
    u32 t0 = sceKernelGetSystemTimeLow();      \
    int r = call;                              \
    k3.us += sceKernelGetSystemTimeLow() - t0; \
    k3.n++;                                    \
    return r;                                  \
  }
int k3WaitEventFlag(int id, u32 bits, u32 wait, u32 *out, SceUInt *timeout) {
  K3_WAIT(flag_us, flag_n, _sceKernelWaitEventFlag(id, bits, wait, out, timeout))
}
int k3WaitEventFlagCB(int id, u32 bits, u32 wait, u32 *out, SceUInt *timeout) {
  K3_WAIT(flag_us, flag_n, _sceKernelWaitEventFlagCB(id, bits, wait, out, timeout))
}
int k3WaitSema(SceUID id, int signal, SceUInt *timeout) {
  K3_WAIT(sema_us, sema_n, _sceKernelWaitSema(id, signal, timeout))
}
int k3WaitSemaCB(SceUID id, int signal, SceUInt *timeout) {
  K3_WAIT(sema_us, sema_n, _sceKernelWaitSemaCB(id, signal, timeout))
}
int k3DelayThread(SceUInt delay) {
  K3_WAIT(delay_us, delay_n, _sceKernelDelayThread(delay))
}
int k3DelayThreadCB(SceUInt delay) {
  K3_WAIT(delay_us, delay_n, _sceKernelDelayThreadCB(delay))
}
int k3SleepThread(void) {
  K3_WAIT(sleep_us, sleep_n, _sceKernelSleepThread())
}
int k3SleepThreadCB(void) {
  K3_WAIT(sleep_us, sleep_n, _sceKernelSleepThreadCB())
}

static void patchSyscall(const char *name, void *original, void *replacement);
static void installK3Hooks(void) {
#define K3_FIND(nid) (void *)FindProc("sceThreadManager", "ThreadManForUser", nid)
  _sceKernelWaitEventFlag = K3_FIND(0x402FCF22);
  _sceKernelWaitEventFlagCB = K3_FIND(0x328C546A);
  _sceKernelWaitSema = K3_FIND(0x4E3A1105);
  _sceKernelWaitSemaCB = K3_FIND(0x6D212BAC);
  _sceKernelDelayThread = K3_FIND(0xCEADEB47);
  _sceKernelDelayThreadCB = K3_FIND(0x68DA9E36);
  _sceKernelSleepThread = K3_FIND(0x9ACE131E);
  _sceKernelSleepThreadCB = K3_FIND(0x82826F70);
#undef K3_FIND
  patchSyscall("sceKernelWaitEventFlag", (void *)_sceKernelWaitEventFlag, k3WaitEventFlag);
  patchSyscall("sceKernelWaitEventFlagCB", (void *)_sceKernelWaitEventFlagCB, k3WaitEventFlagCB);
  patchSyscall("sceKernelWaitSema", (void *)_sceKernelWaitSema, k3WaitSema);
  patchSyscall("sceKernelWaitSemaCB", (void *)_sceKernelWaitSemaCB, k3WaitSemaCB);
  patchSyscall("sceKernelDelayThread", (void *)_sceKernelDelayThread, k3DelayThread);
  patchSyscall("sceKernelDelayThreadCB", (void *)_sceKernelDelayThreadCB, k3DelayThreadCB);
  patchSyscall("sceKernelSleepThread", (void *)_sceKernelSleepThread, k3SleepThread);
  patchSyscall("sceKernelSleepThreadCB", (void *)_sceKernelSleepThreadCB, k3SleepThreadCB);
}

// At each 5-s report: window totals in us (divide by fr for per-frame values).
static __attribute__((noinline)) void k3Report(u32 fr) {
  K3Count *k = &k3;
  u32 t = diagNow();
  u32 *g;

  log("kz t=%u fr=%u enq=%u/%u stall=%u/%u dsp=%u/%u\n", (unsigned int)t, (unsigned int)fr, (unsigned int)k->enq_us,
      (unsigned int)k->enq_n, (unsigned int)k->stall_us, (unsigned int)k->stall_n, (unsigned int)k->dsp_us,
      (unsigned int)k->dsp_n);
  log("kzo t=%u own_enq=%u own_flip=%u copy=%u/%u log=%u/%u\n", (unsigned int)t, (unsigned int)k->own_enq_us,
      (unsigned int)k->own_flip_us, (unsigned int)k->copy_us, (unsigned int)k->copy_n, (unsigned int)log_write_us,
      (unsigned int)log_write_n);
  log("kzw t=%u thr=%x flag=%u/%u sema=%u/%u delay=%u/%u sleep=%u/%u\n", (unsigned int)t, (unsigned int)k3_thread,
      (unsigned int)k->flag_us, (unsigned int)k->flag_n, (unsigned int)k->sema_us, (unsigned int)k->sema_n,
      (unsigned int)k->delay_us, (unsigned int)k->delay_n, (unsigned int)k->sleep_us, (unsigned int)k->sleep_n);
  g = k->ge_submit;
  log("kzge t=%u submit=%u,%u,%u,%u,%u,%u\n", (unsigned int)t, (unsigned int)g[0], (unsigned int)g[1],
      (unsigned int)g[2], (unsigned int)g[3], (unsigned int)g[4], (unsigned int)g[5]);
  g = k->ge_flip;
  log("kzgf t=%u flip=%u,%u,%u,%u,%u,%u\n", (unsigned int)t, (unsigned int)g[0], (unsigned int)g[1],
      (unsigned int)g[2], (unsigned int)g[3], (unsigned int)g[4], (unsigned int)g[5]);
  if (k->stall_n) {
    g = k->ge_stall;
    log("kzgs t=%u stall=%u,%u,%u,%u,%u,%u\n", (unsigned int)t, (unsigned int)g[0], (unsigned int)g[1],
        (unsigned int)g[2], (unsigned int)g[3], (unsigned int)g[4], (unsigned int)g[5]);
  }
  memset(&k3, 0, sizeof(k3));
  log_write_us = log_write_n = 0;
}

static void copyFrameBufferNow(void);
void copyFrameBuffer() {
  u32 t0 = k3_mode ? sceKernelGetSystemTimeLow() : 0;
  copyFrameBufferNow();
  if (k3_mode) {
    k3.copy_us += sceKernelGetSystemTimeLow() - t0;
    k3.copy_n++;
  }
}

static void copyFrameBufferNow(void) {
  if (videoPlaybackActive() || !native_frame_ready || !_sceGeListEnQueue)

    return;

  stats.copies++;
  drawn_since_copy = 0;
  *(u32 *)DRAW_NATIVE = 1;

  // memcpy((void *)DISPLAY_BUFFER, (void *)VRAM_DRAW_BUFFER_OFFSET, 960*544*2);
  sceGuStart(0, (void *)(RENDER_LIST | 0xA0000000));
  // Experiment A: rows below max_row are never drawn; the display buffer
  // keeps them black (module_start).
  sceGuCopyImage(PIXELFORMAT, 0, 0, WIDTH, max_row + 1, PITCH,
                 (void *)VRAM_DRAW_BUFFER_OFFSET,
                 0, 0, PITCH, (void *)DISPLAY_BUFFER);
  sceGuFinish();
  copy_qid = _sceGeListEnQueue((void *)RENDER_LIST, NULL, -1, NULL);
}

int sceGeListUpdateStallAddrPatched(int qid, void *stall) {
  int k1 = pspSdkSetK1(0);
  char info[64];
  if (_sceGeGetList && _sceGeGetList(qid, info, NULL) == 0) {
    u16 state = *(u16 *)(info + 0x08);
    if (state != 3) { // completed
      void *list = *(void **)(info + 0x18); // previous stall
      if (!list)
        list = *(void **)(info + 0x14); // list
      if (((u32)list & 0x0fffffff) < ((u32)stall & 0x0fffffff)) {
        stats.stalls++;
        patchGeList((u32 *)((u32)list & 0x0fffffff), (u32 *)((u32)stall & 0x0fffffff));
      }
    }
  }
  pspSdkSetK1(k1);
  return k3_mode ? k3Stall(qid, stall) : _sceGeListUpdateStallAddr(qid, stall);
}

static void rrCheck(void);

int sceGeListEnQueuePatched(const void *list, void *stall, int cbid, PspGeListArgs *arg) {
  if (k3_mode)
    k3_enq_t0 = sceKernelGetSystemTimeLow();
  if (rr_pending)
    rrCheck();
  stats.lists++;
  patch_clock++;
  if (state.has_draws && !dry_walk) {
    // dev18 (B1, Down): when the flip copy already took the last frame and
    // nothing was walked since, this copy would copy the same picture.
    // dev24 (C1, Down): a game that flipped within the last 100 ms gets its
    // copy at the flip only, so a frame drawn in 2-3 lists (Killzone,
    // LocoRoco) is copied once, not once per list (STATUS open threads).
    if (env_ram && (!drawn_since_copy || (u32)(sceKernelGetSystemTimeLow() - last_flip_us) < 100000))
      stats.copy_skips++;
    else
      copyFrameBuffer();
  }
  if (restore_pending && !dry_walk && !videoPlaybackActive())
    restoreGeState();
  resetGeState();
  patchGeList((u32 *)((u32)list & 0x0fffffff), (u32 *)((u32)stall & 0x0fffffff));
  return k3_mode ? k3EnQueue(0, list, stall, cbid, arg) : _sceGeListEnQueue(list, stall, cbid, arg);
}

int sceGeListEnQueueHeadPatched(const void *list, void *stall, int cbid, PspGeListArgs *arg) {
  if (k3_mode)
    k3_enq_t0 = sceKernelGetSystemTimeLow();
  if (rr_pending)
    rrCheck();
  stats.heads++;
  patch_clock++;
  resetGeState();
  patchGeList((u32 *)((u32)list & 0x0fffffff), (u32 *)((u32)stall & 0x0fffffff));
  return k3_mode ? k3EnQueue(1, list, stall, cbid, arg) : _sceGeListEnQueueHead(list, stall, cbid, arg);
}

// Game ID for the log: the disc ID from UMD_DATA.BIN (ISO/UMD) plus the boot
// file (shows the PSN title folder for EBOOT.PBP games).
// dev20 (R1): the game id at module_start. disc0: is mounted by then
// (Adrenaline loads the plugin by game id). Returns 1 if an id was read.
static __attribute__((noinline)) int readBootGameId(void) {
  char id[11];
  int i;
  SceUID fd;

  memset(id, 0, sizeof(id));
  fd = sceIoOpen("disc0:/UMD_DATA.BIN", PSP_O_RDONLY, 0);
  if (fd < 0)
    return 0;
  sceIoRead(fd, id, 10);
  sceIoClose(fd);
  for (i = 0; i < 10; i++) {
    if (id[i] == '|' || id[i] < 0x20 || id[i] > 0x7e) {
      id[i] = 0;
      break;
    }
  }
  memcpy(game_id, id, sizeof(game_id));
  return id[0] != 0;
}

// The Down set (experiment A, Y pivot, one copy per frame, ...): from
// module_start when Down is held, or at the first list (dev21, R1b).
static void downSetup(void) {
  env_ram = 1;
  log_buffered = 1; // dev23 (Q1)
  max_row = ENV_MAX_Y;
  pivot_y = PIVOT_Y_DOWN;
  memset((void *)((DISPLAY_BUFFER | 0x40000000) + (ENV_MAX_Y + 1) * PITCH * 2), 0,
         (HEIGHT - ENV_MAX_Y - 1) * PITCH * 2);
}

// dev21 (R1b): at the first EnQueue/EnQueueHead of a boot without Down.
// disc0: is readable by then (dev20's read in module_start failed).
static __attribute__((noinline)) void rrCheck(void) {
  int k1 = pspSdkSetK1(0);
  int ok = readBootGameId();
  pspSdkSetK1(k1);
  rr_pending = 0;
  // dev25 (P2): Killzone and LocoRoco too (owner prefers them with Down).
  if (ok && (strcmp(game_id, "UCES-00002") == 0 || strcmp(game_id, "UCUS-98646") == 0 ||
             strcmp(game_id, "UCES-00304") == 0)) {
    downSetup();
    // dev28 (L1): LocoRoco keeps dev16's Y pivot 2048 (dev27's ↙ for it):
    // pivot 3048 leaves less room above the screen before the GE's 4096-px
    // triangle discard, and LocoRoco's background lost big triangles at the
    // camera's far edges more often with it (dev27 result). Ridge Racers
    // and Killzone keep 3048 (Ridge Racers' slab; no vanish in Killzone).
    if (strcmp(game_id, "UCES-00304") == 0)
      pivot_y = PIVOT;
    rr_default = 1;
    boot_kind = "default";
    log("dev21 t=%u game %s: Down set on at the first list (default, no button), y pivot %d\n",
        (unsigned int)diagNow(), game_id, pivot_y);
  } else {
    log("dev21 t=%u game %s at the first list: no Down set%s\n", (unsigned int)diagNow(),
        game_id[0] ? game_id : "?", ok ? "" : " (id not read)");
  }
}

static __attribute__((noinline)) void logGameInfo(void) {
  char id[11];
  int i, k1;
  SceUID fd;
  char *init;

  memset(id, 0, sizeof(id));
  k1 = pspSdkSetK1(0);
  fd = sceIoOpen("disc0:/UMD_DATA.BIN", PSP_O_RDONLY, 0);
  if (fd >= 0) {
    sceIoRead(fd, id, 10);
    sceIoClose(fd);
  }
  init = sceKernelInitFileName();
  pspSdkSetK1(k1);

  for (i = 0; i < 10; i++) {
    if (id[i] == '|' || id[i] < 0x20 || id[i] > 0x7e) {
      id[i] = 0;
      break;
    }
  }

  memcpy(game_id, id, sizeof(game_id));
  log("game id=%s apitype=0x%x boot=%s\n", id[0] ? id : "?", sceKernelInitApitype(),
      init ? init : "?");
}

// dev16 counters, Down boots only (the stats line is near log_msg's 200).
static __attribute__((noinline)) void reportDev16(void) {
  log("dev16 t=%u 2d guard: doubled=%u left=%u evict=%u; clut drops=%u; copy skips=%u\n", (unsigned int)diagNow(),
      (unsigned int)stats.v2d_dbl, (unsigned int)stats.v2d_skip, (unsigned int)stats.v2d_evict,
      (unsigned int)stats.nop_clut, (unsigned int)stats.copy_skips);
}

// dev22/25: N3a drops per 5 s (Down set).
static __attribute__((noinline)) void reportDev23(void) {
  log("dev25 t=%u disp drops=%u\n", (unsigned int)diagNow(), (unsigned int)stats.nop_disp);
}

// dev17 (S1): the walker's own time on every boot that walks lists; per
// flip = what it adds to each frame on the game's thread (GPU time unseen).
// dev19 (D1): per flip, words walked (matrix and texture words among them)
// and the time of the 2D-draw and screen-word sections (timer reads included).
static __attribute__((noinline)) void reportWalk(void) {
  u32 f = stats.flips ? stats.flips : 1;
  log("walk t=%u walks=%u walker=%uus flush=%uus; per flip %u+%u us, max %u us; words %u mtx %u tex %u 2d %uus scr %uus%s\n",
      (unsigned int)diagNow(),
      (unsigned int)stats.walks, (unsigned int)stats.walk_us, (unsigned int)stats.flush_us,
      (unsigned int)(stats.walk_us / f), (unsigned int)(stats.flush_us / f), (unsigned int)stats.walk_max,
      (unsigned int)(stats.words / f), (unsigned int)(stats.mtx_words / f), (unsigned int)(stats.tex_words / f),
      (unsigned int)(stats.t2d_us / f), (unsigned int)(stats.scr_us / f), "");
  if (env_ram)
    reportDev23();
  if (x1_mode)
    x1Report();
}

// dev18 (S2): per flip, how long the game waits for vblank and for the GE.
// Under vsync a frame that takes 17 or 33 ms both show as 30 fps; the wait
// says which (every boot, Left included).
static __attribute__((noinline)) void reportWait(void) {
  u32 f = stats.flips ? stats.flips : 1;
  // dev19: the emulated PSP's CPU clock (the game may set it after boot).
  log("wait t=%u vblank=%uus/%u gesync=%uus/%u; per flip %u+%u us; cpu %u MHz\n", (unsigned int)diagNow(),
      (unsigned int)stats.vbl_us, (unsigned int)stats.vbl_calls,
      (unsigned int)stats.sync_us, (unsigned int)stats.sync_calls,
      (unsigned int)(stats.vbl_us / f), (unsigned int)(stats.sync_us / f), (unsigned int)sctrlHENGetSpeed());
}

static void walkFlip(void) {
  if (walk_frame_us > stats.walk_max)
    stats.walk_max = walk_frame_us;
  walk_frame_us = 0;
}

// One "stats" line every 5 s for the first 3 minutes (dev19; 1 minute
// before), then every 60 s.
static __attribute__((noinline)) void reportStats(void) {
  static u32 last_report = 0;
  static int reports = 0;
  u32 now = sceKernelGetSystemTimeLow();
  u32 period = reports < 36 ? 5000000U : 60000000U;

  if (last_report == 0) {
    last_report = now;
    logFlush();
    return;
  }
  if ((u32)(now - last_report) < period)
    return;

  log("stats t=%u %us lists=%u heads=%u stalls=%u prims=%u nopfb=%u noptex=%u inh=%u 2d=%u "
      "screen=%u resent=%u evict=%u copies=%u flips=%u ovf=%u video=%d\n",
      (unsigned int)diagNow(), (unsigned int)((now - last_report) / 1000000U),
      (unsigned int)stats.lists,
      (unsigned int)stats.heads, (unsigned int)stats.stalls, (unsigned int)stats.prims,
      (unsigned int)stats.nop_fb, (unsigned int)stats.nop_tex, (unsigned int)stats.nop_inh,
      (unsigned int)stats.through,
      (unsigned int)stats.screen, (unsigned int)stats.resent, (unsigned int)stats.evict,
      (unsigned int)stats.copies, (unsigned int)stats.flips, (unsigned int)stats.overflow,
      video_active);
  // dev27: only windows with patch-table victim hits get a line.
  if (screen_victim_hits)
    log("dev27 t=%u screen victims=%u (%s)\n", (unsigned int)diagNow(), screen_victim_hits,
        screen_victim_skip ? "left as is" : "scaled again");
  screen_victim_hits = 0;
  envReport();
  if (env_ram)
    reportDev16();
  if (stats.walks)
    reportWalk();
  if (stats.vbl_calls || stats.sync_calls)
    reportWait();
  if (k3_mode)
    k3Report(stats.flips);

  memset(&stats, 0, sizeof(stats));
  last_report = now;
  reports++;
  logFlush();
}

// dev23: R+TRIANGLE (dev24; R+SELECT in dev23) held in a game = screenshot of what GePatch shows: the
// native display copy (960x544 565) when it is on screen, else the buffer the
// game flips (PSP res, its own format: Left/Right boots, movies). Raw pixels
// after a 32-byte header ("GPSHOT1", w, h, stride, fmt, t); the agent turns
// them into PNGs (tools/shot2png.py). Every boot, up to 20 per boot, polled
// every 2nd flip (dev28, S1; every 8th before, which missed quick taps);
// each costs one card write (a short hitch).
#define SHOT_MAX 20
static char shot_path[96];
static u32 shot_hdr[8];

static __attribute__((noinline)) int shotHeld(void) {
  SceCtrlData pad;
  int k1 = pspSdkSetK1(0);
  int r = sceCtrlPeekBufferPositive(&pad, 1);
  pspSdkSetK1(k1);
  return r > 0 && (pad.Buttons & (PSP_CTRL_RTRIGGER | PSP_CTRL_TRIANGLE)) ==
                      (PSP_CTRL_RTRIGGER | PSP_CTRL_TRIANGLE);
}

static __attribute__((noinline)) void shotWrite(void *topaddr, int bufferwidth, int pixelformat) {
  static int shots = 0;
  u32 w, h, stride, fmt, bpp, src;
  SceUID fd;
  int k1;

  if (shots >= SHOT_MAX)
    return;
  if (*(volatile u32 *)DRAW_NATIVE == 1) {
    if (copy_qid >= 0 && _sceGeListSync)
      _sceGeListSync(copy_qid, 0); // the copy on screen has landed
    w = WIDTH, h = HEIGHT, stride = PITCH, fmt = 0, src = DISPLAY_BUFFER;
  } else {
    if (!topaddr || bufferwidth <= 0)
      return;
    w = 480, h = 272, stride = bufferwidth, fmt = pixelformat & 3, src = (u32)topaddr & 0x0fffffff;
  }
  bpp = fmt == 3 ? 4 : 2;
  shots++;
  snprintf(shot_path, sizeof(shot_path), "ms0:/ge_patch_shot_%s_%s_t%u_%02d.bin",
           game_id[0] ? game_id : "game", boot_kind, (unsigned int)diagNow(), shots);
  shot_hdr[0] = 0x4f485350; // "PSHO" (with the next word: "PSHOT1\0\0", read by tools/shot2png.py)
  shot_hdr[1] = 0x00003154;
  shot_hdr[2] = w;
  shot_hdr[3] = h;
  shot_hdr[4] = stride;
  shot_hdr[5] = fmt;
  shot_hdr[6] = diagNow();
  shot_hdr[7] = 0;
  k1 = pspSdkSetK1(0);
  fd = sceIoOpen(shot_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
  if (fd >= 0) {
    sceIoWrite(fd, shot_hdr, sizeof(shot_hdr));
    sceIoWrite(fd, (void *)(src | 0x40000000), stride * h * bpp);
    sceIoClose(fd);
  }
  pspSdkSetK1(k1);
  log("shot t=%u %ux%u fmt=%u -> %s%s\n", (unsigned int)diagNow(), (unsigned int)w, (unsigned int)h,
      (unsigned int)fmt, shot_path, fd >= 0 ? "" : " (write failed)");
  if (x1_mode)
    x1Shot(); // dev30
}

static void shotFlip(void *topaddr, int bufferwidth, int pixelformat) {
  static u32 polls;
  static int held_before;
  int held;

  if ((++polls & 1) != 0)
    return;
  held = shotHeld();
  if (held && !held_before)
    shotWrite(topaddr, bufferwidth, pixelformat);
  held_before = held;
}

int sceDisplaySetFrameBufPatched(void *topaddr, int bufferwidth, int pixelformat, int sync) {
  static int game_logged = 0;
  static int previous_mode = -1;
  int native;

  if (k3_mode)
    k3_flip_t0 = sceKernelGetSystemTimeLow(); // dev31 (K3)
  if (!game_logged) {
    game_logged = 1;
    logGameInfo();
  }

  stats.flips++;
  flip_serial++;
  last_flip_us = sceKernelGetSystemTimeLow();
  if (x1_mode)
    x1Flip(); // dev30: before reportStats, so the frame is in the window
  if (((u32)topaddr & 0x0fffffff) && ((u32)topaddr & 0x0fffffff) != disp_addr[0]) {
    disp_addr[1] = disp_addr[0];
    disp_addr[0] = (u32)topaddr & 0x0fffffff;
  }
  walkFlip();
  reportStats();
  diagDump();
  capFlip();
  shotFlip(topaddr, bufferwidth, pixelformat);
  if (ord_state == 1) {
    ord_state = 2;
    ord_n = ord_draws = ord_flips = 0;
  } else if (ord_state == 2) {
    ordNote('F', 0, 0);
    if (++ord_flips == 2 || ord_n >= ORD_MAX) {
      ord_state = 3;
      ordFlush();
    }
  }

  if (firstSeen(&seen_display, (u32)topaddr ^ ((u32)bufferwidth << 1) ^ (u32)pixelformat))
    log("display buffer %08x width=%d fmt=%d\n", (unsigned int)topaddr, bufferwidth, pixelformat);

  native = topaddr && native_frame_ready && !videoPlaybackActive();
  if (native != previous_mode) {
    log("display %s buf=%08x width=%d fmt=%d\n", native ? "native" : "psp",
        (unsigned int)topaddr, bufferwidth, pixelformat);
    previous_mode = native;
  }

  if (!video_fallback) {
    // Upstream v0.2 display hook.
    copyFrameBuffer();
    return k3_mode ? k3Display(topaddr, bufferwidth, pixelformat, sync)
                 : _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
  }

  if (!native) {
    // Video playing or nothing drawn yet: let Adrenaline show the PSP buffer.
    *(volatile u32 *)DRAW_NATIVE = 0;
    return k3_mode ? k3Display(topaddr, bufferwidth, pixelformat, sync)
                 : _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
  }

  copyFrameBuffer();
  return k3_mode ? k3Display(topaddr, bufferwidth, pixelformat, sync)
                 : _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
}

// ---- MPEG colour-conversion hooks (from gepatch-movie 1.0.0) ----

static int (*original_csc_avc)(void *, void *, int, void *);
static int (*original_csc_vme)(void *, void *, int, void *);
static int (*original_csc_range)(void *, void *, void *, int, void *);
static STMOD_HANDLER previous_module_handler;

static int cscAvcPatched(void *rgb, void *rgb2, int width, void *yuv) {
  int result = original_csc_avc(rgb, rgb2, width, yuv);
  if (result >= 0)
    videoFrameConverted(rgb, width);
  return result;
}

static int cscVmePatched(void *rgb, void *rgb2, int width, void *yuv) {
  int result = original_csc_vme(rgb, rgb2, width, yuv);
  if (result >= 0)
    videoFrameConverted(rgb, width);
  return result;
}

static int cscRangePatched(void *rgb, void *rgb2, void *range, int width, void *yuv) {
  int result = original_csc_range(rgb, rgb2, range, width, yuv);
  if (result >= 0)
    videoFrameConverted(rgb, width);
  return result;
}

static void *findVideoFunction(const char *module, u32 nid) {
  void *address = (void *)FindProc(module, "sceMpegbase", nid);
  if (!address)
    address = (void *)FindProc(module, "sceMpegbase_driver", nid);
  return address;
}

static void installVideoHooks(const char *module) {
  void *address = findVideoFunction(module, 0x91929A21); // sceMpegBaseCscAvc
  if (address && address != (void *)original_csc_avc) {
    original_csc_avc = address;
    sctrlHENPatchSyscall(address, cscAvcPatched);
    log("movie hook-avc %s %08x\n", module, (unsigned int)address);
  }
  address = findVideoFunction(module, 0xCE8EB837); // sceMpegBaseCscVme
  if (address && address != (void *)original_csc_vme) {
    original_csc_vme = address;
    sctrlHENPatchSyscall(address, cscVmePatched);
    log("movie hook-vme %s %08x\n", module, (unsigned int)address);
  }
  address = findVideoFunction(module, 0x304882E1); // sceMpegBaseCscAvcRange
  if (address && address != (void *)original_csc_range) {
    original_csc_range = address;
    sctrlHENPatchSyscall(address, cscRangePatched);
    log("movie hook-range %s %08x\n", module, (unsigned int)address);
  }
  sceKernelDcacheWritebackInvalidateAll();
  sceKernelIcacheClearAll();
}

static int onModuleStart(SceModule *module) {
  static int modules_logged = 0;
  int result = previous_module_handler ? previous_module_handler(module) : 0;
  if (modules_logged < 48) {
    modules_logged++;
    log("module %s\n", module->modname);
  }
  if (strstr(module->modname, "Mpegbase") || strstr(module->modname, "mpegbase"))
    installVideoHooks(module->modname);
  return result;
}

static void patchSyscall(const char *name, void *original, void *replacement) {
  if (original)
    sctrlHENPatchSyscall(original, replacement);
  else
    log("hook MISSING %s (not patched)\n", name);
}

// dev18 (S2): wait timers (reportWait). Leaf hooks: two clock reads around
// the original call, no locals worth a frame.
static int (*_sceDisplayWaitVblankStart)(void);
static int (*_sceDisplayWaitVblankStartCB)(void);
static int (*_sceDisplayWaitVblank)(void);
static int (*_sceDisplayWaitVblankCB)(void);
static int (*_sceGeDrawSync)(int);
static int (*_sceGeListSync)(int, int);

#define VBL_TIMED(call)                                  \
  u32 t0 = sceKernelGetSystemTimeLow();                  \
  int r = call;                                          \
  stats.vbl_us += sceKernelGetSystemTimeLow() - t0;      \
  stats.vbl_calls++;                                     \
  return r;
#define SYNC_TIMED(call)                                 \
  u32 t0 = sceKernelGetSystemTimeLow();                  \
  int r = call;                                          \
  stats.sync_us += sceKernelGetSystemTimeLow() - t0;     \
  stats.sync_calls++;                                    \
  return r;

int sceDisplayWaitVblankStartTimed(void) { VBL_TIMED(_sceDisplayWaitVblankStart()) }
int sceDisplayWaitVblankStartCBTimed(void) { VBL_TIMED(_sceDisplayWaitVblankStartCB()) }
int sceDisplayWaitVblankTimed(void) { VBL_TIMED(_sceDisplayWaitVblank()) }
int sceDisplayWaitVblankCBTimed(void) { VBL_TIMED(_sceDisplayWaitVblankCB()) }
int sceGeDrawSyncTimed(int mode) { SYNC_TIMED(_sceGeDrawSync(mode)) }
int sceGeListSyncTimed(int qid, int type) { SYNC_TIMED(_sceGeListSync(qid, type)) }

static void installWaitHooks(void) {
  _sceDisplayWaitVblankStart = (void *)FindProc("sceDisplay_Service", "sceDisplay_driver", 0x984C27E7);
  _sceDisplayWaitVblankStartCB = (void *)FindProc("sceDisplay_Service", "sceDisplay_driver", 0x46F186C3);
  _sceDisplayWaitVblank = (void *)FindProc("sceDisplay_Service", "sceDisplay_driver", 0x36CDFADE);
  _sceDisplayWaitVblankCB = (void *)FindProc("sceDisplay_Service", "sceDisplay_driver", 0x8EB9EC49);
  _sceGeDrawSync = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0xB287BD61);
  _sceGeListSync = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0x03444EB4);
  patchSyscall("sceDisplayWaitVblankStart", (void *)_sceDisplayWaitVblankStart, sceDisplayWaitVblankStartTimed);
  patchSyscall("sceDisplayWaitVblankStartCB", (void *)_sceDisplayWaitVblankStartCB, sceDisplayWaitVblankStartCBTimed);
  patchSyscall("sceDisplayWaitVblank", (void *)_sceDisplayWaitVblank, sceDisplayWaitVblankTimed);
  patchSyscall("sceDisplayWaitVblankCB", (void *)_sceDisplayWaitVblankCB, sceDisplayWaitVblankCBTimed);
  patchSyscall("sceGeDrawSync", (void *)_sceGeDrawSync, sceGeDrawSyncTimed);
  patchSyscall("sceGeListSync", (void *)_sceGeListSync, sceGeListSyncTimed);
}

// dev16: D-pad Left = reference boot for the frame rate (STATUS Open
// threads): no GE hooks, so the game runs at PSP res with nothing walked
// or copied; only flips are counted, in the usual stats line. dev13's env
// map dump (every 10 s) is gone: its job is done (dev14) and its writes
// could cost frames in this measurement.
int sceDisplaySetFrameBufCounted(void *topaddr, int bufferwidth, int pixelformat, int sync) {
  static int game_logged = 0;

  if (!game_logged) {
    game_logged = 1;
    logGameInfo();
  }
  stats.flips++;
  walkFlip();
  reportStats();
  shotFlip(topaddr, bufferwidth, pixelformat);
  return _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
}

int module_start(SceSize args, void *argp) {
  SceCtrlData pad;
  diag_t0 = sceKernelGetSystemTimeLow();
  sceCtrlPeekBufferPositive(&pad, 1);
  if (pad.Buttons & PSP_CTRL_LTRIGGER) {
    log("GePatchDev %s: L held, disabled for this boot\n", GEPATCH_DEV_VERSION);
    return 0;
  }
  // dev19: Down+Left and Down+Right (D-pad diagonals) are Down variants.
  if ((pad.Buttons & PSP_CTRL_LEFT) && !(pad.Buttons & PSP_CTRL_DOWN) && sceKernelInitApitype() < 0x200) {
    _sceDisplaySetFrameBuf = (void *)FindProc("sceDisplay_Service", "sceDisplay_driver", 0x289D82FE);
    boot_kind = "left";
    log("GePatchDev %s: Left held, reference boot (nothing patched, PSP res), flips counted%s\n",
        GEPATCH_DEV_VERSION, _sceDisplaySetFrameBuf ? "" : " (hook MISSING)");
    if (_sceDisplaySetFrameBuf)
      patchSyscall("sceDisplaySetFrameBuf", (void *)_sceDisplaySetFrameBuf, sceDisplaySetFrameBufCounted);
    installWaitHooks();
    sceKernelDcacheWritebackInvalidateAll();
    sceKernelIcacheClearAll();
    return 0;
  }
  // dev25 (P2): D-pad Right = the old default (dev7 rules, no Down set),
  // for A/B and as the fallback. dev17's dry walk is retired (its question
  // was answered in dev17); dry_walk stays 0.
  if ((pad.Buttons & PSP_CTRL_RIGHT) && !(pad.Buttons & PSP_CTRL_DOWN) && sceKernelInitApitype() < 0x200) {
    old_default = 1;
    boot_kind = "right";
  }
  if (pad.Buttons & PSP_CTRL_UP) {
    fixes_enabled = 0;
    upstream_screen = 1;
    boot_kind = "up";
  }
  // The XMB keeps its icons in real VRAM over GePatch's depth buffer, where
  // they survive because it never writes depth; the VRAM rule dropped them.
  if (sceKernelInitApitype() >= 0x200)
    fixes_enabled = 0;
  if (pad.Buttons & PSP_CTRL_TRIANGLE) {
    video_fallback = 0;
    native_frame_ready = 1; // never cleared without the MPEG hooks
  }
  if (pad.Buttons & PSP_CTRL_CIRCLE)
    video_switch = 0;
  // Experiment A: D-pad Down (Up wins; never in the XMB).
  if ((pad.Buttons & PSP_CTRL_DOWN) && fixes_enabled && !upstream_screen) {
    downSetup();
    boot_kind = "down";
    // dev31: Down+Left = K3 frame-time timers (measurement only, STATUS
    // Next 3 "Killzone fps, K3 plan"); Down+Right = dev30's X1 census on
    // every 8th frame (X1 parked). The Down set stays as the default
    // boot's (Y pivot 3048). dev30's Down+Left was the census on every
    // frame; dev27-29 had pivot 2048 and victims left as is here.
    if (pad.Buttons & PSP_CTRL_LEFT) {
      k3_mode = 1;
      boot_kind = "downleft";
    } else if (pad.Buttons & PSP_CTRL_RIGHT) {
      x1_mode = 8;
      boot_kind = "downright";
    }
  } else if (fixes_enabled && !upstream_screen && !old_default) {
    // dev21 (R1b) / dev25 (P2): the three test games get the Down set without
    // a button, decided at the first list by game ID.
    rr_pending = 1;
  }
  log("GePatchDev %s loaded, apitype 0x%x, drop %s, screen %s, video %s, log+rt %s, envmap %s\n",
      GEPATCH_DEV_VERSION, sceKernelInitApitype(), fixes_enabled ? "on" : "off",
      upstream_screen ? "upstream(up)" : "scaled",
      !video_fallback ? "off(tri)" : video_switch ? "on" : "detect-only(circle)",
      (pad.Buttons & PSP_CTRL_SQUARE) ? "off(sq)" : "on", env_ram ? "ON(down): rows 0-540, env copy, composite+clut drop, 2d guard, 1 copy per frame" : "off");
  if (env_ram)
    log("down set: y pivot %d, victims %s, x1 census %s, k3 timers %s, cpu %u MHz at boot\n", pivot_y,
        screen_victim_skip ? "left as is" : "counted",
        x1_mode == 1 ? "every frame" : x1_mode ? "every 8th frame" : "off", k3_mode ? "on" : "off",
        (unsigned int)sctrlHENGetSpeed());
  if (pad.Buttons & PSP_CTRL_SQUARE) {
    log_lines_left = 0;
    diag_enabled = 0;
  }

  _sceGeEdramGetAddr = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0xE47E40E4);
  _sceGeEdramGetSize = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0x1F6752AD);
  _sceGeGetList = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0x67B01D8E);
  _sceGeListUpdateStallAddr = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0xE0D68148);
  _sceGeListEnQueue = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0xAB49E76A);
  _sceGeListEnQueueHead = (void *)FindProc("sceGE_Manager", "sceGe_driver", 0x1C0D95A6);

  patchSyscall("sceGeEdramGetAddr", (void *)_sceGeEdramGetAddr, sceGeEdramGetAddrPatched);
  patchSyscall("sceGeEdramGetSize", (void *)_sceGeEdramGetSize, sceGeEdramGetSizePatched);
  patchSyscall("sceGeListUpdateStallAddr", (void *)_sceGeListUpdateStallAddr, sceGeListUpdateStallAddrPatched);
  patchSyscall("sceGeListEnQueue", (void *)_sceGeListEnQueue, sceGeListEnQueuePatched);
  patchSyscall("sceGeListEnQueueHead", (void *)_sceGeListEnQueueHead, sceGeListEnQueueHeadPatched);
  if (!_sceGeGetList)
    log("hook MISSING sceGeGetList (stall updates not patched)\n");

  _sceDisplaySetFrameBuf = (void *)FindProc("sceDisplay_Service", "sceDisplay_driver", 0x289D82FE);
  patchSyscall("sceDisplaySetFrameBuf", (void *)_sceDisplaySetFrameBuf, sceDisplaySetFrameBufPatched);
  installWaitHooks();
  if (k3_mode)
    installK3Hooks(); // dev31: after installWaitHooks (sets _sceGeDrawSync/_sceGeListSync)

  if (video_fallback) {
    previous_module_handler = sctrlHENSetStartModuleHandler(onModuleStart);
    installVideoHooks("sceMpegbase_Driver");
    installVideoHooks("sceMpegbase");
    installVideoHooks("sceMpegbase_library");
  }

  sceKernelDcacheWritebackInvalidateAll();
  sceKernelIcacheClearAll();

  return 0;
}
