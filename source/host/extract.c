/* extract.c --- tos extract: the sprites, the pictures and the other data in
 * TempleOS's files.  It starts no TempleOS.
 *
 * A document or a source is text, a zero byte, and then its bins: draw.h.
 * The text has BI=NUM where it shows one.  A sprite with a mesh spins, as in
 * a document of TempleOS, so its picture is a GIF.
 *
 * tos extract batch draws many pictures.  Each request is a line on stdin,
 * then the bytes of the sprite or the .GR file:
 *     SIZE sprite|gr [options of tos extract]
 * In a word, %XX is the byte with this hexadecimal number.  The answers have
 * the same order, and one that went wrong doesn't end it.  Each is a line of
 * Lisp data, then the picture:
 *     (:index N :type png ... :bytes SIZE)
 *     (:index N :error "WHY")
 * tos extract expand --many reads names of files, one a line, and answers
 * with (:index N :bytes SIZE) and what is in them, or with an :error. */
#include "draw.h"
#include <errno.h>
#include <math.h>
#include <sys/stat.h>

#define ORG (1 << 16)              /* where a sprite is: as on a screen, right of 0 and below it, since I64s round towards 0 */
#define FRAMES 72                  /* of a mesh that spins */
#define ANIMATION_MAX (1LL << 24)  /* pixels of all frames together: larger ones get fewer */

/* ------------------------------------------------------------ files */

static const char *shown(const char *file) { return strcmp(file, "-") ? file : "stdin"; }

/* What is in a file, a .Z file expanded; or what comes on stdin, for "-".  That
 * has no name: it is expanded if it looks compressed. */
static U8 *file_need(const char *file, size_t *_size) {
  I64 size = 0;
  U8 *b;
  if (!strcmp(file, "-")) {
    U8 *const in = (U8 *)stdin_get(_size);
    if (!(b = host_expand(in, *_size, &size))) return errno == ENOMEM ? host_need(NULL) : in;
    free(in);
  } else if (!(b = host_text_get(file, &size))) host_die("can't read %s: %s", file, strerror(errno));
  *_size = size;
  return b;
}

/* To a file, or to stdout for NULL. */
static void put_out(const char *file, const Buf *b) {
  FILE *o = file ? fopen(file, "wb") : stdout;
  const Bool ok = o && fwrite(b->data, 1, b->len, o) == b->len;
  if ((o && file && fclose(o)) || !ok) host_die("can't write %s: %s", file ? file : "to stdout", strerror(errno));
}

int bins_get(const U8 *file, size_t size, Bin **_bins) {
  const U8 *text_end = memchr(file, 0, size);
  size_t at = text_end ? text_end + 1 - file : size;
  int n = 0;
  *_bins = NULL;
  while (size - at >= BIN_HEAD) {
    Bin b;
    memcpy(&b, file + at, BIN_HEAD);
    at = b.at = at + BIN_HEAD;
    b.have = MinI64(b.size, size - at);
    if (!(n & 15)) *_bins = host_need(realloc(*_bins, (n + 16) * sizeof b));
    (*_bins)[n++] = b;
    at += b.have;
  }
  return n;
}

/* The bins of a file that has some, and which of them is number num (NULL:
 * the first one). */
static int bins_need(const char *file, const U8 *data, size_t size, const char *num, Bin **_bins, const Bin **_b) {
  const int n = bins_get(data, size, _bins);
  char *e;
  if (!n) host_die("%s has no bins", shown(file));
  *_b = *_bins;
  if (!num) return n;
  const unsigned long long want = strtoull(num, &e, 10);
  if (*num < '0' || *num > '9' || *e) host_die("%s: that is no number of a bin", num);
  while (*_b < *_bins + n && (*_b)->num != want) ++*_b;
  if (*_b == *_bins + n) host_die("%s has no bin %s; tos extract list shows them", shown(file), num);
  return n;
}

/* ------------------------------------------------------------ Lisp data */

