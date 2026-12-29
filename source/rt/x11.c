/* x11.c --- the window of a program: the view, scaled to fit, and the
 * keyboard and mouse that go with it.
 *
 * A program that is to run anywhere can't count on a library for this,
 * so it talks to the X server itself, over its socket.  (Under Wayland
 * that is Xwayland.)  A thread of its own does it all: it draws the
 * picture (scrn_get(), host/vga.c) whenever that changed, turns keys into
 * PC scan codes and the mouse into mouse interrupts. */
#include "../kernel/kernel.h"
#include "../host/host.h"
#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

extern const char rt_name[];
HostView host_win;                 /* tosrun -o with --window, or --scale */
I64 host_scale;

static int fd = -1, wake_fd = -1;
static U32 pending;                /* wake_fd has been told */

/* The picture changed (host/vga.c). */
void rt_show(void) {
  U64 one = 1;
  if (wake_fd >= 0 && !__atomic_exchange_n(&pending, 1, __ATOMIC_ACQ_REL)) (void)!write(wake_fd, &one, 8);
}

/* ------------------------------------------------------------ requests */

static U8 obuf[8192];
static I64 no;
static Bool gone;                  /* the server has hung up */
static U16 seq;

static void send_now(const void *p, I64 n) {
  for (const U8 *b = p; n && !gone;) {
    I64 k = write(fd, b, n);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) gone = TRUE;
    else b += k, n -= k;
  }
}

static void flush(void) {
  send_now(obuf, no);
  no = 0;
}

static void put(const void *p, I64 n) {
  if (no + n > (I64)sizeof obuf) flush();
  if (n > (I64)sizeof obuf) {
    send_now(p, n);
    return;
  }
  memcpy(obuf + no, p, n);
  no += n;
}

/* Request op: the byte after that, n words, and nb bytes at the end. */
static void request(U8 op, U8 b, I64 n, const U32 *a, const void *bytes, I64 nb) {
  U32 head = op | (U32)b << 8 | (U32)(1 + n + (nb + 3) / 4) << 16, zero = 0;
  put(&head, 4);
  put(a, 4 * n);
  if (nb) put(bytes, nb);
  put(&zero, -nb & 3);
  seq++;
}
#define REQ(op, b, ...)                             \
  do {                                              \
    const U32 a_[] = {__VA_ARGS__ __VA_OPT__(,) 0}; \
    request(op, b, ARRAY_LEN(a_) - 1, a_, "", 0);   \
  } while (0)
#define TWO(lo, hi) ((U32)(U16)(lo) | (U32)(U16)(hi) << 16)

/* ------------------------------------------------------------ answers and events */

static U8 ibuf[4096];
static I64 ni, used;

/* n bytes that must come.  FALSE: the server is gone. */
static Bool take(void *p, I64 n) {
  U8 *d = p;
  while (n) {
    if (used == ni) {
      used = ni = 0;
      I64 k = read(fd, ibuf, sizeof ibuf);
      if (k < 0 && errno == EINTR) continue;
      if (k <= 0) {
        gone = TRUE;
        return FALSE;
      }
      ni = k;
    }
    I64 k = MinI64(n, ni - used);
    if (d) memcpy(d, ibuf + used, k), d += k;
    used += k;
    n -= k;
  }
  return TRUE;
}

/* The next event, or the 32 bytes that every answer has. */
static Bool next(U8 e[32]) { return take(e, 32); }

static U16 failed;                 /* the last request that was one too many */
static void event(const U8 *e);

/* The answer to the last request; *more: what comes after the 32 bytes,
 * malloc'ed.  FALSE: it was an error. */
static Bool answer(U8 r[32], U32 **more) {
  flush();
  for (;;) {
    if (!next(r)) return FALSE;
    if (r[0] > 1) {
      event(r);
      continue;
    }
    if (!r[0]) failed = *(U16 *)(r + 2);
    I64 n = r[0] ? 4 * (I64)*(U32 *)(r + 4) : 0;
    Bool mine = *(U16 *)(r + 2) == seq;
    if (mine && more && r[0]) {
      *more = malloc(n + 1);
      if (!*more) gone = TRUE;
      return *more && take(*more, n);
    }
    if (n && !take(NULL, n)) return FALSE;
    if (mine) return r[0];
  }
}

