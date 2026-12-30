/* front.c --- the screen in another program, such as Emacs.
 *
 * A front end shows TOS's screen and has a keyboard and a mouse for it.
 * It talks to TOS over a Unix socket: its own (--emacs-socket PATH: TOS
 * connects there, and after Reboot() again), or that of a TOS that runs
 * already, after an "attach" (remote.c).  Any number of them can be there
 * at once.  A TOS of "tos run" ends when the front end of its --emacs-socket
 * goes away; one in the background goes on.
 *
 * TOS to the front end: frames, each "F <length>\n" then <length> bytes
 * of PNG (the view, 640x480 pixels unless --view or a "v" says otherwise;
 * 16-color palette), at most about 30 a second, only when the screen
 * changed.
 *
 * The front end to TOS: lines of text.
 *   c <code> <mods>     a character key: <code> is its ASCII code
 *   n <name> <mods>     a named key: escape return tab backspace up ...
 *   d <name>            the key goes down, and stays down until ...
 *   u <name>            ... it comes up again; a character by its name is
 *                       the key it is on; u - is all of them
 *   h <name> <mods>     the user pressed this key, and may hold it: for a
 *                       front end that is not told when it comes up (Emacs).
 *                       It is sent again for each repeat of the key
 *   x <display> <file>  the X display that the user's keyboard is on, and
 *                       $XAUTHORITY or -: TOS asks there which keys are down
 *   k <0|1>             1: the front end has the keyboard; 0: no longer
 *   m <x> <y> <bttns>   the mouse at x,y (pixels of the picture), buttons as bits
 *   w <delta>           the mouse wheel: +1 down, -1 up
 *   v <x> <y> <w> <h>   show this part of the canvas
 *   f <w> <h>           a view with the shape of a place of this size, as
 *                       --view fit has it for the window
 *   q                   end TOS
 * <mods> is a word of the letters C (ctrl), M (alt), S (shift), or "-". */
#include "../tos.h"
#include "host.h"
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

const char *host_emacs_socket;
int fronts;                       /* how many are there */

/* A key that "h" holds down. */
typedef struct Held {
  U16 sc;                         /* 0: a free place */
  U8 mods;                        /* down with it, such as the Shift of an A */
  U8 not;                         /* down on the user's keyboard, but part of the character: Shift-7 is / in Germany */
  int ncodes;
  U8 codes[4];                    /* its X key codes; if there are none, it goes by time */
  double at;                      /* when it was pressed */
} Held;

typedef struct Front {
  int fd;
  Bool gone;
  HostView pic;                   /* what the picture there shows */
  pthread_mutex_t mu;             /* the rest */
  pthread_cond_t cv;
  U8 down[2 * HK_E0];             /* the keys that "d" holds down */
  Held held[16];
  XKeys *x;
  Bool kbd;                       /* "k 1" */
  U8 xdown[32], stale[32];        /* the X keys that are down, and those whose press was used */
  U8 mods;                        /* Ctrl, Shift and Alt as TempleOS has them from here */
} Front;

static double now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* ------------------------------------------------------------ frames */

static void *frame_main(void *arg) {
  Front *t = arg;
  HostFrame f = {.gen = vga_gen - 1};
  while (!__atomic_load_n(&t->gone, __ATOMIC_ACQUIRE)) {
    size_t n;
    char *png = NULL;
    if (__atomic_load_n(&vga_gen, __ATOMIC_ACQUIRE) != f.gen && scrn_get(&f) && (png = scrn_png_mem(&f, 1, &n))) {
      t->pic = f.v;
      char head[32];
      int hn = snprintf(head, sizeof(head), "F %zu\n", n);
      Bool ok = sock_send(t->fd, head, (size_t)hn) && sock_send(t->fd, png, n);
      free(png);
      if (!ok) {
        shutdown(t->fd, SHUT_RDWR);     /* it went away: front_main() sees that */
        break;
      }
    }
    host_sleep(0.02);                     /* no more than 50 a second */
    while (__atomic_load_n(&vga_gen, __ATOMIC_ACQUIRE) == f.gen && !__atomic_load_n(&t->gone, __ATOMIC_ACQUIRE))
      host_sleep(0.003);
  }
  free(f.px);
  return NULL;
}

