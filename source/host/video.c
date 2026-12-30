/* video.c --- the window: the view, scaled to fit, and the keyboard and
 * mouse that go with it.
 *
 * A thread of its own owns SDL: it shows the picture (scrn_get(), vga.c)
 * whenever it changes and turns key presses into PC scan codes (set 1,
 * as the 8042 hands them to TempleOS) and mouse moves into mouse
 * interrupts.  It starts when a window is first wanted, which can be
 * while TOS runs (tos send ID --show); other threads leave word for it
 * in want. */
#include "../tos.h"
#include "host.h"
#include <SDL2/SDL.h>
#include <errno.h>
#include <time.h>

Bool host_headless;
I64 host_scale;                 /* 0: pick one that fits the desktop */
HostView host_win;

/* ------------------------------------------------------------ scan codes */

#define E0 HK_E0

static U16 sc_map[SDL_NUM_SCANCODES];

static void sc_map_init(void) {
  static const struct { SDL_Scancode s; U16 pc; } m[] = {
      {SDL_SCANCODE_ESCAPE, 0x01}, {SDL_SCANCODE_1, 0x02}, {SDL_SCANCODE_2, 0x03}, {SDL_SCANCODE_3, 0x04},
      {SDL_SCANCODE_4, 0x05}, {SDL_SCANCODE_5, 0x06}, {SDL_SCANCODE_6, 0x07}, {SDL_SCANCODE_7, 0x08},
      {SDL_SCANCODE_8, 0x09}, {SDL_SCANCODE_9, 0x0A}, {SDL_SCANCODE_0, 0x0B}, {SDL_SCANCODE_MINUS, 0x0C},
      {SDL_SCANCODE_EQUALS, 0x0D}, {SDL_SCANCODE_BACKSPACE, 0x0E}, {SDL_SCANCODE_TAB, 0x0F},
      {SDL_SCANCODE_Q, 0x10}, {SDL_SCANCODE_W, 0x11}, {SDL_SCANCODE_E, 0x12}, {SDL_SCANCODE_R, 0x13},
      {SDL_SCANCODE_T, 0x14}, {SDL_SCANCODE_Y, 0x15}, {SDL_SCANCODE_U, 0x16}, {SDL_SCANCODE_I, 0x17},
      {SDL_SCANCODE_O, 0x18}, {SDL_SCANCODE_P, 0x19}, {SDL_SCANCODE_LEFTBRACKET, 0x1A},
      {SDL_SCANCODE_RIGHTBRACKET, 0x1B}, {SDL_SCANCODE_RETURN, 0x1C}, {SDL_SCANCODE_LCTRL, 0x1D},
      {SDL_SCANCODE_A, 0x1E}, {SDL_SCANCODE_S, 0x1F}, {SDL_SCANCODE_D, 0x20}, {SDL_SCANCODE_F, 0x21},
      {SDL_SCANCODE_G, 0x22}, {SDL_SCANCODE_H, 0x23}, {SDL_SCANCODE_J, 0x24}, {SDL_SCANCODE_K, 0x25},
      {SDL_SCANCODE_L, 0x26}, {SDL_SCANCODE_SEMICOLON, 0x27}, {SDL_SCANCODE_APOSTROPHE, 0x28},
      {SDL_SCANCODE_GRAVE, 0x29}, {SDL_SCANCODE_LSHIFT, 0x2A}, {SDL_SCANCODE_BACKSLASH, 0x2B},
      {SDL_SCANCODE_NONUSHASH, 0x2B}, {SDL_SCANCODE_Z, 0x2C}, {SDL_SCANCODE_X, 0x2D}, {SDL_SCANCODE_C, 0x2E},
      {SDL_SCANCODE_V, 0x2F}, {SDL_SCANCODE_B, 0x30}, {SDL_SCANCODE_N, 0x31}, {SDL_SCANCODE_M, 0x32},
      {SDL_SCANCODE_COMMA, 0x33}, {SDL_SCANCODE_PERIOD, 0x34}, {SDL_SCANCODE_SLASH, 0x35},
      {SDL_SCANCODE_RSHIFT, 0x36}, {SDL_SCANCODE_KP_MULTIPLY, 0x37}, {SDL_SCANCODE_LALT, 0x38},
      {SDL_SCANCODE_SPACE, 0x39}, {SDL_SCANCODE_CAPSLOCK, 0x3A}, {SDL_SCANCODE_F1, 0x3B},
      {SDL_SCANCODE_F2, 0x3C}, {SDL_SCANCODE_F3, 0x3D}, {SDL_SCANCODE_F4, 0x3E}, {SDL_SCANCODE_F5, 0x3F},
      {SDL_SCANCODE_F6, 0x40}, {SDL_SCANCODE_F7, 0x41}, {SDL_SCANCODE_F8, 0x42}, {SDL_SCANCODE_F9, 0x43},
      {SDL_SCANCODE_F10, 0x44}, {SDL_SCANCODE_NUMLOCKCLEAR, 0x45}, {SDL_SCANCODE_SCROLLLOCK, 0x46},
      {SDL_SCANCODE_KP_7, 0x47}, {SDL_SCANCODE_KP_8, 0x48}, {SDL_SCANCODE_KP_9, 0x49},
      {SDL_SCANCODE_KP_MINUS, 0x4A}, {SDL_SCANCODE_KP_4, 0x4B}, {SDL_SCANCODE_KP_5, 0x4C},
      {SDL_SCANCODE_KP_6, 0x4D}, {SDL_SCANCODE_KP_PLUS, 0x4E}, {SDL_SCANCODE_KP_1, 0x4F},
      {SDL_SCANCODE_KP_2, 0x50}, {SDL_SCANCODE_KP_3, 0x51}, {SDL_SCANCODE_KP_0, 0x52},
      {SDL_SCANCODE_KP_PERIOD, 0x53}, {SDL_SCANCODE_NONUSBACKSLASH, 0x56}, {SDL_SCANCODE_F11, 0x57},
      {SDL_SCANCODE_F12, 0x58},
      {SDL_SCANCODE_KP_ENTER, E0 | 0x1C}, {SDL_SCANCODE_RCTRL, E0 | 0x1D}, {SDL_SCANCODE_KP_DIVIDE, E0 | 0x35},
      {SDL_SCANCODE_PRINTSCREEN, E0 | 0x37}, {SDL_SCANCODE_RALT, E0 | 0x38}, {SDL_SCANCODE_HOME, E0 | 0x47},
      {SDL_SCANCODE_UP, E0 | 0x48}, {SDL_SCANCODE_PAGEUP, E0 | 0x49}, {SDL_SCANCODE_LEFT, E0 | 0x4B},
      {SDL_SCANCODE_RIGHT, E0 | 0x4D}, {SDL_SCANCODE_END, E0 | 0x4F}, {SDL_SCANCODE_DOWN, E0 | 0x50},
      {SDL_SCANCODE_PAGEDOWN, E0 | 0x51}, {SDL_SCANCODE_INSERT, E0 | 0x52}, {SDL_SCANCODE_DELETE, E0 | 0x53},
      {SDL_SCANCODE_LGUI, E0 | 0x5B}, {SDL_SCANCODE_RGUI, E0 | 0x5C}, {SDL_SCANCODE_APPLICATION, E0 | 0x5D},
  };
  for (size_t i = 0; i < ARRAY_LEN(m); i++) sc_map[m[i].s] = m[i].pc;
}