static U32 atom(const char *name) {
  U8 r[32];
  U32 a = (U32)strlen(name);
  request(16, 0, 1, &a, name, a);
  return answer(r, NULL) ? *(U32 *)(r + 8) : 0;
}

/* The number of an extension's requests, or 0; *event: of its first event. */
static U8 extension(const char *name, U8 *event) {
  U8 r[32];
  U32 a = (U32)strlen(name);
  request(98, 0, 1, &a, name, a);
  if (!answer(r, NULL) || !r[8]) return 0;
  if (event) *event = r[10];
  return r[9];
}

/* ------------------------------------------------------------ the connection */

static U32 id_next, id_mask, root, visual, masks[3];
static I64 root_w, root_h, depth, bpp, max_req;
static Bool local, big_end;
static U8 key_min, key_max;

static U32 id_new(void) {
  static U32 k;
  return id_next | (k++ & id_mask);
}

/* The server's password for display number num, from ~/.Xauthority. */
static I64 cookie(const char *num, U8 out[16]) {
  char name[4200];
  I64 size, best = 0;
  struct utsname u;
  const char *e = getenv("XAUTHORITY"), *home = getenv("HOME");
  if (!e) snprintf(name, sizeof name, "%s/.Xauthority", home ? home : "");
  U8 *b = host_file_get(e ? e : name, &size), *p = b, *end = b + (b ? size : 0);
  uname(&u);
  while (p && p + 2 <= end) {
    struct { U8 *s; I64 n; } f[4];           /* address, display number, name, data */
    I64 family = p[0] << 8 | p[1];
    p += 2;
    for (int i = 0; i < 4; i++) {
      f[i].n = p + 2 <= end ? p[0] << 8 | p[1] : 0;
      f[i].s = p + 2;
      p += 2 + f[i].n;
      if (p > end) goto over;
    }
    if (f[2].n != 18 || memcmp(f[2].s, "MIT-MAGIC-COOKIE-1", 18) || f[3].n != 16) continue;
    if (f[1].n && (f[1].n != (I64)strlen(num) || memcmp(f[1].s, num, f[1].n))) continue;
    I64 good = family == 65535 || (family == 256 && f[0].n == (I64)strlen(u.nodename) && !memcmp(f[0].s, u.nodename, f[0].n)) ? 2 : 1;
    if (good <= best) continue;
    best = good;
    memcpy(out, f[3].s, 16);
  }
over:
  free(b);
  return best ? 16 : 0;
}

/* A socket to $DISPLAY: [HOST]:NUMBER[.SCREEN]. */
static Bool dial(const char *d, char *num) {
  const char *c = d ? strrchr(d, ':') : NULL;
  if (!c || c[1] < '0' || c[1] > '9') return FALSE;
  I64 n = 0, len = c - d;
  for (const char *p = c + 1; *p >= '0' && *p <= '9'; p++) n = n * 10 + *p - '0';
  snprintf(num, 16, "%ld", (long)(n & 0xFFFF));
  local = !len || (len == 4 && !strncmp(d, "unix", 4));
  if (local) {
    for (int hidden = 0; hidden < 2; hidden++) {       /* the file, or Linux's name without one */
      struct sockaddr_un a = {.sun_family = AF_UNIX};
      I64 k = snprintf(a.sun_path + hidden, sizeof a.sun_path - 1, "/tmp/.X11-unix/X%s", num);
      fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
      if (!connect(fd, (struct sockaddr *)&a, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + hidden + k + !hidden))) return TRUE;
      close(fd);
    }
    return FALSE;
  }
  U32 ip = 0, part = 0;                      /* ssh -X makes it localhost:10.0 */
  if (len == 9 && !strncmp(d, "localhost", 9)) ip = 0x7F000001;
  else
    for (I64 i = 0; i <= len; i++) {
      if (i == len || d[i] == '.') ip = ip << 8 | (part & 255), part = 0;
      else if (d[i] >= '0' && d[i] <= '9') part = part * 10 + d[i] - '0';
      else return FALSE;
    }
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((U16)(6000 + n)), .sin_addr.s_addr = htonl(ip)};
  fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (!connect(fd, (struct sockaddr *)&a, sizeof a)) return TRUE;
  close(fd);
  return FALSE;
}

