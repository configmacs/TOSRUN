/* draw.c --- TempleOS's drawing (::/Adam/Gr) in C, for tos extract.
 *
 * So pictures can be made without a TempleOS that runs, and a damaged one
 * does no harm.  The fixed-point numbers, the order of the steps and the
 * rounding are those of GrPrimatives.HC, GrBitMap.HC, GrMath.HC,
 * GrComposites.HC and GrDC.HC: tests/extract.py compares the pixels with
 * those of Sprite3().  Left out is what a sprite can't ask for, as other
 * raster operations, and what is only for windows, as their clipping.
 *
 * A DC with DCF_RECORD_EXTENTS draws nothing, but notes how far the picture
 * goes, as in SpriteExtents(). */
#include "draw.h"
#include "../kernel/kernel.h"
#include <math.h>

#define PENS 64                    /* GR_PEN_BRUSHES_NUM */
#define FAR (1 << 20)              /* no picture goes that far, but a damaged one */
#define SHIFTED (DCF_TRANSFORMATION | DCF_SYMMETRY)

extern U64 sys_font_std[256];      /* a bit per pixel */

static inline I64 hi32(I64 v) { return (I32)(v >> 32); }                /* v.i32[1] */
static inline Bool near(I64 v) { return v > -FAR && v < FAR; }
static inline I64 sqr(I64 v) { return v * v; }
static inline CD3I32 point(I64 x, I64 y, I64 z) {      /* its members are in a union, where an initializer sets one */
  CD3I32 p;
  p.x = (I32)x;
  p.y = (I32)y;
  p.z = (I32)z;
  return p;
}

static Bool points_near(const DC *dc, const CD3I32 *p, I64 n) {
  const I64 z = dc->flags & DCF_TRANSFORMATION ? 0 : dc->z;
  while (n > 0 && near(p->x) && near(p->y) && near(p->z - z)) p++, n--;
  return n <= 0;
}

/* n pixels more.  TRUE: those are too many. */
static Bool spent(DC *dc, I64 n) {
  dc->work += n;
  if (dc->work > dc->work_max) dc->stopped = TRUE;
  return dc->stopped;
}

/* ------------------------------------------------------------ matrices: fixed point, 32 bits and 32 bits */

void mat_ident(I64 *r) {
  memset(r, 0, 16 * sizeof *r);
  r[0] = r[5] = r[10] = r[15] = GR_SCALE;
}

/* m2 first, then m1 */
void mat_mul(I64 *dst, const I64 *m1, const I64 *m2) {
  I64 res[16];
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) {
      F64 sum = 0;
      for (int k = 0; k < 4; k++) sum += (F64)m1[k + 4 * j] * (F64)m2[i + 4 * k];
      res[i + 4 * j] = (I64)(sum / (F64)GR_SCALE);
    }
  memcpy(dst, res, sizeof res);
}

void mat_mul_xyz(const I64 *r, I64 *_x, I64 *_y, I64 *_z) {
  const I64 x = *_x, y = *_y, z = *_z;
  *_x = (r[0] * x + r[1] * y + r[2] * z + r[3]) >> 32;
  *_y = (r[4] * x + r[5] * y + r[6] * z + r[7]) >> 32;
  *_z = (r[8] * x + r[9] * y + r[10] * z + r[11]) >> 32;
}

void mat_rot(I64 *m, char axis, F64 angle) {
  const F64 c = cos(angle) * (F64)GR_SCALE, s = sin(angle) * (F64)GR_SCALE;
  const int a = axis == 'X' ? 1 : 0, b = axis == 'Z' ? 1 : 2;           /* the axes that turn */
  I64 r[16];
  mat_ident(r);
  r[5 * a] = r[5 * b] = (I64)c;
  r[4 * b + a] = (I64)(axis == 'Y' ? -s : s);
  r[4 * a + b] = (I64)(axis == 'Y' ? s : -s);
  mat_mul(m, r, m);
}

/* ------------------------------------------------------------ device contexts */

void dc_reset(DC *dc) {
  dc->color = BLACK;
  dc->thick = 1;
  dc->x = dc->y = dc->z = 0;
  mat_ident(dc->r);
  dc->r_norm = GR_SCALE;
  dc->flags &= ~SHIFTED;
}

/* The pens are circles: where each of their rows begins and ends. */
static I8 circle_lo[PENS][PENS], circle_hi[PENS][PENS];

void dc_init(DC *dc) {
  *dc = (DC){.min_x = (I64)I64_MAX, .max_x = I64_MIN, .min_y = (I64)I64_MAX, .max_y = I64_MIN, .work_max = (I64)I64_MAX};
  dc_reset(dc);
  if (circle_hi[3][1]) return;
  for (int i = 0; i < PENS; i++)
    for (int k = i + 1, y = 1; y < k; y++)
      for (int x = 1; x < k; x++)
        if (sqr(2 * y - k) + sqr(2 * x - k) < k * k) {
          const int v = x - 1 - (i >> 1);
          if (v < circle_lo[i][i - y]) circle_lo[i][i - y] = (I8)v;
          if (v > circle_hi[i][i - y]) circle_hi[i][i - y] = (I8)v;
        }
}

/* An empty picture, its first pixel at (ox,oy). */
void dc_canvas(DC *dc, I64 ox, I64 oy, I64 width, I64 height) {
  const size_t n = (size_t)(width * height);
  dc_free(dc);
  dc->ox = ox;
  dc->oy = oy;
  dc->width = width;
  dc->height = height;
  dc->body = memset(host_need(malloc(n)), TRANSPARENT, n);
  if (dc->depth) {
    dc->depth_buf = host_need(malloc(n * sizeof(I32)));
    for (size_t i = 0; i < n; i++) dc->depth_buf[i] = I32_MAX;
  }
}

void dc_free(DC *dc) {
  free(dc->body);
  free(dc->depth_buf);
  dc->body = NULL;
  dc->depth_buf = NULL;
}

void dc_mat_set(DC *dc, const I64 *r) {
  memmove(dc->r, r, sizeof dc->r);
  const I64 norm = sqr((r[0] * 37838 + r[1] * 37838 + r[2] * 37838) >> 32) + sqr((r[4] * 37837 + r[5] * 37837 + r[6] * 37837) >> 32) +
                   sqr((r[8] * 37837 + r[9] * 37837 + r[10] * 37837) >> 32);
  dc->r_norm = (I64)(sqrt((F64)norm) * 65536);
}

static void transform(const DC *dc, I64 *x, I64 *y, I64 *z) {
  mat_mul_xyz(dc->r, x, y, z);
  *x += dc->x;
  *y += dc->y;
  *z += dc->z;
}