static void lisp_str(Buf *b, const char *s) {
  buf_u8(b, '"');
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') buf_u8(b, '\\');
    buf_u8(b, *s);
  }
  buf_u8(b, '"');
}

static const char *lisp_bool(Bool b) { return b ? "t" : "nil"; }

/* What a sprite is made of: :elements 2 ... :types (("color" . 1) ("line" . 1)) */
static void lisp_info(Buf *b, const SpriteInfo *info) {
  Bool any = FALSE;
  buf_print(b, ":elements %d :complete %s :vertices %lld :triangles %lld :types (", info->elems, lisp_bool(info->complete),
            (long long)info->vertices, (long long)info->tris);
  for (int i = 0; i < SPT_TYPES_NUM; i++)
    if (info->counts[i]) {
      buf_print(b, "%s(\"%s\" . %d)", any ? " " : "", spt_names[i], info->counts[i]);
      any = TRUE;
    }
  buf_u8(b, ')');
}

/* ------------------------------------------------------------ pictures */

/* Frame f of n, as DocRecalc() has it: a mesh turns around its origin. */
static void frame_draw(DC *dc, const Draw *o, int f, int n, const U8 *elems, size_t size) {
  const F64 t = n > 1 ? 2 * M_PI * f / n : o->time;
  dc_reset(dc);
  dc->color = (U32)o->color;
  dc->seed = 0x2545F491 + (U32)f * 7919;
  if (!dc->depth) {
    sprite3(dc, ORG, ORG, 0, elems, size);
    return;
  }
  for (int i = 0; i < 3; i++) mat_rot(dc->r, "ZYX"[i], t * o->rates[i]);
  dc->flags |= DCF_TRANSFORMATION;
  dc->x = dc->y = ORG;
  dc->z = GR_Z_ALL;
  sprite3(dc, 0, 0, 0, elems, size);
}

typedef struct Area { I64 x0, y0, x1, y1; } Area;

static void cover(Area *a, I64 x0, I64 y0, I64 x1, I64 y1) {
  a->x0 = MinI64(a->x0, x0);
  a->y0 = MinI64(a->y0, y0);
  a->x1 = MaxI64(a->x1, x1);
  a->y1 = MaxI64(a->y1, y1);
}

static void size_check(const Draw *o, I64 w, I64 h) {
  w *= o->scale;
  h *= o->scale;
  if (w * h > PICTURE_MAX) host_die("the picture would have %lld x %lld pixels; --scale and --max-size make it smaller", (long long)w, (long long)h);
}

/* Frames in the size and the format that are asked for, and what there is
 * to say about them. */
static void picture_put(Buf *out, Buf *header, const Draw *o, Image *frames, int n, int delay, const U32 pal[16]) {
  const char *kind = o->format ? o->format : n > 1 ? "gif" : "png";
  const I64 w = frames->width * o->scale, h = frames->height * o->scale;
  for (int f = 0; f < n && o->scale > 1; f++) {
    const Image big = image_scaled(&frames[f], o->scale);
    free(frames[f].px);
    frames[f] = big;
  }
  image_write(out, kind, frames, n, delay, pal);
  buf_print(header, "(:type %s :width %lld :height %lld :scale %d :bytes %zu", kind, (long long)w, (long long)h, o->scale, out->len);
}