static const char *greet(const char *num) {
  U8 key[16], r[8];
  I64 n = cookie(num, key);
  U16 hello[6] = {'l', 11, 0, (U16)(n ? 18 : 0), (U16)n, 0};
  put(hello, 12);
  if (n) put("MIT-MAGIC-COOKIE-1\0", 20), put(key, 16);
  flush();
  if (!take(r, 8)) return "the X server hung up";
  I64 size = 4 * (I64)*(U16 *)(r + 6);
  U8 *s = malloc(size + 64);
  if (!s || !take(s, size)) return "the X server hung up";
  if (r[0] != 1) return "the X server lets no one in without a key";
  id_next = *(U32 *)(s + 4);
  id_mask = *(U32 *)(s + 8);
  max_req = *(U16 *)(s + 18);
  big_end = s[22];
  key_min = s[26];
  key_max = s[27];
  U8 *formats = s + 32 + ((*(U16 *)(s + 16) + 3) & ~3), *scr = formats + 8 * s[21];
  root = *(U32 *)scr;
  root_w = *(U16 *)(scr + 20);
  root_h = *(U16 *)(scr + 22);
  visual = *(U32 *)(scr + 32);
  depth = scr[38];
  for (int i = 0; i < s[21]; i++)
    if (formats[8 * i] == depth) bpp = formats[8 * i + 1] / 8;
  U8 *p = scr + 40;
  for (int i = 0; i < scr[39]; i++) {
    U8 *v = p + 8;
    for (int k = 0; k < *(U16 *)(p + 2); k++, v += 24)
      if (*(U32 *)v == visual && (v[4] == 4 || v[4] == 5)) memcpy(masks, v + 8, 12);
    p = v;
  }
  free(s);
  return masks[0] && bpp >= 2 && bpp <= 4 ? NULL : "the X server's screen has too few colors";
}

/* ------------------------------------------------------------ keys */

static U16 sc_of[256];             /* the PC's code of each of the server's: HK_E0 for those after an E0 */
static U8 down[32];

/* Today's servers number the keys as Linux does, plus 8; Linux in turn
 * took most of the PC's codes. */
static void keys_linux(void) {
  static const U8 ext[32] = {0x1C, 0x1D, 0x35, 0x37, 0x38, 0, 0x47, 0x48, 0x49, 0x4B, 0x4D, 0x4F, 0x50, 0x51, 0x52, 0x53,
                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x5B, 0x5C, 0x5D};       /* 96 to 127 */
  for (int i = 1; i < 89; i++) sc_of[i + 8] = (U16)i;
  for (int i = 0; i < 32; i++)
    if (ext[i]) sc_of[96 + i + 8] = HK_E0 | ext[i];
  sc_of[119 + 8] = HK_PAUSE;
}