/* ------------------------------------------------------------ keys */

#define SC_LSHIFT 0x2A
#define SC_LCTRL 0x1D
#define SC_LALT 0x38
#define E0 HK_E0

/* ASCII to set-1 scan codes, US layout; SHIFTED marks keys that need Shift. */
#define SHIFTED 0x200
static U16 ascii_sc[128];

static void ascii_init(void) {
  static const char *rows[] = {"1234567890-=", "qwertyuiop[]", "asdfghjkl;'`", "\\zxcvbnm,./"};
  static const char *srows[] = {"!@#$%^&*()_+", "QWERTYUIOP{}", "ASDFGHJKL:\"~", "|ZXCVBNM<>?"};
  static const U8 base[] = {0x02, 0x10, 0x1E, 0x2B};
  for (int r = 0; r < 4; r++)
    for (int i = 0; rows[r][i]; i++) {
      ascii_sc[(U8)rows[r][i]] = base[r] + i;
      ascii_sc[(U8)srows[r][i]] = (base[r] + i) | SHIFTED;
    }
  ascii_sc[' '] = 0x39;
  ascii_sc['\n'] = ascii_sc['\r'] = 0x1C;
  ascii_sc['\t'] = 0x0F;
  ascii_sc[8] = ascii_sc[127] = 0x0E;
  ascii_sc[27] = 0x01;
}

/* The other keys by name, with their X symbols. */
static const struct { const char *name; U16 sc; U32 sym; } named[] = {
    {"escape", 0x01, 0xFF1B}, {"return", 0x1C, 0xFF0D}, {"tab", 0x0F, 0xFF09}, {"backspace", 0x0E, 0xFF08},
    {"space", 0x39, ' '}, {"f1", 0x3B, 0xFFBE}, {"f2", 0x3C, 0xFFBF}, {"f3", 0x3D, 0xFFC0}, {"f4", 0x3E, 0xFFC1},
    {"f5", 0x3F, 0xFFC2}, {"f6", 0x40, 0xFFC3}, {"f7", 0x41, 0xFFC4}, {"f8", 0x42, 0xFFC5}, {"f9", 0x43, 0xFFC6},
    {"f10", 0x44, 0xFFC7}, {"f11", 0x57, 0xFFC8}, {"f12", 0x58, 0xFFC9}, {"up", E0 | 0x48, 0xFF52},
    {"down", E0 | 0x50, 0xFF54}, {"left", E0 | 0x4B, 0xFF51}, {"right", E0 | 0x4D, 0xFF53}, {"home", E0 | 0x47, 0xFF50},
    {"end", E0 | 0x4F, 0xFF57}, {"prior", E0 | 0x49, 0xFF55}, {"next", E0 | 0x51, 0xFF56}, {"insert", E0 | 0x52, 0xFF63},
    {"delete", E0 | 0x53, 0xFFFF}, {"kp-enter", E0 | 0x1C, 0xFF8D}, {"kp-0", 0x0B, 0xFFB0}, {"kp-1", 0x02, 0xFFB1},
    {"kp-2", 0x03, 0xFFB2}, {"kp-3", 0x04, 0xFFB3}, {"kp-4", 0x05, 0xFFB4}, {"kp-5", 0x06, 0xFFB5}, {"kp-6", 0x07, 0xFFB6},
    {"kp-7", 0x08, 0xFFB7}, {"kp-8", 0x09, 0xFFB8}, {"kp-9", 0x0A, 0xFFB9}, {"kp-decimal", 0x34, 0xFFAE},
    {"kp-home", E0 | 0x47, 0xFF95}, {"kp-left", E0 | 0x4B, 0xFF96}, {"kp-up", E0 | 0x48, 0xFF97},
    {"kp-right", E0 | 0x4D, 0xFF98}, {"kp-down", E0 | 0x50, 0xFF99}, {"kp-prior", E0 | 0x49, 0xFF9A},
    {"kp-next", E0 | 0x51, 0xFF9B}, {"kp-end", E0 | 0x4F, 0xFF9C}, {"kp-begin", 0x4C, 0xFF9D},
    {"kp-insert", E0 | 0x52, 0xFF9E}, {"kp-delete", E0 | 0x53, 0xFF9F}, {"kp-add", 0x4E, 0xFFAB},
    {"kp-subtract", 0x4A, 0xFFAD}, {"kp-multiply", 0x37, 0xFFAA}, {"kp-divide", E0 | 0x35, 0xFFAF},
    {"ctrl", SC_LCTRL, 0xFFE3}, {"shift", SC_LSHIFT, 0xFFE1}, {"alt", SC_LALT, 0xFFE9}, {"caps-lock", 0x3A, 0xFFE5},
    {"num-lock", 0x45, 0xFF7F}, {"print", E0 | 0x37, 0xFF61}, {"scroll-lock", 0x46, 0xFF14}, {"pause", HK_PAUSE, 0xFF13},
    {"super", E0 | 0x5B, 0xFFEB}, {"menu", E0 | 0x5D, 0xFF67},
};