Bool dc_symmetry3_set(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2, I64 x3, I64 y3, I64 z3) {
  const I64 xx1 = x1 - x2, yy1 = y1 - y2, zz1 = z1 - z2, xx2 = x3 - x2, yy2 = y3 - y2, zz2 = z3 - z2;
  if ((!xx1 && !yy1 && !zz1) || (!xx2 && !yy2 && !zz2) || (xx1 == xx2 && yy1 == yy2 && zz1 == zz2)) return FALSE;
  F64 x = (F64)(yy1 * zz2 - zz1 * yy2), y = (F64)(-xx1 * zz2 + zz1 * xx2), z = (F64)(xx1 * yy2 - yy1 * xx2);
  if (dc->flags & DCF_TRANSFORMATION) {
    const I64 *r = dc->r;
    const F64 xx = x * r[0] + y * r[1] + z * r[2], yy = x * r[4] + y * r[5] + z * r[6], zz = x * r[8] + y * r[9] + z * r[10];
    x = xx;
    y = yy;
    z = zz;
    transform(dc, &x1, &y1, &z1);
  }
  F64 d = sqrt(x * x + y * y + z * z);
  if (d) {
    d = (F64)GR_SCALE / d;
    dc->sym.snx = (I64)(d * x);
    dc->sym.sny = (I64)(d * y);
    dc->sym.snz = (I64)(d * z);
  }
  dc->sym.sx = (I32)x1;
  dc->sym.sy = (I32)y1;
  dc->sym.sz = (I32)z1;
  return TRUE;
}

static void reflect(const DC *dc, I64 *_x, I64 *_y, I64 *_z) {
  const CGrSym *s = &dc->sym;
  const I64 x = *_x << 32, y = *_y << 32, z = *_z << 32;
  const I64 d = ((*_x - s->sx) * s->snx + (*_y - s->sy) * s->sny + (*_z - s->sz) * s->snz) >> 16;
  const I64 xn = d * (s->snx >> 15), yn = d * (s->sny >> 15), zn = d * (s->snz >> 15);
  const I64 sx = (I64)s->sx << 16, sy = (I64)s->sy << 16, sz = (I64)s->sz << 16;
  const Bool minus = sqr(((x - xn) >> 16) - sx) + sqr(((y - yn) >> 16) - sy) + sqr(((z - zn) >> 16) - sz) <
                     sqr(((x + xn) >> 16) - sx) + sqr(((y + yn) >> 16) - sy) + sqr(((z + zn) >> 16) - sz);
  *_x = hi32(minus ? x - xn : x + xn);
  *_y = hi32(minus ? y - yn : y + yn);
  *_z = hi32(minus ? z - zn : z + zn);
}

/* ------------------------------------------------------------ pixels */

static void extend(DC *dc, I64 x, I64 y) {
  dc->min_x = MinI64(dc->min_x, x);
  dc->max_x = MaxI64(dc->max_x, x);
  dc->min_y = MinI64(dc->min_y, y);
  dc->max_y = MaxI64(dc->max_y, y);
}

/* Does this pixel get the second color?  For the shades of a mesh TempleOS
 * asks a random number each time; the others here make smaller files. */