/* A sprite, as a document has it: over its label.  FALSE: nothing is to be seen. */
static Bool sprite_picture(const U8 *elems, size_t size, const Draw *o, Buf *out, Buf *header) {
  const I64 label_w = o->label ? (I64)strlen(o->label) * FONT_WIDTH : 0, label_x = o->label_from_start ? 0 : -label_w, most = o->max_size / 2;
  SpriteInfo info;
  DC dc, label;
  sprite_info(elems, size, &info);
  dc_init(&dc);
  dc.depth = info.counts[SPT_MESH] || info.counts[SPT_SHIFTABLE_MESH];
  dc.dither = o->dither;
  dc.work_max = o->max_work;
  dc.flags = DCF_RECORD_EXTENTS;
  int n = !dc.depth || (o->format && !strcmp(o->format, "png")) ? 1 : o->frames ? o->frames : FRAMES, step = 1;
  for (int f = 0; f < n; f++) frame_draw(&dc, o, f, n, elems, info.size);
  Bool stopped = dc.stopped;
  Area a = {I32_MAX, I32_MAX, I32_MIN, I32_MIN};
  if (dc.min_x <= dc.max_x) a = (Area){dc.min_x - ORG, dc.min_y - ORG, dc.max_x - ORG, dc.max_y - ORG};
  if (label_w) cover(&a, label_x, 0, label_x + label_w - 1, FONT_HEIGHT - 1);
  if (a.x0 > a.x1 || a.x0 > most || a.y0 > most || a.x1 < -most || a.y1 < -most) return FALSE;
  if (o->grid) {
    cover(&a, 0, 0, FONT_WIDTH - 1, FONT_HEIGHT - 1);
    a = (Area){a.x0 & ~7LL, a.y0 & ~7LL, a.x1 | 7, a.y1 | 7};
  }
  a.x0 = ClampI64(a.x0 - o->margin, -most, most);
  a.y0 = ClampI64(a.y0 - o->margin, -most, most);
  a.x1 = ClampI64(a.x1 + o->margin, a.x0, most);
  a.y1 = ClampI64(a.y1 + o->margin, a.y0, most);
  const I64 w = a.x1 - a.x0 + 1, h = a.y1 - a.y0 + 1;
  size_check(o, w, h);
  if (n > 1) {                     /* every step-th frame, so that they still go around */
    const I64 fit = MaxI64(2, ANIMATION_MAX / (w * h * o->scale * o->scale));
    while (n / step > fit || n % step) step++;
  }
  const int num = n / step, delay = num < 2 ? 0 : o->delay ? o->delay * step : (int)(200 * M_PI / num + 0.5);

  dc_init(&label);
  if (label_w) {
    dc_canvas(&label, a.x0, a.y0, w, h);
    label.color = (U32)o->label_color;
    gr_print(&label, label_x, 0, (const U8 *)o->label);
  }
  Image *frames = host_need(calloc(num, sizeof *frames));
  dc.flags = 0;
  dc.work_max = o->max_work / num;
  for (int f = 0; f < num; f++) {
    dc.work = 0;
    dc.stopped = FALSE;
    dc_canvas(&dc, ORG + a.x0, ORG + a.y0, w, h);
    frame_draw(&dc, o, f * step, n, elems, info.size);
    stopped |= dc.stopped;
    for (I64 i = 0; i < w * h; i++) {
      if (dc.body[i] == TRANSPARENT && label_w) dc.body[i] = label.body[i];
      if (dc.body[i] == TRANSPARENT) dc.body[i] = (U8)o->bg;
    }
    frames[f] = (Image){w, h, dc.body};
    dc.body = NULL;
  }
  picture_put(out, header, o, frames, num, delay, pal_std);
  buf_print(header, " :x0 %lld :y0 %lld :frames %d :delay %d :mesh %s :aborted %s ", (long long)a.x0, (long long)a.y0, num, delay,
            lisp_bool(dc.depth), lisp_bool(stopped));
  lisp_info(header, &info);
  buf_put(header, ")\n", 2);
  for (int f = 0; f < num; f++) free(frames[f].px);
  free(frames);
  dc_free(&dc);
  dc_free(&label);
  return TRUE;
}

static void gr_picture(const U8 *file, size_t size, const Draw *o, Buf *out, Buf *header) {
  U32 pal[16];
  Image img;
  I64 w, h;
  if (!gr_file_size(file, size, &w, &h)) host_die("that is no .GR picture");
  size_check(o, w, h);
  if (!gr_file_get(file, size, &img, pal)) host_die("the .GR picture is damaged");
  for (I64 i = 0; i < w * h; i++)
    if (img.px[i] == TRANSPARENT) img.px[i] = (U8)o->bg;
  picture_put(out, header, o, &img, 1, 0, pal);
  buf_print(header, " :picture-width %lld :picture-height %lld)\n", (long long)w, (long long)h);
  free(img.px);
}

