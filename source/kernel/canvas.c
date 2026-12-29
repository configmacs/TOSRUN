/* canvas.c --- the screen past TempleOS's 640x480 pixels.
 *
 * TempleOS draws its screen in two 640x480 DCs: gr.dc2, a frame drawn
 * anew 30 times a second, and gr.dc, what stays.  Adam's functions still
 * draw there, as they are.  But the screen goes on in all directions, to
 * negative coordinates too: each function that clips first hands what it
 * was asked to draw to its Host... function here (adam_patch.c), which
 * draws the part that falls outside those 640x480 pixels, the base.
 *
 * What shows is the view (--view, ViewSet()): any rectangle of this
 * canvas, smaller or larger than the base.
 *
 *   frame   gr.dc2 outside the base: the view's pixels, new each frame
 *   keep    gr.dc outside the base: tiles of 64x64 pixels, made when they
 *           are drawn on, for the whole canvas.  What was drawn while it
 *           was out of view is there when the view gets to it
 *   cells   gr.text_base outside the base: the view's text cells
 *   zs      gr.win_z_buf outside the base: the top window of each cell
 *
 * A window draws outside the base where it is there itself.  And one that
 * is as wide as the base draws past both sides, one that is as high
 * above and below: what a full-screen program draws goes on past all
 * four edges.  In between is what covers the edges of the base, the menu
 * line and the window's border: there it draws too, on the canvas, but
 * the base shows.  (So a flood fill gets across.)
 *
 * The arrays are reserved once, at their largest, and never move or go
 * away; the host backs the parts in use.  Each function works with one
 * copy of the view.  So when the view changes while a task on another
 * CPU draws, that task draws pixels nobody sees, and does no harm. */
#include "kernel.h"
#include "../host/host.h"
#include <errno.h>
#include <sys/mman.h>
#include <time.h>

#define LIM CANVAS_LIM                  /* the canvas: -LIM to LIM-1, both ways */
#define TILE 64
#define TILES (2 * LIM / TILE)
#define TILE_BYTES (TILE * TILE)
#define KEEP_STEP 8192                  /* tiles that get memory before TOSRUN looks how much there is: 32 MB */
#define CMAX (VIEW_MAX / FONT_WIDTH + 2)
#define FAR (1LL << 40)

typedef struct Reg { I64 x0, y0, x1, y1; } Reg;       /* x1 and y1 excluded */
enum { L_NONE, L_FRAME, L_KEEP };

static HostView view = {0, 0, GR_WIDTH, GR_HEIGHT};    /* what is being drawn */
static HostView view_req = {0, 0, GR_WIDTH, GR_HEIGHT};
static Bool view_out;                   /* the view shows some of the outside */
static U8 view_lock;

static U8 *frame;                       /* VIEW_MAX bytes per row, from the view's corner */
static U32 *cells;                      /* CMAX per row, from the view's first cell */
static U16 *zs;                         /* the same */

/* Adam's */
static U32 *base_text;
static U16 *base_z;
static U8 *base_keep, *base_frame;

static inline void reg_cut(Reg *a, const Reg *b) {
  if (a->x0 < b->x0) a->x0 = b->x0;
  if (a->y0 < b->y0) a->y0 = b->y0;
  if (a->x1 > b->x1) a->x1 = b->x1;
  if (a->y1 > b->y1) a->y1 = b->y1;
}

static inline Bool in_base(I64 x0, I64 y0, I64 x1, I64 y1) {
  return x0 >= 0 && y0 >= 0 && x1 <= GR_WIDTH && y1 <= GR_HEIGHT;
}

static inline Bool cell_in_base(I64 x, I64 y) { return 0 <= x && x < RAW_COLS && 0 <= y && y < RAW_ROWS; }

/* ------------------------------------------------------------ setup */

static void *reserve(size_t n) {
  void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) return NULL;
  madvise(p, n, MADV_NOHUGEPAGE);       /* a page here and there is the point */
  return p;
}

static U8 *keep;                        /* the tiles, by place: TILE_BYTES each */
static U64 *keep_st;                    /* and the state of each */

void canvas_init(void) {
  frame = reserve((size_t)VIEW_MAX * VIEW_MAX);
  cells = reserve((size_t)CMAX * CMAX * sizeof(U32));
  zs = reserve((size_t)CMAX * CMAX * sizeof(U16));
  if (!frame || !cells || !zs) host_die("no memory for the screen");
  keep = reserve((size_t)TILES * TILES * TILE_BYTES);
  keep_st = reserve((size_t)TILES * TILES * sizeof(U64));
  if (!keep || !keep_st) {
    keep = NULL;
    host_log("tosrun: no address space for the canvas: what gr.dc draws outside 640x480 will not stay");
  }
}

/* ------------------------------------------------------------ the view */

Bool view_fit;                          /* it takes the window's shape */

/* The view to show from the next frame on.  From any thread. */
void view_set(I64 x, I64 y, I64 w, I64 h) {
  HostView v;
  v.w = ClampI64(w, VIEW_MIN, VIEW_MAX);
  v.h = ClampI64(h, VIEW_MIN, VIEW_MAX);
  v.x = ClampI64(x, -LIM, LIM - v.w);
  v.y = ClampI64(y, -LIM, LIM - v.h);
  spin_lock_bit(&view_lock, 0);
  view_req = v;
  spin_unlock_bit(&view_lock, 0);
}

HostView view_get(void) {
  spin_lock_bit(&view_lock, 0);
  HostView v = view_req;
  spin_unlock_bit(&view_lock, 0);
  return v;
}

/* --view fit: as much of the canvas as fills w x h pixels, with
 * TempleOS's screen whole and in the middle. */
void view_fit_to(I64 w, I64 h) {
  I64 vw = GR_WIDTH, vh = GR_HEIGHT;
  if (w <= 0 || h <= 0) return;
  if (w * GR_HEIGHT >= h * GR_WIDTH)
    vw = MinI64(GR_HEIGHT * w / h, VIEW_MAX);
  else
    vh = MinI64(GR_WIDTH * h / w, VIEW_MAX);
  view_set((GR_WIDTH - vw) / 2, (GR_HEIGHT - vh) / 2, vw, vh);
}

void ViewSet(I64 x, I64 y, I64 w, I64 h) {
  view_fit = FALSE;                     /* the program's choice now */
  view_set(x, y, w, h);
}

void ViewGet(I64 *x, I64 *y, I64 *w, I64 *h) {
  HostView v = view_get();
  if (x) *x = v.x;
  if (y) *y = v.y;
  if (w) *w = v.w;
  if (h) *h = v.h;
}

/* The smallest rectangle with the base and the view: where the mouse and
 * windows can go. */
void view_span(I64 *x0, I64 *y0, I64 *x1, I64 *y1) {
  HostView v = view_get();
  *x0 = MinI64(v.x, 0);
  *y0 = MinI64(v.y, 0);
  *x1 = MaxI64(v.x + v.w, GR_WIDTH);
  *y1 = MaxI64(v.y + v.h, GR_HEIGHT);
}

/* WinHorz() and WinVert(): the first and the last column (or row) that
 * a window may still touch. */
I64 HostWinLimit(I64 which) {
  I64 x0, y0, x1, y1;
  view_span(&x0, &y0, &x1, &y1);
  switch (which) {
    case 0: return x0 >> 3;
    case 1: return (x1 - 1) >> 3;
    case 2: return y0 >> 3;
  }
  return (y1 - 1) >> 3;
}