/* The others: by what is on the keys, on an American keyboard. */
static void keys_by_symbol(const U32 *syms, I64 per) {
  static const struct { U8 sc; char s[13]; } rows[] = {
      {2, "1234567890-="}, {16, "qwertyuiop[]"}, {30, "asdfghjkl;'`"}, {43, "\\zxcvbnm,./"}, {57, " "}};
  static const U16 others[][2] = {           /* 0xFF__ */
      {0x1B, 1}, {8, 14}, {9, 15}, {13, 28}, {0xE3, 29}, {0xE1, 42}, {0xE2, 54}, {0xAA, 55}, {0xE9, 56}, {0xE5, 58}, {0x7F, 69},
      {0x14, 70}, {0xAD, 74}, {0xAB, 78}, {0x95, 71}, {0x97, 72}, {0x9A, 73}, {0x96, 75}, {0x9D, 76}, {0x98, 77}, {0x9C, 79},
      {0x99, 80}, {0x9B, 81}, {0x9E, 82}, {0x9F, 83}, {0xC8, 87}, {0xC9, 88}, {0x13, HK_PAUSE}, {0x8D, HK_E0 | 28},
      {0xE4, HK_E0 | 29}, {0xAF, HK_E0 | 53}, {0x61, HK_E0 | 55}, {0xEA, HK_E0 | 56}, {0x50, HK_E0 | 71}, {0x52, HK_E0 | 72},
      {0x55, HK_E0 | 73}, {0x51, HK_E0 | 75}, {0x53, HK_E0 | 77}, {0x57, HK_E0 | 79}, {0x54, HK_E0 | 80}, {0x56, HK_E0 | 81},
      {0x63, HK_E0 | 82}, {0xFF, HK_E0 | 83}, {0xEB, HK_E0 | 91}, {0xEC, HK_E0 | 92}, {0x67, HK_E0 | 93}};
  for (int k = key_min; k <= key_max; k++) {
    U32 s = syms[(k - key_min) * per];
    if (s >= 'A' && s <= 'Z') s += 'a' - 'A';
    sc_of[k] = s >= 0xFFBE && s <= 0xFFC7 ? (U16)(s - 0xFFBE + 59) : 0;      /* F1 to F10 */
    for (size_t i = 0; i < ARRAY_LEN(rows); i++) {
      const char *at = s && s < 128 ? strchr(rows[i].s, (int)s) : NULL;
      if (at) sc_of[k] = (U16)(rows[i].sc + (at - rows[i].s));
    }
    for (size_t i = 0; i < ARRAY_LEN(others); i++)
      if (s == (0xFF00u | others[i][0])) sc_of[k] = others[i][1];
  }
}

static void keys_init(void) {
  U8 r[32];
  U32 *syms;
  I64 per;
  REQ(101, 0, key_min | (U32)(key_max - key_min + 1) << 8);
  keys_linux();
  if (!answer(r, &syms) || !(per = r[1])) return;
#define SYM(k) ((k) >= key_min && (k) <= key_max ? syms[((k) - key_min) * per] : 0)
  if (SYM(9) != 0xFF1B || SYM(36) != 0xFF0D || SYM(111) != 0xFF52) keys_by_symbol(syms, per);      /* Esc, Enter, Up */
  free(syms);
}

static void key(U8 k, Bool up) {
  if (up != (Bool)Bt(down, k)) return;      /* the server's own repeat: host_key() does that */
  BEqu(down, k, !up);
  if (sc_of[k]) host_key(sc_of[k], up);
}

/* ------------------------------------------------------------ the picture */

static U32 win, gc;
static I64 win_w, win_h;           /* the window */
static HostFrame shown;
static I64 at_x, at_y, w, h;       /* where in it the picture is */
static U8 *img;                    /* w * h pixels, as the server wants them */
static size_t img_cap;
static U8 shm, shm_event;          /* the MIT-SHM extension: memory shared with the server */
static U32 shm_seg;
static Bool busy;                  /* it still reads there */
static U16 shm_put;                /* the request for that */

static Bool shm_get(size_t n) {
  U8 r[32];
  if (img) {
    REQ(shm, 2, shm_seg);
    shmdt(img);
  }
  img = NULL;
  int id = shmget(IPC_PRIVATE, n, IPC_CREAT | 0600);
  if (id < 0) return FALSE;
  void *p = shmat(id, NULL, 0);
  if (p != (void *)-1) {
    shm_seg = id_new();
    REQ(shm, 1, shm_seg, (U32)id, 0);
    U16 attach = seq;
    failed = (U16)(attach - 1);
    REQ(43, 0);                    /* just to get an answer: an error of the other comes before */
    if (answer(r, NULL) && failed != attach) img = p;
    else shmdt(p);
  }
  shmctl(id, IPC_RMID, NULL);      /* it goes when both have let go of it */
  return img != NULL;
}

