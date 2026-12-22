// x1.h: dev30 X1 census math (measurement only: nothing is written to the
// game's lists). Host-tested in tests/test_x1.c.
//
// The GE drops a whole triangle when one of its vertices lands outside the
// 4096x4096 drawing space after the viewport transform (before OFFSET):
// real PSP behaviour (pspautotests gpu/clipping/guardband), modelled the
// same way by PPSSPP. GePatch's 2x viewport halves the room around the
// screen, so triangles the game drew fine at 1x can vanish at 2x (Ridge
// Racers' see-through road, LocoRoco's wedges). The census transforms each
// 3D draw's vertices on the CPU and counts the triangles by class
// (docs/x1-guardband-clipping.md 6.1).
#ifndef X1_H
#define X1_H

// Matrix layouts as the GE uploads them (PPSSPP's Vec3ByMatrix43 /
// Vec4ByMatrix44): world and view are 4x3, m[col * 3 + row], column 3 the
// translation; projection is 4x4, m[col * 4 + row].
typedef struct {
  float x, y, z, w;
} X1Clip;

// out (4x4) = proj * view * world.
static inline void x1Combine(const float *proj, const float *view, const float *world, float *out) {
  float vw[12];
  int c, r, k;

  for (c = 0; c < 4; c++)
    for (r = 0; r < 3; r++) {
      float s = c == 3 ? view[9 + r] : 0.0f;
      for (k = 0; k < 3; k++)
        s += view[k * 3 + r] * world[c * 3 + k];
      vw[c * 3 + r] = s;
    }
  for (c = 0; c < 4; c++)
    for (r = 0; r < 4; r++) {
      float s = c == 3 ? proj[12 + r] : 0.0f;
      for (k = 0; k < 3; k++)
        s += proj[k * 4 + r] * vw[c * 3 + k];
      out[c * 4 + r] = s;
    }
}

static inline void x1Transform(const float *m, float px, float py, float pz, X1Clip *o) {
  o->x = m[0] * px + m[4] * py + m[8] * pz + m[12];
  o->y = m[1] * px + m[5] * py + m[9] * pz + m[13];
  o->z = m[2] * px + m[6] * py + m[10] * pz + m[14];
  o->w = m[3] * px + m[7] * py + m[11] * pz + m[15];
}

// The viewport as the GE executes it (GePatch's scaled words), the offset
// in pixels, the pivots that turn 2x drawing coordinates back into the
// game's own (d1 = (d2 + pivot) / 2, scale.h), and the native screen size.
typedef struct {
  float sx, sy, cx, cy;
  float offx, offy;
  float pivx, pivy;
  float scrw, scrh;
} X1View;

enum { X1_S, X1_O, X1_A, X1_A1, X1_N0, X1_NB, X1_NC, X1_NCLS };

// Behind the near plane (OpenGL-style clip volume, as PPSSPP's clipper):
// z < -w, or no positive w at all.
static inline int x1Behind(const X1Clip *c) {
  return c->w <= 0.0f || c->z < -c->w;
}

static inline int x1InRange(float x, float y) {
  return x >= 0.0f && x < 4096.0f && y >= 0.0f && y < 4096.0f;
}

static inline void x1Draw2(const X1View *v, float x, float y, float w, float *dx, float *dy) {
  float iw = 1.0f / w;
  *dx = x * iw * v->sx + v->cx;
  *dy = y * iw * v->sy + v->cy;
}

// Grows box (PSP pixels of the game's screen: (d2 - offset2) / 2).
static inline void x1BoxAdd(const X1View *v, float *box, float dx, float dy) {
  float x = (dx - v->offx) * 0.5f, y = (dy - v->offy) * 0.5f;
  if (x < box[0])
    box[0] = x;
  if (y < box[1])
    box[1] = y;
  if (x > box[2])
    box[2] = x;
  if (y > box[3])
    box[3] = y;
}

// Class of one triangle: S safe; O invisible; A out of range at 2x but in
// range at 1x (X1's target); A1 out of range at 1x too. Crossing the near
// plane: N0 all in range; NB only a vertex behind the plane projects out
// of range (dropped only if Sony's emulator has no near-plane exemption,
// which PPSSPP has); NC a vertex in front or a near-plane point out of
// range at 2x (dropped either way). box (min x/y, max x/y) gets the
// on-screen extent (PSP px) for the classes A..NC.
static inline int x1Classify(const X1View *v, const X1Clip *p0, const X1Clip *p1, const X1Clip *p2, float *box) {
  const X1Clip *p[3];
  float dx[3], dy[3];
  int behind[3], nb = 0, i;

  p[0] = p0, p[1] = p1, p[2] = p2;
  box[0] = box[1] = 1e30f;
  box[2] = box[3] = -1e30f;
  for (i = 0; i < 3; i++) {
    behind[i] = x1Behind(p[i]);
    nb += behind[i];
    if (!behind[i])
      x1Draw2(v, p[i]->x, p[i]->y, p[i]->w, &dx[i], &dy[i]);
  }
  if (nb == 3)
    return X1_O;
  if (nb == 0) {
    float l = v->offx, t = v->offy, r = v->offx + v->scrw, b = v->offy + v->scrh;
    int out2 = 0, out1 = 0;
    if ((dx[0] < l && dx[1] < l && dx[2] < l) || (dx[0] >= r && dx[1] >= r && dx[2] >= r) ||
        (dy[0] < t && dy[1] < t && dy[2] < t) || (dy[0] >= b && dy[1] >= b && dy[2] >= b))
      return X1_O;
    for (i = 0; i < 3; i++) {
      if (!x1InRange(dx[i], dy[i]))
        out2 = 1;
      if (!x1InRange((dx[i] + v->pivx) * 0.5f, (dy[i] + v->pivy) * 0.5f))
        out1 = 1;
    }
    if (!out2)
      return X1_S;
    for (i = 0; i < 3; i++)
      x1BoxAdd(v, box, dx[i], dy[i]);
    return out1 ? X1_A1 : X1_A;
  }
  {
    int dropped = 0, exempt = 0, j;
    float bx, by;
    for (i = 0; i < 3; i++) {
      if (!behind[i]) {
        x1BoxAdd(v, box, dx[i], dy[i]);
        if (!x1InRange(dx[i], dy[i]))
          dropped = 1;
      } else if (p[i]->w <= 0.0f) {
        exempt = 1;
      } else {
        x1Draw2(v, p[i]->x, p[i]->y, p[i]->w, &bx, &by);
        if (!x1InRange(bx, by))
          exempt = 1;
      }
    }
    // Near-plane points on the edges from a vertex in front to one behind.
    for (i = 0; i < 3; i++) {
      const X1Clip *a, *c;
      float da, dc, t, x, y, w, ex, ey;
      j = i == 2 ? 0 : i + 1;
      if (behind[i] == behind[j])
        continue;
      a = behind[i] ? p[j] : p[i];
      c = behind[i] ? p[i] : p[j];
      da = a->z + a->w;
      dc = c->z + c->w;
      t = da / (da - dc);
      x = a->x + t * (c->x - a->x);
      y = a->y + t * (c->y - a->y);
      w = a->w + t * (c->w - a->w);
      if (w <= 0.0f)
        continue;
      x1Draw2(v, x, y, w, &ex, &ey);
      x1BoxAdd(v, box, ex, ey);
      if (!x1InRange(ex, ey))
        dropped = 1;
    }
    return dropped ? X1_NC : exempt ? X1_NB : X1_N0;
  }
}

#endif