/* The key of a name, or of a character; 0 if there is none. */
static U16 key_named(const char *name, U32 *_sym) {
  if (name[0] && !name[1]) {
    *_sym = (U8)name[0];
    return ascii_sc[name[0] & 127];
  }
  for (size_t i = 0; i < ARRAY_LEN(named); i++)
    if (!strcmp(named[i].name, name)) {
      *_sym = named[i].sym;
      return named[i].sc;
    }
  return 0;
}

static void press(U16 sc, const char *mods) {
  if (!sc) return;
  Bool c = strchr(mods, 'C') != NULL, a = strchr(mods, 'M') != NULL;
  Bool s = strchr(mods, 'S') != NULL || (sc != HK_PAUSE && sc & SHIFTED);
  if (sc != HK_PAUSE) sc &= ~SHIFTED;
  if (c) host_key(SC_LCTRL, FALSE);
  if (a) host_key(SC_LALT, FALSE);
  if (s) host_key(SC_LSHIFT, FALSE);
  host_key(sc, FALSE);
  host_key(sc, TRUE);
  if (s) host_key(SC_LSHIFT, TRUE);
  if (a) host_key(SC_LALT, TRUE);
  if (c) host_key(SC_LCTRL, TRUE);
}

/* "d" and "u". */
static void hold(Front *t, U16 sc, Bool down) {
  if (!sc || sc == HK_PAUSE) return;
  sc &= ~SHIFTED;
  if (t->down[sc] == down) return;
  t->down[sc] = down;
  host_key(sc, !down);
}

/* ------------------------------------------------------------ keys that the user holds */

enum { M_CTRL = 1, M_SHIFT = 2, M_ALT = 4 };
static const struct { U8 bit; U16 sc; U32 syms[4]; } mod_keys[3] = {
    {M_CTRL, SC_LCTRL, {0xFFE3, 0xFFE4}}, {M_SHIFT, SC_LSHIFT, {0xFFE1, 0xFFE2}}, {M_ALT, SC_LALT, {0xFFE9, 0xFFEA, 0xFFE7, 0xFFE8}}};

/* How long a key stays down that was only tapped: a frame, so that
 * programs which look at the keys once in each see it. */
#define TAP 0.04
/* Without X, a key is down for this long after its press or a repeat. */
#define NO_X 0.12
/* The first repeat of a key takes longer than this. */
#define NO_REPEAT 0.15

