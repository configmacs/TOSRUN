/* xkeys.c --- which keys of the user's keyboard are down, from the X server.
 *
 * Emacs tells its programs when a key is pressed, but not when it is let
 * go.  The X server that Emacs shows its frames on knows, and tells any
 * client that asks (under Wayland, Xwayland does, as long as one of its
 * windows has the focus).  libxcb is loaded when it is needed; without it
 * or an X server, front.c does without. */
#include "../tosrun.h"
#include "host.h"
#include <dlfcn.h>
#include <pthread.h>

/* What is needed of <xcb/xcb.h>. */
typedef struct xcb_connection_t xcb_connection_t;
typedef struct { unsigned int sequence; } Cookie;
typedef struct { U8 type, pad; U16 sequence; U32 length; U8 keys[32]; } KeymapReply;
typedef struct { U8 type, per_code; U16 sequence; U32 length; U8 pad[24]; } MappingReply;      /* and the symbols */
#define MAPPING_NOTIFY 34

static xcb_connection_t *(*connect_)(const char *display, int *screen);
static int (*has_error)(xcb_connection_t *c);
static void (*disconnect)(xcb_connection_t *c);
static const U8 *(*get_setup)(xcb_connection_t *c);
static void *(*poll_for_event)(xcb_connection_t *c);
static Cookie (*query_keymap)(xcb_connection_t *c);
static KeymapReply *(*query_keymap_reply)(xcb_connection_t *c, Cookie k, void **e);
static Cookie (*get_mapping)(xcb_connection_t *c, U8 first, U8 count);
static MappingReply *(*get_mapping_reply)(xcb_connection_t *c, Cookie k, void **e);
static Bool loaded;

struct XKeys {
  xcb_connection_t *c;
  U32 *syms;                       /* per symbols for each key code from first on */
  int first, count, per;
};

static void load(void) {
  void *l = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
  if (!l) return;
  static const struct { void *fn; const char *name; } fns[] = {
      {&connect_, "xcb_connect"}, {&has_error, "xcb_connection_has_error"}, {&disconnect, "xcb_disconnect"},
      {&get_setup, "xcb_get_setup"}, {&poll_for_event, "xcb_poll_for_event"}, {&query_keymap, "xcb_query_keymap"},
      {&query_keymap_reply, "xcb_query_keymap_reply"}, {&get_mapping, "xcb_get_keyboard_mapping"},
      {&get_mapping_reply, "xcb_get_keyboard_mapping_reply"}};
  for (size_t i = 0; i < ARRAY_LEN(fns); i++)
    if (!(*(void **)fns[i].fn = dlsym(l, fns[i].name))) return;
  loaded = TRUE;
}

/* The symbols on the keys. */
static Bool mapping_get(XKeys *k) {
  const U8 *setup = get_setup(k->c);
  if (!setup) return FALSE;
  int first = setup[34], count = setup[35] - first + 1;
  MappingReply *r = get_mapping_reply(k->c, get_mapping(k->c, (U8)first, (U8)count), NULL);
  if (!r) return FALSE;
  size_t n = (size_t)count * r->per_code * sizeof(U32);
  U32 *syms = r->length * 4UL >= n ? malloc(n + 1) : NULL;
  if (syms) {
    memcpy(syms, r + 1, n);
    free(k->syms);
    k->syms = syms;
    k->first = first;
    k->count = count;
    k->per = r->per_code;
  }
  free(r);
  return syms != NULL;
}

void xkeys_close(XKeys *k) {
  if (!k) return;
  if (k->c) disconnect(k->c);
  free(k->syms);
  free(k);
}

/* display as in $DISPLAY.  NULL: there is none, or no libxcb. */
XKeys *xkeys_open(const char *display) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, load);
  XKeys *k = loaded ? calloc(1, sizeof *k) : NULL;
  if (!k) return NULL;
  k->c = connect_(display, NULL);
  if (k->c && !has_error(k->c) && mapping_get(k)) return k;
  xkeys_close(k);
  return NULL;
}

/* The key codes of the keys with the symbol sym, up to max. */
int xkeys_codes(XKeys *k, U32 sym, U8 *codes, int max) {
  int n = 0;
  for (int i = 0; i < k->count && n < max; i++)
    for (int j = 0; j < k->per; j++)
      if (k->syms[i * k->per + j] == sym) {
        codes[n++] = (U8)(k->first + i);
        break;
      }
  return n;
}

/* A bit for each key code whose key is down.  FALSE: the server is gone. */
Bool xkeys_get(XKeys *k, U8 down[32]) {
  Bool changed = FALSE;
  for (U8 *e; (e = poll_for_event(k->c)); free(e)) changed |= (e[0] & 127) == MAPPING_NOTIFY;
  if (changed) mapping_get(k);       /* another keyboard layout */
  KeymapReply *r = query_keymap_reply(k->c, query_keymap(k->c), NULL);
  if (!r) return FALSE;
  memcpy(down, r->keys, 32);
  free(r);
  return TRUE;
}