static void key_event(SDL_Scancode s, Bool up) {
  U16 pc = s == SDL_SCANCODE_PAUSE ? HK_PAUSE : s < SDL_NUM_SCANCODES ? sc_map[s] : 0;
  if (pc) host_key(pc, up);
}

/* ------------------------------------------------------------ the window */

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;

static U32 sdl_bttn_bit(int b) {
  switch (b) {
    case SDL_BUTTON_LEFT: return 1;
    case SDL_BUTTON_RIGHT: return 2;
    case SDL_BUTTON_MIDDLE: return 4;
    case SDL_BUTTON_X1: return 8;
    case SDL_BUTTON_X2: return 16;
  }
  return 0;
}

static HostFrame shown;          /* the picture in the window */
static int tex_w, tex_h;
static Bool tex_small;           /* smaller than the picture: smooth, or lines vanish */

/* The window's size in pixels changed, or the picture's. */
static void fit(void) {
  int w, h;
  if (SDL_GetRendererOutputSize(ren, &w, &h)) return;
  if (view_fit) view_fit_to(w, h);
  Bool small = w < shown.v.w || h < shown.v.h;
  if (tex && tex_w == shown.v.w && tex_h == shown.v.h && small == tex_small) return;
  if (tex) SDL_DestroyTexture(tex);
  tex_w = (int)shown.v.w;
  tex_h = (int)shown.v.h;
  tex_small = small;
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, small ? "linear" : "nearest");
  tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, tex_w, tex_h);
  SDL_RenderSetLogicalSize(ren, tex_w, tex_h);          /* mouse events come in pixels of the picture */
}