/* Make TempleOS's Ctrl, Shift and Alt those in want. */
static void mods_set(Front *t, U8 want) {
  for (int i = 0; i < 3; i++)
    if ((t->mods ^ want) & mod_keys[i].bit) host_key(mod_keys[i].sc, !(want & mod_keys[i].bit));
  t->mods = want;
}

/* Those that are down on the user's keyboard. */
static U8 mods_there(Front *t) {
  U8 m = 0;
  if (t->x && t->kbd)
    for (int i = 0; i < 3; i++)
      for (int k = 0; k < 4 && mod_keys[i].syms[k]; k++) {
        U8 codes[4];
        int n = xkeys_codes(t->x, mod_keys[i].syms[k], codes, 4);
        while (n--)
          if (t->xdown[codes[n] >> 3] >> (codes[n] & 7) & 1) m |= mod_keys[i].bit;
      }
  return m;
}

/* Those that should be down in TempleOS. */
static U8 mods_now(Front *t) {
  U8 m = mods_there(t);
  for (size_t i = 0; i < ARRAY_LEN(t->held); i++)
    if (t->held[i].sc) m &= ~t->held[i].not;
  for (size_t i = 0; i < ARRAY_LEN(t->held); i++)
    if (t->held[i].sc) m |= t->held[i].mods;
  return m;
}

/* Ask the X server.  A key that came up can be pressed again. */
static void x_look(Front *t) {
  if (!t->x) return;
  if (!xkeys_get(t->x, t->xdown)) {
    xkeys_close(t->x);
    t->x = NULL;
    return;
  }
  for (int i = 0; i < 32; i++) t->stale[i] &= t->xdown[i];
}

static Bool x_down(Front *t, const Held *h) {
  for (int i = 0; i < h->ncodes; i++)
    if (t->xdown[h->codes[i] >> 3] >> (h->codes[i] & 7) & 1) return TRUE;
  return FALSE;
}

static void held_end(Held *h) {
  host_key(h->sc, TRUE);
  h->sc = 0;
}

/* "h": a key was pressed; or it is held, and this is its repeat. */
static void pressed(Front *t, U16 sc, U32 sym, const char *mods) {
  if (!sc) return;
  if (sc == HK_PAUSE) {
    press(sc, mods);
    return;
  }
  U8 m = (U8)((strchr(mods, 'C') ? M_CTRL : 0) | (strchr(mods, 'M') ? M_ALT : 0) |
              (strchr(mods, 'S') || sc & SHIFTED ? M_SHIFT : 0));
  sc &= ~SHIFTED;
  Held *h = NULL, new = {.sc = sc, .mods = m, .at = now()};
  x_look(t);
  if (t->x) new.ncodes = xkeys_codes(t->x, sym, new.codes, 4);
  for (size_t i = 0; i < ARRAY_LEN(t->held); i++)
    if (t->held[i].sc == sc) h = &t->held[i];
  if (x_down(t, &new)) {
    /* A repeat; also of a press that was not for us, such as that of the
     * command which brought the keyboard here.  A front end that was busy
     * can tell of two quick taps when the second one is down. */
    if (h && new.at - h->at > NO_REPEAT) return;
    Bool fresh = FALSE;
    for (int i = 0; i < new.ncodes; i++) fresh |= !(t->stale[new.codes[i] >> 3] >> (new.codes[i] & 7) & 1);
    if (!h && !fresh) return;
  }
  if (h) held_end(h);
  for (size_t i = 0; i < ARRAY_LEN(t->held) && !h; i++)
    if (!t->held[i].sc) h = &t->held[i];
  if (!h) {                                      /* a fast typist: the oldest one has been down long enough */
    h = t->held;
    for (size_t i = 1; i < ARRAY_LEN(t->held); i++)
      if (t->held[i].at < h->at) h = &t->held[i];
    held_end(h);
  }
  for (int i = 0; i < new.ncodes; i++) t->stale[new.codes[i] >> 3] |= (U8)(1 << (new.codes[i] & 7));
  new.not = mods_there(t) & ~m;
  mods_set(t, m);                                /* what it was typed with, whatever is down by now */
  *h = new;
  host_key(sc, FALSE);
  mods_set(t, mods_now(t));
  pthread_cond_signal(&t->cv);
}

