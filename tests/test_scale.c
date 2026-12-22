/* Host tests for scale.h: make test */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scale.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static PatchEntry table[PATCH_TABLE_SIZE];

static unsigned int f24(float f) { return floatToF24(f); }
static unsigned int word(unsigned int cmd, unsigned int data) { return (cmd << 24) | (data & 0xffffff); }

/* Pixel the GE produces on one axis for ndc in [-1, 1]. */
static float pixel(float scale, float center, unsigned int offset16, float ndc) {
  return scale * ndc + center - offset16 / 16.0f;
}

static void reset(void) {
  memset(table, 0, sizeof(table));
  memset(patch_victims, 0, sizeof(patch_victims));
  screen_victim_hits = 0;
  screen_victim_skip = 0;
}

static void test_f24(void) {
  float v[] = { 240.0f, -136.0f, 2048.0f, 0.5f, 1808.0f };
  unsigned int i;
  for (i = 0; i < sizeof(v) / sizeof(v[0]); i++)
    CHECK(f24ToFloat(f24(v[i])) == v[i], "f24 roundtrip %f", v[i]);
}

/* For a viewport/offset pair, the scaled setup must draw every point at
 * exactly twice its PSP pixel position. */
static void check_axis(float scale, float center, unsigned int offset16, int dim, const char *what) {
  unsigned int out, s2, c2, o2;
  int axis_x = dim == PSP_W;
  float ndc;
  reset();
  scaleScreenWord(table, 1, 0x08900000, word(axis_x ? GE_CMD_OFFSETX : GE_CMD_OFFSETY, offset16), &out);
  o2 = out & 0xffff;
  scaleScreenWord(table, 1, 0x08900004, word(axis_x ? GE_CMD_VIEWPORTXSCALE : GE_CMD_VIEWPORTYSCALE, f24(scale)), &out);
  s2 = out & 0xffffff;
  scaleScreenWord(table, 1, 0x08900008, word(axis_x ? GE_CMD_VIEWPORTXCENTER : GE_CMD_VIEWPORTYCENTER, f24(center)), &out);
  c2 = out & 0xffffff;
  for (ndc = -1.0f; ndc <= 1.0f; ndc += 0.25f) {
    float want = 2.0f * pixel(scale, center, offset16, ndc);
    float got = pixel(f24ToFloat(s2), f24ToFloat(c2), o2, ndc);
    CHECK(fabsf(want - got) < 0.01f, "%s ndc=%.2f want %.3f got %.3f", what, ndc, want, got);
  }
  /* Drawing coordinates must stay inside 0..4095 for the visible screen. */
  CHECK(o2 / 16 + 2 * dim <= 4096, "%s offset %u leaves drawing space", what, o2 / 16);
}

static void test_viewport(void) {
  unsigned int out;

  /* Standard libGu full screen gives the values GePatch v0.2 hardcoded. */
  reset();
  scaleScreenWord(table, 1, 0x08800000, word(GE_CMD_VIEWPORTXSCALE, f24(240)), &out);
  CHECK(f24ToFloat(out) == 480.0f, "xscale 240 -> %f", f24ToFloat(out));
  scaleScreenWord(table, 1, 0x08800004, word(GE_CMD_VIEWPORTYSCALE, f24(-136)), &out);
  CHECK(f24ToFloat(out) == -272.0f, "yscale -136 -> %f", f24ToFloat(out));
  scaleScreenWord(table, 1, 0x08800008, word(GE_CMD_VIEWPORTXCENTER, f24(2048)), &out);
  CHECK(f24ToFloat(out) == 2048.0f, "xcenter 2048 -> %f", f24ToFloat(out));
  scaleScreenWord(table, 1, 0x0880000c, word(GE_CMD_OFFSETX, (2048 - 240) << 4), &out);
  CHECK((out & 0xffff) == (2048 - 480) << 4, "offsetx -> %u", (out & 0xffff) >> 4);
  scaleScreenWord(table, 1, 0x08800010, word(GE_CMD_OFFSETY, (2048 - 136) << 4), &out);
  CHECK((out & 0xffff) == (2048 - 272) << 4, "offsety -> %u", (out & 0xffff) >> 4);

  check_axis(240, 2048, (2048 - 240) << 4, PSP_W, "full screen x");
  check_axis(-136, 2048, (2048 - 136) << 4, PSP_H, "full screen y");
  check_axis(120, 2048 - 120, (2048 - 240) << 4, PSP_W, "left half (split screen)");
  check_axis(-102, 2048, (2048 - 136) << 4, PSP_H, "letterbox 480x204");
  check_axis(64, 2048 - 176, (2048 - 240) << 4, PSP_W, "small 3D window");
  check_axis(240, 2400, (2400 - 240) << 4, PSP_W, "offset 2160 (shifted right)");
  check_axis(-136, 1500, (1500 - 136) << 4, PSP_H, "offset 1364 y (shifted up)");
  CHECK(offsetIsUnusual(0, PSP_W) && !offsetIsUnusual((2048 - 240) << 4, PSP_W), "unusual offset check");
}