/* ------------------------------------------------------------ windows */

/* The cells of a window with its border; ext: and on past the edges of
 * the base if it goes from one to the other.  A maximized window leaves
 * the top row to the menu: it is as high as the base all the same. */
static void win_cells(CTask *t, Bool ext, Reg *r) {
  I64 b = !Bt(&t->display_flags, DISPLAYf_NO_BORDER);
  r->x0 = t->win_left - b;
  r->x1 = t->win_right + b + 1;
  r->y0 = t->win_top - b;
  r->y1 = t->win_bottom + b + 1;
  if (!ext) return;
  if (r->x0 == 0 && r->x1 == RAW_COLS) {
    r->x0 = -FAR;
    r->x1 = FAR;
  }
  if ((r->y0 == 0 || r->y0 == 1) && r->y1 == RAW_ROWS) {
    r->y0 = -FAR;
    r->y1 = FAR;
  }
}

/* The pixels where a window draws, past the edges too. */
static void win_area(CTask *t, Reg *r) {
  win_cells(t, TRUE, r);
  r->x0 = r->x0 == -FAR ? -FAR : t->pix_left;
  r->y0 = r->y0 == -FAR ? -FAR : t->pix_top;
  r->x1 = r->x1 == FAR ? FAR : t->pix_right + 1;
  r->y1 = r->y1 == FAR ? FAR : t->pix_bottom + 1;
}

/* WinInside() for a point outside the base. */
Bool canvas_win_inside(CTask *t, I64 x, I64 y, I64 border) {
  Reg r;
  win_area(t, &r);
  return r.x0 - border <= x && x < r.x1 + border && r.y0 - border <= y && y < r.y1 + border;
}

/* The view's cells: the first, and how many. */
static void view_cells(const HostView *v, Reg *r) {
  r->x0 = v->x >> 3;
  r->y0 = v->y >> 3;
  r->x1 = (v->x + v->w + 7) >> 3;
  r->y1 = (v->y + v->h + 7) >> 3;
}

/* A value for the cells of r that are in view.  (Those of the base have
 * a place in these arrays too, but nobody looks there.) */
static void cells_fill(Reg r, U32 val) {
  const HostView v = view;
  Reg c;
  view_cells(&v, &c);
  reg_cut(&r, &c);
  for (I64 y = r.y0; y < r.y1; y++)
    for (I64 x = r.x0; x < r.x1; x++) cells[(y - c.y0) * CMAX + x - c.x0] = val;
}

static void zs_fill(Reg r, U16 val) {
  const HostView v = view;
  Reg c;
  view_cells(&v, &c);
  reg_cut(&r, &c);
  for (I64 y = r.y0; y < r.y1; y++)
    for (I64 x = r.x0; x < r.x1; x++) zs[(y - c.y0) * CMAX + x - c.x0] = val;
}

/* WinZBufUpdate(): the window on top of each cell outside the base. */
void HostZBufStart(void) {
  Reg all = {-FAR, -FAR, FAR, FAR};
  if (view_out) zs_fill(all, 0);
}

void HostZBufFill(CTask *task) {
  Reg r;
  if (!view_out) return;
  win_cells(task, TRUE, &r);
  zs_fill(r, task->win_z_num);
}

void HostZBufEnd(U8 *uncovered) {
  if (!view_out) return;
  HostView v = view;
  Reg c;
  I64 last = -1;
  view_cells(&v, &c);
  for (I64 y = c.y0; y < c.y1; y++)
    for (I64 x = c.x0; x < c.x1; x++) {
      if (cell_in_base(x, y)) continue;
      U16 z = zs[(y - c.y0) * CMAX + x - c.x0];
      if (z != last) uncovered[z >> 3] |= 1 << (z & 7);
      last = z;
    }
}

static U32 desktop_attr(void) { return sys_winmgr_task ? (U32)sys_winmgr_task->text_attr << 8 : 0; }

/* The background of a window that is about to be drawn.  One without a
 * border colors all of the outside where it draws; past a border is what
 * was there, the desktop or a window below. */
void HostWinBack(CTask *task) {
  Reg r;
  if (!view_out) return;
  win_cells(task, Bt(&task->display_flags, DISPLAYf_NO_BORDER), &r);
  cells_fill(r, (U32)task->text_attr << 8);
}

/* ------------------------------------------------------------ text cells */

/* The cell at column x, row y of the canvas, or NULL if it is neither in
 * the base nor in view. */
U32 *HostTextCell(I64 x, I64 y) {
  if (cell_in_base(x, y)) return base_text ? base_text + y * RAW_COLS + x : NULL;
  if (!view_out) return NULL;
  HostView v = view;
  Reg c;
  view_cells(&v, &c);
  if (x < c.x0 || x >= c.x1 || y < c.y0 || y >= c.y1) return NULL;
  return cells + (y - c.y0) * CMAX + x - c.x0;
}

/* TextChar(), TextLenStr()...: as in Adam's GrTextBase.HC, and outside
 * the base.  A task's cell: NULL where the task may not write. */
typedef struct TextWin { CTask *t; Reg own, ext; I64 dx, dy; Bool border; } TextWin;

static void text_win(TextWin *w, CTask *t, Bool border) {
  w->t = t;
  w->border = border;
  w->own = (Reg){t->win_left - border, t->win_top - border, t->win_right + border + 1, t->win_bottom + border + 1};
  w->ext = w->own;
  if (view_out) {
    Reg e;
    win_cells(t, TRUE, &e);
    if (e.x0 == -FAR) w->ext.x0 = -FAR;
    if (e.y0 == -FAR) w->ext.y0 = -FAR;
    if (e.x1 == FAR) w->ext.x1 = FAR;
    if (e.y1 == FAR) w->ext.y1 = FAR;
  }
  w->dx = t->win_left + (t->scroll_x >> 3);
  w->dy = t->win_top + (t->scroll_y >> 3);
}

static U32 *text_at(TextWin *w, I64 x, I64 y) {
  x += w->dx;
  y += w->dy;
  Reg *r = cell_in_base(x, y) ? &w->own : &w->ext;
  if (x < r->x0 || x >= r->x1 || y < r->y0 || y >= r->y1) return NULL;
  return HostTextCell(x, y);
}

Bool HostTextChar(CTask *task, Bool allow_border, I64 x, I64 y, I64 d) {
  TextWin w;
  text_win(&w, task, !!allow_border);
  U32 *c = text_at(&w, x, y);
  if (!c) return FALSE;
  *c = (U32)d;
  return TRUE;
}

/* Not to step through a million cells that show nowhere. */
static Bool text_span(TextWin *w, I64 x, I64 len, I64 *_i0, I64 *_i1) {
  I64 lo = MinI64(0, view.x >> 3) - w->dx - x, hi = MaxI64(RAW_COLS, (view.x + view.w + 7) >> 3) - w->dx - x;
  *_i0 = MaxI64(lo, 0);
  *_i1 = MinI64(hi, len);
  return *_i0 < *_i1;
}

Bool HostTextLenStr(CTask *task, I64 x, I64 y, I64 len, I64 attr, U8 *s) {
  TextWin w;
  Bool res = FALSE;
  I64 i, n;
  text_win(&w, task, FALSE);
  if (text_span(&w, x, len, &i, &n))
    for (; i < n; i++) {
      U32 *c = text_at(&w, x + i, y);
      if (!c) continue;
      *c = ((U32)attr & ~0xFFU) | s[i];
      res = TRUE;
    }
  return res;
}

