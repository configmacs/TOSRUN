/* keyscript.c --- keys and mouse from text: --type.
 *
 * The text goes through the same path as real key presses: PC scan codes
 * (set 1, US layout) into the emulated 8042.  Plain characters type
 * themselves; a newline is Enter.  Special keys are written in braces:
 *   {ENTER} {ESC} {TAB} {BKSP} {DEL} {INS} {HOME} {END} {PGUP} {PGDN}
 *   {UP} {DOWN} {LEFT} {RIGHT} {F1}..{F12} {SPACE}
 *   {CTRL+x} {ALT+x} {SHIFT+x} (x a character or a key name, and
 *   combinations such as {CTRL+ALT+x})
 *   {PRESS:x} {RELEASE:x} hold a key: {PRESS:LEFT}{WAIT:500}{RELEASE:LEFT}
 *   {WAIT} half a second, {WAIT:ms} that long
 * and {{ is a brace.  The mouse:
 *   {MS:x,y} move to screen pixel (x,y); {CLICK} {RCLICK} click the left
 *   or right button there; {LDOWN} {LUP} {RDOWN} {RUP} press or release
 *   (a drag: {LDOWN}{MS:x,y}{LUP}).
 */
#include "../tosrun.h"
#include "host.h"
#include <poll.h>
#include <time.h>

#define E0 HK_E0

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;     /* one script types at a time */
__thread int step_client = -1;
static __thread Bool gone;         /* the client whose script it is: it only lets go of keys now */

/* Sleep, or until the client is gone. */
static void ms_sleep(I64 ms) {
  F64 left = (F64)ms / 1000, end = tS() + left;
  do {
    struct pollfd p = {.fd = step_client, .events = POLLRDHUP};       /* -1: just sleep */
    left = left < 0 ? 0 : left > 1000 ? 1000 : left;
    struct timespec ts = {(time_t)left, (long)((left - (F64)(time_t)left) * 1e9)};
    if (!gone && ppoll(&p, 1, &ts, NULL) > 0) gone = TRUE;
  } while (!gone && (left = end - tS()) > 0);
}

/* The make code of a character, and whether it needs shift. */
static U16 char_sc(int ch, Bool *shift) {
  static const char *rows[2] = {"1234567890-=", "!@#$%^&*()_+"};
  static const char *q[2] = {"qwertyuiop[]", "QWERTYUIOP{}"};
  static const char *a[2] = {"asdfghjkl;'`", "ASDFGHJKL:\"~"};
  static const char *z[2] = {"zxcvbnm,./", "ZXCVBNM<>?"};
  *shift = FALSE;
  for (int s = 0; s < 2; s++) {
    const char *p;
    if ((p = strchr(rows[s], ch)) && ch) { *shift = s; return 0x02 + (p - rows[s]); }
    if ((p = strchr(q[s], ch)) && ch) { *shift = s; return 0x10 + (p - q[s]); }
    if ((p = strchr(a[s], ch)) && ch) { *shift = s; return 0x1E + (p - a[s]); }
    if ((p = strchr(z[s], ch)) && ch) { *shift = s; return 0x2C + (p - z[s]); }
  }
  switch (ch) {
    case '\\': return 0x2B;
    case '|': *shift = TRUE; return 0x2B;
    case ' ': return 0x39;
    case '\t': return 0x0F;
    case '\n': return 0x1C;
    case '\b': return 0x0E;
  }
  return 0;
}

static U16 key_name_sc(const char *s, I64 n) {
  static const struct { const char *name; U16 pc; } keys[] = {
      {"ENTER", 0x1C}, {"ESC", 0x01}, {"TAB", 0x0F}, {"BKSP", 0x0E}, {"SPACE", 0x39},
      {"DEL", E0 | 0x53}, {"INS", E0 | 0x52}, {"HOME", E0 | 0x47}, {"END", E0 | 0x4F},
      {"PGUP", E0 | 0x49}, {"PGDN", E0 | 0x51}, {"UP", E0 | 0x48}, {"DOWN", E0 | 0x50},
      {"LEFT", E0 | 0x4B}, {"RIGHT", E0 | 0x4D}, {"F1", 0x3B}, {"F2", 0x3C}, {"F3", 0x3D},
      {"F4", 0x3E}, {"F5", 0x3F}, {"F6", 0x40}, {"F7", 0x41}, {"F8", 0x42}, {"F9", 0x43},
      {"F10", 0x44}, {"F11", 0x57}, {"F12", 0x58}, {"WIN", E0 | 0x5B},
      {"CTRL", 0x1D}, {"ALT", 0x38}, {"SHIFT", 0x2A}, {"PAUSE", HK_PAUSE}};
  for (size_t i = 0; i < ARRAY_LEN(keys); i++)
    if ((I64)strlen(keys[i].name) == n && !strncmp(keys[i].name, s, n)) return keys[i].pc;
  return 0;
}