static void test_corners(void) {
  CHECK(scaleCorner(0, 0) == 0, "scissor 0,0");
  CHECK(scaleCorner((271 << 10) | 479, 1) == ((543u << 10) | 959), "scissor full far corner");
  CHECK(scaleCorner((50 << 10) | 100, 0) == ((100u << 10) | 200), "scissor near corner 100,50");
  CHECK(scaleCorner((149 << 10) | 299, 1) == ((299u << 10) | 599), "scissor far corner 299,149");
  CHECK(scaleCorner((511 << 10) | 511, 1) == ((543u << 10) | 959), "512x512 target clamps");
  CHECK(scaleCorner(scaleCorner((271 << 10) | 479, 1), 1) == ((543u << 10) | 959), "full far corner is a fixed point");
}

static void test_resent_lists(void) {
  unsigned int list[4], out;
  unsigned int a = 0x08a00000;
  int r;

  reset();
  list[0] = word(GE_CMD_VIEWPORTXSCALE, f24(240));
  list[1] = word(GE_CMD_OFFSETX, (2048 - 240) << 4);
  list[2] = word(GE_CMD_SCISSOR1, (50 << 10) | 100);

  /* First pass scales. */
  r = scaleScreenWord(table, 1, a, list[0], &out); list[0] = out;
  CHECK(r == SCREEN_SCALED && f24ToFloat(out) == 480.0f, "first pass scales");
  r = scaleScreenWord(table, 1, a + 4, list[1], &out); list[1] = out;
  r = scaleScreenWord(table, 1, a + 8, list[2], &out); list[2] = out;

  /* Same list re-sent (static list CALLed again): untouched. */
  r = scaleScreenWord(table, 1, a, list[0], &out);
  CHECK(r == SCREEN_RESENT && f24ToFloat(out) == 480.0f, "re-sent scale untouched (got %f)", f24ToFloat(out));
  r = scaleScreenWord(table, 1, a + 4, list[1], &out);
  CHECK(r == SCREEN_RESENT, "re-sent offset untouched");
  r = scaleScreenWord(table, 1, a + 8, list[2], &out);
  CHECK(r == SCREEN_RESENT && out == word(GE_CMD_SCISSOR1, (100 << 10) | 200), "re-sent scissor untouched");

  /* Game rebuilds the list in the same buffer: scaled again from fresh data. */
  list[0] = word(GE_CMD_VIEWPORTXSCALE, f24(240));
  r = scaleScreenWord(table, 1, a, list[0], &out);
  CHECK(r == SCREEN_SCALED && f24ToFloat(out) == 480.0f, "rebuilt list scaled once");

  /* Rebuilt with a different viewport: new value scaled. */
  list[0] = word(GE_CMD_VIEWPORTXSCALE, f24(120));
  r = scaleScreenWord(table, 1, a, list[0], &out);
  CHECK(r == SCREEN_SCALED && f24ToFloat(out) == 240.0f, "changed viewport scaled (got %f)", f24ToFloat(out));

  /* A different command at a recorded address is never mistaken for ours. */
  r = scaleScreenWord(table, 1, a, word(GE_CMD_VIEWPORTYSCALE, f24(240)), &out);
  CHECK(r == SCREEN_SCALED, "other command at same address scaled");
}