/* Lets keys go when the user does. */
static void *keys_main(void *arg) {
  Front *t = arg;
  double used = 0;                               /* when keys were last down */
  mu_lock(&t->mu);
  while (!t->gone) {
    Bool any = FALSE;
    double at = now();
    x_look(t);
    for (size_t i = 0; i < ARRAY_LEN(t->held); i++) {
      Held *h = &t->held[i];
      if (!h->sc) continue;
      if (h->ncodes && t->x ? at - h->at >= TAP && !x_down(t, h) : at - h->at >= NO_X)
        held_end(h);
      else
        any = TRUE;
    }
    mods_set(t, mods_now(t));
    if (any || t->mods) used = at;
    if (any || (t->kbd && t->x)) {
      mu_unlock(&t->mu);
      host_sleep(at - used < 2 ? 0.008 : 0.025);
      mu_lock(&t->mu);
    } else
      pthread_cond_wait(&t->cv, &t->mu);
  }
  mu_unlock(&t->mu);
  return NULL;
}

static void let_go(Front *t) {
  for (int i = 0; i < (int)sizeof t->down; i++) hold(t, (U16)i, FALSE);
  for (size_t i = 0; i < ARRAY_LEN(t->held); i++)
    if (t->held[i].sc) held_end(&t->held[i]);
  mods_set(t, 0);
}

/* "k": the user's keyboard is here, or elsewhere.  Keys that are down
 * when it comes were pressed for something else. */
static void keyboard(Front *t, Bool here) {
  t->kbd = here;
  if (!here) {
    let_go(t);
    return;
  }
  x_look(t);
  memcpy(t->stale, t->xdown, sizeof t->stale);
  pthread_cond_signal(&t->cv);
}

/* ------------------------------------------------------------ input */

/* FALSE: a "q". */
static Bool line(Front *t, char *l) {
  char name[128], mods[8] = "-";
  U32 sym = 0;
  int code, at = 0;
  long x, y, w, h, b;
  switch (l[0]) {
    case 'c':
      if (sscanf(l + 1, "%d %7s", &code, mods) >= 1 && code > 0 && code < 128) press(ascii_sc[code], mods);
      break;
    case 'n':
      if (sscanf(l + 1, "%127s %7s", name, mods) >= 1) press(key_named(name, &sym), mods);
      break;
    case 'h':
      if (sscanf(l + 1, "%127s %7s", name, mods) < 1) break;
      code = key_named(name, &sym);
      pressed(t, (U16)code, sym, mods);
      break;
    case 'x':
      if (sscanf(l + 1, "%127s %n", name, &at) < 1) break;
      if (at && l[1 + at] && strcmp(l + 1 + at, "-")) setenv("XAUTHORITY", l + 1 + at, 1);
      xkeys_close(t->x);
      t->x = xkeys_open(name);
      keyboard(t, t->kbd);
      break;
    case 'k':
      if (sscanf(l + 1, "%ld", &x) == 1) keyboard(t, x != 0);
      break;
    case 'd':
    case 'u':
      if (sscanf(l + 1, "%127s", name) != 1) break;
      if (l[0] == 'u' && !strcmp(name, "-") && !t->down[ascii_sc['-']])
        let_go(t);
      else
        hold(t, key_named(name, &sym), l[0] == 'd');
      break;
    case 'm':
      if (sscanf(l + 1, "%ld %ld %ld", &x, &y, &b) == 3) {
        host_ms_move(t->pic.x + x, t->pic.y + y);
        host_ms_bttn(~b, FALSE);
        host_ms_bttn(b, TRUE);
      }
      break;
    case 'w':
      if (sscanf(l + 1, "%ld", &x) == 1) host_ms_wheel(x);
      break;
    case 'v':
      if (sscanf(l + 1, "%ld %ld %ld %ld", &x, &y, &w, &h) == 4) view_set(x, y, w, h);
      break;
    case 'f':
      if (sscanf(l + 1, "%ld %ld", &w, &h) == 2) view_fit_to(w, h);
      break;
    case 'q':
      return FALSE;
  }
  return TRUE;
}

