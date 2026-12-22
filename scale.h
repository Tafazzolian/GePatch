/*
 * Screen-space scaling for GePatch: viewport, screen offset, scissor and
 * drawing region, plus the table that stops a re-sent display list from
 * being scaled twice.
 *
 * Pure functions only (no PSP calls), so tests/test_scale.c can check them
 * on any host.
 */
#ifndef GEPATCH_SCALE_H
#define GEPATCH_SCALE_H

#include "ge_constants.h"

#ifndef PSP_W
#define PSP_W 480
#define PSP_H 272
#endif

/* The native buffer is exactly 2x the PSP screen. */
#define NATIVE_W (PSP_W * 2)
#define NATIVE_H (PSP_H * 2)

/* ---- 24-bit GE floats: the top 24 bits of an IEEE single ---- */

static inline float f24ToFloat(unsigned int data) {
  union { unsigned int i; float f; } t;
  t.i = (data & 0xffffff) << 8;
  return t.f;
}

static inline unsigned int floatToF24(float f) {
  union { unsigned int i; float f; } t;
  t.f = f;
  return t.i >> 8;
}

/*
 * Pixel x on the PSP = xscale * ndc + xcenter - offsetx (drawing space is
 * 0..4095, offset in 1/16 pixel). Doubling the result needs
 *   scale' = 2*scale, center' = 2*center - K, offset' = 2*offset - K
 * for one pivot K per axis. K is fixed (2048; Y on a dev17 Down boot: 3048),
 * so each word is scaled on its own:
 * a center must not depend on an offset set elsewhere (dev2 did that, and
 * libGu's init list, which sets offset 0, pushed LocoRoco's center to 4096).
 * Every game seen so far keeps center/offset near 2048. An offset below
 * K/2 can't be doubled this way (it clamps to 0); it is logged as unusual.
 */
#define PIVOT 2048

/*
 * dev17 (D-pad Down): Y may use another pivot. Pixels stay where they are,
 * but the screen moves within the 4096-px drawing space: with offset o the
 * screen starts at drawing row 2o - K, so a larger K moves it up, leaving
 * more room below it and less above. The GE is thought to drop a whole
 * triangle with a vertex outside the drawing space (guard band); after 2x
 * the room around the screen is halved in PSP pixels (STATUS Next 3, the
 * orange slab over Ridge Racers' near road). Centre and offset of one axis
 * must use the same K.
 */
#define PIVOT_Y_DOWN 3048
/* dev19 (A2, Down+Left): room 162 PSP px above the screen, 1614 below. */
#define PIVOT_Y_DOWNLEFT 3500

static inline int offsetIsUnusualK(unsigned int offset16, int dim, int pivot) {
  int scaled = 2 * (int)offset16 - pivot * 16;
  return scaled < 0 || scaled + 2 * dim * 16 > 4096 * 16;
}

static inline int offsetIsUnusual(unsigned int offset16, int dim) {
  return offsetIsUnusualK(offset16, dim, PIVOT);
}

static inline unsigned int scaleOffset16K(unsigned int offset16, int pivot) {
  int v = 2 * (int)offset16 - pivot * 16;
  if (v < 0)
    v = 0;
  if (v > 0xffff)
    v = 0xffff;
  return (unsigned int)v;
}

static inline unsigned int scaleOffset16(unsigned int offset16) {
  return scaleOffset16K(offset16, PIVOT);
}

static inline unsigned int scaleViewportScale(unsigned int data) {
  return floatToF24(2.0f * f24ToFloat(data));
}

static inline unsigned int scaleViewportCenterK(unsigned int data, int pivot) {
  return floatToF24(2.0f * f24ToFloat(data) - (float)pivot);
}

static inline unsigned int scaleViewportCenter(unsigned int data) {
  return scaleViewportCenterK(data, PIVOT);
}

/*
 * Scissor and region corners: x in bits 0-9, y in bits 10-19.
 * Corner 1 (top-left, inclusive): 2x. Corner 2 (bottom-right, inclusive):
 * 2x+1. Both clamp to the native buffer, so a full-screen corner stays put
 * when it is scaled again.
 */
/* max_y: last native row a pass may touch (dev12 keeps the bottom rows
 * free for Ridge Racers' env map; NATIVE_H - 1 otherwise). */
static inline unsigned int scaleCornerMax(unsigned int data, int far_corner, unsigned int max_y) {
  unsigned int x = data & 0x3ff;
  unsigned int y = (data >> 10) & 0x3ff;
  x = 2 * x + (far_corner ? 1 : 0);
  y = 2 * y + (far_corner ? 1 : 0);
  if (x > NATIVE_W - 1)
    x = NATIVE_W - 1;
  if (y > max_y)
    y = max_y;
  return (data & 0xf00000) | (y << 10) | x;
}