static void test_table(void) {
  unsigned int i, out;
  int evicted = 0;
  reset();
  /* PATCH_TABLE_PROBES + 1 addresses with the same hash. */
  for (i = 0; i <= PATCH_TABLE_PROBES; i++) {
    unsigned int addr = 0x08800000 + i * (PATCH_TABLE_SIZE << 2);
    if (scaleScreenWord(table, 1, addr, word(GE_CMD_SCISSOR1, 1), &out) == SCREEN_EVICTED)
      evicted++;
  }
  CHECK(evicted == 1, "one eviction after %u colliding addresses (got %d)", PATCH_TABLE_PROBES + 1, evicted);

  /* Many distinct addresses in a list buffer: nothing lost. */
  reset();
  evicted = 0;
  for (i = 0; i < 4096; i++)
    if (scaleScreenWord(table, 1, 0x08900000 + i * 4, word(GE_CMD_SCISSOR1, 1), &out) == SCREEN_EVICTED)
      evicted++;
  CHECK(evicted == 0, "no evictions for 4096 sequential words (got %d)", evicted);
  for (i = 0; i < 4096; i++) {
    PatchEntry *e = patchLookup(table, 0x08900000 + i * 4);
    CHECK(e && e->original == word(GE_CMD_SCISSOR1, 1), "lookup %u", i);
    if (!e) break;
  }
}

/* A list re-sent every frame keeps its entry while one-off lists that
 * collide with it keep arriving (ring-buffer style allocation). */
static void test_lru(void) {
  unsigned int out, frame, i;
  unsigned int live = 0x08800000;
  unsigned int stride = PATCH_TABLE_SIZE << 2; /* same hash as `live` */
  int evicted = 0, live_rescaled = 0;
  reset();
  scaleScreenWord(table, 0, live, word(GE_CMD_SCISSOR1, (50 << 10) | 100), &out);
  {
    unsigned int live_word = out;
    for (frame = 1; frame < 200; frame++) {
      int r = scaleScreenWord(table, frame, live, live_word, &out);
      if (r != SCREEN_RESENT)
        live_rescaled++;
      for (i = 0; i < 3; i++) {
        unsigned int addr = live + stride * (1 + (frame * 3 + i) % 64);
        if (scaleScreenWord(table, frame, addr, word(GE_CMD_SCISSOR1, 1), &out) == SCREEN_EVICTED)
          evicted++;
      }
    }
  }
  CHECK(evicted > 0, "test should force evictions (got %d)", evicted);
  CHECK(live_rescaled == 0, "list re-sent every frame was scaled again %d times", live_rescaled);
}

/* dev2 regression (LocoRoco): libGu's init list sets offset 0; a center
 * scaled afterwards must not depend on it. */
static void test_center_independent_of_offset(void) {
  unsigned int out;
  reset();
  scaleScreenWord(table, 1, 0x08800000, word(GE_CMD_OFFSETX, 0), &out);
  scaleScreenWord(table, 1, 0x08800004, word(GE_CMD_VIEWPORTXCENTER, f24(2048)), &out);
  CHECK(f24ToFloat(out) == 2048.0f, "center after offset 0 -> %f", f24ToFloat(out));
}

/* dev10: Ridge Racers' 64x64 env pass (dev9 log) inherits the main pass's
 * offset 1808/1912, scaled to 1568/1776. Its centers 1840/1944 must move
 * so every point lands where it did on the PSP; other words stay. */