Bool HostTextLenAttrStr(CTask *task, I64 x, I64 y, I64 len, U32 *attr) {
  TextWin w;
  Bool res = FALSE;
  I64 i, n;
  text_win(&w, task, FALSE);
  if (text_span(&w, x, len, &i, &n))
    for (; i < n; i++) {
      U32 *c = text_at(&w, x + i, y);
      if (!c) continue;
      *c = attr[i];
      res = TRUE;
    }
  return res;
}

/* Only over blanks, and only up to the first character. */
Bool HostTextLenAttr(CTask *task, I64 x, I64 y, I64 len, I64 attr) {
  TextWin w;
  Bool res = FALSE;
  I64 i, n;
  text_win(&w, task, FALSE);
  if (text_span(&w, x, len, &i, &n))
    for (; i < n; i++) {
      U32 *c = text_at(&w, x + i, y);
      if (!c) continue;
      res = TRUE;
      if ((U8)*c) break;
      *c = (U32)attr;
    }
  return res;
}

/* TextRect(): the part outside the base. */
void HostTextRect(I64 l, I64 r, I64 t, I64 b, I64 d) {
  Reg a = {l, t, r + 1, b + 1};
  if (view_out && l <= r && t <= b) cells_fill(a, (U32)d);
}

/* ------------------------------------------------------------ keep */

/* A tile's state: the epoch it was made in, its kind and, for T_SOLID,
 * its color.  A tile of another epoch is blank: clearing them all is
 * going to the next epoch.  HAS_MEM: its page is in use. */
enum { T_SOLID = 1 << 8, T_MEM = 2 << 8, T_BUSY = 3 << 8, T_KIND = 3 << 8, HAS_MEM = 1 << 10 };
#define EPOCH_SHIFT 11
static U64 keep_epoch = 1;
static U8 keep_color = TRANSPARENT;                    /* of a blank tile */
static I64 keep_used;                                  /* tiles with memory */
static Reg keep_box = {FAR, FAR, -FAR, -FAR};          /* pixels around all the others */

static inline I64 tile_num(I64 x, I64 y) { return ((y + LIM) >> 6) * TILES + ((x + LIM) >> 6); }

static void keep_mark(I64 x0, I64 y0, I64 x1, I64 y1) {
  if (x0 < keep_box.x0) keep_box.x0 = x0;
  if (y0 < keep_box.y0) keep_box.y0 = y0;
  if (x1 > keep_box.x1) keep_box.x1 = x1;
  if (y1 > keep_box.y1) keep_box.y1 = y1;
}

/* The pixels of a tile to read: NULL if it has only one color, *_c. */
static U8 *keep_rd(I64 t, U8 *_c) {
  U64 s = __atomic_load_n(&keep_st[t], __ATOMIC_ACQUIRE);
  *_c = keep_color;
  if (s >> EPOCH_SHIFT != keep_epoch) return NULL;
  if ((s & T_KIND) == T_SOLID) {
    *_c = (U8)s;
    return NULL;
  }
  return (s & T_KIND) == T_MEM ? keep + t * TILE_BYTES : NULL;
}

static I64 keep_may = 4 * KEEP_STEP;                   /* so many tiles may have memory: there is enough */

