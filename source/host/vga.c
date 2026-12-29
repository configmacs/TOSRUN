/* vga.c --- the emulated VGA: 640x480 pixels of 16 colors and the DAC.
 *
 * TempleOS draws its screen in an 8-bit-per-pixel DC (gr.dc2) and copies
 * it to the VGA planes; raw mode writes the planes directly, all four at
 * once (white on black), and so do some programs (kernel/vgamem.c).  Here
 * all land in vga_mem, one byte per pixel holding a color index, and the
 * palette comes from the DAC ports (0x3C7-0x3C9) that GrPaletteColorSet()
 * programs.
 *
 * The window, Emacs and screenshots show the picture, scrn_get(): the
 * view (kernel/canvas.c), put together from vga_mem and what was drawn
 * outside of it.  vga_gen changes whenever the picture does. */
#include "../tosrun.h"
#include "host.h"
#include "../kernel/kernel.h"
#include <sys/mman.h>

U8 vga_mem[GR_WIDTH * GR_HEIGHT] __attribute__((aligned(64)));
U32 vga_gen;                       /* bumped on every change */
U32 vga_frames;
static U8 dac[256][3];             /* 6-bit R,G,B */
static U8 dac_lock;
static pthread_mutex_t scrn_lock = PTHREAD_MUTEX_INITIALIZER;     /* the three below, and vga_mem's frames */
static U8 *out_mem;                /* the last frame's outside: VIEW_MAX bytes per row */
static HostView out_view;          /* the view it was drawn for */

/* The standard palette (gr_palette_std) until TempleOS sets its own. */
static const U8 std16[16][3] = {
    {0x00, 0x00, 0x00}, {0x00, 0x00, 0xAA}, {0x00, 0xAA, 0x00}, {0x00, 0xAA, 0xAA},
    {0xAA, 0x00, 0x00}, {0xAA, 0x00, 0xAA}, {0xAA, 0x55, 0x00}, {0xAA, 0xAA, 0xAA},
    {0x55, 0x55, 0x55}, {0x55, 0x55, 0xFF}, {0x55, 0xFF, 0x55}, {0x55, 0xFF, 0xFF},
    {0xFF, 0x55, 0x55}, {0xFF, 0x55, 0xFF}, {0xFF, 0xFF, 0x55}, {0xFF, 0xFF, 0xFF}};