static Bool img_room(size_t n) {
  if (n <= img_cap) return TRUE;
  n += n / 4;
  img_cap = n;
  if (shm && shm_get(n)) return TRUE;
  shm = 0;                         /* another machine's server, or one in a box: send the pixels */
  free(img);
  if (!(img = malloc(n))) img_cap = 0;
  return img != NULL;
}

/* 0xRRGGBB as a pixel of the server's. */
static U32 pixel(U32 rgb) {
  U32 p = 0;
  for (int i = 0; i < 3; i++) {
    U32 c = rgb >> (16 - 8 * i) & 255, max = masks[i] >> __builtin_ctz(masks[i] | 1U << 31);
    p |= (U32)(((U64)c * max + 127) / 255) << __builtin_ctz(masks[i] | 1U << 31);
  }
  return !big_end ? p : bpp == 2 ? (U32)__builtin_bswap16((U16)p) : __builtin_bswap32(p) >> (32 - 8 * bpp);
}

static inline void pixel_put(U8 *d, I64 x, U32 p) {
  if (bpp == 4) ((U32 *)d)[x] = p;
  else if (bpp == 2) ((U16 *)d)[x] = (U16)p;
  else memcpy(d + 3 * x, &p, 3);
}

/* The picture as w x h pixels.  Smaller than it is, each is the mean of
 * those it stands for, or thin lines would vanish. */
static void scale(I64 stride) {
  const HostView v = shown.v;
  U32 pix[16];
  for (int i = 0; i < 16; i++) pix[i] = pixel(shown.pal[i]);
  if (w < v.w || h < v.h) {
    for (I64 y = 0; y < h; y++)
      for (I64 x = 0; x < w; x++) {
        I64 x0 = x * v.w / w, x1 = MaxI64(x0 + 1, (x + 1) * v.w / w), y0 = y * v.h / h, y1 = MaxI64(y0 + 1, (y + 1) * v.h / h);
        U32 sum[3] = {0}, n = (U32)((x1 - x0) * (y1 - y0));
        for (I64 b = y0; b < y1; b++)
          for (I64 a = x0; a < x1; a++) {
            U32 c = shown.pal[shown.px[b * v.w + a]];
            sum[0] += c >> 16, sum[1] += c >> 8 & 255, sum[2] += c & 255;
          }
        pixel_put(img + y * stride, x, pixel(sum[0] / n << 16 | sum[1] / n << 8 | sum[2] / n));
      }
    return;
  }
  for (I64 y = 0, last = -1; y < h; y++) {
    U8 *d = img + y * stride;
    I64 sy = y * v.h / h;
    if (sy == last) {
      memcpy(d, d - stride, stride);
      continue;
    }
    const U8 *s = shown.px + sy * v.w;
    U64 at = 0, step = ((U64)v.w << 32) / w + 1;
    for (I64 x = 0; x < w; x++, at += step) pixel_put(d, x, pix[s[at >> 32]]);
    last = sy;
  }
}

static void present(void) {
  if (!scrn_get(&shown)) return;
  const HostView v = shown.v;
  I64 nw = win_w, nh = win_w * v.h / v.w;
  if (nh > win_h) nh = win_h, nw = win_h * v.w / v.h;
  nw = MaxI64(nw, 1), nh = MaxI64(nh, 1);
  I64 nx = (win_w - nw) / 2, ny = (win_h - nh) / 2, stride = (nw * bpp + 3) & ~3;
  if (nx != at_x || ny != at_y || nw != w || nh != h) REQ(61, 0, win, 0, 0);      /* clear what is around it */
  at_x = nx, at_y = ny, w = nw, h = nh;
  if (!img_room((size_t)(stride * h))) return;
  scale(stride);
  if (shm) {
    REQ(shm, 3, win, gc, TWO(w, h), 0, TWO(w, h), TWO(at_x, at_y), (U32)depth | 2 << 8 | 1 << 16, shm_seg, 0);
    busy = TRUE;
    shm_put = seq;
    return;
  }
  I64 rows = MaxI64((max_req * 4 - 24) / stride, 1);
  for (I64 y = 0; y < h; y += rows) {
    I64 n = MinI64(rows, h - y);
    const U32 a[] = {win, gc, TWO(w, n), TWO(at_x, at_y + y), (U32)depth << 8};
    request(72, 2, 5, a, img + y * stride, n * stride);
  }
}