/* May one more have memory? */
static Bool keep_more(void) {
  static F64 full_at;                                  /* when there was none left */
  I64 may = __atomic_load_n(&keep_may, __ATOMIC_RELAXED);
  if (__atomic_load_n(&keep_used, __ATOMIC_RELAXED) < may) return TRUE;
  const F64 now = tS();
  if (now - full_at < 1 && full_at) return FALSE;
  if (!host_mem_left(KEEP_STEP * TILE_BYTES)) {
    full_at = now;
    return FALSE;
  }
  __atomic_compare_exchange_n(&keep_may, &may, may + KEEP_STEP, FALSE, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
  return TRUE;
}

/* The pixels of a tile to write: NULL if the canvas is full. */
static U8 *keep_wr(I64 t) {
  while (TRUE) {
    U64 e = keep_epoch, s = __atomic_load_n(&keep_st[t], __ATOMIC_ACQUIRE);
    Bool now = s >> EPOCH_SHIFT == e;
    if (now && (s & T_KIND) == T_MEM) return keep + t * TILE_BYTES;
    if (now && (s & T_KIND) == T_BUSY) {
      cpu_pause();
      continue;
    }
    if (!(s & HAS_MEM) && !keep_more()) {
      static Bool said;
      if (!said) host_log("tosrun: the canvas is full: what gr.dc draws outside 640x480 is lost until DCFill()");
      said = TRUE;
      return NULL;
    }
    U8 c = now ? (U8)s : keep_color;
    if (!__atomic_compare_exchange_n(&keep_st[t], &s, e << EPOCH_SHIFT | T_BUSY | HAS_MEM, FALSE, __ATOMIC_ACQ_REL,
                                     __ATOMIC_RELAXED))
      continue;
    if (!(s & HAS_MEM)) __atomic_add_fetch(&keep_used, 1, __ATOMIC_RELAXED);
    memset(keep + t * TILE_BYTES, c, TILE_BYTES);
    I64 x = (t % TILES) * TILE - LIM, y = (t / TILES) * TILE - LIM;
    keep_mark(x, y, x + TILE, y + TILE);
    __atomic_store_n(&keep_st[t], e << EPOCH_SHIFT | T_MEM | HAS_MEM, __ATOMIC_RELEASE);
    return keep + t * TILE_BYTES;
  }
}

static void keep_solid(I64 t, U8 c) {
  U64 s = __atomic_load_n(&keep_st[t], __ATOMIC_ACQUIRE);
  __atomic_store_n(&keep_st[t], keep_epoch << EPOCH_SHIFT | T_SOLID | (s & HAS_MEM) | c, __ATOMIC_RELEASE);
  I64 x = (t % TILES) * TILE - LIM, y = (t / TILES) * TILE - LIM;
  keep_mark(x, y, x + TILE, y + TILE);
}

static void keep_clear(U8 c) {
  if (!keep) return;
  keep_color = c;
  keep_box = (Reg){FAR, FAR, -FAR, -FAR};
  __atomic_add_fetch(&keep_epoch, 1, __ATOMIC_ACQ_REL);
  if (keep_used > KEEP_STEP) {                         /* give much memory back */
    madvise(keep_st, (size_t)TILES * TILES * sizeof(U64), MADV_DONTNEED);
    madvise(keep, (size_t)TILES * TILES * TILE_BYTES, MADV_DONTNEED);
    keep_used = 0;
    keep_may = 4 * KEEP_STEP;
  }
}

static U8 keep_get(I64 x, I64 y) {
  U8 c, *p = keep_rd(tile_num(x, y), &c);
  return p ? p[(y & 63) << 6 | (x & 63)] : c;
}

/* ------------------------------------------------------------ depth buffers */

/* A program's depth buffer (dc->depth_buf) covers the base.  This is its
 * part for the view.  Rows are reset when first used: most frames draw
 * on few. */
#define DEPTHS 16
typedef struct Depth { I32 *id, *mem; U64 gen, used; U64 row_gen[VIEW_MAX]; U8 lock; } Depth;
static Depth depths[DEPTHS];
static U64 depth_clock;
static U8 depth_lock;

/* DCDepthBufRst() */
void HostDepthRst(I32 *db) {
  if (!view_out || !db) return;
  spin_lock_bit(&depth_lock, 0);
  Depth *d = NULL, *old = depths;
  for (int i = 0; i < DEPTHS && !d; i++) {
    if (depths[i].id == db) d = &depths[i];
    if (depths[i].used < old->used) old = &depths[i];
  }
  if (!d) d = old;
  if (!d->mem) d->mem = reserve((size_t)VIEW_MAX * VIEW_MAX * sizeof(I32));
  if (d->mem) {
    d->id = db;
    d->used = ++depth_clock;
    __atomic_add_fetch(&d->gen, 1, __ATOMIC_ACQ_REL);
  }
  spin_unlock_bit(&depth_lock, 0);
}

static Depth *depth_find(I32 *db) {
  for (int i = 0; i < DEPTHS; i++)
    if (depths[i].id == db && depths[i].mem) return &depths[i];
  return NULL;
}

static I32 *depth_row(Depth *d, const HostView *v, I64 y) {
  I64 r = y - v->y;
  I32 *p = d->mem + r * VIEW_MAX;
  if (__atomic_load_n(&d->row_gen[r], __ATOMIC_ACQUIRE) != d->gen) {
    spin_lock_bit(&d->lock, 0);
    if (d->row_gen[r] != d->gen) {
      for (I64 i = 0; i < v->w; i++) p[i] = I32_MAX;
      __atomic_store_n(&d->row_gen[r], d->gen, __ATOMIC_RELEASE);
    }
    spin_unlock_bit(&d->lock, 0);
  }
  return p;
}

/* ------------------------------------------------------------ drawing */

typedef struct Out {
  CDC *dc;
  int ly;
  HostView v;
  Reg r;                                /* where it may draw */
  Reg own;                              /* the window's part of the base: Adam draws that */
  I64 z, zb;                            /* its window's place among the windows, or -1: on top.  And in the base */
  Bool draw, note;                      /* not DCF_DONT_DRAW; DCF_LOCATE_NEAREST or DCF_RECORD_EXTENTS */
  Depth *d;
  CColorROPU32 c;
  I64 hits;                             /* pixels in the way, for ROPB_COLLISION */
  /* what is drawn: a blot, a character, or a depth that changes along x or y */
  CDC *img;
  U8 *font;
  I64 x, y, z0, dzx, dzy;
} Out;

static U32 rnd_state = 2463534242U;     /* not the task's random numbers: a program's must not depend on the view */
static inline U16 rnd16(void) {
  U32 x = rnd_state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  rnd_state = x;
  return x >> 8;
}

static int layer(CDC *dc) {
  if (dc->body && dc->body == base_frame) return L_FRAME;
  if (dc->body && dc->body == base_keep) return L_KEEP;
  return L_NONE;
}

static inline Bool reg_in(const Reg *a, const Reg *b) {
  return a->x0 >= b->x0 && a->y0 >= b->y0 && a->x1 <= b->x1 && a->y1 <= b->y1;
}

/* Get ready for the pixels x0,y0 - x1,y1 (excluded) of the canvas.
 * FALSE if Adam sees to all of those that there are. */
static Bool out_area(Out *o, CDC *dc, I64 x0, I64 y0, I64 x1, I64 y1) {
  static const Reg base = {0, 0, GR_WIDTH, GR_HEIGHT};
  CTask *t = dc->win_task;
  Reg a = {x0, y0, x1, y1};
  o->own = (Reg){t->pix_left, t->pix_top, t->pix_right + 1, t->pix_bottom + 1};
  reg_cut(&o->own, &base);
  if (reg_in(&a, &o->own)) return FALSE;
  o->ly = layer(dc);
  if (o->ly == L_NONE) return FALSE;
  if (o->ly == L_FRAME) {
    if (!view_out) return FALSE;
    o->v = view;
    o->r = (Reg){o->v.x, o->v.y, o->v.x + o->v.w, o->v.y + o->v.h};
  } else {
    if (!keep) return FALSE;
    o->r = (Reg){-LIM, -LIM, LIM, LIM};
  }
  reg_cut(&o->r, &a);
  if (o->r.x0 >= o->r.x1 || o->r.y0 >= o->r.y1) return FALSE;
  win_area(t, &a);
  reg_cut(&o->r, &a);
  if (o->r.x0 >= o->r.x1 || o->r.y0 >= o->r.y1 || reg_in(&o->r, &o->own)) return FALSE;
  o->dc = dc;
  o->zb = dc->flags & DCF_ON_TOP || !base_z ? -1 : t->win_z_num;
  o->z = o->ly == L_FRAME && !(dc->flags & DCF_ON_TOP) ? t->win_z_num : -1;
  return TRUE;
}

/* The same, to draw them. */
static Bool out_init(Out *o, CDC *dc, I64 x0, I64 y0, I64 x1, I64 y1) {
  o->draw = !(dc->flags & DCF_DONT_DRAW);
  o->note = !!(dc->flags & (DCF_LOCATE_NEAREST | DCF_RECORD_EXTENTS));
  if (!out_area(o, dc, x0, y0, x1, y1) || !(o->draw || o->note)) return FALSE;
  o->d = NULL;
  o->c = dc->color;
  o->hits = 0;
  return TRUE;
}

static void out_done(Out *o) {
  if (o->hits) o->dc->collision_cnt += o->hits;
}

typedef void (*PutFn)(Out *o, U8 *p, I64 n, I64 x, I64 y);

/* n pixels in the DC's color, dithered as GrPlot0() and GrRect() do. */
static void put_color(Out *o, U8 *p, I64 n, I64 x, I64 y) {
  U8 c0 = o->c.c0.color, c1 = o->c.c1.color, how = o->c.c1.rop;
  int rop = o->c.c0.rop & 3;
  if (rop == ROPB_COLLISION) {
    for (I64 i = 0; i < n; i++)
      if (p[i] != TRANSPARENT && p[i] != o->dc->bkcolor.c0.color) o->hits++;
  } else if (!(how & (ROPBF_DITHER | ROPBF_PROBABILITY_DITHER))) {
    if (rop == ROPB_XOR)
      for (I64 i = 0; i < n; i++) p[i] ^= c0;
    else
      memset(p, c0, n);
  } else
    for (I64 i = 0; i < n; i++) {
      U8 c = (how & ROPBF_PROBABILITY_DITHER ? rnd16() < o->dc->dither_probability_u16 : ((x + i) ^ y) & 1) ? c1 : c0;
      p[i] = rop == ROPB_XOR ? p[i] ^ c : c;
    }
}

/* The same where it is nearer than what is there. */
static void put_depth(Out *o, U8 *p, I64 n, I64 x, I64 y) {
  I32 *db = depth_row(o->d, &o->v, y) + (x - o->v.x);
  I64 z = o->z0 + (x - o->x) * o->dzx + (y - o->y) * o->dzy;
  for (I64 i = 0; i < n; i++, z += o->dzx) {
    I64 zi = z >> 32;
    if (zi < 0 || zi > db[i]) continue;
    db[i] = (I32)zi;
    put_color(o, p + i, 1, x + i, y);
  }
}

static void put_img(Out *o, U8 *p, I64 n, I64 x, I64 y) {
  const U8 *s = o->img->body + (y - o->y) * o->img->width_internal + (x - o->x);
  Bool all = !!(o->img->flags & DCF_NO_TRANSPARENTS);
  U8 c = o->c.c0.color;
  I64 i;
  switch (o->c.c0.rop & 3) {
    case ROPB_EQU:
      if (all)
        memcpy(p, s, n);
      else
        for (i = 0; i < n; i++)
          if (s[i] != TRANSPARENT) p[i] = s[i];
      break;
    case ROPB_XOR:
      for (i = 0; i < n; i++)
        if (all || s[i] != TRANSPARENT) p[i] ^= s[i];
      break;
    case ROPB_MONO:
      for (i = 0; i < n; i++)
        if (all || s[i]) p[i] = all ? s[i] & c : c;
      break;
    case ROPB_COLLISION:
      for (i = 0; i < n; i++)
        if (p[i] != TRANSPARENT && p[i] != o->dc->bkcolor.c0.color && s[i] != TRANSPARENT) o->hits++;
      break;
  }
}

static void put_char(Out *o, U8 *p, I64 n, I64 x, I64 y) {
  U8 bits = o->font[y - o->y] >> (x - o->x), c = o->c.c0.color;
  int rop = o->c.c0.rop & 3;
  for (I64 i = 0; i < n; i++, bits >>= 1) {
    if (!(bits & 1)) continue;
    if (rop == ROPB_COLLISION) {
      if (p[i] != TRANSPARENT && p[i] != o->dc->bkcolor.c0.color) o->hits++;
    } else if (rop == ROPB_XOR) {
      if (c) p[i] ^= 0xFF;
    } else
      p[i] = c;
  }
}

/* What a program that picks objects with the mouse, or asks for their
 * extents, wants to know of the pixels x0 to x1 (included). */
static void take_note(Out *o, I64 x0, I64 x1, I64 y) {
  CDC *dc = o->dc;
  if (dc->flags & DCF_LOCATE_NEAREST) {
    I64 dx = ClampI64(dc->cur_x, x0, x1) - dc->cur_x, dy = y - dc->cur_y, d = dx * dx + dy * dy;
    if (d <= dc->nearest_dist) dc->nearest_dist = d;
  }
  if (dc->flags & DCF_RECORD_EXTENTS) {
    if (x0 < dc->min_x) dc->min_x = x0;
    if (x1 > dc->max_x) dc->max_x = x1;
    if (y < dc->min_y) dc->min_y = y;
    if (y > dc->max_y) dc->max_y = y;
  }
}

/* The pixels of row y from x0 to x1 (excluded), piece by piece as they
 * lie in memory, without those that other windows cover. */
static void span(Out *o, I64 x0, I64 x1, I64 y, PutFn put) {
  const Reg *own = &o->own;
  const Bool meets = own->y0 <= y && y < own->y1 && x0 < own->x1 && own->x0 < x1;
  while (x0 < x1) {
    I64 n = x1 - x0;
    U8 *p = NULL;
    Bool in = meets && own->x0 <= x0 && x0 < own->x1;    /* a piece of the base */
    if (in)
      n = MinI64(n, own->x1 - x0);
    else if (meets && x0 < own->x0)
      n = MinI64(n, own->x0 - x0);
    I64 wz = in ? o->zb : o->z;
    if (wz >= 0) {
      const U16 *z = in ? base_z + (y >> 3) * RAW_COLS + (x0 >> 3)
                        : zs + ((y >> 3) - (o->v.y >> 3)) * CMAX + ((x0 >> 3) - (o->v.x >> 3));
      Bool covered = wz < *z;
      I64 m = 8 - (x0 & 7);
      while (m < n && (wz < *++z) == covered) m += 8;
      if (m < n) n = m;
      if (covered) {
        x0 += n;
        continue;
      }
    }
    if (o->note) take_note(o, x0, x0 + n - 1, y);
    if (o->draw) {
      if (in)
        p = o->dc->body + y * o->dc->width_internal + x0;
      else if (o->ly == L_FRAME)
        p = frame + (y - o->v.y) * VIEW_MAX + (x0 - o->v.x);
      else {
        I64 m = TILE - (x0 & 63);
        if (m < n) n = m;
        p = keep_wr(tile_num(x0, y));
        if (p) p += (y & 63) << 6 | (x0 & 63);
      }
    }
    if (p) put(o, p, n, x0, y);
    x0 += n;
  }
}

/* The same without those Adam draws. */
static void row(Out *o, I64 x0, I64 x1, I64 y, PutFn put) {
  if (o->own.y0 <= y && y < o->own.y1) {
    span(o, x0, MinI64(x1, o->own.x0), y, put);
    span(o, MaxI64(x0, o->own.x1), x1, y, put);
  } else
    span(o, x0, x1, y, put);
}

static void area(Out *o, PutFn put) {
  for (I64 y = o->r.y0; y < o->r.y1; y++) row(o, o->r.x0, o->r.x1, y, put);
}

/* A big rectangle of what stays: whole tiles have one color and need no
 * memory. */
static void keep_rect(Out *o) {
  Reg r = o->r;
  for (I64 ty = r.y0 & ~63LL; ty < r.y1; ty += TILE)
    for (I64 tx = r.x0 & ~63LL; tx < r.x1; tx += TILE) {
      Reg a = {tx, ty, tx + TILE, ty + TILE};
      if (reg_in(&a, &o->own)) continue;
      if (r.x0 <= tx && tx + TILE <= r.x1 && r.y0 <= ty && ty + TILE <= r.y1)
        keep_solid(tile_num(tx, ty), o->c.c0.color);
      else {
        reg_cut(&a, &r);
        for (I64 y = a.y0; y < a.y1; y++) row(o, a.x0, a.x1, y, put_color);
      }
    }
}

static inline void to_canvas(CDC *dc, I64 *x, I64 *y) {
  CTask *t = dc->win_task;
  *x += t->pix_left + t->scroll_x;
  *y += t->pix_top + t->scroll_y;
}

/* ------------------------------------------------------------ Adam's functions
 *
 * Coordinates are the window's, as the function got them. */

void HostGrPlot(CDC *dc, I64 x, I64 y, Bool depth) {
  Out o;
  to_canvas(dc, &x, &y);
  if (!out_init(&o, dc, x, y, x + 1, y + 1)) return;
  if (depth && o.ly == L_FRAME && dc->depth_buf && (o.d = depth_find(dc->depth_buf))) {
    o.x = x;
    o.y = y;
    o.z0 = dc->db_z << 32;
    o.dzx = o.dzy = 0;
    row(&o, x, x + 1, y, put_depth);
  } else
    row(&o, x, x + 1, y, put_color);
  out_done(&o);
}

I64 HostGrPeek(CDC *dc, I64 x, I64 y) {
  Out o;
  to_canvas(dc, &x, &y);
  if (in_base(x, y, x + 1, y + 1) || !out_area(&o, dc, x, y, x + 1, y + 1)) return -1;
  if (o.ly == L_KEEP) return keep_get(x, y);
  if (o.z >= 0 && o.z < zs[((y >> 3) - (o.v.y >> 3)) * CMAX + ((x >> 3) - (o.v.x >> 3))]) return -1;
  return frame[(y - o.v.y) * VIEW_MAX + (x - o.v.x)];
}

void HostGrRect(CDC *dc, I64 x, I64 y, I64 w, I64 h) {
  Out o;
  if (w <= 0 || h <= 0) return;
  to_canvas(dc, &x, &y);
  if (!out_init(&o, dc, x, y, x + w, y + h)) return;
  int rop = o.c.c0.rop & 3;
  if (o.c.c1.rop & ROPBF_PROBABILITY_DITHER) {         /* GrRect() picks one color for a row */
    CColorROPU32 c = o.c;
    o.c.c1.rop = 0;
    for (I64 yy = o.r.y0; yy < o.r.y1; yy++) {
      o.c.c0.color = rnd16() < dc->dither_probability_u16 ? c.c1.color : c.c0.color;
      row(&o, o.r.x0, o.r.x1, yy, put_color);
    }
  } else if (o.ly == L_KEEP && !o.note && !(o.c.c1.rop & ROPBF_DITHER) && (rop == ROPB_EQU || rop == ROPB_MONO))
    keep_rect(&o);
  else
    area(&o, put_color);
  out_done(&o);
}

/* With a depth buffer: without one they are GrRect(). */
static void line_z(CDC *dc, I64 x1, I64 y1, I64 x2, I64 y2, I64 z1, I64 z2) {
  Out o;
  to_canvas(dc, &x1, &y1);
  to_canvas(dc, &x2, &y2);
  if (x2 < x1 || y2 < y1) {
    I64 t;
    t = x1, x1 = x2, x2 = t;
    t = y1, y1 = y2, y2 = t;
    t = z1, z1 = z2, z2 = t;
  }
  if (!out_init(&o, dc, x1, y1, x2 + 1, y2 + 1)) return;
  if (o.ly == L_FRAME) o.d = depth_find(dc->depth_buf);
  z1 += dc->win_task->scroll_z;
  z2 += dc->win_task->scroll_z;
  o.x = x1;
  o.y = y1;
  o.z0 = z1 << 32;
  o.dzx = x2 > x1 ? ((z2 - z1) << 32) / (x2 - x1) : 0;
  o.dzy = y2 > y1 ? ((z2 - z1) << 32) / (y2 - y1) : 0;
  area(&o, o.d ? put_depth : put_color);
  out_done(&o);
}

void HostGrHLine(CDC *dc, I64 x1, I64 x2, I64 y, I64 z1, I64 z2) { line_z(dc, x1, y, x2, y, z1, z2); }
void HostGrVLine(CDC *dc, I64 x, I64 y1, I64 y2, I64 z1, I64 z2) { line_z(dc, x, y1, x, y2, z1, z2); }

/* DCClipLine(): a thin line, one of whose ends at least is outside.  The
 * pixels are those Line() would step through without clipping.  Adam's
 * are not always: it moves the ends to the edge of the window first.  So
 * when the outside shows, this draws the line in the base too, and is
 * TRUE: there is no line left to draw. */
Bool HostGrLine(CDC *dc, I64 x1, I64 y1, I64 x2, I64 y2) {
  Out o;
  const Bool whole = view_out;
  to_canvas(dc, &x1, &y1);
  to_canvas(dc, &x2, &y2);
  if (!out_init(&o, dc, MinI64(x1, x2), MinI64(y1, y2), MaxI64(x1, x2) + 1, MaxI64(y1, y2) + 1)) return FALSE;
  const I64 big = 1LL << 30;
  if (llabs(x1) >= big || llabs(y1) >= big || llabs(x2) >= big || llabs(y2) >= big) return FALSE;
  I64 dx = x2 - x1, dy = y2 - y1, adx = llabs(dx), ady = llabs(dy), d = MaxI64(adx, ady), i0 = 0, i1 = d;
  /* the steps along the long side that are in the region */
  I64 from = adx >= ady ? x1 : y1, up = adx >= ady ? dx >= 0 : dy >= 0;
  I64 lo = adx >= ady ? o.r.x0 : o.r.y0, hi = adx >= ady ? o.r.x1 : o.r.y1;
  if (up) {
    i0 = MaxI64(i0, lo - from);
    i1 = MinI64(i1, hi - 1 - from);
  } else {
    i0 = MaxI64(i0, from - hi + 1);
    i1 = MinI64(i1, from - lo);
  }
  if (d) {
    if (adx >= ady) {
      dx = dx >= 0 ? 1LL << 32 : -(1LL << 32);
      dy = (dy << 32) / d;
    } else {
      dx = (dx << 32) / d;
      dy = dy >= 0 ? 1LL << 32 : -(1LL << 32);
    }
  }
  void (*const put)(Out *, I64, I64, I64, PutFn) = whole ? span : row;
  I64 x = (x1 << 32) + i0 * dx, y = (y1 << 32) + i0 * dy;
  for (I64 i = i0; i <= i1; i++, x += dx, y += dy) {
    I64 px = x >> 32, py = y >> 32;
    if (px >= o.r.x0 && px < o.r.x1 && py >= o.r.y0 && py < o.r.y1) put(&o, px, px + 1, py, put_color);
  }
  /* rounded down, the steps can end next to the end: that is a pixel too */
  if ((((x1 << 32) + d * dx) >> 32 != x2 || ((y1 << 32) + d * dy) >> 32 != y2) && x2 >= o.r.x0 && x2 < o.r.x1 &&
      y2 >= o.r.y0 && y2 < o.r.y1)
    put(&o, x2, x2 + 1, y2, put_color);
  out_done(&o);
  return whole;
}

void HostGrPutChar(CDC *dc, I64 x, I64 y, U8 ch) {
  Out o;
  to_canvas(dc, &x, &y);
  if (!out_init(&o, dc, x, y, x + FONT_WIDTH, y + FONT_HEIGHT)) return;
  o.font = (U8 *)&font_now()[ch];
  o.x = x;
  o.y = y;
  area(&o, put_char);
  out_done(&o);
}

void HostGrBlot(CDC *dc, I64 x, I64 y, CDC *img) {
  Out o;
  to_canvas(dc, &x, &y);
  if (!out_init(&o, dc, x, y, x + img->width, y + img->height) || !img->body) return;
  o.img = img;
  o.x = x;
  o.y = y;
  area(&o, put_img);
  out_done(&o);
}

/* GrFillTri0() steps through the rows (or columns, axis 1) from *_min to
 * *_max, those of the base and its window.  A triangle that goes outside
 * needs more of them.  And it leaves out the window's last one, which
 * would show as a gap next to the outside. */
void HostTriClip(CDC *dc, CD3I32 *p1, CD3I32 *p2, CD3I32 *p3, I64 *_min, I64 *_max, I64 axis) {
  if (!(dc->flags & DCF_SCRN_BITMAP)) return;
  Out o;
  I64 x0 = MinI64(p1->x, MinI64(p2->x, p3->x)), y0 = MinI64(p1->y, MinI64(p2->y, p3->y)),
      x1 = MaxI64(p1->x, MaxI64(p2->x, p3->x)), y1 = MaxI64(p1->y, MaxI64(p2->y, p3->y)), dx = 0, dy = 0;
  to_canvas(dc, &dx, &dy);
  if (!out_init(&o, dc, x0 + dx, y0 + dy, x1 + dx + 1, y1 + dy + 1)) {
    if (view_out) *_max = MaxI64(*_max, axis ? o.own.x1 - dx : o.own.y1 - dy);
    return;
  }
  *_min = MinI64(*_min, axis ? o.r.x0 - dx : o.r.y0 - dy);
  *_max = MaxI64(*_max, axis ? o.r.x1 - dx : o.r.y1 - dy);
}

/* DCFill(), of a whole screen DC: the outside too. */
void HostDCFill(CDC *dc, I64 val) {
  if (!(dc->flags & DCF_SCRN_BITMAP)) return;
  int ly = layer(dc);
  if (ly == L_KEEP)
    keep_clear((U8)val);
  else if (ly == L_FRAME && view_out) {
    HostView v = view;
    for (I64 y = 0; y < v.h; y++) memset(frame + y * VIEW_MAX, (U8)val, v.w);
  }
}

/* ------------------------------------------------------------ flood fill */

typedef struct Fill {
  Out o;
  Reg r;                                /* the whole region */
  U64 *seen;                            /* a bit for each pixel of r: 64 rows of a tile, then the next */
  I64 tiles;                            /* across r */
  U8 c;
  Bool not_color;
} Fill;

#define FILL_FAR 8192                   /* how far a fill goes when the canvas is used far and wide */

/* The pixel at x,y, or -1 where the window can't draw. */
static I64 fill_get(Fill *f, I64 x, I64 y) {
  const Reg *w = &f->o.own;
  if (x >= w->x0 && x < w->x1 && y >= w->y0 && y < w->y1) {
    if (f->o.zb >= 0 && f->o.zb < base_z[(y >> 3) * RAW_COLS + (x >> 3)]) return -1;
    return f->o.dc->body[y * f->o.dc->width_internal + x];
  }
  if (x < f->o.r.x0 || x >= f->o.r.x1 || y < f->o.r.y0 || y >= f->o.r.y1) return -1;
  if (f->o.ly == L_KEEP) return keep_get(x, y);
  if (f->o.z >= 0 && f->o.z < zs[((y >> 3) - (f->o.v.y >> 3)) * CMAX + ((x >> 3) - (f->o.v.x >> 3))]) return -1;
  return frame[(y - f->o.v.y) * VIEW_MAX + (x - f->o.v.x)];
}

static inline U64 *fill_seen(Fill *f, I64 x, I64 y) {
  x -= f->r.x0;
  y -= f->r.y0;
  return f->seen + (((y >> 6) * f->tiles + (x >> 6)) << 6) + (y & 63);
}

static Bool fill_match(Fill *f, I64 x, I64 y) {
  if (x < f->r.x0 || x >= f->r.x1 || y < f->r.y0 || y >= f->r.y1) return FALSE;
  if (*fill_seen(f, x, y) >> ((x - f->r.x0) & 63) & 1) return FALSE;
  I64 p = fill_get(f, x, y);
  return p >= 0 && (f->not_color ? p != f->c : p == f->c);
}

static void fill_put(Fill *f, I64 x, I64 y) {
  *fill_seen(f, x, y) |= 1ULL << ((x - f->r.x0) & 63);
  span(&f->o, x, x + 1, y, put_color);
}

/* GrFloodFill() where the fill can leave the base: all of it, inside
 * too, and the count of pixels.  FALSE: let TempleOS do it. */
Bool HostGrFloodFill(CDC *dc, I64 x, I64 y, Bool not_color, I64 *_cnt) {
  Fill f;
  I64 res = 0;
  int ly = layer(dc);
  if (!ly || (dc->flags & DCF_DONT_DRAW) || (ly == L_FRAME && !view_out)) return FALSE;
  to_canvas(dc, &x, &y);
  HostView v = view;
  f.r = (Reg){MinI64(v.x, 0), MinI64(v.y, 0), MaxI64(v.x + v.w, GR_WIDTH), MaxI64(v.y + v.h, GR_HEIGHT)};
  if (ly == L_KEEP) {                   /* and as far as there is anything to fill around */
    Reg b = keep_box, near = {x - FILL_FAR, y - FILL_FAR, x + FILL_FAR, y + FILL_FAR};
    if (b.x0 < b.x1)
      f.r = (Reg){MinI64(f.r.x0, b.x0 - 1), MinI64(f.r.y0, b.y0 - 1), MaxI64(f.r.x1, b.x1 + 1), MaxI64(f.r.y1, b.y1 + 1)};
    if ((f.r.x1 - f.r.x0) * (f.r.y1 - f.r.y0) > 4LL * FILL_FAR * FILL_FAR) reg_cut(&f.r, &near);
    if (f.r.x0 >= f.r.x1 || f.r.y0 >= f.r.y1) return FALSE;
  }
  if (in_base(f.r.x0, f.r.y0, f.r.x1, f.r.y1)) return FALSE;
  if (!out_init(&f.o, dc, f.r.x0, f.r.y0, f.r.x1, f.r.y1)) return FALSE;  /* its window stays in the base */
  *_cnt = 0;
  I64 p = fill_get(&f, x, y);
  if (p < 0) return TRUE;
  f.not_color = not_color;
  f.c = not_color ? dc->color.c0.color : (U8)p;
  if (not_color) {
    if (p == f.c) return TRUE;
  } else if (f.c == dc->color.c0.color && (!(dc->color.c1.rop & ROPBF_DITHER) || f.c == dc->color.c1.color))
    return TRUE;
  f.tiles = (f.r.x1 - f.r.x0 + 63) >> 6;
  f.seen = calloc(f.tiles * ((f.r.y1 - f.r.y0 + 63) >> 6), 64 * sizeof(U64));
  I64 cap = 4096, n = 0;
  struct { I32 x, y; } *stk = malloc(cap * sizeof(*stk));
  if (f.seen && stk) {
    stk[n].x = (I32)x;
    stk[n++].y = (I32)y;
    while (n) {
      n--;
      x = stk[n].x;
      y = stk[n].y;
      if (!fill_match(&f, x, y)) continue;
      while (fill_match(&f, x - 1, y)) x--;
      Bool up = FALSE, down = FALSE;    /* a run above, below, already has its seed */
      do {
        fill_put(&f, x, y);
        res++;
        if (n + 2 > cap) {
          void *q = realloc(stk, 2 * cap * sizeof(*stk));
          if (!q) break;
          stk = q;
          cap *= 2;
        }
        Bool m = fill_match(&f, x, y - 1);
        if (m && !up) {
          stk[n].x = (I32)x;
          stk[n++].y = (I32)(y - 1);
        }
        up = m;
        m = fill_match(&f, x, y + 1);
        if (m && !down) {
          stk[n].x = (I32)x;
          stk[n++].y = (I32)(y + 1);
        }
        down = m;
        x++;
      } while (fill_match(&f, x, y));
    }
  }
  free(stk);
  free(f.seen);
  out_done(&f.o);
  *_cnt = res;
  return TRUE;
}

/* ------------------------------------------------------------ frames */

/* The text cells in view, as GrUpdateTextBG() and GrUpdateTextFG() draw
 * the base's. */
static void text_draw(void) {
  const HostView v = view;
  const Bool blink = Blink(2.5);
  Reg c;
  view_cells(&v, &c);
  for (I64 cy = c.y0; cy < c.y1; cy++) {
    I64 y0 = MaxI64(cy * 8, v.y) - v.y, y1 = MinI64(cy * 8 + 8, v.y + v.h) - v.y;
    U32 *src = cells + (cy - c.y0) * CMAX - c.x0;
    for (int pass = 0; pass < 2; pass++)                 /* all backgrounds, then the characters */
      for (I64 cx = c.x0; cx < c.x1; cx++) {
        if (cell_in_base(cx, cy)) {
          cx = RAW_COLS - 1;
          continue;
        }
        U32 ch = src[cx];
        U8 at = ch >> 8;
        if (ch & ATTRF_SEL) at ^= 0xFF;
        if (ch & ATTRF_INVERT) at = at << 4 | at >> 4;
        if ((ch & ATTRF_BLINK) && blink) at = at << 4 | at >> 4;
        I64 x0 = MaxI64(cx * 8, v.x) - v.x, x1 = MinI64(cx * 8 + 8, v.x + v.w) - v.x;
        if (!pass) {
          for (I64 y = y0; y < y1; y++) memset(frame + y * VIEW_MAX + x0, at >> 4, x1 - x0);
          continue;
        }
        U64 glyph = font_now()[(U8)ch];
        if (ch & ATTRF_UNDERLINE) glyph |= 0xFFULL << 56;
        if (!glyph) continue;
        I64 sx = ch >> 16 & 31, sy = ch >> 21 & 31;       /* moved by a few pixels */
        if (sx & 16) sx -= 32;
        if (sy & 16) sy -= 32;
        for (I64 i = 0; i < 64; i++) {
          if (!(glyph >> i & 1)) continue;
          I64 x = cx * 8 + sx + (i & 7), y = cy * 8 + sy + (i >> 3);
          if (x >= v.x && x < v.x + v.w && y >= v.y && y < v.y + v.h && !in_base(x, y, x + 1, y + 1))
            frame[(y - v.y) * VIEW_MAX + (x - v.x)] = at & 15;
        }
      }
  }
}

/* --screen: the text in view, asked for from another thread.  It is
 * whole when the next frame starts. */
static pthread_mutex_t text_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t text_cv = PTHREAD_COND_INITIALIZER;
static Bool text_wanted;
static char *text_got;
char *raw_text(void);                                  /* kbd.c */

static char *cells_text(void) {
  const HostView v = view;
  Reg c;
  view_cells(&v, &c);
  size_t n = 0, end = 0;
  char *s = malloc((c.y1 - c.y0) * ((c.x1 - c.x0) * 3 + 1) + 1);
  for (I64 y = c.y0; s && y < c.y1; y++) {
    size_t keep = n;
    for (I64 x = c.x0; x < c.x1; x++) {
      U32 *p = HostTextCell(x, y);
      U8 ch = p ? (U8)*p : 0;
      n += utf8_cell(ch, s + n);
      if (ch > 1 && ch != ' ' && (ch < 14 || ch > ' ')) keep = n;
    }
    n = keep;                                          /* no blanks at the end of a line */
    s[n++] = '\n';
    if (n > 1 && s[n - 2] != '\n') end = n;           /* nor blank lines at the end */
  }
  if (s) s[end] = 0;
  return s;
}

static void text_give(void) {
  if (!__atomic_load_n(&text_wanted, __ATOMIC_ACQUIRE)) return;
  mu_lock(&text_mu);
  if (text_wanted) {
    text_wanted = FALSE;
    text_got = cells_text();
    pthread_cond_broadcast(&text_cv);
  }
  mu_unlock(&text_mu);
}

char *scrn_text(void) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;     /* asks at a time */
  char *res = NULL;
  struct timespec ts;
  mu_lock(&one);
  for (int i = 0; i < 40 && !res; i++) {
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += 50000000;
    if (ts.tv_nsec >= 1000000000) ts.tv_nsec -= 1000000000, ts.tv_sec++;
    mu_lock(&text_mu);
    text_wanted = TRUE;
    while (text_wanted && pthread_cond_timedwait(&text_cv, &text_mu, &ts) != ETIMEDOUT) {}
    res = text_got;
    text_got = NULL;
    text_wanted = FALSE;
    mu_unlock(&text_mu);
    if (!res && i >= 3) res = raw_text();              /* the debugger draws no frames */
  }
  mu_unlock(&one);
  return res;
}