/* ------------------------------------------------------------ tos extract WHAT */

static Buf picture, header, answer;

/* tos extract sprite FILE [NUM], or - for a sprite on stdin; and gr */
static int draw_one(const char *file, const char *num, Bool is_gr) {
  size_t size;
  const Bool bare = !is_gr && !strcmp(file, "-") && !num;       /* a sprite, and no file that has some */
  U8 *data = bare ? (U8 *)stdin_get(&size) : file_need(file, &size);
  Bin all = {.have = size}, *bins = NULL;
  const Bin *b = &all;
  if (is_gr) gr_picture(data, size, &opts.draw, &picture, &header);
  else {
    if (!bare) bins_need(file, data, size, num, &bins, &b);
    if (!sprite_picture(data + b->at, b->have, &opts.draw, &picture, &header)) {
      if (bare) host_log("tos: there is nothing to draw in it");
      else host_log("tos: there is nothing to draw in bin %u of %s", b->num, shown(file));
      return 1;
    }
  }
  if (opts.draw.header) put_out(NULL, &header);
  put_out(opts.output, &picture);
  return 0;
}

/* tos extract all FILE DIR: DIR/Name.DD-3.png, and so on.  Prints which. */
static int draw_all(const char *file, const char *dir) {
  size_t size;
  U8 *data = file_need(file, &size);
  Bin *bins;
  const Bin *b;
  const int n = bins_need(file, data, size, NULL, &bins, &b);
  const char *slash = strrchr(shown(file), '/'), *base = slash ? slash + 1 : shown(file);
  int drawn = 0;
  if (mkdir(dir, 0777) && errno != EEXIST) host_die("can't make %s: %s", dir, strerror(errno));
  for (; b < bins + n; b++) {
    char *path;
    picture.len = header.len = 0;
    if (!sprite_picture(data + b->at, b->have, &opts.draw, &picture, &header)) continue;
    if (asprintf(&path, "%s/%s-%u.%.3s", dir, base, b->num, (char *)header.data + strlen("(:type ")) < 0) host_need(NULL);
    put_out(path, &picture);
    if (opts.draw.header) printf("%s %.*s", path, (int)header.len, (char *)header.data);
    else puts(path);
    free(path);
    drawn++;
  }
  if (!drawn) host_log("tos: there is nothing to draw in %s", shown(file));
  return !drawn;
}

/* tos extract list FILE */
static void list(const char *file) {
  size_t size;
  U8 *data = file_need(file, &size);
  Bin *bins;
  const int n = bins_get(data, size, &bins);
  buf_u8(&answer, '(');
  for (const Bin *b = bins; b < bins + n; b++) {
    SpriteInfo info;
    sprite_info(data + b->at, b->have, &info);
    buf_print(&answer, "%s(:num %u :flags %u :size %u :use-count %u :offset %zu :truncated %s :sprite-bytes %zu ", b > bins ? "\n " : "", b->num,
              b->flags, b->size, b->use_cnt, b->at, lisp_bool(b->have < b->size), info.size);
    lisp_info(&answer, &info);
    buf_u8(&answer, ')');
  }
  buf_put(&answer, ")\n", 2);
  put_out(NULL, &answer);
}

/* tos extract raw FILE NUM */
static int raw(const char *file, const char *num) {
  size_t size;
  U8 *data = file_need(file, &size);
  Bin *bins;
  const Bin *b;
  bins_need(file, data, size, num, &bins, &b);
  put_out(NULL, &(Buf){.data = data + b->at, .len = b->have});
  if (b->have == b->size) return 0;
  host_log("tos: %s is cut off: bin %u has %zu of its %u bytes", shown(file), b->num, b->have, b->size);
  return host_failed;
}