/* The server didn't take the shared picture: from now on it gets the pixels. */
static void shm_off(void) {
  busy = FALSE;
  shm = 0;
  shmdt(img);
  img = NULL;
  img_cap = 0;
  shown.gen = vga_gen - 1;
}

/* ------------------------------------------------------------ the window */

static U32 wm_protocols, wm_delete;

static void event(const U8 *e) {
  I64 x = *(I16 *)(e + 24), y = *(I16 *)(e + 26);
  switch (e[0] & 127) {
    case 2: case 3: key(e[1], (e[0] & 127) == 3); break;
    case 4: case 5: case 6:
      if (!w || !shown.v.w) break;
      host_ms_move(shown.v.x + (x - at_x) * shown.v.w / w, shown.v.y + (y - at_y) * shown.v.h / h);
      if ((e[0] & 127) == 6) break;
      static const U8 bttns[10] = {0, 1, 4, 2, 0, 0, 0, 0, 8, 16};
      if (e[1] == 4 || e[1] == 5) {
        if ((e[0] & 127) == 4) host_ms_wheel(e[1] == 4 ? -1 : 1);
      } else if (e[1] < 10 && bttns[e[1]])
        host_ms_bttn(bttns[e[1]], (e[0] & 127) == 4);
      break;
    case 10:                       /* the keys go to another window now, and so would their being let go */
      for (int k = 0; k < 256; k++) key((U8)k, TRUE);
      break;
    case 12: shown.gen = vga_gen - 1; break;
    case 22:
      win_w = MaxI64(*(U16 *)(e + 20), 1);
      win_h = MaxI64(*(U16 *)(e + 22), 1);
      if (view_fit) view_fit_to(win_w, win_h);
      shown.gen = vga_gen - 1;
      break;
    case 33:
      if (*(U32 *)(e + 8) == wm_protocols && *(U32 *)(e + 12) == wm_delete) tosrun_exit(0);
      break;
    default:
      if (shm && (e[0] & 127) == shm_event) busy = FALSE;
  }
}

static void property(U32 name, U32 type, I64 bits, const void *v, I64 n) {
  const U32 a[] = {win, name, type, (U32)bits, (U32)n};
  request(18, 0, 5, a, v, n * bits / 8);
}

/* As large as fits the screen in whole steps, or at all, if the program
 * was not made with --window or --scale. */