static inline unsigned int scaleCorner(unsigned int data, int far_corner) {
  return scaleCornerMax(data, far_corner, NATIVE_H - 1);
}

/* ---- Re-sent list detection ----
 *
 * Doubling is not idempotent, and games re-send lists: a static list CALLed
 * every frame, or the same list enqueued again. The table remembers, per
 * list address, the word we wrote and the game's original word. When the
 * address still holds the word we wrote, the list was not rebuilt and is
 * left alone. A rebuilt list holds the game's fresh word there, so it is
 * scaled again. The address alone is not enough: most games rebuild lists
 * in the same buffers every frame.
 *
 * Known gaps: a game that copies an already-patched list to a new address
 * gets it scaled twice; a fresh word that equals our earlier output at the
 * same address is left alone. An entry evicted while its list is still
 * reused gets scaled twice (counted as "evict" in the log); eviction takes
 * the least recently used slot of the probe run, so a list re-sent every
 * frame survives unless 8 other live entries share its slot run.
 */
typedef struct {
  unsigned int addr;
  unsigned int written;
  unsigned int original;
  unsigned int stamp; /* clock value of the last store or re-sent hit */
} PatchEntry;

#define PATCH_TABLE_BITS 12
#define PATCH_TABLE_SIZE (1u << PATCH_TABLE_BITS)
#define PATCH_TABLE_MASK (PATCH_TABLE_SIZE - 1)
#define PATCH_TABLE_PROBES 8

/* dev27: an evicted entry moves to a small direct-mapped victim table, so a
 * word we scaled whose entry was evicted is recognised when its list comes
 * back unchanged (it would otherwise be scaled a second time: a viewport
 * doubled twice). Always counted (screen_victim_hits); with
 * screen_victim_skip set (the Down+Right boot) the word is left as is, like
 * a table hit, and its entry goes back into the table. */
typedef struct {
  unsigned int addr;
  unsigned int written;
  unsigned int original;
} PatchVictim;

#define PATCH_VICTIM_BITS 9
#define PATCH_VICTIM_SIZE (1u << PATCH_VICTIM_BITS)
static PatchVictim patch_victims[PATCH_VICTIM_SIZE];
static unsigned int screen_victim_hits;
static int screen_victim_skip;

static inline PatchVictim *patchVictim(unsigned int addr) {
  return &patch_victims[((addr >> 2) * 2654435761u) >> (32 - PATCH_VICTIM_BITS)];
}

static inline PatchEntry *patchLookup(PatchEntry *table, unsigned int addr) {
  unsigned int h = (addr >> 2) & PATCH_TABLE_MASK;
  unsigned int i;
  for (i = 0; i < PATCH_TABLE_PROBES; i++) {
    PatchEntry *e = &table[(h + i) & PATCH_TABLE_MASK];
    if (e->addr == addr)
      return e;
    if (e->addr == 0)
      return 0;
  }
  return 0;
}

/* Returns 1 when a live entry had to be evicted. Entries are never removed,
 * so an empty slot ends a probe run and lookups stay correct. */
static inline int patchStore(PatchEntry *table, unsigned int addr, unsigned int written,
                             unsigned int original, unsigned int clock) {
  unsigned int h = (addr >> 2) & PATCH_TABLE_MASK;
  unsigned int i, age, oldest_age = 0;
  PatchEntry *e, *victim = &table[h];
  int evicted = 0;
  for (i = 0; i < PATCH_TABLE_PROBES; i++) {
    e = &table[(h + i) & PATCH_TABLE_MASK];
    if (e->addr == addr || e->addr == 0)
      break;
    age = clock - e->stamp;
    if (age >= oldest_age) {
      oldest_age = age;
      victim = e;
    }
  }
  if (i == PATCH_TABLE_PROBES) {
    PatchVictim *v = patchVictim(victim->addr);
    v->addr = victim->addr;
    v->written = victim->written;
    v->original = victim->original;
    e = victim;
    evicted = 1;
  }
  e->addr = addr;
  e->written = written;
  e->original = original;
  e->stamp = clock;
  return evicted;
}

/* ---- One screen-space command word ---- */

#define SCREEN_RESENT 0  /* list re-sent unchanged: word left as is */
#define SCREEN_SCALED 1
#define SCREEN_EVICTED 2 /* scaled, but another entry was evicted */