/* ------------------------------------------------------------ many at once */

static int answers;

/* (:index N, then what fn makes of the rest: the answer to one request.  It
 * may end with host_die(). */
static void answer_one(void (*fn)(void *arg), void *arg) {
  jmp_buf back;
  answer.len = 0;
  buf_print(&answer, "(:index %d ", answers);
  if (setjmp(back)) {
    host_die_to = NULL;
    answer.len = 0;
    buf_print(&answer, "(:index %d :error ", answers);
    lisp_str(&answer, host_die_why);
    buf_put(&answer, ")\n", 2);
  } else {
    host_die_to = &back;
    fn(arg);
    host_die_to = NULL;
  }
  put_out(NULL, &answer);
  if (fflush(stdout)) host_die("can't write to stdout: %s", strerror(errno));
  answers++;
}

typedef struct Request {
  char *words[64];
  int n;
  U8 *data;
  size_t size;
} Request;

static void request(void *arg) {
  const Request *r = arg;
  opts_request(r->n, (char **)r->words);
  picture.len = header.len = 0;
  if (!strcmp(opts.words[0], "gr")) gr_picture(r->data, r->size, &opts.draw, &picture, &header);
  else if (!sprite_picture(r->data, r->size, &opts.draw, &picture, &header)) host_die("there is nothing to draw");
  buf_put(&answer, header.data + 1, header.len - 1);
  buf_put(&answer, picture.data, picture.len);
}

static void unescape(char *s) {
  char *d = s;
  int ch, used;
  while (*s) {
    used = 0;
    if (*s == '%' && s[1] && s[2] && sscanf(s + 1, "%2x%n", &ch, &used) == 1 && used == 2) {
      *d++ = (char)ch;
      s += 3;
    } else
      *d++ = *s++;
  }
  *d = 0;
}

static void batch(void) {
  char *line = NULL, *rest, *e;
  size_t cap = 0, cap_data = 0;
  Request r = {0};
  while (getline(&line, &cap, stdin) > 0) {
    line[strcspn(line, "\n")] = 0;
    char *w = strtok_r(line, " ", &rest);
    const long long size = w ? strtoll(w, &e, 10) : -1;
    if (size < 0 || *e || size > 1 << 30) host_die("request %d doesn't begin with the size of its data: %.40s", answers, w ? w : "");
    r.size = size;
    if (r.size > cap_data || !r.data) r.data = host_need(realloc(r.data, cap_data = r.size + 1));
    if (fread(r.data, 1, r.size, stdin) != r.size) host_die("request %d has less data than it says", answers);
    r.n = 0;
    while (r.n < ARRAY_LEN(r.words) && (w = strtok_r(NULL, " ", &rest))) {
      unescape(w);
      r.words[r.n++] = w;
    }
    answer_one(request, &r);
  }
}

static void expanded(void *arg) {
  size_t size;
  U8 *b = file_need(arg, &size);
  buf_print(&answer, ":bytes %zu)\n", size);
  buf_put(&answer, b, size);
  free(b);
}

static void expand_many(void) {
  char *line = NULL;
  size_t cap = 0;
  while (getline(&line, &cap, stdin) > 0) {
    line[strcspn(line, "\n")] = 0;
    answer_one(expanded, line);
  }
}

int extract_main(void) {
  const char *what = opts.words[0], *file = opts.words[1], *more = opts.words[2];
  int status = 0;
  if (!strcmp(what, "list")) list(file);
  else if (!strcmp(what, "sprite") || !strcmp(what, "gr")) status = draw_one(file, more, what[0] == 'g');
  else if (!strcmp(what, "all")) status = draw_all(file, more);
  else if (!strcmp(what, "raw")) status = raw(file, more);
  else if (!strcmp(what, "batch")) batch();
  else if (opts.many) expand_many();
  else {
    Buf b = {0};
    b.data = file_need(file, &b.len);
    put_out(NULL, &b);
  }
  return host_out(status);
}