static void check_psp_res_axis(float scale, float center, unsigned int game16, int axis_x) {
  unsigned int cur16, out, c2, scaled;
  float ndc;
  int r;
  reset();
  scaleScreenWord(table, 1, 0x08900000, word(axis_x ? GE_CMD_OFFSETX : GE_CMD_OFFSETY, game16), &out);
  cur16 = out & 0xffff;
  CHECK(screenOriginal(table, 0x08900000, out) == word(axis_x ? GE_CMD_OFFSETX : GE_CMD_OFFSETY, game16),
        "original offset recovered from the written word");
  r = pspResScreenWord(table, 1, 0x08a00000, word(axis_x ? GE_CMD_VIEWPORTXCENTER : GE_CMD_VIEWPORTYCENTER, f24(center)),
                       game16, cur16, &out);
  c2 = out & 0xffffff;
  CHECK(r == SCREEN_SCALED, "center rewritten");
  for (ndc = -1.0f; ndc <= 1.0f; ndc += 0.25f) {
    float want = pixel(scale, center, game16, ndc);
    float got = pixel(scale, f24ToFloat(c2), cur16, ndc);
    CHECK(fabsf(want - got) < 0.01f, "psp-res axis %d ndc=%.2f want %.3f got %.3f", axis_x, ndc, want, got);
  }
  /* Re-sent: left alone. */
  r = pspResScreenWord(table, 1, 0x08a00000, out, game16, cur16, &out);
  CHECK(r == SCREEN_RESENT && (out & 0xffffff) == c2, "re-sent center untouched");
  /* Other words: as the game wrote them, nothing recorded. */
  scaled = word(axis_x ? GE_CMD_VIEWPORTXSCALE : GE_CMD_VIEWPORTYSCALE, f24(scale));
  r = pspResScreenWord(table, 1, 0x08a00004, scaled, game16, cur16, &out);
  CHECK(r == SCREEN_RESENT && out == scaled && !patchLookup(table, 0x08a00004), "scale kept");
  r = pspResScreenWord(table, 1, 0x08a00008, word(GE_CMD_SCISSOR2, (63 << 10) | 63), game16, cur16, &out);
  CHECK(r == SCREEN_RESENT && out == word(GE_CMD_SCISSOR2, (63 << 10) | 63), "scissor kept");
}

/* The env pass (Y) after the main pass's offset was scaled with `pivot`. */
static void check_psp_res_axis_cur(float scale, float center, unsigned int game16, int pivot) {
  unsigned int cur16 = scaleOffset16K(game16, pivot), out;
  float ndc;
  reset();
  pspResScreenWord(table, 1, 0x08a00000, word(GE_CMD_VIEWPORTYCENTER, f24(center)), game16, cur16, &out);
  for (ndc = -1.0f; ndc <= 1.0f; ndc += 0.25f) {
    float want = pixel(scale, center, game16, ndc);
    float got = pixel(scale, f24ToFloat(out), cur16, ndc);
    CHECK(fabsf(want - got) < 0.01f, "env pivot %d ndc=%.2f want %.3f got %.3f", pivot, ndc, want, got);
    CHECK(got >= 0.0f && got <= 64.0f, "env point %.3f inside the 64x64 target", got);
  }
}

static void test_psp_res_pass(void) {
  unsigned int out;
  check_psp_res_axis(32.0f, 1840.0f, 1808 << 4, 1);
  check_psp_res_axis(-32.0f, 1944.0f, 1912 << 4, 0);
  CHECK(f24ToFloat(pspResCenter(f24(1840.0f), 1808 << 4, 1568 << 4)) == 1600.0f, "RR x center 1600");
  CHECK(f24ToFloat(pspResCenter(f24(1944.0f), 1912 << 4, 1776 << 4)) == 1808.0f, "RR y center 1808");
  /* Pass that sets its own offset (unscaled): no-op. */
  reset();
  pspResScreenWord(table, 1, 0x08a00000, word(GE_CMD_VIEWPORTXCENTER, f24(2048.0f)), 1808 << 4, 1808 << 4, &out);
  CHECK(f24ToFloat(out) == 2048.0f, "center unchanged with the game's offset in place");
}

/* dev17: Y pivot 3048 (Down). Ridge Racers' Y words (dev16 log: offset
 * 1912, centres 1941 and 2048, scale -136): every pixel exactly 2x, the
 * screen at drawing rows 776-1319, so the room is 388 PSP px above (2x:
 * 888) and 1388 below (2x: 888). */
static void check_pivot_y(float scale, float center, unsigned int offset16, int pivot) {
  unsigned int out, s2, c2, o2;
  float ndc;
  reset();
  scaleScreenWordPivot(table, 1, 0x08c00000, word(GE_CMD_OFFSETY, offset16), NATIVE_H - 1, pivot, &out);
  o2 = out & 0xffff;
  scaleScreenWordPivot(table, 1, 0x08c00004, word(GE_CMD_VIEWPORTYSCALE, f24(scale)), NATIVE_H - 1, pivot, &out);
  s2 = out & 0xffffff;
  scaleScreenWordPivot(table, 1, 0x08c00008, word(GE_CMD_VIEWPORTYCENTER, f24(center)), NATIVE_H - 1, pivot, &out);
  c2 = out & 0xffffff;
  for (ndc = -1.0f; ndc <= 1.0f; ndc += 0.125f) {
    float want = 2.0f * pixel(scale, center, offset16, ndc);
    float got = pixel(f24ToFloat(s2), f24ToFloat(c2), o2, ndc);
    CHECK(fabsf(want - got) < 0.01f, "pivot %d centre %.0f ndc=%.3f want %.3f got %.3f", pivot, center, ndc, want, got);
  }
  CHECK(o2 == (unsigned int)(2 * (int)offset16 - pivot * 16), "pivot %d offset %u", pivot, o2 / 16);
}