static void press(U16 pc, Bool shift, Bool ctrl, Bool alt) {
  if (ctrl) host_key(0x1D, FALSE);
  if (alt) host_key(0x38, FALSE);
  if (shift) host_key(0x2A, FALSE);
  host_key(pc, FALSE);
  ms_sleep(15);
  host_key(pc, TRUE);
  if (shift) host_key(0x2A, TRUE);
  if (alt) host_key(0x38, TRUE);
  if (ctrl) host_key(0x1D, TRUE);
  ms_sleep(25);
}

static void bttn(I64 mask, Bool down) {
  host_ms_bttn(mask, down);
  ms_sleep(40);
}

/* {MS:x,y} {CLICK} {RCLICK} {LDOWN} {LUP} {RDOWN} {RUP}: TRUE if s is one. */
static Bool ms_special(const char *s, I64 n) {
  static const struct { const char *name; I64 mask; Bool down, up; } b[] = {
      {"CLICK", 1, TRUE, TRUE}, {"RCLICK", 2, TRUE, TRUE}, {"LDOWN", 1, TRUE, FALSE},
      {"LUP", 1, FALSE, TRUE}, {"RDOWN", 2, TRUE, FALSE}, {"RUP", 2, FALSE, TRUE}};
  const char *c;
  if (n > 3 && !strncmp(s, "MS:", 3) && (c = memchr(s, ',', n))) {
    if (!gone) host_ms_move(atol(s + 3), atol(c + 1));
    ms_sleep(40);
    return TRUE;
  }
  for (size_t i = 0; i < ARRAY_LEN(b); i++)
    if ((I64)strlen(b[i].name) == n && !strncmp(b[i].name, s, n)) {
      if (b[i].down && !gone) bttn(b[i].mask, TRUE);
      if (b[i].up) bttn(b[i].mask, FALSE);
      return TRUE;
    }
  return FALSE;
}

/* {...}: s points after the '{', n is the length up to the '}'. */
static void special(const char *s, I64 n) {
  if (n >= 4 && !strncmp(s, "WAIT", 4)) {
    mu_unlock(&mu);                        /* others can type now: <CTRL-ALT-c>, for one */
    ms_sleep(n > 5 && s[4] == ':' ? atol(s + 5) : 500);
    mu_lock(&mu);
    return;
  }
  if (ms_special(s, n)) return;
  Bool shift = FALSE, ctrl = FALSE, alt = FALSE, down = TRUE, up = TRUE;
  if (n > 6 && !strncmp(s, "PRESS:", 6)) { up = FALSE; s += 6; n -= 6; }
  else if (n > 8 && !strncmp(s, "RELEASE:", 8)) { down = FALSE; s += 8; n -= 8; }
  for (;;) {
    if (n > 5 && !strncmp(s, "CTRL+", 5)) { ctrl = TRUE; s += 5; n -= 5; }
    else if (n > 4 && !strncmp(s, "ALT+", 4)) { alt = TRUE; s += 4; n -= 4; }
    else if (n > 6 && !strncmp(s, "SHIFT+", 6)) { shift = TRUE; s += 6; n -= 6; }
    else break;
  }
  if (gone && down) return;
  U16 pc;
  if (n == 1) {
    Bool sh;
    int ch = s[0];
    if (ctrl || alt) ch = ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch;
    pc = char_sc(ch, &sh);
    shift |= sh;
  } else
    pc = key_name_sc(s, n);
  if (pc && down && up)
    press(pc, shift, ctrl, alt);
  else if (pc)
    host_key(pc, up);
  else
    host_log("tosrun: --type: unknown key {%.*s}", (int)n, s);
}

/* Type the text. */
void key_script(const char *text) {
  if (!*text) return;                      /* a client that says it will type; not to wait for others */
  gone = FALSE;
  mu_lock(&mu);
  ms_sleep(0);                             /* is it still there? */
  for (const char *p = text, *e; *p;) {
    Bool sh;
    if (*p == '{' && p[1] != '{' && (e = strchr(p + 1, '}'))) {
      special(p + 1, e - p - 1);
      p = e + 1;
      continue;
    }
    U16 pc = char_sc((unsigned char)*p, &sh);
    if (gone)
      ;
    else if (pc)
      press(pc, sh, FALSE, FALSE);
    else
      host_log("tosrun: --type: no key for %#x", (unsigned char)*p);
    p += *p == '{' && p[1] == '{' ? 2 : 1;
  }
  mu_unlock(&mu);
}