/* Serve the front end at the other end of fd, until it goes away.  n
 * bytes of what it sent have been read already. */
void front_main(int fd, const char *had, size_t n) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_t frames, keys;
  char buf[8192];
  size_t have = MinI64(n, sizeof buf - 1);
  Front *t = calloc(1, sizeof *t);
  pthread_once(&once, ascii_init);
  if (!t) return;
  memcpy(buf, had, have);
  t->fd = fd;
  t->pic = view_get();
  pthread_mutex_init(&t->mu, NULL);
  pthread_cond_init(&t->cv, NULL);
  if (pthread_create(&frames, NULL, frame_main, t)) {
    free(t);
    return;
  }
  if (pthread_create(&keys, NULL, keys_main, t)) {
    mu_lock(&t->mu);
    __atomic_store_n(&t->gone, TRUE, __ATOMIC_RELEASE);
    pthread_cond_signal(&t->cv);
    mu_unlock(&t->mu);
    pthread_join(frames, NULL);
    free(t);
    return;
  }
  pthread_setname_np(frames, "tos-front");
  pthread_setname_np(keys, "tos-keys");
  __atomic_add_fetch(&fronts, 1, __ATOMIC_RELAXED);
  for (;;) {
    char *start = buf, *nl;
    while ((nl = memchr(start, '\n', buf + have - start))) {
      *nl = 0;
      mu_lock(&t->mu);
      Bool on = line(t, start);
      mu_unlock(&t->mu);
      if (!on) tos_close();
      start = nl + 1;
    }
    have = (size_t)(buf + have - start);
    memmove(buf, start, have);
    if (have == sizeof(buf) - 1) have = 0;   /* a line too long: drop it */
    ssize_t r = read(fd, buf + have, sizeof(buf) - 1 - have);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) break;
    have += (size_t)r;
  }
  __atomic_sub_fetch(&fronts, 1, __ATOMIC_RELAXED);
  shutdown(fd, SHUT_RDWR);
  mu_lock(&t->mu);
  __atomic_store_n(&t->gone, TRUE, __ATOMIC_RELEASE);
  pthread_cond_signal(&t->cv);
  mu_unlock(&t->mu);
  pthread_join(frames, NULL);
  pthread_join(keys, NULL);
  let_go(t);
  host_ms_bttn(-1, FALSE);
  xkeys_close(t->x);
  free(t);
}

/* ------------------------------------------------------------ --emacs-socket */

typedef struct Own { int fd; Bool ends; } Own;

static void *own_main(void *arg) {
  Own o = *(Own *)arg;
  free(arg);
  front_main(o.fd, "", 0);
  close(o.fd);
  if (o.ends) tos_close();
  return NULL;
}

/* Connect to the front end that listens at path; with ends, TOS ends when
 * it goes away.  Why it can't, or NULL. */
const char *front_connect(const char *path, Bool ends) {
  static char why[200];
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  pthread_t t;
  if (strlen(path) >= sizeof(a.sun_path)) return "the socket's name is too long";
  strcpy(a.sun_path, path);
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
    snprintf(why, sizeof why, "can't connect to %.120s: %s", path, strerror(errno));
    if (fd >= 0) close(fd);
    return why;
  }
  Own *o = malloc(sizeof *o);
  if (o) *o = (Own){fd, ends};
  if (!o || pthread_create(&t, NULL, own_main, o)) {
    close(fd);
    free(o);
    return "can't start a thread";
  }
  pthread_detach(t);
  return NULL;
}
