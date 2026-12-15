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

// Development build: own module name, file name and log, so it can sit
// next to the original ge_patch.prx (enable only one of them).
PSP_MODULE_INFO("GePatchDev", 0x1007, 1, 0);
#define GEPATCH_DEV_VERSION "dev7"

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
#define LOG_MAX_LINES 400

static int log_lines_left = LOG_MAX_LINES;

void logmsg(const char *msg) {
  int k1 = pspSdkSetK1(0);

  SceUID fd = sceIoOpen(LOG_PATH, PSP_O_WRONLY | PSP_O_CREAT, 0777);
  if (fd >= 0) {
    sceIoLseek(fd, 0, PSP_SEEK_END);
    sceIoWrite(fd, msg, strlen(msg));
    sceIoClose(fd);
  }

  pspSdkSetK1(k1);
}

#define log(...) \
do { \
  if (log_lines_left > 0) { \
    char msg[160]; \
    log_lines_left--; \
    snprintf(msg, sizeof(msg), __VA_ARGS__); \
    logmsg(msg); \
    if (log_lines_left == 0) \
      logmsg("log line limit reached\n"); \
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
} fbreg[FBREG_MAX];
static u32 fbreg_count;

// Real VRAM holds GePatch's native color and depth buffers; only the last
// 8 KB is free. Anything the game reads from or copies into the rest is
// garbage or corrupts the native picture. Covers the VRAM mirrors too.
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
  u32 through;    // through-mode (2D) PRIMs, vertices doubled in place
  u32 screen;     // viewport/offset/scissor/region words scaled
  u32 resent;     // ...left alone because the list was re-sent unchanged
  u32 evict;      // patch-table evictions (risk of double scaling)
  u32 copies;     // native frame copies queued
  u32 flips;      // sceDisplaySetFrameBuf calls
  u32 overflow;   // CALL stack overflows (sub-list skipped)
} stats;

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
} StackEntry;

typedef struct {
  u32 ge_cmd[0x100];

  u32 texbufptr[8];
  u32 texbufwidth[8];
  u32 framebufptr;
  u32 framebufwidth;
  u32 *framebufwidth_addr;
  u32 framebuf;

  u32 base;
  u32 offset;
  u32 address;

  u32 index_addr;
  u32 vertex_addr;
  u32 vertex_type;

  u32 ignore_framebuf;
  u32 ignore_texture;

  u32 has_draws;

  StackEntry stack[64];
  u32 curr_stack;

} GeState;

static GeState state;

// ---- Video fallback (ported from Startupingarage/gepatch-movie 1.0.0) ----
// Sony's MPEG colour conversion writes video frames into the game's PSP-res
// framebuffer, which GePatch never shows. While frames are converted, show
// Adrenaline's normal PSP framebuffer and stop rewriting lists; after one
// second without a converted frame, native rendering resumes.

static volatile int native_frame_ready = 0;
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

