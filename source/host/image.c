/* image.c --- pictures of 16 colors as files: PNG, GIF and text, and those
 * that TempleOS writes, .GR (::/Adam/Gr/GrDC.HC). */
#include "draw.h"
#include <png.h>

/* ------------------------------------------------------------ bytes */

void buf_put(Buf *b, const void *p, size_t n) {
  if (b->len + n > b->cap) b->data = host_need(realloc(b->data, b->cap = 2 * b->cap + n + 256));
  if (n) memcpy(b->data + b->len, p, n);
  b->len += n;
}

void buf_u8(Buf *b, int ch) {
  const U8 c = (U8)ch;
  buf_put(b, &c, 1);
}

void buf_print(Buf *b, const char *fmt, ...) {
  va_list ap;
  char *s;
  va_start(ap, fmt);
  const int n = vasprintf(&s, fmt, ap);
  va_end(ap);
  if (n < 0) host_need(NULL);
  buf_put(b, s, n);
  free(s);
}

/* ------------------------------------------------------------ PNG */

#define NO_COLOR 16                /* the palette's entry for pixels that are transparent */

typedef struct PngOut { void (*out)(void *arg, const U8 *p, size_t n); void *arg; } PngOut;

static void png_out(png_structp png, png_bytep p, png_size_t n) {
  PngOut *o = png_get_io_ptr(png);
  o->out(o->arg, p, n);
}

static void png_out_flush(png_structp png) { (void)png; }

/* w times h pixels as a PNG with the palette pal, each a color from 0 to
 * 15; with see_through also NO_COLOR.  level is zlib's, 1 the fastest. */
Bool png_make(const U8 *px, I64 w, I64 h, const U32 pal[16], Bool see_through, int level, void (*out)(void *arg, const U8 *p, size_t n), void *arg) {
  PngOut o = {out, arg};
  png_color pc[NO_COLOR + 1] = {0};
  png_byte alpha[NO_COLOR + 1];
  png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  png_infop info = png ? png_create_info_struct(png) : NULL;
  if (!info || setjmp(png_jmpbuf(png))) {
    png_destroy_write_struct(&png, &info);
    return FALSE;
  }
  for (int i = 0; i < 16; i++) {
    pc[i].red = pal[i] >> 16;
    pc[i].green = pal[i] >> 8;
    pc[i].blue = pal[i];
  }
  png_set_write_fn(png, &o, png_out, png_out_flush);
  png_set_compression_level(png, level);
  png_set_user_limits(png, PNG_UINT_31_MAX, PNG_UINT_31_MAX);
  png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, see_through ? 8 : 4, PNG_COLOR_TYPE_PALETTE, PNG_INTERLACE_NONE,
               PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
  png_set_PLTE(png, info, pc, see_through ? NO_COLOR + 1 : 16);
  if (see_through) {
    memset(alpha, 255, sizeof alpha);
    alpha[NO_COLOR] = 0;
    png_set_tRNS(png, info, alpha, NO_COLOR + 1, NULL);
  }
  png_write_info(png, info);
  png_set_packing(png);                /* rows are one byte per pixel; write 4 bits */
  for (I64 y = 0; y < h; y++) png_write_row(png, px + y * w);
  png_write_end(png, NULL);
  png_destroy_write_struct(&png, &info);
  return TRUE;
}

/* ------------------------------------------------------------ GIF */

typedef struct GifOut {
  Buf *out;
  U32 bits;
  int nbits, n;
  U8 block[255];
} GifOut;

static void gif_block(GifOut *g) {
  if (!g->n) return;
  buf_u8(g->out, g->n);
  buf_put(g->out, g->block, g->n);
  g->n = 0;
}

static void gif_code(GifOut *g, int code, int size) {
  g->bits |= (U32)code << g->nbits;
  for (g->nbits += size; g->nbits >= 8; g->nbits -= 8, g->bits >>= 8) {
    g->block[g->n++] = (U8)g->bits;
    if (g->n == sizeof g->block) gif_block(g);
  }
}

#define GIF_CODES 4096

/* The LZW of GIF, with a clear code when the codes are used up.  next has
 * for each code and each color that can follow it the code for both. */
static void gif_pixels(Buf *out, const U8 *px, I64 n) {
  enum { COLORS = 32, CLEAR = COLORS, END };
  static U16 next[GIF_CODES][COLORS];
  GifOut g = {.out = out};
  int size = 6, codes = END + 1, code = px[0];
  memset(next, 0, sizeof next);
  buf_u8(out, 5);
  gif_code(&g, CLEAR, size);
  for (I64 i = 1; i < n; i++) {
    U16 *to = &next[code][px[i]];
    if (*to) {
      code = *to;
      continue;
    }
    gif_code(&g, code, size);
    code = px[i];
    if (codes == GIF_CODES) {
      gif_code(&g, CLEAR, size);
      size = 6;
      codes = END + 1;
      memset(next, 0, sizeof next);
      continue;
    }
    if (codes == 1 << size) size++;
    *to = (U16)codes++;
  }
  gif_code(&g, code, size);
  if (codes == 1 << size && size < 12) size++;
  gif_code(&g, END, size);
  if (g.nbits) gif_code(&g, 0, 8 - g.nbits);
  gif_block(&g);
  buf_u8(out, 0);
}

static void buf_u16(Buf *b, I64 v) {
  buf_u8(b, (int)(v & 0xFF));
  buf_u8(b, (int)(v >> 8 & 0xFF));
}