/* GrUpdateTextBG(): a frame starts. */
void HostFrameStart(U32 *text_base, U16 *win_z_buf, U8 *keep_body, U8 *frame_body) {
#ifndef TOSRUN_RT
  hooks_check();
#endif
  base_text = text_base;
  base_z = win_z_buf;
  base_keep = keep_body;
  base_frame = frame_body;
  text_give();
  Reg all = {-FAR, -FAR, FAR, FAR};
  HostView v = view_get();
  if (memcmp(&v, &view, sizeof(v))) {
    view = v;
    view_out = !in_base(v.x, v.y, v.x + v.w, v.y + v.h);
    LBts(&sys_semas[SEMA_UPDATE_WIN_Z_BUF], 0);
    if (view_out) {                     /* until the windows are drawn */
      cells_fill(all, desktop_attr());
      zs_fill(all, 0);
    }
  }
  if (!view_out) return;
  text_draw();
  cells_fill(all, desktop_attr());
}

#ifdef TOSRUN_RT
/* A program's desktop: TempleOS's colors, and in the status line, where the
 * pull-down menu comes from, the program's name. */
extern const char rt_name[];
HC_THUNK(title_draw, 2, v);
__attribute__((used)) static void title_draw(CTask *task, CDC *dc) {
  for (I64 i = 0; rt_name[i] && i < GR_WIDTH / FONT_WIDTH - 2; i++) base_text[i + 1] = (U32)task->text_attr << 8 | (U8)rt_name[i];
}

