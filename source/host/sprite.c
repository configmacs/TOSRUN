/* sprite.c --- the elements of a sprite, and Sprite3(), which draws them
 * (::/Adam/Gr/SpriteNew.HC and GrSpritePlot.HC), for tos extract.
 *
 * An element that is cut off, or has an unknown type or an impossible
 * number in it, is where a sprite ends. */
#include "draw.h"

const char *const spt_names[SPT_TYPES_NUM] = {
    "end",  "color",    "dither-color", "thick",        "planar-symmetry", "transform-on",    "transform-off", "shift",           "point",      "polypoint",
    "line", "polyline", "rect",         "rotated-rect", "circle",          "ellipse",         "polygon",       "bspline2",        "bspline2-closed", "bspline3",
    "bspline3-closed", "flood-fill", "flood-fill-not", "bitmap", "mesh",   "shiftable-mesh",  "arrow",         "text",            "text-box",   "text-diamond"};

#define COUNT_MAX (1 << 24)

/* Its size without what comes after its fields: sprite_elem_base_sizes */
static const U8 base_sizes[SPT_TYPES_NUM] = {1,  2,  3, 5, 17, 1, 1, 9, 9,  13, 17, 5,  17, 25, 13,
                                             25, 29, 5, 5, 5,  5, 9, 9, 17, 9,  21, 17, 9,  9,  9};

typedef struct Elem {
  int type;
  size_t size;                     /* 0: it is damaged */
  I32 v[5];                        /* the numbers behind the type */
  F64 angle;
  I32 sides;
} Elem;

static Elem elem_at(const U8 *p, size_t left) {
  Elem e = {.type = left ? *p & 0x7F : 0};                              /* SPG_TYPE_MASK */
  const size_t base = e.type < SPT_TYPES_NUM ? base_sizes[e.type] : 0;
  I64 more = 0;
  if (!base || left < base) return e;
  memcpy(e.v, p + 1, MinI64((I64)base - 1, sizeof e.v));
  if (base >= 25) memcpy(&e.angle, p + 17, sizeof e.angle);
  if (base == 29) memcpy(&e.sides, p + 25, sizeof e.sides);
  const I64 n = e.v[0], m = e.type == SPT_MESH ? 0 : 3;                 /* where vertex_cnt is, and after it tri_cnt */
  Bool ok = TRUE;
  switch (e.type) {
    case SPT_POLYLINE:
    case SPT_POLYPT:
    case SPT_BSPLINE2:
    case SPT_BSPLINE2_CLOSED:
    case SPT_BSPLINE3:
    case SPT_BSPLINE3_CLOSED:
      ok = n >= 0 && n <= COUNT_MAX;
      more = e.type == SPT_POLYLINE ? n * 8 : e.type == SPT_POLYPT ? (n * 3 + 7) >> 3 : n * 12;
      break;
    case SPT_TEXT:
    case SPT_TEXT_BOX:
    case SPT_TEXT_DIAMOND: {
      const U8 *end = memchr(p + base, 0, left - base);
      ok = end != NULL;
      more = ok ? end + 1 - (p + base) : 0;
      break;
    }
    case SPT_BITMAP:
      ok = e.v[2] >= 0 && e.v[3] >= 0 && e.v[2] <= COUNT_MAX && e.v[3] <= COUNT_MAX;
      more = (((I64)e.v[2] + 7) & ~7) * e.v[3];
      break;
    case SPT_MESH:
    case SPT_SHIFTABLE_MESH:
      ok = e.v[m] >= 0 && e.v[m + 1] >= 0 && e.v[m] <= COUNT_MAX && e.v[m + 1] <= COUNT_MAX;
      more = e.v[m] * 12LL + e.v[m + 1] * 16LL;
      break;
  }
  if (ok && (U64)more <= left - base) e.size = base + more;
  return e;
}

void sprite_info(const U8 *elems, size_t size, SpriteInfo *info) {
  *info = (SpriteInfo){0};
  for (;;) {
    const Elem e = elem_at(elems + info->size, size - info->size);
    if (!e.size) return;
    info->size += e.size;
    if (e.type == SPT_END) {
      info->complete = TRUE;
      return;
    }
    info->elems++;
    info->counts[e.type]++;
    if (e.type == SPT_MESH || e.type == SPT_SHIFTABLE_MESH) {
      const I32 *n = &e.v[e.type == SPT_MESH ? 0 : 3];
      info->vertices += n[0];
      info->tris += n[1];
    }
  }
}