static void patchScreenCommand(u32 *list, u32 cmd, u32 data) {
  unsigned int word = *list;

  if (upstream_screen) {
    upstreamScreenCommand(list, cmd, data);
    return;
  }

  unsigned int new_word;
  int result = scaleScreenWord(patch_table, patch_clock, (u32)list, word, &new_word);

  if (result == SCREEN_RESENT) {
    stats.resent++;
    return;
  }

  *list = new_word;
  stats.screen++;
  if (result == SCREEN_EVICTED)
    stats.evict++;

  if (firstSeen(&seen_screen, word)) {
    int unusual = (cmd == GE_CMD_OFFSETX || cmd == GE_CMD_OFFSETY) &&
                  offsetIsUnusual(data & 0xffff, cmd == GE_CMD_OFFSETX ? PSP_W : PSP_H);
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

  for (; list && (!stall || (stall && list != stall)); list++) {
    // if (checkAddress((u32)list) < 0)
      // goto finish;

    u32 *current = list;
    u32 op = *list;
    u32 cmd = op >> 24;
    u32 data = op & 0xffffff;

    state.ge_cmd[cmd] = data;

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
        if (push(stack_entry) == 0) {
          list = (u32 *)(state.address - 4);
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
        break;

      case GE_CMD_VADDR:
        state.vertex_addr = ((state.base | data) + state.offset) & 0x0fffffff;
        break;

      case GE_CMD_VERTEXTYPE:
        state.vertex_type = data;
        break;

      case GE_CMD_BEZIER:
      case GE_CMD_SPLINE:
      {
        state.has_draws = 1;
        stats.prims++;

        if (state.ignore_framebuf || (state.ignore_texture && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE])) {
          if (state.ignore_framebuf)
            stats.nop_fb++;
          else
            stats.nop_tex++;
          *list = 0;
          break;
        }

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

      case GE_CMD_PRIM:
      {
        state.has_draws = 1;

        // Dragon Ball Z Tenkaichi Tag Team uses the same GE list again,
        // therefore NOPing it makes character invisible.
        stats.prims++;

        if (state.ignore_framebuf || (state.ignore_texture && state.ge_cmd[GE_CMD_TEXTUREMAPENABLE])) {
          if (state.ignore_framebuf)
            stats.nop_fb++;
          else
            stats.nop_tex++;
          *list = 0;
          break;
        }

        if (data & 0xffff)
          native_frame_ready = 1;

        if ((state.vertex_type & GE_VTYPE_THROUGH_MASK) == GE_VTYPE_THROUGH) {
          u16 count = data & 0xffff;

          stats.through++;

          u8 vertex_size = 0, pos_off = 0, visit_off = 0;
          getVertexInfo(state.vertex_type, &vertex_size, &pos_off, &visit_off);

          u16 lower = 0;
          u16 upper = count;
          if ((state.vertex_type & GE_VTYPE_IDX_MASK) != GE_VTYPE_IDX_NONE) {
            GetIndexBounds((void *)state.index_addr, count, state.vertex_type, &lower, &upper);
            upper += 1;
          }

          int pos = (state.vertex_type & GE_VTYPE_POS_MASK) >> GE_VTYPE_POS_SHIFT;
          int pos_size = possize[pos] / 3;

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
          AdvanceVerts(count, vertex_size);
        }

        break;
      }

      // Patch GE commands

      // case GE_CMD_DITHERENABLE:
        // *list = (cmd << 24) | 1;
        // break;

      case GE_CMD_FRAMEBUFPIXFORMAT:
        // Reads back 565 when the list is re-sent (already rewritten).
        game_fb_format = data & 3;
        *list = (cmd << 24) | PIXELFORMAT;
        break;

      case GE_CMD_FRAMEBUFPTR:
      case GE_CMD_FRAMEBUFWIDTH:
      {
        // dev2 recovered the original words through the patch table; that
        // misfires because the word written here (ptr 0) is also a normal
        // game value. Upstream behaviour: a re-sent list reads ptr 0.
        if (cmd == GE_CMD_FRAMEBUFPTR) {
          *list = (cmd << 24) | (VRAM_DRAW_BUFFER_OFFSET & 0xffffff);
          state.framebufptr = op;
        } else {
          u16 pitch = (op & 0xffff) != 512 ? (op & 0xffff) : 960;
          *list = (cmd << 24) | ((VRAM_DRAW_BUFFER_OFFSET >> 24) << 16) | pitch;
          state.framebufwidth = op;
          state.framebufwidth_addr = list;
        }

        if (state.framebufptr && state.framebufwidth) {
          state.framebuf = FAKE_VRAM | (state.framebufptr & 0xffffff);

          // This allows more games to work, but causes weird triangles in Sonic.
          u32 pitch = state.framebufwidth & 0xffff;
          if (pitch == 512 || pitch == 960) {
            state.ignore_framebuf = 0;
          } else {
            *state.framebufwidth_addr = (GE_CMD_FRAMEBUFWIDTH << 24) | ((VRAM_1KB >> 24) << 16) | 0;
            last_patched_word[GE_CMD_FRAMEBUFWIDTH] = *state.framebufwidth_addr;
            state.ignore_framebuf = 1;
          }

          if (firstSeen(&seen_framebuf, (state.framebufptr & 0xffffff) ^ (pitch << 20)))
            log("framebuf ptr=%06x width=%u fmt=%u %s\n",
                (unsigned int)(state.framebufptr & 0xffffff), (unsigned int)pitch,
                (unsigned int)game_fb_format, state.ignore_framebuf ? "IGNORED" : "drawn");

          insertFramebuf(state.framebuf, 0x400);

          state.framebufptr = 0;
          state.framebufwidth = 0;
        }

        break;
      }

      case GE_CMD_ZBUFPTR:
        *list = (cmd << 24) | (VRAM_DEPTH_BUFFER_OFFSET & 0xffffff);
        break;

      case GE_CMD_ZBUFWIDTH:
        *list = (cmd << 24) | ((VRAM_DEPTH_BUFFER_OFFSET >> 24) << 16) | PITCH;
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
        if (cmd >= GE_CMD_TEXADDR0 && cmd <= GE_CMD_TEXADDR7) {
          index = cmd - GE_CMD_TEXADDR0;
          state.texbufptr[index] = op;
        } else {
          index = cmd - GE_CMD_TEXBUFWIDTH0;
          state.texbufwidth[index] = op;
        }

        if (state.texbufptr[index] && state.texbufwidth[index]) {
          u32 texaddr = ((state.texbufwidth[index] & 0x0f0000) << 8) | (state.texbufptr[index] & 0xffffff);
          if (texaddr != state.framebuf && findFramebuf(texaddr) >= 0) {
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
        u32 src = ((state.ge_cmd[GE_CMD_TRANSFERSRCW] & 0xff0000) << 8) |
                  (state.ge_cmd[GE_CMD_TRANSFERSRC] & 0xffffff);
        u32 dst = ((state.ge_cmd[GE_CMD_TRANSFERDSTW] & 0xff0000) << 8) |
                  (state.ge_cmd[GE_CMD_TRANSFERDST] & 0xffffff);
        u32 dstw = state.ge_cmd[GE_CMD_TRANSFERDSTW] & 0xffff;
        u32 w = (state.ge_cmd[GE_CMD_TRANSFERSIZE] & 0x3ff) + 1;
        u32 h = ((state.ge_cmd[GE_CMD_TRANSFERSIZE] >> 10) & 0x3ff) + 1;
        u32 bpp = (data & 1) ? 4 : 2;
        int from_target = findFramebuf(src) >= 0 || inNativeVram(src);
        int dropped = 0;

        if (fixes_enabled) {
          if (inNativeVram(dst)) {
            // Would overwrite the native color/depth buffers.
            *list = 0;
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
        patchScreenCommand(list, cmd, data);
        break;

      default:
        break;
    }

    if (list == current) // jumps move list; their target may be invalid
      last_patched_word[cmd] = *current;
  }

finish:
  sceKernelDcacheWritebackInvalidateAll();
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

void copyFrameBuffer() {
  if (videoPlaybackActive() || !native_frame_ready || !_sceGeListEnQueue)
    return;

  stats.copies++;
  *(u32 *)DRAW_NATIVE = 1;

  // memcpy((void *)DISPLAY_BUFFER, (void *)VRAM_DRAW_BUFFER_OFFSET, 960*544*2);
  sceGuStart(0, (void *)(RENDER_LIST | 0xA0000000));
  sceGuCopyImage(PIXELFORMAT, 0, 0, WIDTH, HEIGHT, PITCH,
                 (void *)VRAM_DRAW_BUFFER_OFFSET,
                 0, 0, PITCH, (void *)DISPLAY_BUFFER);
  sceGuFinish();
  _sceGeListEnQueue((void *)RENDER_LIST, NULL, -1, NULL);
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
  return _sceGeListUpdateStallAddr(qid, stall);
}

int sceGeListEnQueuePatched(const void *list, void *stall, int cbid, PspGeListArgs *arg) {
  stats.lists++;
  patch_clock++;
  if (state.has_draws)
    copyFrameBuffer();
  if (restore_pending && !videoPlaybackActive())
    restoreGeState();
  resetGeState();
  patchGeList((u32 *)((u32)list & 0x0fffffff), (u32 *)((u32)stall & 0x0fffffff));
  return _sceGeListEnQueue(list, stall, cbid, arg);
}

int sceGeListEnQueueHeadPatched(const void *list, void *stall, int cbid, PspGeListArgs *arg) {
  stats.heads++;
  patch_clock++;
  resetGeState();
  patchGeList((u32 *)((u32)list & 0x0fffffff), (u32 *)((u32)stall & 0x0fffffff));
  return _sceGeListEnQueueHead(list, stall, cbid, arg);
}

// Game ID for the log: the disc ID from UMD_DATA.BIN (ISO/UMD) plus the boot
// file (shows the PSN title folder for EBOOT.PBP games).
static void logGameInfo(void) {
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

  log("game id=%s apitype=0x%x boot=%s\n", id[0] ? id : "?", sceKernelInitApitype(),
      init ? init : "?");
}

// One "stats" line every 5 s for the first minute, then every 60 s.
static void reportStats(void) {
  static u32 last_report = 0;
  static int reports = 0;
  u32 now = sceKernelGetSystemTimeLow();
  u32 period = reports < 12 ? 5000000U : 60000000U;

  if (last_report == 0) {
    last_report = now;
    return;
  }
  if ((u32)(now - last_report) < period)
    return;

  log("stats %us lists=%u heads=%u stalls=%u prims=%u nopfb=%u noptex=%u 2d=%u "
      "screen=%u resent=%u evict=%u copies=%u flips=%u ovf=%u video=%d\n",
      (unsigned int)((now - last_report) / 1000000U), (unsigned int)stats.lists,
      (unsigned int)stats.heads, (unsigned int)stats.stalls, (unsigned int)stats.prims,
      (unsigned int)stats.nop_fb, (unsigned int)stats.nop_tex, (unsigned int)stats.through,
      (unsigned int)stats.screen, (unsigned int)stats.resent, (unsigned int)stats.evict,
      (unsigned int)stats.copies, (unsigned int)stats.flips, (unsigned int)stats.overflow,
      video_active);

  memset(&stats, 0, sizeof(stats));
  last_report = now;
  reports++;
}

int sceDisplaySetFrameBufPatched(void *topaddr, int bufferwidth, int pixelformat, int sync) {
  static int game_logged = 0;
  static int previous_mode = -1;
  int native;

  if (!game_logged) {
    game_logged = 1;
    logGameInfo();
  }

  stats.flips++;
  reportStats();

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
    return _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
  }

  if (!native) {
    // Video playing or nothing drawn yet: let Adrenaline show the PSP buffer.
    *(volatile u32 *)DRAW_NATIVE = 0;
    return _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
  }

  copyFrameBuffer();
  return _sceDisplaySetFrameBuf(topaddr, bufferwidth, pixelformat, sync);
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

int module_start(SceSize args, void *argp) {
  SceCtrlData pad;
  sceCtrlPeekBufferPositive(&pad, 1);
  if (pad.Buttons & PSP_CTRL_LTRIGGER) {
    log("GePatchDev %s: L held, disabled for this boot\n", GEPATCH_DEV_VERSION);
    return 0;
  }

  if (pad.Buttons & PSP_CTRL_UP) {
    fixes_enabled = 0;
    upstream_screen = 1;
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
  log("GePatchDev %s loaded, apitype 0x%x, drop %s, screen %s, video %s, log %s\n",
      GEPATCH_DEV_VERSION, sceKernelInitApitype(), fixes_enabled ? "on" : "off",
      upstream_screen ? "upstream(up)" : "scaled",
      !video_fallback ? "off(tri)" : video_switch ? "on" : "detect-only(circle)",
      (pad.Buttons & PSP_CTRL_SQUARE) ? "off(sq)" : "on");
  if (pad.Buttons & PSP_CTRL_SQUARE)
    log_lines_left = 0;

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