/*
 * Scale the viewport/offset/region/scissor word found at list address
 * `addr`. `clock` is any counter that advances over time (one per enqueued
 * list in the plugin); it only orders entries for eviction. *out receives
 * the word to store.
 */
static inline int scaleScreenWordPivot(PatchEntry *table, unsigned int clock, unsigned int addr,
                                       unsigned int word, unsigned int max_y, int pivot_y,
                                       unsigned int *out) {
  unsigned int cmd = word >> 24;
  unsigned int data = word & 0xffffff;
  unsigned int new_data;
  PatchEntry *e = patchLookup(table, addr);

  if (e && e->written == word) {
    e->stamp = clock;
    *out = word;
    return SCREEN_RESENT;
  }
  if (!e) {
    PatchVictim *v = patchVictim(addr);
    if (v->addr == addr && v->written == word) {
      unsigned int original = v->original;
      screen_victim_hits++;
      v->addr = 0;
      if (screen_victim_skip) {
        patchStore(table, addr, word, original, clock);
        *out = word;
        return SCREEN_RESENT;
      }
    }
  }

  switch (cmd) {
    case GE_CMD_VIEWPORTXSCALE:
    case GE_CMD_VIEWPORTYSCALE:
      new_data = scaleViewportScale(data);
      break;
    case GE_CMD_VIEWPORTXCENTER:
      new_data = scaleViewportCenter(data);
      break;
    case GE_CMD_VIEWPORTYCENTER:
      new_data = scaleViewportCenterK(data, pivot_y);
      break;
    case GE_CMD_OFFSETX:
      new_data = scaleOffset16(data & 0xffff);
      break;
    case GE_CMD_OFFSETY:
      new_data = scaleOffset16K(data & 0xffff, pivot_y);
      break;
    case GE_CMD_REGION1:
    case GE_CMD_SCISSOR1:
      new_data = scaleCornerMax(data, 0, max_y);
      break;
    case GE_CMD_REGION2:
    case GE_CMD_SCISSOR2:
      new_data = scaleCornerMax(data, 1, max_y);
      break;
    default:
      *out = word;
      return SCREEN_RESENT;
  }

  *out = (cmd << 24) | (new_data & 0xffffff);
  return patchStore(table, addr, *out, word, clock) ? SCREEN_EVICTED : SCREEN_SCALED;
}

static inline int scaleScreenWordMax(PatchEntry *table, unsigned int clock, unsigned int addr,
                                     unsigned int word, unsigned int max_y, unsigned int *out) {
  return scaleScreenWordPivot(table, clock, addr, word, max_y, PIVOT, out);
}

static inline int scaleScreenWord(PatchEntry *table, unsigned int clock, unsigned int addr,
                                  unsigned int word, unsigned int *out) {
  return scaleScreenWordMax(table, clock, addr, word, NATIVE_H - 1, out);
}

/* The game's own word behind `word` at `addr`: the recorded original when
 * the address still holds what we wrote there, else `word` itself. */
static inline unsigned int screenOriginal(PatchEntry *table, unsigned int addr, unsigned int word) {
  PatchEntry *e = patchLookup(table, addr);
  return e && e->written == word ? e->original : word;
}

/* ---- A pass kept at PSP resolution inside a scaled frame (dev10) ----
 *
 * A render target drawn at PSP size (Ridge Racers' 64x64 environment map,
 * moved to RAM) keeps the game's viewport scale, scissor, region and
 * offset words. The screen offset is a GE register that persists, and the
 * game need not set it for the pass: Ridge Racers' env pass inherits the
 * main pass's 1808/1912, which the plugin scaled to 1568/1776. Pixel =
 * scale*ndc + center - offset, so only the center moves:
 *   center' = center - game_offset + current_offset
 * (offsets in 1/16 pixel). With the game's offset in place it is a no-op.
 */
static inline unsigned int pspResCenter(unsigned int data, unsigned int game_ofs16,
                                        unsigned int cur_ofs16) {
  return floatToF24(f24ToFloat(data) - game_ofs16 / 16.0f + cur_ofs16 / 16.0f);
}

/* Same contract as scaleScreenWord: centers are rewritten and recorded in
 * the table (so a re-sent list is not shifted twice), every other screen
 * word is left as the game wrote it (SCREEN_RESENT, nothing stored). */
