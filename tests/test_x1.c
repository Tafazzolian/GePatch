// Host tests for x1.h (dev30 X1 census math).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "scale.h"
#include "x1.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const float ident43[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };

// Drawing coordinates = clip x/w, y/w (viewport scale 1, centre 0); the
// native screen at offset 2048,2048; pivots 2048 (scale.h PIVOT).
static X1View view1(void) {
  X1View v;
  v.sx = v.sy = 1.0f;
  v.cx = v.cy = 0.0f;
  v.offx = v.offy = 2048.0f;
  v.pivx = v.pivy = 2048.0f;
  v.scrw = 960.0f;
  v.scrh = 544.0f;
  return v;
}

static X1Clip clip(float x, float y, float z, float w) {
  X1Clip c;
  c.x = x, c.y = y, c.z = z, c.w = w;
  return c;
}

static int cls3(const X1View *v, X1Clip a, X1Clip b, X1Clip c) {
  float box[4];
  return x1Classify(v, &a, &b, &c, box);
}

static void testTransform(void) {
  float proj[16], m[16], world[12];
  X1Clip o;
  int i;

  // Projection: w = z, z' = z - 1.5 (the near plane at z = 0.75).
  memset(proj, 0, sizeof(proj));
  proj[0] = 1, proj[5] = 1, proj[10] = 1, proj[14] = -1.5f, proj[11] = 1;
  x1Combine(proj, ident43, ident43, m);
  for (i = 0; i < 16; i++)
    CHECK(fabsf(m[i] - proj[i]) < 1e-6f, "identity world/view keeps proj [%d] %f vs %f", i, m[i], proj[i]);
  memcpy(world, ident43, sizeof(world));
  world[9] = 10, world[10] = 20, world[11] = 1; // translation
  x1Combine(proj, ident43, world, m);
  x1Transform(m, 1, 2, 3, &o);
  CHECK(fabsf(o.x - 11) < 1e-5f && fabsf(o.y - 22) < 1e-5f && fabsf(o.w - 4) < 1e-5f && fabsf(o.z - 2.5f) < 1e-5f,
        "world translation then proj: %f %f %f %f", o.x, o.y, o.z, o.w);
  // View scale 2 on x after the world translation.
  {
    float view[12];
    memcpy(view, ident43, sizeof(view));
    view[0] = 2;
    x1Combine(proj, view, world, m);
    x1Transform(m, 1, 2, 3, &o);
    CHECK(fabsf(o.x - 22) < 1e-5f, "view applied after world: %f", o.x);
  }
}

// d1 = (d2 + pivot) / 2 matches scale.h's viewport scaling.
static void testPivot(void) {
  int piv;
  for (piv = 2048; piv <= 3048; piv += 1000) {
    float s1 = -136.0f, c1 = 1941.0f, ndc = 0.73f;
    float s2 = f24ToFloat(scaleViewportScale(floatToF24(s1)));
    float c2 = f24ToFloat(scaleViewportCenterK(floatToF24(c1), piv));
    float d1 = ndc * s1 + c1, d2 = ndc * s2 + c2;
    CHECK(fabsf((d2 + piv) * 0.5f - d1) < 0.05f, "pivot %d: d1 %f vs (d2+p)/2 %f", piv, d1, (d2 + piv) * 0.5f);
  }
}

static void testClasses(void) {
  X1View v = view1();
  X1Clip a = clip(2100, 2100, 0, 1), b = clip(2200, 2100, 0, 1), c = clip(2100, 2200, 0, 1);
  float box[4];

  CHECK(cls3(&v, a, b, c) == X1_S, "on screen, in range: S");
  CHECK(cls3(&v, a, clip(4196, 2100, 0, 1), c) == X1_A, "x 4196 at 2x, 3122 at 1x: A");
  CHECK(cls3(&v, a, clip(-100, 2100, 0, 1), c) == X1_A, "x -100: A");
  CHECK(cls3(&v, a, b, clip(2100, 4196, 0, 1)) == X1_A, "y 4196: A");
  CHECK(cls3(&v, a, clip(7000, 2100, 0, 1), c) == X1_A1, "x 7000 (4524 at 1x): A1");
  CHECK(cls3(&v, a, clip(4095.5f, 2100, 0, 1), c) == X1_S, "x 4095.5 in range");
  CHECK(cls3(&v, a, clip(4096.0f, 2100, 0, 1), c) == X1_A, "x 4096 out of range");
  CHECK(cls3(&v, clip(100, 2100, 0, 1), clip(200, 2100, 0, 1), clip(100, 2200, 0, 1)) == X1_O, "left of the screen: O");
  CHECK(cls3(&v, clip(2100, 2700, 0, 1), clip(2200, 2700, 0, 1), clip(5000, 2800, 0, 1)) == X1_O,
        "below the screen with a vertex out of range: O, not A");
  CHECK(cls3(&v, clip(0, 0, 0, -1), clip(0, 0, 0, -1), clip(0, 0, 0, -1)) == X1_O, "all behind: O");
  // w scales the drawing position: 8400/2 = 4200 is out of range.
  CHECK(cls3(&v, a, clip(8400, 4200, 0, 2), c) == X1_A, "divide by w");

  // Crossing the near plane (z < -w = behind).
  CHECK(cls3(&v, a, b, clip(2150, 2150, -3, 1)) == X1_N0, "crossing, all in range: N0");
  CHECK(cls3(&v, a, b, clip(5000, 2150, -3, 1)) == X1_NB, "only the behind vertex out of range: NB");
  CHECK(cls3(&v, a, b, clip(0, 0, -3, -1)) == X1_NB, "behind with w < 0: NB");
  CHECK(cls3(&v, clip(4196, 2100, 0, 1), b, clip(2150, 2150, -3, 1)) == X1_NC, "front vertex out of range: NC");
  CHECK(cls3(&v, a, b, clip(20000, 2150, -1.5f, 1)) == X1_NC, "near-plane point 14033: NC");

  // Box in PSP pixels: (d2 - 2048) / 2.
  x1Classify(&v, &a, &b, &c, box);
  {
    X1Clip far = clip(4196, 2100, 0, 1);
    x1Classify(&v, &a, &far, &c, box);
    CHECK(fabsf(box[0] - 26) < 0.01f && fabsf(box[1] - 26) < 0.01f && fabsf(box[2] - 1074) < 0.01f &&
              fabsf(box[3] - 76) < 0.01f,
          "A box %f %f %f %f", box[0], box[1], box[2], box[3]);
  }
}

int main(void) {
  testTransform();
  testPivot();
  testClasses();
  if (failures) {
    printf("x1 tests: %d failed\n", failures);
    return 1;
  }
  printf("x1 tests passed\n");
  return 0;
}