static void test_pivot_y(void) {
  unsigned int out, o2;
  int pivot;
  check_pivot_y(-136.0f, 1941.0f, 1912 << 4, PIVOT_Y_DOWN);
  check_pivot_y(-136.0f, 2048.0f, 1912 << 4, PIVOT_Y_DOWN);
  check_pivot_y(-136.0f, 1941.0f, 1912 << 4, PIVOT);
  /* The words themselves. */
  reset();
  scaleScreenWordPivot(table, 1, 0x08c00000, word(GE_CMD_OFFSETY, 0x7780), NATIVE_H - 1, PIVOT_Y_DOWN, &out);
  CHECK((out & 0xffff) == 776 * 16, "RR offset y 1912 -> 776 (got %u)", (out & 0xffff) / 16);
  scaleScreenWordPivot(table, 1, 0x08c00004, word(GE_CMD_VIEWPORTYCENTER, f24(1941.0f)), NATIVE_H - 1, PIVOT_Y_DOWN, &out);
  CHECK(f24ToFloat(out) == 834.0f, "RR centre y 1941 -> 834 (got %f)", f24ToFloat(out));
  /* X keeps 2048 on the same boot. */
  scaleScreenWordPivot(table, 1, 0x08c00008, word(GE_CMD_OFFSETX, 0x7100), NATIVE_H - 1, PIVOT_Y_DOWN, &out);
  CHECK((out & 0xffff) == 1568 * 16, "offset x 1808 -> 1568 (got %u)", (out & 0xffff) / 16);
  scaleScreenWordPivot(table, 1, 0x08c0000c, word(GE_CMD_VIEWPORTXCENTER, f24(2048.0f)), NATIVE_H - 1, PIVOT_Y_DOWN, &out);
  CHECK(f24ToFloat(out) == 2048.0f, "centre x 2048 kept");
  /* Room around the screen, in PSP pixels: drawing rows 0..4095 hold
   * (2o - K) rows above the screen and 4096 - (2o - K) - 544 below. */
  for (pivot = PIVOT; pivot <= PIVOT_Y_DOWN; pivot += PIVOT_Y_DOWN - PIVOT) {
    o2 = scaleOffset16K(1912 << 4, pivot) / 16;
    if (pivot == PIVOT)
      CHECK(o2 / 2 == 888 && (4096 - o2 - NATIVE_H) / 2 == 888, "2048: room 888/888 (got %u/%u)", o2 / 2, (4096 - o2 - NATIVE_H) / 2);
    else
      CHECK(o2 / 2 == 388 && (4096 - o2 - NATIVE_H) / 2 == 1388, "3048: room 388/1388 (got %u/%u)", o2 / 2, (4096 - o2 - NATIVE_H) / 2);
  }
  /* Offsets that can't be doubled with K=3048 are flagged. */
  CHECK(!offsetIsUnusualK(1912 << 4, PSP_H, PIVOT_Y_DOWN), "1912 usual for 3048");
  CHECK(offsetIsUnusualK(1523 << 4, PSP_H, PIVOT_Y_DOWN), "1523 unusual for 3048");
  CHECK(!offsetIsUnusualK(1524 << 4, PSP_H, PIVOT_Y_DOWN), "1524 usual for 3048");
  CHECK(!offsetIsUnusual(1024 << 4, PSP_H) && offsetIsUnusual(1023 << 4, PSP_H), "2048 limit unchanged");
  /* Re-sent: left alone, as with 2048. */
  reset();
  scaleScreenWordPivot(table, 1, 0x08c00000, word(GE_CMD_OFFSETY, 0x7780), NATIVE_H - 1, PIVOT_Y_DOWN, &out);
  CHECK(scaleScreenWordPivot(table, 1, 0x08c00000, out, NATIVE_H - 1, PIVOT_Y_DOWN, &o2) == SCREEN_RESENT && o2 == out,
        "re-sent offset untouched");
  /* dev10's PSP-res env pass inherits the new offset (776): its centre
   * shift still puts every point where the PSP did (64x64 target). */
  CHECK(f24ToFloat(pspResCenter(f24(1944.0f), 1912 << 4, 776 << 4)) == 808.0f, "RR env y centre 808");
  check_psp_res_axis_cur(-32.0f, 1944.0f, 1912 << 4, PIVOT_Y_DOWN);
}

