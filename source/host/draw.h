/* draw.h --- sprites and pictures without a TempleOS, for tos extract. */
#ifndef DRAW_H
#define DRAW_H
#include "host.h"

/* Bytes that grow; no memory ends TOS. */
typedef struct Buf {
  U8 *data;
  size_t len, cap;
} Buf;
void buf_put(Buf *b, const void *p, size_t n);
void buf_u8(Buf *b, int ch);
__attribute__((format(printf, 2, 3))) void buf_print(Buf *b, const char *fmt, ...);

/* The bins of a document: after its text and a zero byte, each a head of 16
 * bytes and its data (::/Adam/DolDoc/DocFile.HC). */
#define BIN_HEAD 16
typedef struct Bin {
  U32 num, flags, size, use_cnt;
  size_t at, have;                 /* where its data is in the file, and how much of it */
} Bin;
int bins_get(const U8 *file, size_t size, Bin **_bins);

/* sprite.c: a sprite is a list of elements, a type and its fields each, up
 * to one of type SPT_END (::/Adam/Gr/Gr.HH). */
enum {
  SPT_END, SPT_COLOR, SPT_DITHER_COLOR, SPT_THICK, SPT_PLANAR_SYMMETRY, SPT_TRANSFORM_ON, SPT_TRANSFORM_OFF, SPT_SHIFT, SPT_PT,
  SPT_POLYPT, SPT_LINE, SPT_POLYLINE, SPT_RECT, SPT_ROTATED_RECT, SPT_CIRCLE, SPT_ELLIPSE, SPT_POLYGON, SPT_BSPLINE2,
  SPT_BSPLINE2_CLOSED, SPT_BSPLINE3, SPT_BSPLINE3_CLOSED, SPT_FLOOD_FILL, SPT_FLOOD_FILL_NOT, SPT_BITMAP, SPT_MESH,
  SPT_SHIFTABLE_MESH, SPT_ARROW, SPT_TEXT, SPT_TEXT_BOX, SPT_TEXT_DIAMOND, SPT_TYPES_NUM
};
extern const char *const spt_names[SPT_TYPES_NUM];
typedef struct SpriteInfo {
  size_t size;                     /* of the elements that are whole, with the end if it is there */
  int elems, counts[SPT_TYPES_NUM];
  I64 vertices, tris;              /* of all meshes */
  Bool complete;                   /* it has an end */
} SpriteInfo;
void sprite_info(const U8 *elems, size_t size, SpriteInfo *info);

/* draw.c: TempleOS's CDC, with what the drawing needs of it */
enum { DITHER_ORDERED, DITHER_RANDOM, DITHER_NONE };
#define GR_SCALE (1LL << 32)
typedef struct DC {
  I64 width, height, ox, oy;       /* the first pixel of body is at (ox,oy) */
  U8 *body;                        /* a byte per pixel */
  I32 *depth_buf;
  Bool depth;                      /* it is a 3D picture: there is a depth_buf, or would be */
  int flags;                       /* DCF_ */
  U32 color;
  I64 thick, dither_probability_u16;
  I64 x, y, z, r[16], r_norm;
  CGrSym sym;
  I64 min_x, max_x, min_y, max_y;
  int dither;
  U32 seed;
  I64 work, work_max;              /* pixels drawn so far, and the most: a damaged sprite can have any number */
  Bool stopped;                    /* that was reached */
} DC;
void dc_init(DC *dc);
void dc_reset(DC *dc);
void dc_canvas(DC *dc, I64 ox, I64 oy, I64 width, I64 height);
void dc_free(DC *dc);
void dc_mat_set(DC *dc, const I64 *r);
void mat_ident(I64 *r);
void mat_mul(I64 *dst, const I64 *m1, const I64 *m2);
void mat_mul_xyz(const I64 *r, I64 *x, I64 *y, I64 *z);
void mat_rot(I64 *r, char axis, F64 angle);
Bool dc_symmetry3_set(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2, I64 x3, I64 y3, I64 z3);
void gr_plot3(DC *dc, I64 x, I64 y, I64 z);
void gr_line3(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2);
void gr_arrow3(DC *dc, I64 x1, I64 y1, I64 z1, I64 x2, I64 y2, I64 z2);
void gr_circle3(DC *dc, I64 cx, I64 cy, I64 cz, I64 radius);
void gr_ellipse3(DC *dc, I64 cx, I64 cy, I64 cz, I64 x_radius, I64 y_radius, F64 angle);
void gr_reg_poly3(DC *dc, I64 cx, I64 cy, I64 cz, I64 x_radius, I64 y_radius, I64 sides, F64 angle);
void gr_bspline3(DC *dc, int order, CD3I32 *ctrl, I64 cnt, Bool closed);
void gr_flood_fill3(DC *dc, I64 x, I64 y, I64 z, Bool not_color);
void gr_rect3(DC *dc, I64 x, I64 y, I64 z, I64 w, I64 h);
void gr_blot3(DC *dc, I64 x, I64 y, I64 z, I64 w, I64 h, const U8 *body);
void gr_mesh3(DC *dc, I64 vertex_cnt, CD3I32 *p, I64 tri_cnt, const U8 *tris);
void gr_print(DC *dc, I64 x, I64 y, const U8 *s);
void gr_print3(DC *dc, I64 x, I64 y, I64 z, const U8 *s);
void gr_text_box3(DC *dc, I64 x, I64 y, I64 z, const U8 *s);
void gr_text_diamond3(DC *dc, I64 x, I64 y, I64 z, const U8 *s);
void sprite3(DC *dc, I64 x, I64 y, I64 z, const U8 *elems, size_t size);        /* sprite.c */

/* image.c */
typedef struct Image {
  I64 width, height;
  U8 *px;                          /* a color from 0 to 15, or TRANSPARENT */
} Image;
Image image_scaled(const Image *img, int scale);
#define PICTURE_MAX (1LL << 28)    /* more pixels than that are a mistake */
Bool gr_file_size(const U8 *file, size_t size, I64 *_width, I64 *_height);
Bool gr_file_get(const U8 *file, size_t size, Image *img, U32 pal[16]);
void image_write(Buf *out, const char *kind, const Image *frames, int n, int delay, const U32 pal[16]);

#endif