static void window_make(void) {
  HostView v = view_get();
  I64 k = host_scale ? host_scale : MinI64((root_w - 64) / v.w, (root_h - 96) / v.h), len = (I64)strlen(rt_name);
  win_w = v.w * k, win_h = v.h * k;
  if (k < 1) {
    F64 f = MinI64((root_w - 64) * 1000 / v.w, (root_h - 96) * 1000 / v.h) / 1000.0;
    win_w = MaxI64((I64)(v.w * f), 64), win_h = MaxI64((I64)(v.h * f), 64);
  }
  I64 x = (root_w - win_w) / 2, y = (root_h - win_h) / 2;
  if (host_win.w) win_w = host_win.w, win_h = host_win.h, x = host_win.x, y = host_win.y;
  if (view_fit) view_fit_to(win_w, win_h);
  U32 pm = id_new(), pgc = id_new(), cursor = id_new();
  win = id_new(), gc = id_new();
  REQ(53, 1, pm, root, TWO(8, 8));                       /* no pointer: TempleOS draws its own */
  REQ(55, 0, pgc, pm, 0);
  REQ(70, 0, pm, pgc, 0, TWO(8, 8));
  REQ(93, 0, cursor, pm, pm, 0, 0, 0, 0);
  REQ(1, 0, win, root, TWO(x, y), TWO(win_w, win_h), TWO(0, 1), 0,
      1 << 1 | 1 << 11 | 1 << 14, pixel(0), 1 | 2 | 4 | 8 | 1 << 6 | 1 << 15 | 1 << 17 | 1 << 21, cursor);
  REQ(55, 0, gc, win, 0);
  wm_protocols = atom("WM_PROTOCOLS"), wm_delete = atom("WM_DELETE_WINDOW");
  U32 utf8 = atom("UTF8_STRING"), name = atom("_NET_WM_NAME"), pid = atom("_NET_WM_PID"), me = (U32)getpid();
  property(wm_protocols, 4, 32, &wm_delete, 1);
  const U32 user[18] = {1 | 2, (U32)x, (U32)y, (U32)win_w, (U32)win_h};      /* where the user wants it */
  if (host_win.w) property(40, 41, 32, user, 18);
  property(39, 31, 8, rt_name, len);
  property(name, utf8, 8, rt_name, len);
  property(pid, 6, 32, &me, 1);
  char class[256];
  I64 n = snprintf(class, sizeof class - 1, "%s%c%s", rt_name, 0, rt_name);
  property(67, 31, 8, class, MinI64(n, sizeof class - 2) + 1);
}

static const char *window_open(void) {
  char num[16];
  U8 r[32];
  const char *d = getenv("DISPLAY"), *why;
  if (!d || !*d) return "DISPLAY is not set";
  if (!dial(d, num)) return "the X server does not answer";
  if ((why = greet(num))) return why;
  U8 xkb = extension("XKEYBOARD", NULL);
  if (xkb) {                       /* a key that is held is not let go again and again */
    REQ(xkb, 0, TWO(1, 0));
    if (answer(r, NULL)) {
      REQ(xkb, 21, 0x100, 1, 1, 0, 0, 0);
      answer(r, NULL);
    }
  }
  if (local) shm = extension("MIT-SHM", &shm_event);
  keys_init();
  window_make();
  flush();
  return gone ? "the X server hung up" : NULL;
}

static I64 now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void *window_main(void *arg) {
  const char *why = window_open();
  if (why) {
    host_log("%s: no window: %s", rt_name, why);
    return NULL;
  }
  Bool mapped = FALSE;
  I64 again = 0;                   /* not to draw more than 100 times a second */
  while (!gone) {
    struct pollfd p[2] = {{fd, POLLIN, 0}, {wake_fd, POLLIN, 0}};
    Bool old = mapped && __atomic_load_n(&vga_gen, __ATOMIC_ACQUIRE) != shown.gen;
    flush();
    if (used == ni) poll(p, 2, old && !busy ? (int)MaxI64(again - now_ms(), 0) : -1);
    if (p[1].revents) {
      U64 n;
      __atomic_store_n(&pending, 0, __ATOMIC_RELEASE);
      (void)!read(wake_fd, &n, 8);
    }
    if (p[0].revents || used != ni) {
      U8 e[32];
      if (!next(e)) break;
      if (e[0] > 1) event(e);
      else if (!e[0] && busy && *(U16 *)(e + 2) == shm_put) shm_off();
      if (used != ni) continue;
    }
    if (!mapped && __atomic_load_n(&vga_frames, __ATOMIC_ACQUIRE)) {
      REQ(8, 0, win);              /* there is something to see */
      mapped = TRUE;
      shown.gen = vga_gen - 1;
    }
    if (mapped && !busy && vga_gen != shown.gen && now_ms() >= again) {
      present();
      again = now_ms() + 10;
    }
  }
  tosrun_exit(1);                  /* as other programs do when their X server goes */
}

void rt_window(void) {
  pthread_t t;
  wake_fd = eventfd(0, EFD_CLOEXEC);
  pthread_create(&t, NULL, window_main, NULL);
}