static CD3I32 *points(const U8 *p, I64 cnt, I64 x, I64 y, I64 z) {
  CD3I32 *res = host_need(malloc((cnt + 1) * sizeof *res));
  memcpy(res, p, cnt * sizeof *res);
  for (I64 i = 0; i < cnt; i++) {
    res[i].x += (I32)x;
    res[i].y += (I32)y;
    res[i].z += (I32)z;
  }
  return res;
}

static I32 i32_at(const U8 *p) {
  I32 v;
  memcpy(&v, p, sizeof v);
  return v;
}

/* A rectangle turned about its first corner: with a matrix of its own */
static void rotated_rect(DC *dc, const Elem *e, I64 x, I64 y, I64 z, int old_flags) {
  I64 x1 = e->v[0] + x, y1 = e->v[1] + y, z1 = z, old_r[16], r[16];
  if (e->angle != e->angle) return;
  mat_mul_xyz(dc->r, &x1, &y1, &z1);
  memcpy(old_r, dc->r, sizeof old_r);
  mat_ident(r);
  mat_rot(r, 'Z', -e->angle);
  r[3] = x1 << 32;
  r[7] = y1 << 32;
  r[11] = z1 << 32;
  mat_mul(r, old_r, r);
  dc_mat_set(dc, r);
  dc->flags |= DCF_TRANSFORMATION;
  gr_rect3(dc, 0, 0, 0, (I64)e->v[2] - e->v[0], (I64)e->v[3] - e->v[1]);
  dc_mat_set(dc, old_r);
  dc->flags = (dc->flags & ~DCF_TRANSFORMATION) | old_flags;
}