static Bool second_color(DC *dc, I64 x, I64 y) {
  static const U8 bayer[8][8] = {{0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
                                 {60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
                                 {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
  const I64 p = dc->dither_probability_u16;
  if (!(dc->color & ROPF_PROBABILITY_DITHER)) return (x ^ y) & 1;
  if (dc->dither == DITHER_NONE) return p >= 0x8000;
  if (dc->dither == DITHER_ORDERED) return bayer[y & 7][x & 7] * 1024 + 512 < p;
  dc->seed ^= dc->seed << 13;
  dc->seed ^= dc->seed >> 17;
  dc->seed ^= dc->seed << 5;
  return dc->seed >> 16 < p;
}

/* A pixel that is on the canvas, if nothing is before it. */
static inline void put(DC *dc, I64 x, I64 y, I64 z) {
  const I64 at = (y - dc->oy) * dc->width + x - dc->ox;
  if (dc->depth_buf) {
    if (z < 0 || z > dc->depth_buf[at]) return;
    dc->depth_buf[at] = (I32)z;
  }
  const Bool two = dc->color & (ROPF_DITHER | ROPF_PROBABILITY_DITHER) && second_color(dc, x, y);
  dc->body[at] = (U8)(two ? dc->color >> COLORROP_BITS : dc->color);
}

static void plot(DC *dc, I64 x, I64 y, I64 z) {
  if (spent(dc, 1)) return;
  if (dc->flags & DCF_RECORD_EXTENTS) extend(dc, x, y);
  else if (x >= dc->ox && y >= dc->oy && x < dc->ox + dc->width && y < dc->oy + dc->height) put(dc, x, y, z);
}

/* GrHLine(): row b from a1 to a2, or GrVLine(): column b. */
static void span(DC *dc, Bool vert, I64 a1, I64 a2, I64 b, I64 z1, I64 z2) {
  if (a2 < a1) {
    I64 t = a1;
    a1 = a2;
    a2 = t;
    t = z1;
    z1 = z2;
    z2 = t;
  }
  if (spent(dc, 1)) return;
  if (dc->flags & DCF_RECORD_EXTENTS) {
    extend(dc, vert ? b : a1, vert ? a1 : b);
    extend(dc, vert ? b : a2, vert ? a2 : b);
    return;
  }
  const I64 a0 = vert ? dc->oy : dc->ox, a_end = a0 + (vert ? dc->height : dc->width);
  const I64 b0 = vert ? dc->ox : dc->oy, b_end = b0 + (vert ? dc->width : dc->height);
  if (b < b0 || b >= b_end || a2 < a0 || a1 >= a_end) return;
  const I64 dz = a2 > a1 ? ((z2 - z1) << 32) / (a2 - a1) : 0;
  I64 z = z1 << 32;
  if (a1 < a0) {
    z += (a0 - a1) * dz;
    a1 = a0;
  }
  a2 = MinI64(a2, a_end - 1);
  if (spent(dc, a2 - a1)) return;
  for (; a1 <= a2; a1++, z += dz) put(dc, vert ? b : a1, vert ? a1 : b, hi32(z));
}

/* Where row i of a circle around c begins and ends. */
static void circle_row(I64 diameter, I64 i, I64 c, I64 *_a, I64 *_b) {
  if (diameter < PENS) {
    *_a = circle_lo[diameter][i] + c;
    *_b = circle_hi[diameter][i] + c;
  } else {
    const F64 w = sqrt((F64)(sqr((diameter + 2) >> 1) - sqr(i - (diameter >> 1))));
    *_a = (I64)(-w + (F64)c);
    *_b = (I64)(w + (F64)c);
  }
}

static I64 circle_rows(I64 diameter) { return diameter < PENS ? diameter : diameter + 1; }

static void fill_circle(DC *dc, I64 cx, I64 cy, I64 z, I64 diameter) {
  I64 a, b;
  for (I64 i = 0; i < circle_rows(diameter) && !dc->stopped; i++) {
    circle_row(diameter, i, cx, &a, &b);
    span(dc, FALSE, a, b, cy + i - (diameter >> 1), z, z);
  }
}

/* The half before the middle, or the one after it. */
static void fill_semi_circle(DC *dc, Bool vert, Bool after, I64 cx, I64 cy, I64 z, I64 diameter) {
  const I64 r = diameter >> 1;
  I64 a, b;
  for (I64 i = after ? r + 1 : 0; i < (after ? circle_rows(diameter) : r); i++) {
    circle_row(diameter, i, vert ? cy : cx, &a, &b);
    span(dc, vert, a, b, (vert ? cx : cy) + i - r, z, z);
  }
}

/* With the thickness and the mirror. */
void gr_plot3(DC *dc, I64 x, I64 y, I64 z) {
  const int flags = dc->flags;
  if (spent(dc, 1)) return;
  if (flags & DCF_TRANSFORMATION) transform(dc, &x, &y, &z);
  dc->flags &= ~SHIFTED;
  if (flags & DCF_SYMMETRY) {
    I64 x2 = x, y2 = y, z2 = z;
    reflect(dc, &x2, &y2, &z2);
    gr_plot3(dc, x2, y2, z2);
  }
  if (dc->thick < 2) plot(dc, x, y, z);
  else fill_circle(dc, x, y, z, dc->thick);
  dc->flags = flags;
}

/* ------------------------------------------------------------ lines */

typedef void (*PlotFn)(DC *dc, I64 x, I64 y, I64 z);

/* How many steps the way has, which are pixels along its longest side; and
 * it becomes one of them. */
static I64 steps(I64 *dx, I64 *dy, I64 *dz) {
  const I64 d = MaxI64(MaxI64(llabs(*dx), llabs(*dy)), llabs(*dz));
  if (d) {
    *dx = (*dx << 32) / d;
    *dy = (*dy << 32) / d;
    *dz = (*dz << 32) / d;
  }
  return d;
}

static void line(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2, PlotFn fn) {
  I64 dx = x2 - x1, dy = y2 - y1, dz = z2 - z1, x = 0, y = 0, z = 0;
  if (!near(x1) || !near(y1) || !near(x2) || !near(y2)) return;
  if (dc->flags & DCF_RECORD_EXTENTS && fn == plot) {
    extend(dc, x1, y1);
    extend(dc, x2, y2);
    return;
  }
  const I64 d = steps(&dx, &dy, &dz);
  if (d > 4 * FAR) return;
  x1 <<= 32;
  y1 <<= 32;
  z1 <<= 32;
  for (I64 i = 0; i <= d && !dc->stopped; i++) {
    if (!i || x != hi32(x1) || y != hi32(y1) || z != hi32(z1)) fn(dc, hi32(x1), hi32(y1), hi32(z1));
    x = hi32(x1);
    y = hi32(y1);
    z = hi32(z1);
    x1 += dx;
    y1 += dy;
    z1 += dz;
  }
  if (x != x2 || y != y2 || z != z2) fn(dc, x2, y2, z2);
}

/* GrLine(): it leaves the depth as it is. */
static void line_flat(DC *dc, I64 x1, I64 y1, I64 x2, I64 y2) {
  I32 *const depth_buf = dc->depth_buf;
  dc->depth_buf = NULL;
  line(dc, x1, y1, 0, x2, y2, 0, plot);
  dc->depth_buf = depth_buf;
}

/* GrLineFat3(): of rows, or of columns where it is wider than it is high,
 * and with round ends. */
static void line_fat(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2) {
  const I64 width = dc->thick, adx = llabs(x2 - x1), ady = llabs(y2 - y1);
  const Bool vert = adx >= ady, back = vert ? x2 < x1 : y2 < y1;
  const I64 a = vert ? adx : ady, b = vert ? ady : adx;
  I64 dx = x2 - x1, dy = y2 - y1, dz = z2 - z1;
  if (width <= 0 || !near(x1) || !near(y1) || !near(x2) || !near(y2)) return;
  const I64 d = steps(&dx, &dy, &dz);
  if (d > 4 * FAR) return;
  if (!d) {
    fill_circle(dc, x1, y1, z1, width);
    return;
  }
  x1 <<= 32;
  y1 <<= 32;
  z1 <<= 32;
  /* Straight to the eye, a line has no direction, and nothing between its ends. */
  const I64 len = width == 1 ? 1 : a ? (I64)((F64)width * sqrt((F64)(sqr(a) + sqr(b))) / (F64)a) : 0;
  if (width > 1) fill_semi_circle(dc, vert, back, hi32(x1), hi32(y1), hi32(z1), width);
  for (I64 i = 0; i <= d && !dc->stopped; i++) {
    const I64 x = hi32(x1), y = hi32(y1), z = hi32(z1), at = vert ? y : x;
    if (width == 1) plot(dc, x, y, z);
    else if (len) span(dc, vert, at - (len >> 1), at + ((len - 1) >> 1), vert ? x : y, z, z);
    x1 += dx;
    y1 += dy;
    z1 += dz;
  }
  if (width > 1) fill_semi_circle(dc, vert, !back, hi32(x1 - dx), hi32(y1 - dy), hi32(z1 - dz), width);
}

static void line_any(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2) {
  if (dc->thick < 2 && !dc->depth) line_flat(dc, x1, y1, x2, y2);
  else line_fat(dc, x1, y1, z1, x2, y2, z2);
}

static void arrow(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2) {
  const I64 dx = x2 - x1, dy = y2 - y1;
  F64 d = sqrt((F64)(sqr(dx) + sqr(dy)));
  line(dc, x1, y1, z1, x2, y2, z2, gr_plot3);
  if (!d) return;
  d = 2.75 * (F64)dc->thick / d;
  const F64 xd = (F64)dx * d, yd = (F64)dy * d;
  line(dc, (I64)((F64)x2 - xd + yd + 0.5), (I64)((F64)y2 - yd - xd + 0.5), z2, x2, y2, z2, gr_plot3);
  line(dc, (I64)((F64)x2 - xd - yd + 0.5), (I64)((F64)y2 - yd + xd + 0.5), z2, x2, y2, z2, gr_plot3);
}

/* What goes from one point to another: moved, mirrored, and as it is. */
static void two_points(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2, void (*fn)(DC *dc, I64, I64, I64, I64, I64, I64)) {
  const int flags = dc->flags;
  if (flags & DCF_TRANSFORMATION) {
    transform(dc, &x1, &y1, &z1);
    transform(dc, &x2, &y2, &z2);
  }
  dc->flags &= ~SHIFTED;
  if (flags & DCF_SYMMETRY) {
    I64 a1 = x1, b1 = y1, c1 = z1, a2 = x2, b2 = y2, c2 = z2;
    reflect(dc, &a1, &b1, &c1);
    reflect(dc, &a2, &b2, &c2);
    fn(dc, a1, b1, c1, a2, b2, c2);
  }
  fn(dc, x1, y1, z1, x2, y2, z2);
  dc->flags = flags;
}

void gr_line3(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2) { two_points(dc, x1, y1, z1, x2, y2, z2, line_any); }
void gr_arrow3(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2) { two_points(dc, x1, y1, z1, x2, y2, z2, arrow); }

/* ------------------------------------------------------------ circles and polygons */

#define SCALE1 (1 << 24)
#define SCALE1_BITS 24
#define SCALE2_BITS 8

/* A way around (cx,cy), scaled and turned. */
typedef struct Round {
  I64 cx, cy, x_radius, y_radius;
  I64 c, s;                        /* the turn from one step to the next */
  I64 rot_c, rot_s;                /* and of all of it */
  I64 x, y;
} Round;

static void round_start(Round *o, I64 cx, I64 cy, I64 x_radius, I64 y_radius, F64 step, F64 angle) {
  *o = (Round){.cx = cx, .cy = cy, .x_radius = x_radius, .y_radius = y_radius, .x = x_radius << SCALE2_BITS};
  o->c = (I64)(SCALE1 * cos(step));
  o->s = (I64)(SCALE1 * sin(step));
  o->rot_c = (I64)(SCALE1 * cos(angle));
  o->rot_s = (I64)(SCALE1 * sin(angle));
}

static void round_at(const Round *o, I64 *_x, I64 *_y) {
  const I64 y = o->y * o->y_radius / o->x_radius;
  *_x = ((o->rot_c * o->x + o->rot_s * y) >> SCALE1_BITS) >> SCALE2_BITS;
  *_y = ((-o->rot_s * o->x + o->rot_c * y) >> SCALE1_BITS) >> SCALE2_BITS;
}

static void round_next(Round *o) {
  const I64 x = (o->c * o->x + o->s * o->y) >> SCALE1_BITS;
  o->y = (-o->s * o->x + o->c * o->y) >> SCALE1_BITS;
  o->x = x;
}

static void ellipse(DC *dc, I64 cx, I64 cy, I64 cz, I64 x_radius, I64 y_radius, F64 angle) {
  const I64 r = MaxI64(x_radius, y_radius), len = (I64)ceil(2 * M_PI * (F64)r);
  I64 x, y, last_x = 0, last_y = 0;
  Round o;
  round_start(&o, cx, cy, x_radius, y_radius, 1.0 / (F64)r, angle);
  for (I64 i = 0; i <= len && !dc->stopped; i++, round_next(&o)) {
    round_at(&o, &x, &y);
    if (!i || x != last_x || y != last_y) gr_plot3(dc, cx + x, cy + y, cz);
    last_x = x;
    last_y = y;
  }
}

static void reg_poly(DC *dc, I64 cx, I64 cy, I64 cz, I64 x_radius, I64 y_radius, I64 sides, F64 angle) {
  I64 x1, y1, x2, y2;
  Round o;
  if (sides <= 0 || sides > 4096) return;
  round_start(&o, cx, cy, x_radius, y_radius, 2 * M_PI / (F64)sides, angle);
  round_at(&o, &x1, &y1);
  for (I64 i = 0; i < sides && !dc->stopped; i++) {
    round_next(&o);
    round_at(&o, &x2, &y2);
    line(dc, cx + x1, cy + y1, cz, cx + x2, cy + y2, cz, gr_plot3);
    x1 = x2;
    y1 = y2;
  }
}

/* Around a center, with sides or 0 for an ellipse.  Of one that is turned
 * in space it is known how long its two radii look, and how the first one
 * lies. */
static void around(DC *dc, I64 cx, I64 cy, I64 cz, I64 x_radius, I64 y_radius, I64 sides, F64 angle) {
  const int flags = dc->flags;
  if (angle != angle || x_radius > FAR || y_radius > FAR) return;
  if (flags & DCF_TRANSFORMATION) {
    const F64 c = cos(angle), s = sin(angle), rx = (F64)(x_radius << 16), ry = (F64)(y_radius << 16);
    I64 x0 = 0, y0 = 0, z0 = 0, x1 = (I64)(rx * c), y1 = (I64)(rx * s), z1 = 0, x2 = (I64)(-ry * s), y2 = (I64)(ry * c), z2 = 0;
    transform(dc, &cx, &cy, &cz);
    transform(dc, &x0, &y0, &z0);
    transform(dc, &x1, &y1, &z1);
    transform(dc, &x2, &y2, &z2);
    const F64 a1 = (F64)(x1 - x0), b1 = (F64)(y1 - y0), a2 = (F64)(x2 - x0), b2 = (F64)(y2 - y0);
    const F64 arg1 = atan2(b1, a1), arg2 = atan2(b2, a2);
    x_radius = (I64)(sqrt(a1 * a1 + b1 * b1) / 0x10000);
    y_radius = (I64)(sqrt(a2 * a2 + b2 * b2) * fabs(sin(arg2 - arg1)) / 0x10000);
    angle = -arg1;
    dc->flags &= ~DCF_TRANSFORMATION;
  }
  if (x_radius > 0 && y_radius > 0) {
    if (sides) reg_poly(dc, cx, cy, cz, x_radius, y_radius, sides, angle);
    else ellipse(dc, cx, cy, cz, x_radius, y_radius, angle);
  }
  dc->flags = flags;
}

void gr_ellipse3(DC *dc, I64 cx, I64 cy, I64 cz, I64 x_radius, I64 y_radius, F64 angle) {
  around(dc, cx, cy, cz, x_radius, y_radius, 0, angle);
}

void gr_reg_poly3(DC *dc, I64 cx, I64 cy, I64 cz, I64 x_radius, I64 y_radius, I64 sides, F64 angle) {
  if (sides) around(dc, cx, cy, cz, x_radius, y_radius, sides, angle);
}

void gr_circle3(DC *dc, I64 cx, I64 cy, I64 cz, I64 radius) {
  if (dc->flags & DCF_TRANSFORMATION) {
    gr_ellipse3(dc, cx, cy, cz, radius, radius, 0);
    return;
  }
  if (radius <= 0 || radius > FAR) return;
  const I64 len = (I64)ceil(2 * M_PI * (F64)radius);
  Round o;
  round_start(&o, cx, cy, radius, radius, 1.0 / (F64)radius, 0);
  for (I64 i = 0; i <= len && !dc->stopped; i++, round_next(&o)) gr_plot3(dc, cx + (o.x >> SCALE2_BITS), cy + (o.y >> SCALE2_BITS), cz);
}

/* ------------------------------------------------------------ curves */

static F64 distance(const CD3I32 *a, const CD3I32 *b) {
  return sqrt((F64)(sqr((I64)a->x - b->x) + sqr((I64)a->y - b->y) + sqr((I64)a->z - b->z)));
}

/* Bezier2() and Bezier3(), with n points for one piece.  Its first point is
 * the last one of the piece before it. */
static void bezier(DC *dc, const CD3I32 *p, int n, Bool first) {
  const F64 x0 = p[0].x, y0 = p[0].y, z0 = p[0].z;
  F64 s = 0, w[4] = {0};
  I64 x = p[0].x, y = p[0].y, z = p[0].z;
  for (int i = 0; i < n; i++) s += distance(&p[i], &p[(i + 1) % n]);
  s = 0.5 / s;
  if (first) gr_plot3(dc, x, y, z);
  for (F64 t = 0; t <= 1.0 && !dc->stopped; t += s) {
    const F64 nt = 1.0 - t;
    if (n == 3) {
      w[1] = t * nt;
      w[2] = t * t;
    } else {
      w[1] = t * nt * nt;
      w[2] = t * t * nt;
      w[3] = t * t * t;
    }
    F64 fx = x0, fy = y0, fz = z0;
    for (int i = 1; i < n; i++) {
      fx += (p[i].x - x0) * w[i];
      fy += (p[i].y - y0) * w[i];
      fz += (p[i].z - z0) * w[i];
    }
    const I64 xx = (I64)fx, yy = (I64)fy, zz = (I64)fz;
    if (xx == x && yy == y && zz == z)
      s *= 1.1;
    else {
      s *= 0.9;
      gr_plot3(dc, xx, yy, zz);
      x = xx;
      y = yy;
      z = zz;
    }
  }
  const CD3I32 *e = &p[n - 1];
  if (x != e->x || y != e->y || z != e->z) gr_plot3(dc, e->x, e->y, e->z);
}

static void middle(CD3I32 *d, const CD3I32 *a, const CD3I32 *b) {
  d->x = (I32)((a->x + (F64)b->x) / 2.0);
  d->y = (I32)((a->y + (F64)b->y) / 2.0);
  d->z = (I32)((a->z + (F64)b->z) / 2.0);
}

static void third(CD3I32 *d, const CD3I32 *a, const CD3I32 *b, F64 f) {
  d->x = (I32)(f * (b->x - (F64)a->x) / 3.0 + a->x);
  d->y = (I32)(f * (b->y - (F64)a->y) / 3.0 + a->y);
  d->z = (I32)(f * (b->z - (F64)a->z) / 3.0 + a->z);
}

/* The spline as Bezier curves of that order: between the points of p it
 * gets one more, or two, and from one curve to the next the middle of its
 * neighbors. */
static void bspline(DC *dc, int order, const CD3I32 *p, I64 cnt, Bool closed) {
  if (cnt < 3) return;
  const I64 pieces = closed ? cnt : cnt - 1, last = pieces * order;
  CD3I32 *c = host_need(calloc(last + 1, sizeof *c));
  for (I64 i = 0; i < pieces; i++) {
    const CD3I32 *a = &p[i], *b = &p[(i + 1) % cnt];
    if (order == 3) {
      third(&c[3 * i + 1], a, b, 1.0);
      third(&c[3 * i + 2], a, b, 2.0);
    } else
      middle(&c[2 * i + 1], a, b);
  }
  if (closed) {
    middle(&c[0], &c[1], &c[last - 1]);
    c[last] = c[0];
  } else {
    c[0] = p[0];
    c[last] = p[cnt - 1];
  }
  for (I64 i = order; i < last; i += order) middle(&c[i], &c[i - 1], &c[i + 1]);
  for (I64 i = 0; i < last && !dc->stopped; i += order) bezier(dc, &c[i], order + 1, !i);
  free(c);
}

/* The points moved, or mirrored: p itself, or new ones. */
static CD3I32 *points_through(const DC *dc, CD3I32 *p, I64 cnt, void (*fn)(const DC *dc, I64 *, I64 *, I64 *)) {
  CD3I32 *res = host_need(malloc((cnt + 1) * sizeof *res));
  for (I64 i = 0; i < cnt; i++) {
    I64 x = p[i].x, y = p[i].y, z = p[i].z;
    fn(dc, &x, &y, &z);
    res[i] = point(x, y, z);
  }
  return res;
}

void gr_bspline3(DC *dc, int order, CD3I32 *p, I64 cnt, Bool closed) {
  const int flags = dc->flags;
  CD3I32 *moved = NULL;
  if (!points_near(dc, p, cnt)) return;
  if (flags & DCF_TRANSFORMATION) p = moved = points_through(dc, p, cnt, transform);
  dc->flags &= ~SHIFTED;
  if (points_near(dc, p, cnt)) {
    if (flags & DCF_SYMMETRY) {
      CD3I32 *mirrored = points_through(dc, p, cnt, reflect);
      if (points_near(dc, mirrored, cnt)) bspline(dc, order, mirrored, cnt, closed);
      free(mirrored);
    }
    bspline(dc, order, p, cnt, closed);
  }
  free(moved);
  dc->flags = flags;
}

/* ------------------------------------------------------------ areas */

typedef struct Fill {
  DC *dc;
  U8 *done, color;
  Bool not_color;
  I64 z;
} Fill;

/* A row that was filled, x its last pixel; and what is still to look at above it, then below. */
typedef struct Ray { I64 x, y, len, at, left; int way; } Ray;

static Bool fits(const Fill *f, I64 x, I64 y) {
  return x >= 0 && x < f->dc->width && (f->dc->body[y * f->dc->width + x] == f->color) != f->not_color;
}

/* GrRayLenMinus(): how many pixels fit, from x on to the left. */
static I64 ray_look(const Fill *f, I64 x, I64 y) {
  I64 n = 0;
  if (y >= 0 && y < f->dc->height)
    while (fits(f, x - n, y)) n++;
  return n;
}

/* Fills a pixel, if it fits and nothing is before it. */
static Bool ray_put(const Fill *f, I64 x, I64 y) {
  DC *const dc = f->dc;
  const Bool fit = fits(f, x, y);
  if (dc->depth_buf && x >= 0 && x < dc->width) {
    I32 *d = &dc->depth_buf[y * dc->width + x];
    if (f->z < 0 || f->z > *d) return FALSE;
    *d = (I32)f->z;                /* of one that doesn't fit, too */
  }
  if (!fit || spent(dc, 1)) return FALSE;
  put(dc, x + dc->ox, y + dc->oy, f->z);
  f->done[y * dc->width + x] = TRUE;
  return TRUE;
}

/* GrRayLen(): fills the row around a pixel. */
static void ray_start(const Fill *f, Buf *rays, I64 x, I64 y) {
  I64 a = x, b = x;
  while (ray_put(f, b, y)) b++;
  while (ray_put(f, a - 1, y)) a--;
  buf_put(rays, &(Ray){b - 1, y, b - a, b - 1, b - a, -1}, sizeof(Ray));
}

/* The pixels with the color of this one that hang together with it; or with
 * not_color, all up to those of the color that is drawn with.  In the same
 * order as in GrFloodFillRay(): it goes only by the ends of what fits in a
 * row, so that before a mesh it leaves some out. */
static void flood_fill(DC *dc, I64 x, I64 y, I64 z, Bool not_color) {
  const I64 w = dc->width;
  const U32 c = dc->color;
  if (dc->flags & DCF_RECORD_EXTENTS || x < dc->ox || y < dc->oy || x >= dc->ox + w || y >= dc->oy + dc->height) return;
  const U8 here = dc->body[(y - dc->oy) * w + x - dc->ox];
  if (here == (U8)c && (not_color || !(c & ROPF_DITHER) || (U8)c == (U8)(c >> COLORROP_BITS))) return;
  const Fill f = {dc, host_need(calloc(w, dc->height)), not_color ? (U8)c : here, not_color, z};
  Buf rays = {0};
  ray_start(&f, &rays, x - dc->ox, y - dc->oy);
  while (rays.len && !dc->stopped) {
    Ray *r = (Ray *)(rays.data + rays.len) - 1;
    if (r->left > 0) {
      const I64 at = r->at, row = r->y + r->way, n = ray_look(&f, at, row);
      r->at -= n + 1;
      r->left -= n + 1;
      if (n && !f.done[row * w + at]) ray_start(&f, &rays, at, row);
    } else if (r->way < 0) {
      r->way = 1;
      r->at = r->x;
      r->left = r->len;
    } else
      rays.len -= sizeof(Ray);
  }
  free(rays.data);
  free(f.done);
}

void gr_flood_fill3(DC *dc, I64 x, I64 y, I64 z, Bool not_color) {
  if (dc->flags & DCF_TRANSFORMATION) transform(dc, &x, &y, &z);
  if (dc->flags & DCF_SYMMETRY) {
    I64 x2 = x, y2 = y, z2 = z;
    reflect(dc, &x2, &y2, &z2);
    flood_fill(dc, x2, y2, z2, not_color);
  }
  flood_fill(dc, x, y, z, not_color);
}

/* A corner of a triangle: b counts its rows, or its columns. */
typedef struct Corner { I64 a, b, z; } Corner;
/* One of the two sides between which it is filled */
typedef struct Side { I64 a, z, da, dz; } Side;

static void side_from(Side *s, const Corner *p) {
  s->a = p->a << 32;
  s->z = p->z << 32;
}

/* It goes along p and q, which are n rows apart. */
static void side_dir(Side *s, const Corner *p, const Corner *q, I64 n) {
  s->da = n ? ((p->a - q->a) << 32) / n : 0;
  s->dz = n ? ((p->z - q->z) << 32) / n : 0;
}

static void swap_corners(const Corner **p, const Corner **q, Bool yes) {
  const Corner *t = *p;
  if (!yes) return;
  *p = *q;
  *q = t;
}

/* n rows between two sides, from row *b on, up or down */
static void fill_rows(DC *dc, Bool vert, Side s[2], I64 *b, int dir, I64 n) {
  for (; n > 0 && !dc->stopped; n--, *b += dir) {
    span(dc, vert, hi32(s[0].a), hi32(s[1].a), *b, hi32(s[0].z), hi32(s[1].z));
    for (int i = 0; i < 2; i++) {
      s[i].a += s[i].da;
      s[i].z += s[i].dz;
    }
  }
}

/* GrFillTri0(): in rows if it is wider than high, else in columns. */
static void fill_tri(DC *dc, const CD3I32 *p, const CD3I32 *q, const CD3I32 *r) {
  const CD3I32 *const from[3] = {p, q, r};
  const Bool vert = llabs((I64)p->y - q->y) + llabs((I64)p->y - r->y) > llabs((I64)p->x - q->x) + llabs((I64)p->x - r->x);
  Corner c[3];
  const Corner *p1 = c, *p2 = c + 1, *p4 = c + 2;
  Side s[2];
  I64 b, n;
  for (int i = 0; i < 3; i++) {
    if (!near(from[i]->x) || !near(from[i]->y)) return;
    c[i] = (Corner){vert ? from[i]->y : from[i]->x, vert ? from[i]->x : from[i]->y, from[i]->z};
  }
  swap_corners(&p4, &p2, p4->a < p2->a);       /* p1 has the smallest a */
  swap_corners(&p2, &p1, p2->a < p1->a);
  swap_corners(&p4, &p2, p4->b < p2->b);       /* and p2's b is not above p4's */
  side_from(&s[0], p1);
  side_from(&s[1], p1);
  b = p1->b;
  if (p4->b < p1->b || p2->b > p1->b) {        /* both on the same side of p1: past the nearer one, on to the other */
    const int dir = p4->b < p1->b ? -1 : 1;
    const Corner *near1 = dir < 0 ? p4 : p2, *far1 = dir < 0 ? p2 : p4;
    side_dir(&s[0], p1, far1, llabs(p1->b - far1->b));
    side_dir(&s[1], p1, near1, llabs(p1->b - near1->b));
    for (int i = 0; i < 2; i++) {
      s[i].da = -s[i].da;
      s[i].dz = -s[i].dz;
    }
    fill_rows(dc, vert, s, &b, dir, llabs(near1->b - p1->b));
    if ((n = llabs(far1->b - near1->b))) side_dir(&s[1], far1, near1, n);
    fill_rows(dc, vert, s, &b, dir, n + 1);
    return;
  }
  if ((n = p1->b - p2->b)) {                   /* from p2 to p1, and from p4 to p1 */
    side_from(&s[0], p2);
    side_from(&s[1], p2);
    side_dir(&s[0], p1, p2, n);
    side_dir(&s[1], p4, p2, p4->b - p2->b);
    b = p2->b;
    fill_rows(dc, vert, s, &b, 1, n + 1);
  }
  if ((n = p4->b - p1->b)) {
    side_from(&s[0], p4);
    side_from(&s[1], p4);
    side_dir(&s[0], p1, p4, n);
    side_dir(&s[1], p2, p4, p4->b - p2->b);
    b = p4->b;
    fill_rows(dc, vert, s, &b, -1, n + 1);
  }
}

void gr_rect3(DC *dc, I64 x, I64 y, I64 z, I64 w, I64 h) {
  if (!near(x) || !near(y) || !near(x + w) || !near(y + h)) return;
  for (int mirror = dc->flags & DCF_SYMMETRY ? 1 : 0; mirror >= 0; mirror--) {
    CD3I32 p[4];
    for (int i = 0; i < 4; i++) {
      I64 xx = i == 1 || i == 2 ? x + w : x, yy = i >= 2 ? y + h : y, zz = z;
      if (dc->flags & DCF_TRANSFORMATION) transform(dc, &xx, &yy, &zz);
      if (mirror) reflect(dc, &xx, &yy, &zz);
      p[i] = point(xx, yy, zz);
    }
    fill_tri(dc, &p[0], &p[1], &p[2]);
    fill_tri(dc, &p[0], &p[2], &p[3]);
  }
}

/* ------------------------------------------------------------ meshes */

/* DCLighting(): the color and the shade of a triangle, by how the light
 * falls on it. */
static void lighting(DC *dc, const CD3I32 *p1, const CD3I32 *p2, const CD3I32 *p3, U32 color) {
  const I64 light = 37837;         /* from (1,1,1): 1<<16/Sqrt(3) */
  const CD3I32 v1 = point(p1->x - p2->x, p1->y - p2->y, p1->z - p2->z), v2 = point(p3->x - p2->x, p3->y - p2->y, p3->z - p2->z);
  I64 x = (I64)v1.y * v2.z - (I64)v1.z * v2.y, y = (I64)v1.z * v2.x - (I64)v1.x * v2.z, z = (I64)v1.x * v2.y - (I64)v1.y * v2.x;
  F64 d = sqrt((F64)(sqr(x) + sqr(y) + sqr(z)));
  if (d) d = 65536 / d;
  x = (I64)((F64)x * d);
  y = (I64)((F64)y * d);
  z = (I64)((F64)z * d);
  I64 i = (x * light + y * light + z * light) >> 16;
  if (color & ROPF_TWO_SIDED) {
    color &= ~(U32)ROPF_TWO_SIDED;
    i = llabs(i) << 1;
  } else
    i += 65536;
  if (color & ROPF_HALF_RANGE_COLOR) {
    color &= ~(U32)ROPF_HALF_RANGE_COLOR;
    i >>= 1;
    if (color >= 8) {
      color -= 8;
      i += 65536;
    }
  }
  if (i < 65536) dc->color = (U32)ROPF_PROBABILITY_DITHER + (color << 16) + BLACK;
  else dc->color = (U32)ROPF_PROBABILITY_DITHER + ((color ^ 8) << 16) + color;
  dc->dither_probability_u16 = i < 65536 ? i : i - 65536;
}

/* tris: a color and the numbers of three corners each, all I32 */
void gr_mesh3(DC *dc, I64 vertex_cnt, CD3I32 *p, I64 tri_cnt, const U8 *tris) {
  const U32 color = dc->color;
  CD3I32 *moved = NULL;
  if (dc->flags & DCF_TRANSFORMATION) p = moved = points_through(dc, p, vertex_cnt, transform);
  for (int mirror = dc->flags & DCF_SYMMETRY ? 1 : 0; mirror >= 0; mirror--) {
    CD3I32 *q = mirror ? points_through(dc, p, vertex_cnt, reflect) : p;
    for (I64 i = 0; i < tri_cnt && !dc->stopped; i++) {
      I32 t[4];
      memcpy(t, tris + i * sizeof t, sizeof t);
      if (t[1] < 0 || t[2] < 0 || t[3] < 0 || t[1] >= vertex_cnt || t[2] >= vertex_cnt || t[3] >= vertex_cnt) continue;
      const CD3I32 *a = &q[t[1]], *b = &q[t[mirror ? 3 : 2]], *c = &q[t[mirror ? 2 : 3]];
      lighting(dc, a, b, c, (U32)t[0]);
      fill_tri(dc, a, b, c);
    }
    if (mirror) free(q);
  }
  free(moved);
  dc->color = color;
}

/* ------------------------------------------------------------ pictures and text */

/* An image along its upper and its left side, which end at (x2,y2,z2) and
 * (x3,y3,z3): turned, mirrored, or only with a depth. */
static void blot_along(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2, I64 x3, I64 y3, I64 z3, I64 w, I64 h, const U8 *body) {
  I64 dx1 = x2 - x1, dy1 = y2 - y1, dz1 = z2 - z1, dx2 = x3 - x1, dy2 = y3 - y1, dz2 = z3 - z1;
  I64 d1 = MaxI64(MaxI64(llabs(dx1), llabs(dy1)), llabs(dz1)), d2 = MaxI64(MaxI64(llabs(dx2), llabs(dy2)), llabs(dz2));
  I64 last_x = 0, last_y = 0, u = 0;
  if (!d1 || !d2 || d1 > 4 * FAR || d2 > 4 * FAR) return;
  if (d1 != w || d2 != h) {
    d1 <<= 1;
    d2 <<= 1;
  }
  dx1 = (dx1 << 32) / d1;
  dy1 = (dy1 << 32) / d1;
  dz1 = (dz1 << 32) / d1;
  dx2 = (dx2 << 32) / d2;
  dy2 = (dy2 << 32) / d2;
  dz2 = (dz2 << 32) / d2;
  x1 <<= 32;
  y1 <<= 32;
  z1 <<= 32;
  for (I64 j = 0; j <= d1; j++, u += (w << 32) / d1, x1 += dx1, y1 += dy1, z1 += dz1) {
    I64 x = x1, y = y1, z = z1, v = 0;
    for (I64 i = 0; i <= d2 && !dc->stopped; i++, v += (h << 32) / d2, x += dx2, y += dy2, z += dz2) {
      if ((hi32(x) != last_x || hi32(y) != last_y || (!i && !j)) && hi32(u) < w && hi32(v) < h) {
        dc->color = body[hi32(v) * ((w + 7) & ~7) + hi32(u)];
        if (dc->color != TRANSPARENT) plot(dc, hi32(x), hi32(y), hi32(z));
      }
      last_x = hi32(x);
      last_y = hi32(y);
    }
  }
}

/* w times h bytes, but its rows begin at multiples of 8. */
void gr_blot3(DC *dc, I64 x1, I64 y1, I64 z1, I64 w, I64 h, const U8 *body) {
  const U32 color = dc->color;
  I64 x2 = x1 + w, y2 = y1, z2 = z1, x3 = x1, y3 = y1 + h, z3 = z1;
  if (w <= 0 || h <= 0 || !near(x1) || !near(y1)) return;
  if (!dc->depth && !(dc->flags & SHIFTED)) {
    if (dc->flags & DCF_RECORD_EXTENTS) {
      extend(dc, x1, y1);
      extend(dc, x2 - 1, y3 - 1);
      return;
    }
    for (I64 y = 0; y < h; y++)
      for (I64 x = 0; x < w; x++)
        if ((dc->color = body[y * ((w + 7) & ~7) + x]) != TRANSPARENT) plot(dc, x1 + x, y1 + y, 0);
  } else {
    if (dc->flags & DCF_TRANSFORMATION) {
      transform(dc, &x1, &y1, &z1);
      transform(dc, &x2, &y2, &z2);
      transform(dc, &x3, &y3, &z3);
    }
    if (dc->flags & DCF_SYMMETRY) {
      I64 a1 = x1, b1 = y1, c1 = z1, a2 = x2, b2 = y2, c2 = z2, a3 = x3, b3 = y3, c3 = z3;
      reflect(dc, &a1, &b1, &c1);
      reflect(dc, &a2, &b2, &c2);
      reflect(dc, &a3, &b3, &c3);
      blot_along(dc, a1, b1, c1, a2, b2, c2, a3, b3, c3, w, h, body);
    }
    blot_along(dc, x1, y1, z1, x2, y2, z2, x3, y3, z3, w, h, body);
  }
  dc->color = color;
}

/* Flat, as in TempleOS: without a depth. */
static void put_char(DC *dc, I64 x, I64 y, U8 ch) {
  I32 *db = dc->depth_buf;
  if (dc->flags & DCF_RECORD_EXTENTS) {
    extend(dc, x, y);
    extend(dc, x + FONT_WIDTH - 1, y + FONT_HEIGHT - 1);
    return;
  }
  dc->depth_buf = NULL;
  for (int i = 0; i < FONT_WIDTH * FONT_HEIGHT; i++)
    if (sys_font_std[ch] >> i & 1) plot(dc, x + i % FONT_WIDTH, y + i / FONT_WIDTH, 0);
  dc->depth_buf = db;
}

/* A tab goes to the next multiple of 8 characters, but one at least. */
static I64 tab_stop(I64 x) { return (x + FONT_WIDTH + 8 * FONT_WIDTH - 1) & -(8 * FONT_WIDTH); }

/* GrPutS(): $SX,n$ and $SY,n$ shift what follows. */
void gr_print(DC *dc, I64 x, I64 y, const U8 *s) {
  const I64 x0 = x;
  I64 shift[2] = {0, 0};
  while (*s) {
    if (*s == '\n') {
      x = x0;
      y += FONT_HEIGHT;
    } else if (*s == '\t')
      x = x0 + tab_stop(x - x0);
    else if ((!strncmp((const char *)s, "$SX,", 4) || !strncmp((const char *)s, "$SY,", 4)) && s[4] && s[5] && (s[4] != '-' || s[6])) {
      const Bool minus = s[4] == '-';
      shift[s[2] == 'Y'] = minus ? '0' - s[5] : s[4] - '0';
      s += 6 + minus;
      continue;
    } else {
      put_char(dc, x + shift[0], y + shift[1], *s);
      x += FONT_WIDTH;
    }
    s++;
  }
}

void gr_print3(DC *dc, I64 x, I64 y, I64 z, const U8 *s) {
  if (dc->flags & DCF_TRANSFORMATION) transform(dc, &x, &y, &z);
  gr_print(dc, x, y, s);
}

void gr_text_box3(DC *dc, I64 x1, I64 y1, I64 z1, const U8 *s) {
  const I64 border = 2;
  I64 w = 0, w_max = 0, h = FONT_HEIGHT;
  if (dc->flags & DCF_TRANSFORMATION) transform(dc, &x1, &y1, &z1);
  for (const U8 *p = s; *p; p++) {
    if (*p == '\n') {
      w = 0;
      h += FONT_HEIGHT;
    } else
      w = *p == '\t' ? tab_stop(w) : w + FONT_WIDTH;
    w_max = MaxI64(w_max, w);
  }
  gr_print(dc, x1, y1, s);
  const I64 x0 = x1 - border, y0 = y1 - border;
  x1 += w_max + border;
  y1 += h + border;
  line_flat(dc, x0, y0, x1, y0);
  line_flat(dc, x0, y1, x1, y1);
  line_flat(dc, x0, y0, x0, y1);
  line_flat(dc, x1, y0, x1, y1);
}

void gr_text_diamond3(DC *dc, I64 x1, I64 y1, I64 z1, const U8 *text) {
  const I64 border = 2;
  const F64 slope = 2.75;
  I64 h = FONT_HEIGHT;
  if (dc->flags & DCF_TRANSFORMATION) transform(dc, &x1, &y1, &z1);
  for (const U8 *p = text; *p; p++) h += *p == '\n' ? FONT_HEIGHT : 0;
  char *s = host_need(strdup((const char *)text)), *line_end;
  I64 y = y1 - (h >> 1), dx = FONT_WIDTH + border, dy = FONT_HEIGHT + border + (h >> 1);
  for (char *p = s; p; p = line_end) {
    if ((line_end = strchr(p, '\n'))) *line_end++ = 0;
    StrUtil((U8 *)p, SUF_REM_LEADING | SUF_REM_TRAILING);
    for (char *t = p; *t; t++)
      if (*t == '\r' || *t == '\t') *t = ' ';
    I64 w = (I64)(strlen(p) * FONT_WIDTH) >> 1, old_dx, old_dy;
    gr_print(dc, x1 - w, y, (U8 *)p);
    if (w) {
      w += border;
      do {
        old_dx = dx;
        old_dy = dy;
        F64 m = (F64)dx / (F64)dy;
        if (m < 1 / slope) {
          dy = MaxI64(dy, (I64)ceil(slope * (F64)dx));
          m = 1 / slope;
        } else if (m > slope) {
          dy = MaxI64(dy, (I64)ceil((F64)dx / slope));
          m = slope;
        }
        dx = MaxI64(dx, w + (I64)ceil(m * (F64)llabs(y - y1)));
        dx = MaxI64(dx, w + (I64)ceil(m * (F64)llabs(y + FONT_HEIGHT - y1)));
      } while ((dx != old_dx || dy != old_dy) && dx < FAR);
    }
    y += FONT_HEIGHT;
  }
  free(s);
  line_flat(dc, x1, y1 - dy, x1 + dx, y1);
  line_flat(dc, x1 + dx, y1, x1, y1 + dy);
  line_flat(dc, x1, y1 + dy, x1 - dx, y1);
  line_flat(dc, x1 - dx, y1, x1, y1 - dy);
}