/* delay: hundredths of a second */
static void gif_make(Buf *out, const Image *frames, int n, int delay, const U32 pal[16], Bool see_through) {
  const I64 w = frames->width, h = frames->height;
  if (w > 0xFFFF || h > 0xFFFF) host_die("a GIF can't have %lld x %lld pixels", (long long)w, (long long)h);
  buf_put(out, "GIF89a", 6);
  buf_u16(out, w);
  buf_u16(out, h);
  buf_put(out, "\xF4\0\0", 3);         /* a palette of 32 colors for all frames */
  for (int i = 0; i < 32; i++)
    for (int shift = 16; shift >= 0; shift -= 8) buf_u8(out, i < 16 ? pal[i] >> shift & 0xFF : 0);
  if (n > 1) buf_put(out, "!\xFF\x0BNETSCAPE2.0\3\1\0\0\0", 19);         /* without end */
  for (int f = 0; f < n; f++) {
    buf_put(out, "!\xF9\4", 3);
    buf_u8(out, see_through ? 2 << 2 | 1 : 1 << 2);                      /* the next frame begins with nothing, or goes over it */
    buf_u16(out, delay);
    buf_u8(out, see_through ? NO_COLOR : 0);
    buf_put(out, "\0,\0\0\0\0", 6);
    buf_u16(out, w);
    buf_u16(out, h);
    buf_u8(out, 0);
    gif_pixels(out, frames[f].px, w * h);
  }
  buf_u8(out, ';');
}

/* ------------------------------------------------------------ all of them */

static void png_bytes(void *arg, const U8 *p, size_t n) { buf_put(arg, p, n); }

/* n frames of one size as a file of that kind: png (one frame), gif, or txt,
 * a hexadecimal digit for each pixel and a dot for a transparent one. */
void image_write(Buf *out, const char *kind, const Image *frames, int n, int delay, const U32 pal[16]) {
  const I64 size = frames->width * frames->height;
  Bool see_through = FALSE;
  if (!strcmp(kind, "txt")) {
    for (int f = 0; f < n; f++) {
      const U8 *px = frames[f].px;
      for (I64 y = 0; y < frames->height; y++) {
        for (I64 x = 0; x < frames->width; x++, px++) buf_u8(out, *px == TRANSPARENT ? '.' : "0123456789ABCDEF"[*px & 15]);
        buf_u8(out, '\n');
      }
      buf_u8(out, '\n');
    }
    return;
  }
  Image *im = host_need(calloc(n, sizeof *im));
  for (int f = 0; f < n; f++) {
    im[f] = (Image){frames->width, frames->height, host_need(malloc(size))};
    for (I64 i = 0; i < size; i++) {
      const U8 c = frames[f].px[i];
      im[f].px[i] = c == TRANSPARENT ? NO_COLOR : c & 15;
      see_through |= c == TRANSPARENT;
    }
  }
  if (!strcmp(kind, "gif")) gif_make(out, im, n, delay, pal, see_through);
  else if (!png_make(im->px, im->width, im->height, pal, see_through, 6, png_bytes, out)) host_need(NULL);
  for (int f = 0; f < n; f++) free(im[f].px);
  free(im);
}

/* Each pixel as scale times scale. */
Image image_scaled(const Image *img, int scale) {
  Image res = {img->width * scale, img->height * scale, NULL};
  res.px = host_need(malloc(res.width * res.height));
  for (I64 y = 0; y < img->height; y++) {
    U8 *row = res.px + y * scale * res.width;
    for (I64 x = 0; x < img->width; x++) memset(row + x * scale, img->px[y * img->width + x], scale);
    for (int k = 1; k < scale; k++) memcpy(row + k * res.width, row, res.width);
  }
  return res;
}

/* Is it what DCSave() writes?  The head of a CDC, its palette if that isn't
 * the standard one, and the pixels, compressed or not. */
Bool gr_file_size(const U8 *file, size_t size, I64 *_width, I64 *_height) {
  const CDC *dc = (const CDC *)file;
  if (size < offsetof(CDC, palette) || dc->width <= 0 || dc->height <= 0 || dc->width > 65536 || dc->height > 65536 ||
      dc->width_internal < dc->width || dc->width_internal > dc->width + 64)
    return FALSE;
  *_width = dc->width;
  *_height = dc->height;
  return TRUE;
}

/* The picture in such a file; pixels that are missing are transparent. */
Bool gr_file_get(const U8 *file, size_t size, Image *img, U32 pal[16]) {
  const CDC *dc = (const CDC *)file;
  const U8 *px = file + offsetof(CDC, palette);
  U8 *more = NULL;
  size -= offsetof(CDC, palette);
  memcpy(pal, pal_std, 16 * sizeof *pal);
  if (dc->flags & DCF_PALETTE) {
    if (size < sizeof dc->palette) return FALSE;
    for (int i = 0; i < 16; i++) pal[i] = (U32)(dc->palette[i].r >> 8 << 16 | dc->palette[i].g >> 8 << 8 | dc->palette[i].b >> 8);
    px += sizeof dc->palette;
    size -= sizeof dc->palette;
  }
  if (dc->flags & DCF_COMPRESSED) {
    const CArcCompress *arc = (const CArcCompress *)px;
    I64 n;
    if (size < sizeof *arc || arc->compressed_size < 0 || (U64)arc->compressed_size > size) return FALSE;
    if (!(more = host_expand(px, arc->compressed_size, &n))) return FALSE;
    px = more;
    size = n;
  }
  *img = (Image){dc->width, dc->height, NULL};
  img->px = memset(host_need(malloc(img->width * img->height)), TRANSPARENT, img->width * img->height);
  for (I64 y = 0; y < img->height && size > (size_t)(y * dc->width_internal); y++)
    memcpy(img->px + y * img->width, px + y * dc->width_internal, MinI64(img->width, size - y * dc->width_internal));
  free(more);
  return TRUE;
}