static void present(void) {
  void *px;
  int pitch;
  if (!scrn_get(&shown)) return;
  fit();
  if (!tex || SDL_LockTexture(tex, NULL, &px, &pitch)) return;
  for (I64 y = 0; y < shown.v.h; y++) {
    U32 *d = (U32 *)((U8 *)px + y * pitch);
    const U8 *s = shown.px + y * shown.v.w;
    for (I64 x = 0; x < shown.v.w; x++) d[x] = 0xFF000000 | shown.pal[s[x]];
  }
  SDL_UnlockTexture(tex);
  SDL_RenderClear(ren);
  SDL_RenderCopy(ren, tex, NULL, NULL);
  SDL_RenderPresent(ren);
}

/* Where the window goes: --window, or --scale, or as large as fits the
 * desktop in whole steps, or at all. */
static void win_place(int *x, int *y, int *w, int *h) {
  HostView v = view_get();
  SDL_DisplayMode dm;
  *x = *y = SDL_WINDOWPOS_CENTERED;
  if (host_win.w) {
    *x = (int)host_win.x;
    *y = (int)host_win.y;
    *w = (int)host_win.w;
    *h = (int)host_win.h;
    return;
  }
  F64 scale = host_scale;
  if (scale <= 0) {
    scale = 1;
    if (!SDL_GetDesktopDisplayMode(0, &dm)) {
      F64 most = MinI64((dm.w - 64) * 1000 / v.w, (dm.h - 96) * 1000 / v.h) / 1000.0;
      scale = most >= 1 ? (I64)most : most > 0 ? most : 1;
    }
  }
  *w = (int)MaxI64((I64)(v.w * scale), 64);
  *h = (int)MaxI64((I64)(v.h * scale), 64);
}

/* ------------------------------------------------------------ its thread */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static enum { NO_WINDOW, STARTING, RUNNING } state;
static Bool visible;               /* there is a window, and it is not hidden */
static struct { Bool any, show, place; } want;
static char why_not[256];

Bool video_shown(void) { return __atomic_load_n(&visible, __ATOMIC_ACQUIRE); }

static void set_visible(Bool v) { __atomic_store_n(&visible, v, __ATOMIC_RELEASE); }

static void hide(void) {
  SDL_HideWindow(win);
  set_visible(FALSE);
}

/* Do what the others want. */
static void obey(void) {
  mu_lock(&mu);
  if (want.place) {
    int x, y, w, h;
    win_place(&x, &y, &w, &h);
    SDL_RestoreWindow(win);
    SDL_SetWindowSize(win, w, h);
    SDL_SetWindowPosition(win, x, y);
  }
  if (want.show) {
    SDL_ShowWindow(win);
    SDL_RaiseWindow(win);
    if (!visible) shown.gen = vga_gen - 1;
    set_visible(TRUE);
  } else if (visible)
    hide();
  want.any = want.place = FALSE;
  pthread_cond_broadcast(&cv);
  mu_unlock(&mu);
}

static Bool window_open(void) {
  int x, y, w, h;
  char title[60];
  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  SDL_SetHint(SDL_HINT_GRAB_KEYBOARD, "1");     /* so Ctrl-Alt keys reach TempleOS when grabbed */
  if (SDL_Init(SDL_INIT_VIDEO) < 0) return FALSE;
  win_place(&x, &y, &w, &h);
  snprintf(title, sizeof title, "TOS%s%s", *remote_id() ? " " : "", remote_id());
  win = SDL_CreateWindow(title, x, y, w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!win || !(ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC))) return FALSE;
  SDL_ShowCursor(SDL_DISABLE);                           /* TempleOS draws its own */
  sc_map_init();
  shown.gen = vga_gen - 1;
  return TRUE;
}