static inline int pspResScreenWord(PatchEntry *table, unsigned int clock, unsigned int addr,
                                   unsigned int word, unsigned int game_ofs16,
                                   unsigned int cur_ofs16, unsigned int *out) {
  unsigned int cmd = word >> 24;
  PatchEntry *e;

  *out = word;
  if (cmd != GE_CMD_VIEWPORTXCENTER && cmd != GE_CMD_VIEWPORTYCENTER)
    return SCREEN_RESENT;
  e = patchLookup(table, addr);
  if (e && e->written == word) {
    e->stamp = clock;
    return SCREEN_RESENT;
  }
  *out = (cmd << 24) | (pspResCenter(word & 0xffffff, game_ofs16, cur_ofs16) & 0xffffff);
  return patchStore(table, addr, *out, word, clock) ? SCREEN_EVICTED : SCREEN_SCALED;
}

/* ---- 2D vertices doubled once (dev16) ----
 *
 * Through-mode (2D) vertices are doubled in place. When the game draws the
 * same vertex data again (outline/shadow passes of one sprite, or a static
 * buffer every frame), each draw doubled it again: Ridge Racers' boxed
 * POSITION panel and off-screen HUD (STATUS Next 3, dev15c capture).
 * Upstream's guard keeps a marker in a padding byte, so layouts without
 * padding have none.
 *
 * After doubling a draw's vertices, the plugin stores a checksum of their
 * positions under the address of the first one. Before doubling, if the
 * entry for that address holds the checksum of what is there now, the data
 * is what we wrote: left alone. A game that writes fresh vertices there
 * changes the checksum, unless every position equals our last output.
 *
 * Known gaps: a game that rewrites only some vertices of a buffer gets the
 * others doubled again (as before dev16); an entry evicted while its
 * static buffer is still drawn costs that buffer one extra doubling. Own
 * table, not the patch table: Ridge Racers draws up to 187 2D draws per
 * frame and the patch table already evicts screen words (34 per frame
 * there, 73 in Killzone; dev15c log), where an eviction scales a viewport
 * twice.
 */
typedef struct {
  unsigned int addr; /* first vertex's position; 0 = empty slot */
  unsigned int sum;
  unsigned int stamp;
} VertEntry;

#define VERT_TABLE_BITS 10
#define VERT_TABLE_SIZE (1u << VERT_TABLE_BITS)
#define VERT_TABLE_MASK (VERT_TABLE_SIZE - 1)
#define VERT_TABLE_PROBES 8

/* FNV-1a over the x and y of `count` vertices, `stride` bytes apart.
 * pos_size: 2 (s16) or 4 (float) bytes per coordinate. */
static inline unsigned int vertSum(const void *first_pos, unsigned int count, unsigned int stride,
                                   int pos_size) {
  const unsigned char *p = (const unsigned char *)first_pos;
  unsigned int h = 2166136261u ^ count;
  unsigned int i;
  for (i = 0; i < count; i++, p += stride) {
    unsigned int x, y;
    if (pos_size == 2) {
      x = ((const unsigned short *)p)[0];
      y = ((const unsigned short *)p)[1];
    } else {
      x = ((const unsigned int *)p)[0];
      y = ((const unsigned int *)p)[1];
    }
    h = (h ^ x) * 16777619u;
    h = (h ^ y) * 16777619u;
  }
  return h;
}

/* 1 when `addr` holds the data we doubled last time (entry refreshed). */
static inline int vertSeen(VertEntry *table, unsigned int addr, unsigned int sum, unsigned int clock) {
  unsigned int h = (addr >> 2) & VERT_TABLE_MASK;
  unsigned int i;
  for (i = 0; i < VERT_TABLE_PROBES; i++) {
    VertEntry *e = &table[(h + i) & VERT_TABLE_MASK];
    if (e->addr == addr) {
      if (e->sum != sum)
        return 0;
      e->stamp = clock;
      return 1;
    }
    if (e->addr == 0)
      return 0;
  }
  return 0;
}

/* Same eviction as patchStore (least recently used of the probe run).
 * Returns 1 when a live entry had to be evicted. */
static inline int vertStore(VertEntry *table, unsigned int addr, unsigned int sum, unsigned int clock) {
  unsigned int h = (addr >> 2) & VERT_TABLE_MASK;
  unsigned int i, age, oldest_age = 0;
  VertEntry *e, *victim = &table[h];
  int evicted = 0;
  for (i = 0; i < VERT_TABLE_PROBES; i++) {
    e = &table[(h + i) & VERT_TABLE_MASK];
    if (e->addr == addr || e->addr == 0)
      break;
    age = clock - e->stamp;
    if (age >= oldest_age) {
      oldest_age = age;
      victim = e;
    }
  }
  if (i == VERT_TABLE_PROBES) {
    e = victim;
    evicted = 1;
  }
  e->addr = addr;
  e->sum = sum;
  e->stamp = clock;
  return evicted;
}

#endif