/* Along the pixels: the way to the next one is a number of three bits. */
static void polypoint(DC *dc, const Elem *e, const U8 *bits, I64 x, I64 y, I64 z) {
  static const I8 xs[8] = {-1, 0, 1, -1, 1, -1, 0, 1}, ys[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
  x += e->v[1];
  y += e->v[2];
  gr_plot3(dc, x, y, z);
  for (I64 i = 0; i < e->v[0] && !dc->stopped; i++) {
    int way = 0;
    for (int k = 0; k < 3; k++) way |= (bits[(3 * i + k) >> 3] >> ((3 * i + k) & 7) & 1) << k;
    x += xs[way];
    y += ys[way];
    gr_plot3(dc, x, y, z);
  }
}

void sprite3(DC *dc, I64 x, I64 y, I64 z, const U8 *p, size_t size) {
  const int old_flags = dc->flags;
  const I64 old_thick = dc->thick;
  const U32 old_color = dc->color;
  const CGrSym old_sym = dc->sym;
  Elem e;
  for (const U8 *end = p + size; !dc->stopped && (e = elem_at(p, end - p)).size && e.type != SPT_END; p += e.size) {
    const I64 x1 = e.v[0] + x, y1 = e.v[1] + y, x2 = e.v[2] + x, y2 = e.v[3] + y;
    const U8 *u = p + base_sizes[e.type];
    CD3I32 *pts;
    switch (e.type) {
      case SPT_COLOR: dc->color = (dc->color & ~(U32)(COLORROP_COLORS_MASK | ROPF_DITHER)) | p[1]; break;
      case SPT_DITHER_COLOR: dc->color = (dc->color & ~(U32)COLORROP_COLORS_MASK) | p[1] | p[2] << COLORROP_BITS | ROPF_DITHER; break;
      case SPT_THICK:
        dc->thick = MinI64(e.v[0], 1024);
        if (dc->flags & DCF_TRANSFORMATION && dc->thick) dc->thick = MaxI64(1, (I32)((dc->thick * dc->r_norm + 0x80000000LL) >> 32));
        break;
      case SPT_TRANSFORM_ON:
      case SPT_TRANSFORM_OFF: {
        const Bool on = e.type == SPT_TRANSFORM_ON;
        if (on == !!(dc->flags & DCF_TRANSFORMATION)) break;
        x += on ? -dc->x : dc->x;
        y += on ? -dc->y : dc->y;
        z += on ? -dc->z : dc->z;
        dc->flags ^= DCF_TRANSFORMATION;
        break;
      }
      case SPT_SHIFT:
        x = x1;
        y = y1;
        break;
      case SPT_PLANAR_SYMMETRY:
        if (dc_symmetry3_set(dc, x1, y1, z, x2, y2, z, x2, y2, z + 1)) dc->flags |= DCF_SYMMETRY;
        else dc->flags &= ~DCF_SYMMETRY;
        break;
      case SPT_PT: gr_plot3(dc, x1, y1, z); break;
      case SPT_POLYPT: polypoint(dc, &e, u, x, y, z); break;
      case SPT_LINE: gr_line3(dc, x1, y1, z, x2, y2, z); break;
      case SPT_ARROW: gr_arrow3(dc, x1, y1, z, x2, y2, z); break;
      case SPT_POLYLINE:
        for (I64 i = 1; i < e.v[0] && !dc->stopped; i++, u += 8)
          gr_line3(dc, i32_at(u) + x, i32_at(u + 4) + y, z, i32_at(u + 8) + x, i32_at(u + 12) + y, z);
        break;
      case SPT_RECT: gr_rect3(dc, x1, y1, z, x2 - x1, y2 - y1); break;
      case SPT_ROTATED_RECT: rotated_rect(dc, &e, x, y, z, old_flags); break;
      case SPT_CIRCLE: gr_circle3(dc, x1, y1, z, e.v[2]); break;
      case SPT_ELLIPSE: gr_ellipse3(dc, x1, y1, z, e.v[2], e.v[3], e.angle); break;
      case SPT_POLYGON: gr_reg_poly3(dc, x1, y1, z, e.v[2], e.v[3], e.sides, e.angle); break;
      case SPT_BSPLINE2:
      case SPT_BSPLINE2_CLOSED:
      case SPT_BSPLINE3:
      case SPT_BSPLINE3_CLOSED:
        pts = points(u, e.v[0], x, y, z);
        gr_bspline3(dc, e.type < SPT_BSPLINE3 ? 2 : 3, pts, e.v[0], e.type == SPT_BSPLINE2_CLOSED || e.type == SPT_BSPLINE3_CLOSED);
        free(pts);
        break;
      case SPT_FLOOD_FILL: gr_flood_fill3(dc, x1, y1, z, FALSE); break;
      case SPT_FLOOD_FILL_NOT: {
        const U32 c = dc->color;
        dc->color &= 0xFFFF;
        gr_flood_fill3(dc, x1, y1, z, TRUE);
        dc->color = c;
        break;
      }
      case SPT_BITMAP: gr_blot3(dc, x1, y1, z, e.v[2], e.v[3], u); break;
      case SPT_MESH:
        pts = points(u, e.v[0], x, y, z);
        gr_mesh3(dc, e.v[0], pts, e.v[1], u + e.v[0] * sizeof *pts);
        free(pts);
        break;
      case SPT_SHIFTABLE_MESH: {
        const Bool moves = !!(dc->flags & DCF_TRANSFORMATION);          /* after the turn, not before it */
        pts = points(u, e.v[3], moves ? x : x1, moves ? y : y1, moves ? z : e.v[2] + z);
        dc->x += moves ? e.v[0] : 0;
        dc->y += moves ? e.v[1] : 0;
        dc->z += moves ? e.v[2] : 0;
        gr_mesh3(dc, e.v[3], pts, e.v[4], u + e.v[3] * sizeof *pts);
        dc->x -= moves ? e.v[0] : 0;
        dc->y -= moves ? e.v[1] : 0;
        dc->z -= moves ? e.v[2] : 0;
        free(pts);
        break;
      }
      case SPT_TEXT: gr_print3(dc, x1, y1, z, u); break;
      case SPT_TEXT_BOX: gr_text_box3(dc, x1, y1, z, u); break;
      case SPT_TEXT_DIAMOND: gr_text_diamond3(dc, x1, y1, z, u); break;
    }
  }
  dc->sym = old_sym;
  dc->color = old_color;
  dc->thick = old_thick;
  dc->flags = (dc->flags & ~(DCF_SYMMETRY | DCF_TRANSFORMATION)) | (old_flags & (DCF_SYMMETRY | DCF_TRANSFORMATION));
}