/* dev12: corners limited to row 540; a re-sent clamped word is left alone. */
static void test_max_y(void) {
  unsigned int out, r;
  reset();
  r = scaleScreenWordMax(table, 1, 0x08b00000, word(GE_CMD_SCISSOR2, (271 << 10) | 479), 540, &out);
  CHECK(r == SCREEN_SCALED && out == word(GE_CMD_SCISSOR2, (540u << 10) | 959), "full scissor clamped to 540");
  r = scaleScreenWordMax(table, 1, 0x08b00000, out, 540, &out);
  CHECK(r == SCREEN_RESENT && out == word(GE_CMD_SCISSOR2, (540u << 10) | 959), "re-sent clamped scissor kept");
  r = scaleScreenWordMax(table, 1, 0x08b00004, word(GE_CMD_SCISSOR2, (149 << 10) | 299), 540, &out);
  CHECK(out == word(GE_CMD_SCISSOR2, (299u << 10) | 599), "small scissor unaffected");
  CHECK(scaleCorner((271 << 10) | 479, 1) == ((543u << 10) | 959), "default limit unchanged");
}

/* dev16: a sprite drawn three times from one buffer is doubled once;
 * fresh data at the same address is doubled again. */
static VertEntry vtable[VERT_TABLE_SIZE];

static void double_s16(short *v, unsigned int n, unsigned int stride_shorts) {
  unsigned int i;
  for (i = 0; i < n; i++) {
    v[i * stride_shorts] *= 2;
    v[i * stride_shorts + 1] *= 2;
  }
}

/* What the plugin does per 2D draw: returns 1 when it doubled. */
static int draw_s16(short *pos, unsigned int n, unsigned int stride_shorts, unsigned int clock) {
  unsigned int addr = (unsigned int)(size_t)pos & 0xfffffffc;
  if (vertSeen(vtable, addr, vertSum(pos, n, stride_shorts * 2, 2), clock))
    return 0;
  double_s16(pos, n, stride_shorts);
  vertStore(vtable, addr, vertSum(pos, n, stride_shorts * 2, 2), clock);
  return 1;
}

static void test_vertex_guard(void) {
  /* u, v, x, y, z (s16), like Ridge Racers' HUD sprites: no padding. */
  short buf[2 * 5] = { 0, 0, 8, 4, 0, 128, 20, 136, 24, 0 };
  short *pos = &buf[2];
  float fbuf[2 * 3] = { 10.0f, 20.0f, 0.0f, 30.0f, 40.0f, 0.0f };
  unsigned int i;

  memset(vtable, 0, sizeof(vtable));
  CHECK(draw_s16(pos, 2, 5, 1) == 1, "first draw doubles");
  CHECK(pos[0] == 16 && pos[1] == 8 && pos[5] == 272 && pos[6] == 48, "doubled once");
  CHECK(draw_s16(pos, 2, 5, 1) == 0 && draw_s16(pos, 2, 5, 1) == 0, "same data again: left alone");
  CHECK(pos[0] == 16 && pos[5] == 272, "still doubled once");
  CHECK(draw_s16(pos, 2, 5, 2) == 0, "next frame, static buffer: left alone");

  /* The game writes the same sprite again (fresh data): doubled again. */
  pos[0] = 8; pos[1] = 4; pos[5] = 136; pos[6] = 24;
  CHECK(draw_s16(pos, 2, 5, 3) == 1 && pos[0] == 16 && pos[5] == 272, "fresh data doubled");
  /* Fresh data equal to our output at the first vertex only: still doubled. */
  pos[0] = 16; pos[1] = 8; pos[5] = 100; pos[6] = 50;
  CHECK(draw_s16(pos, 2, 5, 4) == 1 && pos[0] == 32 && pos[5] == 200, "first vertex match not enough");
  /* A different vertex count at the same address is new data. */
  CHECK(vertSum(pos, 1, 10, 2) != vertSum(pos, 2, 10, 2), "count is part of the sum");

  /* Float positions. */
  {
    unsigned int a = (unsigned int)(size_t)fbuf & 0xfffffffc, s = vertSum(fbuf, 2, 12, 4);
    vertStore(vtable, a, s, 5);
    CHECK(vertSeen(vtable, a, s, 5) == 1, "float sum seen");
    fbuf[3] = 60.0f;
    CHECK(vertSeen(vtable, a, vertSum(fbuf, 2, 12, 4), 5) == 0, "float change seen");
  }

  /* Eviction: 8 live entries in one probe run, the oldest goes. */
  memset(vtable, 0, sizeof(vtable));
  for (i = 0; i < VERT_TABLE_PROBES; i++)
    CHECK(vertStore(vtable, 0x09000000 + i * VERT_TABLE_SIZE * 4, 100 + i, 10 + i) == 0, "no eviction yet");
  CHECK(vertStore(vtable, 0x09000000 + VERT_TABLE_PROBES * VERT_TABLE_SIZE * 4, 999, 30) == 1, "evicts");
  CHECK(vertSeen(vtable, 0x09000000, 100, 31) == 0, "oldest evicted");
  CHECK(vertSeen(vtable, 0x09000000 + VERT_TABLE_SIZE * 4, 101, 31) == 1, "others kept");
}