static void *video_main(void *arg) {
  (void)arg;
  Bool ok = window_open();
  mu_lock(&mu);
  state = ok ? RUNNING : NO_WINDOW;
  set_visible(ok);
  if (!ok) snprintf(why_not, sizeof why_not, "no window: %s", SDL_GetError());
  if (!ok && win) SDL_DestroyWindow(win);
  if (!ok) win = NULL;
  if (!ok) SDL_Quit();
  pthread_cond_broadcast(&cv);
  mu_unlock(&mu);
  while (ok) {
    SDL_Event e;
    int got = SDL_WaitEventTimeout(&e, visible ? 8 : 50);
    while (got) {
      switch (e.type) {
        case SDL_QUIT:
          if (!opts.background) tos_close();
          hide();                                        /* it goes on without a window */
          break;
        case SDL_KEYDOWN:
        case SDL_KEYUP:
          if (!e.key.repeat) key_event(e.key.keysym.scancode, e.type == SDL_KEYUP);     /* host_key() repeats it */
          break;
        case SDL_MOUSEMOTION:
          host_ms_move(shown.v.x + e.motion.x, shown.v.y + e.motion.y);
          break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
          host_ms_move(shown.v.x + e.button.x, shown.v.y + e.button.y);
          host_ms_bttn(sdl_bttn_bit(e.button.button), e.type == SDL_MOUSEBUTTONDOWN);
          break;
        case SDL_MOUSEWHEEL:
          host_ms_wheel(-e.wheel.y);
          break;
        case SDL_WINDOWEVENT:
          if (visible && (e.window.event == SDL_WINDOWEVENT_EXPOSED || e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED))
            present();
          break;
      }
      got = SDL_PollEvent(&e);
    }
    if (__atomic_load_n(&want.any, __ATOMIC_ACQUIRE)) obey();
    if (visible && __atomic_load_n(&vga_gen, __ATOMIC_ACQUIRE) != shown.gen) present();
  }
  return NULL;
}

/* ------------------------------------------------------------ for other threads */

/* What a program needs to know to open a window on the user's desktop. */
static const char *const env_names[] = {"DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR",
                                        "XDG_SESSION_TYPE", "SDL_VIDEODRIVER"};

/* That of this process: lines NAME=VALUE, malloc'ed. */
char *video_env(void) {
  char *s = NULL;
  size_t n = 0;
  FILE *f = open_memstream(&s, &n);
  for (size_t i = 0; f && i < ARRAY_LEN(env_names); i++)
    if (getenv(env_names[i])) fprintf(f, "%s=%s\n", env_names[i], getenv(env_names[i]));
  if (f) fclose(f);
  return s;
}

static void env_take(const char *env) {
  for (const char *p = env, *e; p && *p && (e = strchr(p, '\n')); p = e + 1)
    for (size_t i = 0; i < ARRAY_LEN(env_names); i++) {
      size_t n = strlen(env_names[i]);
      if (strncmp(p, env_names[i], n) || p[n] != '=') continue;
      char *v = strndup(p + n + 1, (size_t)(e - p) - n - 1);
      if (v) setenv(env_names[i], v, 1);
      free(v);
    }
}

static Bool env_has(const char *name) {
  const char *e = getenv(name);
  return e && *e;
}

Bool video_possible(void) { return env_has("DISPLAY") || env_has("WAYLAND_DISPLAY") || env_has("SDL_VIDEODRIVER"); }

/* Have the window's thread look at want; with mu held. */
static const char *ask(void) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  ts.tv_sec += 5;
  __atomic_store_n(&want.any, TRUE, __ATOMIC_RELEASE);
  while (want.any)
    if (pthread_cond_timedwait(&cv, &mu, &ts) == ETIMEDOUT) return "the window does not answer";
  return NULL;
}

/* Open the window, or bring it to the front.  env is video_env() of whom
 * it is for, or NULL.  Why it can't, or NULL. */
const char *video_show(const char *env) {
  const char *res = NULL;
  pthread_t t;
  pthread_attr_t a;
  mu_lock(&mu);
  while (state == STARTING) pthread_cond_wait(&cv, &mu);
  if (state == RUNNING) {
    want.show = TRUE;
    res = ask();
    mu_unlock(&mu);
    return res;
  }
  env_take(env);
  if (!video_possible()) {
    mu_unlock(&mu);
    return "no window: neither DISPLAY nor WAYLAND_DISPLAY is set";
  }
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 4 << 20);
  pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
  state = STARTING;
  if (pthread_create(&t, &a, video_main, NULL)) {
    state = NO_WINDOW;
    res = "no window: can't start a thread";
  } else
    pthread_setname_np(t, "tos-video");
  pthread_attr_destroy(&a);
  while (state == STARTING) pthread_cond_wait(&cv, &mu);
  if (state == NO_WINDOW && !res) res = why_not;
  mu_unlock(&mu);
  return res;
}

const char *video_hide(void) {
  const char *res = NULL;
  mu_lock(&mu);
  if (state == RUNNING) {
    want.show = FALSE;
    res = ask();
  }
  mu_unlock(&mu);
  return res;
}

/* The window's place and size, now or when it opens. */
const char *video_place(HostView r) {
  const char *res = NULL;
  mu_lock(&mu);
  host_win = r;
  if (state == RUNNING) {
    want.show = visible;
    want.place = TRUE;
    res = ask();
  }
  mu_unlock(&mu);
  return res;
}