void vga_init(void) {
  canvas_init();
  out_mem = mmap(NULL, (size_t)VIEW_MAX * VIEW_MAX, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (out_mem == MAP_FAILED) host_die("no memory for the screen");
  out_view = view_get();
  for (int i = 0; i < 16; i++)
    for (int j = 0; j < 3; j++) dac[i][j] = std16[i][j] >> 2;
  vga_gen++;
}

#ifdef TOSRUN_RT
RT_WEAK(rt_show);                  /* rt/x11.c waits for that */
#endif

static inline void touch(void) {
  __atomic_add_fetch(&vga_gen, 1, __ATOMIC_RELEASE);
#ifdef TOSRUN_RT
  if (rt_show) rt_show();
#endif
}

/* ------------------------------------------------------------ DAC ports */

static U8 dac_widx, dac_ridx, dac_wsub, dac_rsub, dac_mask = 0xFF;
static U8 seq_idx, map_mask = 15;          /* the planes that a write to the screen's memory goes to */

void vga_port_out(I64 port, I64 val) {
  spin_lock_bit(&dac_lock, 0);
  switch (port) {
    case VGAP_IDX: seq_idx = val; break;
    case VGAP_DATA:
      if (seq_idx == VGAR_MAP_MASK) map_mask = val & 15;
      break;
    case VGAP_PALETTE_MASK: dac_mask = val; break;
    case VGAP_REG_WRITE: dac_widx = val; dac_wsub = 0; break;
    case VGAP_REG_READ: dac_ridx = val; dac_rsub = 0; break;
    case VGAP_PALETTE_DATA:
      dac[dac_widx][dac_wsub] = val & 0x3F;
      if (++dac_wsub == 3) {
        dac_wsub = 0;
        dac_widx++;
      }
      touch();
      break;
  }
  spin_unlock_bit(&dac_lock, 0);
}

I64 vga_port_in(I64 port) {
  static U8 retrace;
  I64 res = 0xFF;
  spin_lock_bit(&dac_lock, 0);
  switch (port) {
    case VGAP_IDX: res = seq_idx; break;
    case VGAP_DATA:
      if (seq_idx == VGAR_MAP_MASK) res = map_mask;
      break;
    case VGAP_PALETTE_MASK: res = dac_mask; break;
    case VGAP_PALETTE_DATA:
      res = dac[dac_ridx][dac_rsub];
      if (++dac_rsub == 3) {
        dac_rsub = 0;
        dac_ridx++;
      }
      break;
    case VGAP_INPUT_STAT: res = (retrace ^= 9); break;   /* toggles display-enable and retrace */
  }
  spin_unlock_bit(&dac_lock, 0);
  return res;
}

/* ------------------------------------------------------------ the picture */

/* A copy of it, for a thread that shows it.  FALSE: no memory. */
Bool scrn_get(HostFrame *f) {
  mu_lock(&scrn_lock);
  const HostView v = out_view;
  size_t need = (size_t)v.w * v.h;
  f->gen = __atomic_load_n(&vga_gen, __ATOMIC_ACQUIRE);
  if (need > f->cap) {
    U8 *p = realloc(f->px, need);
    if (!p) {
      mu_unlock(&scrn_lock);
      return FALSE;
    }
    f->px = p;
    f->cap = need;
  }
  f->v = v;
  I64 l = ClampI64(-v.x, 0, v.w), r = ClampI64(GR_WIDTH - v.x, 0, v.w);      /* the 640 pixels, in the view */
  for (I64 y = 0; y < v.h; y++) {
    U8 *d = f->px + y * v.w;
    const U8 *s = out_mem + y * VIEW_MAX;
    I64 vy = y + v.y;
    if (vy < 0 || vy >= GR_HEIGHT || l >= r) {
      for (I64 x = 0; x < v.w; x++) d[x] = s[x] & 15;
      continue;
    }
    for (I64 x = 0; x < l; x++) d[x] = s[x] & 15;
    memcpy(d + l, vga_mem + vy * GR_WIDTH + v.x + l, r - l);
    for (I64 x = r; x < v.w; x++) d[x] = s[x] & 15;
  }
  mu_unlock(&scrn_lock);
  for (int i = 0; i < 16; i++) {
    U32 cr = dac[i][0], cg = dac[i][1], cb = dac[i][2];
    f->pal[i] = (cr << 2 | cr >> 4) << 16 | (cg << 2 | cg >> 4) << 8 | (cb << 2 | cb >> 4);
  }
  return TRUE;
}

/* ------------------------------------------------------------ the planes, a bit per pixel
 *
 * A byte is eight pixels, the leftmost its highest bit.  The product puts
 * them on the lowest bits of eight bytes, and back. */
#define PX8 0x8040201008040201UL
#define ONES 0x0101010101010101UL

static inline void bits_put(I64 at, const U8 *s, I64 n, U8 mask) {
  for (U64 *d = (U64 *)vga_mem + at; n > 0; n--, d++, s++)
    *d = (*d & ~(mask * ONES)) | ((*s * PX8) >> 7 & ONES) * mask;
}

/* Bytes at to at+n of the screen's memory: what is written to them ... */
void vga_bits_put(I64 at, const U8 *s, I64 n) {
  bits_put(at, s, n, map_mask);
  touch();
}

/* ... and what a read gets, the first plane. */
void vga_bits_get(U8 *d, I64 at, I64 n) {
  for (const U64 *s = (const U64 *)vga_mem + at; n > 0; n--, s++) *d++ = (*s & ONES) * PX8 >> 56;
}

/* Raw mode: one text cell of the image, or all of it. */
void vga_raw_cell(const U8 *bits1, I64 row, I64 col) {
  map_mask = 15;
  for (int y = 0; y < FONT_HEIGHT; y++) {
    const I64 at = (row * FONT_HEIGHT + y) * (GR_WIDTH / 8) + col;
    bits_put(at, bits1 + at, 1, 15);
  }
  touch();
}

void vga_raw_all(const U8 *bits1) {
  map_mask = 15;
  bits_put(0, bits1, GR_WIDTH * GR_HEIGHT / 8, 15);
  touch();
}

/* ------------------------------------------------------------ graphics mode */

/* A whole frame from the window manager: 8 bits per pixel, the low four
 * the color.  Like GrUpdateVGAGraphics() only what changed since the last
 * frame is copied, so raw-mode text written over the screen (the
 * debugger's) stays until the window manager draws there; flush copies
 * all of it. */
static U8 last_frame[GR_WIDTH * GR_HEIGHT] __attribute__((aligned(64)));

void HostScrnUpdate(U8 *src, Bool flush) {
  Bool changed = FALSE;
  mu_lock(&scrn_lock);
  U64 *s = (U64 *)src, *l = (U64 *)last_frame, *d = (U64 *)vga_mem;
  for (I64 i = 0; i < GR_WIDTH * GR_HEIGHT / 8; i++) {
    U64 v = s[i] & 0x0F0F0F0F0F0F0F0FULL;
    if (flush || v != l[i]) {
      l[i] = v;
      d[i] = v;
      changed = TRUE;
    }
  }
  if (canvas_take(out_mem, &out_view)) changed = TRUE;
  mu_unlock(&scrn_lock);
  if (changed) touch();
  __atomic_add_fetch(&vga_frames, 1, __ATOMIC_RELEASE);
}

/* A zoomed frame: four planes of 640x480 bits (plane 0 first, the
 * leftmost pixel in bit 0), as GrZoomInScrn() leaves gr.zoomed_dc. */
void HostScrnUpdatePlanar(U8 *planes, Bool flush) {
  static U8 frame[GR_WIDTH * GR_HEIGHT] __attribute__((aligned(64)));
  const I64 plane_size = GR_WIDTH * GR_HEIGHT / 8;
  for (I64 i = 0; i < plane_size; i++) {
    U8 b0 = planes[i], b1 = planes[i + plane_size], b2 = planes[i + 2 * plane_size], b3 = planes[i + 3 * plane_size];
    U8 *d = frame + i * 8;
    for (int x = 0; x < 8; x++)
      d[x] = (b0 >> x & 1) | (b1 >> x & 1) << 1 | (b2 >> x & 1) << 2 | (b3 >> x & 1) << 3;
  }
  HostScrnUpdate(frame, flush);
}

/* ------------------------------------------------------------ PNG */

#ifndef TOSRUN_RT                  /* a program makes its own: rt/shot.c */
#include <png.h>

typedef struct PngOut { void (*out)(void *arg, const U8 *p, size_t n); void *arg; } PngOut;

static void png_out(png_structp png, png_bytep p, png_size_t n) {
  PngOut *o = png_get_io_ptr(png);
  o->out(o->arg, p, n);
}

static void png_out_flush(png_structp png) { (void)png; }

/* The picture as a PNG with a 16-color palette; level is zlib's, 1 the
 * fastest. */
Bool scrn_png(const HostFrame *f, int level, void (*out)(void *arg, const U8 *p, size_t n), void *arg) {
  PngOut o = {out, arg};
  png_color pc[16];
  png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  png_infop info = png ? png_create_info_struct(png) : NULL;
  if (!info || setjmp(png_jmpbuf(png))) {
    png_destroy_write_struct(&png, &info);
    return FALSE;
  }
  for (int i = 0; i < 16; i++) {
    pc[i].red = f->pal[i] >> 16;
    pc[i].green = f->pal[i] >> 8;
    pc[i].blue = f->pal[i];
  }
  png_set_write_fn(png, &o, png_out, png_out_flush);
  png_set_compression_level(png, level);
  png_set_IHDR(png, info, (png_uint_32)f->v.w, (png_uint_32)f->v.h, 4, PNG_COLOR_TYPE_PALETTE, PNG_INTERLACE_NONE,
               PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
  png_set_PLTE(png, info, pc, 16);
  png_write_info(png, info);
  png_set_packing(png);                /* rows are one byte per pixel; write 4 bits */
  for (I64 y = 0; y < f->v.h; y++) png_write_row(png, f->px + y * f->v.w);
  png_write_end(png, NULL);
  png_destroy_write_struct(&png, &info);
  return TRUE;
}

typedef struct MemBuf { char *b; size_t n, cap; Bool full; } MemBuf;

static void mem_out(void *arg, const U8 *p, size_t n) {
  MemBuf *m = arg;
  if (m->n + n > m->cap) {
    size_t cap = MaxI64(2 * m->cap, m->n + n + 65536);
    char *q = m->full ? NULL : realloc(m->b, cap);
    if (!q) {
      m->full = TRUE;
      return;
    }
    m->b = q;
    m->cap = cap;
  }
  memcpy(m->b + m->n, p, n);
  m->n += n;
}

/* The same in memory, malloc'ed; NULL if there is not enough. */
char *scrn_png_mem(const HostFrame *f, int level, size_t *_n) {
  MemBuf m = {0};
  if (!scrn_png(f, level, mem_out, &m) || m.full) {
    free(m.b);
    return NULL;
  }
  *_n = m.n;
  return m.b;
}

static void file_out(void *arg, const U8 *p, size_t n) { fwrite(p, 1, n, arg); }

Bool HostScrnShot(U8 *filename) {
  HostFrame f = {0};
  FILE *o = fopen((char *)filename, "wb");
  if (!o) return FALSE;
  Bool res = scrn_get(&f) && scrn_png(&f, 6, file_out, o) && !ferror(o);
  free(f.px);
  return !fclose(o) && res;
}
#endif