/* dev27: a scaled word whose entry was evicted, re-sent unchanged. */
static void test_victims(void) {
  unsigned int i, out, first, again;
  unsigned int addr0 = 0x08800000, stride = PATCH_TABLE_SIZE << 2; /* all collide */
  int skip;
  for (skip = 0; skip <= 1; skip++) {
    reset();
    screen_victim_skip = skip;
    scaleScreenWord(table, 0, addr0, word(GE_CMD_VIEWPORTXSCALE, f24(240.0f)), &out);
    first = out;
    CHECK(f24ToFloat(first & 0xffffff) == 480.0f, "first scaling 240 -> 480");
    /* Newer colliding words push addr0 (the oldest) out of its probe run. */
    for (i = 1; i <= PATCH_TABLE_PROBES; i++)
      scaleScreenWord(table, i, addr0 + i * stride, word(GE_CMD_SCISSOR1, 1), &out);
    CHECK(patchLookup(table, addr0) == 0, "addr0 evicted (skip=%d)", skip);
    /* The list comes back with our word in it. */
    int r = scaleScreenWord(table, 20, addr0, first, &again);
    CHECK(screen_victim_hits == 1, "victim hit counted (skip=%d, got %u)", skip, screen_victim_hits);
    if (skip) {
      CHECK(r == SCREEN_RESENT && again == first, "skip: word left as is");
      CHECK(patchLookup(table, addr0) && patchLookup(table, addr0)->original == word(GE_CMD_VIEWPORTXSCALE, f24(240.0f)),
            "skip: entry back with the game's original");
    } else {
      CHECK(r != SCREEN_RESENT && f24ToFloat(again & 0xffffff) == 960.0f, "count only: scaled twice as before (240 -> 960)");
    }
    /* A fresh word from the game at that address is no victim. */
    reset();
    screen_victim_skip = skip;
    scaleScreenWord(table, 0, addr0, word(GE_CMD_VIEWPORTXSCALE, f24(240.0f)), &out);
    for (i = 1; i <= PATCH_TABLE_PROBES; i++)
      scaleScreenWord(table, i, addr0 + i * stride, word(GE_CMD_SCISSOR1, 1), &out);
    scaleScreenWord(table, 20, addr0, word(GE_CMD_VIEWPORTXSCALE, f24(120.0f)), &again);
    CHECK(screen_victim_hits == 0 && f24ToFloat(again & 0xffffff) == 240.0f, "fresh word scaled, no hit (skip=%d)", skip);
  }
}

int main(void) {
  test_victims();
  test_vertex_guard();
  test_f24();
  test_max_y();
  test_pivot_y();
  test_psp_res_pass();
  test_viewport();
  test_corners();
  test_resent_lists();
  test_table();
  test_lru();
  test_center_independent_of_offset();
  if (failures) {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("scale tests passed\n");
  return 0;
}