void title_init(CTask *winmgr) {
  winmgr->text_attr = BLUE << 4 | WHITE;
  winmgr->draw_it = (void *)C2HC(title_draw, "ii", 'v');
}
#endif

/* DCBlotColor8(gr.dc2,gr.dc): what stays, over the frame. */
void HostKeepBlot(void) {
  if (!view_out || !keep) return;
  const HostView v = view;
  for (I64 ty = v.y & ~63LL; ty < v.y + v.h; ty += TILE)
    for (I64 tx = v.x & ~63LL; tx < v.x + v.w; tx += TILE) {
      if (tx < -LIM || ty < -LIM || tx >= LIM || ty >= LIM) continue;
      U8 c, *p = keep_rd(tile_num(tx, ty), &c);
      if (!p && c == TRANSPARENT) continue;
      Reg a = {tx, ty, tx + TILE, ty + TILE}, b = {v.x, v.y, v.x + v.w, v.y + v.h};
      reg_cut(&a, &b);
      for (I64 y = a.y0; y < a.y1; y++) {
        I64 x1 = a.x1;
        if (0 <= y && y < GR_HEIGHT && tx >= 0 && tx < GR_WIDTH) continue;     /* tiles line up with x=640 */
        U8 *d = frame + (y - v.y) * VIEW_MAX - v.x;
        if (!p) {
          memset(d + a.x0, c, x1 - a.x0);
          continue;
        }
        const U8 *s = p + ((y & 63) << 6) - tx;
        for (I64 x = a.x0; x < x1; x++)
          if (s[x] != TRANSPARENT) d[x] = s[x];
      }
    }
}

/* The finished frame's outside, for the window (vga.c): copies the rows
 * of the view that differ to dst, VIEW_MAX bytes each.  TRUE if any did. */
Bool canvas_take(U8 *dst, HostView *_v) {
  const HostView v = view;
  Bool changed = memcmp(&v, _v, sizeof(v)) != 0;
  *_v = v;
  if (!view_out) return changed;
  Bool all = changed;
  for (I64 y = 0; y < v.h; y++) {
    U8 *s = frame + y * VIEW_MAX, *d = dst + y * VIEW_MAX;
    I64 cy = y + v.y, from[2] = {0, 0}, to[2] = {v.w, 0};
    if (0 <= cy && cy < GR_HEIGHT) {
      to[0] = ClampI64(-v.x, 0, v.w);
      from[1] = ClampI64(GR_WIDTH - v.x, 0, v.w);
      to[1] = v.w;
    }
    for (int i = 0; i < 2; i++) {
      I64 n = to[i] - from[i];
      if (n <= 0 || (!all && !memcmp(s + from[i], d + from[i], n))) continue;
      memcpy(d + from[i], s + from[i], n);
      changed = TRUE;
    }
  }
  return changed;
}
