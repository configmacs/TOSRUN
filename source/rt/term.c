/* term.c --- the terminal of a program without graphics.
 *
 * What the program prints goes to stdout as UTF-8, without its DolDoc
 * commands (host/output.c).  Lines (GetStr()) and keys (GetKey(),
 * ScanKey()) come from stdin, which is read only when the program asks
 * for one; a terminal does the editing of lines, and is switched to
 * single keys, without echo, when one is asked for.  Where stdin ends,
 * asking for more throws 'EOF', which ends the program (main.c). */
#include "../kernel/gregs.h"
#include "../kernel/kernel.h"
#include "../hc/hc.h"
#include "../host/host.h"
#include <errno.h>
#include <linux/futex.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <termios.h>
#include <unistd.h>

U16 tosrun_unicode(U8 ch);
CKeyDevEntry *KeyDevAdd(void *fp_put_key, void *fp_puts, I64 priority, Bool key_descs);
void SleepUntil(I64 wake_jiffy);
I64 Char2ScanCode(I64 ch, I64 sc_flags);

/* ------------------------------------------------------------ out */

static char out[16384];
static size_t nout;
static U8 out_lock;
static int out_tty = -1;

/* A terminal that doesn't block, as whoever shares it can make it, is only
 * busy for now. */
static Bool again(int fd, short what) {
  struct pollfd p = {fd, what, 0};
  if (errno == EAGAIN) poll(&p, 1, -1);
  return errno == EAGAIN || errno == EINTR;
}

static void send(const char *s, size_t n) {
  while (n) {
    ssize_t k = write(1, s, n);
    if (k < 0 && again(1, POLLOUT)) continue;
    if (k <= 0) return;
    s += k;
    n -= k;
  }
}

static void flush_locked(void) {
  send(out, nout);
  nout = 0;
}

void rt_flush(void) {
  if (!__atomic_load_n(&nout, __ATOMIC_RELAXED) || LBts(&out_lock, 0)) return;
  flush_locked();
  LBtr(&out_lock, 0);
}

/* At the end, when another CPU may still print. */
void rt_flush_last(void) {
  for (int i = 0; LBts(&out_lock, 0); i++)
    if (i == 1000) return;
    else usleep(1000);
  flush_locked();
  LBtr(&out_lock, 0);
}

static Bool is_tty(int fd) {
  struct termios t;
  return !ioctl(fd, TCGETS, &t);
}

/* Somebody at a terminal sees each piece at once; for others it goes out
 * when the program waits, at the end, and in between if the last time was
 * some milliseconds ago. */
static void put(TextOut *o, const char *s, size_t n) {
  static struct timespec last;
  struct timespec now;
  spin_lock_bit(&out_lock, 0);
  if (out_tty < 0) out_tty = is_tty(1);
  if (nout + n > sizeof out) flush_locked();
  if (n > sizeof out)
    send(s, n);
  else {
    memcpy(out + nout, s, n);
    nout += n;
  }
  clock_gettime(CLOCK_MONOTONIC, &now);
  if (out_tty || (now.tv_sec - last.tv_sec) * 1000000000LL + now.tv_nsec - last.tv_nsec > 10000000) {
    flush_locked();
    last = now;
  }
  LBtr(&out_lock, 0);
}

TextOut out_std = {.put = put};

/* Only the program's own task has the terminal.  (Another would need
 * DocTermNew(), and with that comes a window.) */
static Bool shows(void) { return Fs == rt_task || IsRaw(); }

HC_THUNK(KDConPutS, 1, B);
__attribute__((used)) static Bool KDConPutS(U8 *st) {
  if (shows()) out_text(&out_std, st, (I64)strlen((char *)st));
  return TRUE;
}

HC_THUNK(KDConPutKey, 2, B);
__attribute__((used)) static Bool KDConPutKey(I64 ch, I64 sc) {
  U8 b = (U8)ch;
  if (!b || !shows()) return TRUE;
  if (b == CH_BACKSPACE) put(&out_std, "\b \b", 3);
  else out_text(&out_std, &b, 1);
  return TRUE;
}

RT_INIT_CON(30, keydev) {
  RT_NEED(prog_poll);
  KeyDevAdd(C2HC(KDConPutKey, "ii", 'B'), C2HC(KDConPutS, "i", 'B'), 0x70000000, FALSE);
  tosrun_at_exit(rt_flush_last);
}

/* ------------------------------------------------------------ in */

static U8 in[4096];
static U32 in_first, in_last;      /* counts of bytes */
static volatile I32 asked;         /* a futex: the reader is to read */
static volatile Bool in_end;
static CTask *key_task, *line_task;        /* they wait */
static struct termios normal;
static int in_tty = -1;
static Bool keys_on;

static void normal_again(void) {
  if (keys_on) ioctl(0, TCSETSW, &normal);
  keys_on = FALSE;
}

/* Lines or single keys? */
static void in_mode(Bool keys) {
  if (in_tty < 0) {
    in_tty = !ioctl(0, TCGETS, &normal);
    if (in_tty) {
      tosrun_at_exit(normal_again);
      rt_signals();
    }
  }
  if (!in_tty || keys == keys_on) return;
  if (!keys) {
    normal_again();
    return;
  }
  struct termios t = normal;
  t.c_lflag &= ~(ICANON | ECHO);
  t.c_iflag &= ~(ICRNL | IXON);
  t.c_cc[VMIN] = 1;
  t.c_cc[VTIME] = 0;
  keys_on = !ioctl(0, TCSETSW, &t);
}

static void *reader(void *arg) {
  for (;;) {
    while (!asked) syscall(SYS_futex, &asked, FUTEX_WAIT_PRIVATE, 0, NULL, NULL, 0);
    U8 b[1024];
    ssize_t n = read(0, b, sizeof b);
    if (n < 0 && again(0, POLLIN)) continue;
    for (ssize_t i = 0; i < n; i++) in[(in_last + i) % sizeof in] = b[i];
    if (n > 0) __atomic_store_n(&in_last, in_last + (U32)n, __ATOMIC_RELEASE);
    else in_end = TRUE;
    asked = 0;
    core_wake(&cpu_structs[0]);
    if (n <= 0) return NULL;
  }
}

static U32 in_num(void) { return __atomic_load_n(&in_last, __ATOMIC_ACQUIRE) - in_first; }

/* More bytes, please.  FALSE: there will be none. */
static Bool ask(void) {
  static Bool runs;
  if (in_end) return FALSE;
  if (!runs) {
    pthread_t th;
    runs = TRUE;
    if (pthread_create(&th, NULL, reader, NULL)) {
      in_end = TRUE;
      return FALSE;
    }
  }
  if (!asked && sizeof in - in_num() >= 1024) {
    asked = 1;
    syscall(SYS_futex, &asked, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
  }
  return TRUE;
}

/* The next character, in TempleOS's set: 0: there is none yet. */
static U32 take(void) {
  U32 n = in_num();
  if (!n) return 0;
  U32 c = in[in_first % sizeof in], more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (more >= n) {                 /* the rest of it is on its way */
    if (!in_end) return 0;
    more = n - 1;
  }
  in_first++;
  if (c < 0x80) return c ? c : ' ';
  U32 u = c & (0x3F >> more);
  for (; more; more--) u = u << 6 | (in[in_first++ % sizeof in] & 0x3F);
  for (U32 i = 1; i < 256; i++)
    if (tosrun_unicode((U8)i) == u) return i;
  return '?';
}

/* fp_getstr2 */
HC_THUNK(GetStr2, 1, p);
__attribute__((used)) static U8 *GetStr2(I64 flags) {
  I64 n = 0, cap = 80;
  U8 *st = MAlloc(cap, NULL);
  in_mode(FALSE);
  for (;;) {
    U32 c = take();
    if (!c) {
      if (ask()) {
        line_task = Fs;
        SleepUntil(cnts.jiffies + 1000);
        line_task = NULL;
        continue;
      }
      if (!n) {
        Free(st);
        throw_(CH8("EOF"));
      }
      break;
    }
    if (c == '\r') continue;
    if (c == '\n' && !(flags & GSF_WITH_NEW_LINE)) break;
    if (n + 2 > cap) {
      U8 *big = MAlloc(cap * 2, NULL);
      memcpy(big, st, n);
      Free(st);
      st = big;
      cap *= 2;
    }
    st[n++] = (U8)c;
    if (c == '\n') break;
  }
  st[n] = 0;
  return st;
}

RT_INIT_CON(31, fp_getstr2) {
  RT_NEED(prog_poll);
  fp_getstr2 = C2HC(GetStr2, "i", 'p');
}

/* A key's escape sequence, after the ESC: its scan code, or 0. */
static I64 sequence(void) {
  static const struct { char end; U8 num, sc; } keys[] = {
      {'A', 0, SC_CURSOR_UP}, {'B', 0, SC_CURSOR_DOWN}, {'C', 0, SC_CURSOR_RIGHT}, {'D', 0, SC_CURSOR_LEFT}, {'H', 0, SC_HOME},
      {'F', 0, SC_END}, {'~', 1, SC_HOME}, {'~', 2, SC_INS}, {'~', 3, SC_DELETE}, {'~', 4, SC_END}, {'~', 5, SC_PAGE_UP},
      {'~', 6, SC_PAGE_DOWN}, {'P', 0, SC_F1}, {'Q', 0, SC_F2}, {'R', 0, SC_F3}, {'S', 0, SC_F4}, {'~', 11, SC_F1}, {'~', 12, SC_F2},
      {'~', 13, SC_F3}, {'~', 14, SC_F4}, {'~', 15, SC_F5}, {'~', 17, SC_F6}, {'~', 18, SC_F7}, {'~', 19, SC_F8}, {'~', 20, SC_F9},
      {'~', 21, SC_F10}, {'~', 23, SC_F11}, {'~', 24, SC_F12}, {'Z', 0, SC_TAB}};
  U32 at = in_first, end = in_first + in_num(), num[2] = {0}, k = 0;
  U8 c = in[at++ % sizeof in];
  if ((c != '[' && c != 'O') || at == end) return 0;
  for (; at < end; at++) {
    c = in[at % sizeof in];
    if (c == ';') k = 1;
    else if (c >= '0' && c <= '9') num[k] = num[k] * 10 + c - '0';
    else break;
  }
  if (at == end) return 0;
  if (c != '~' && num[0] < 2) num[0] = 0;
  in_first = at + 1;
  for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
    if (keys[i].end == (char)c && keys[i].num == num[0]) {
      I64 mod = num[1] ? num[1] - 1 : 0, sc = keys[i].sc;
      if (c == 'Z') mod = 1;
      return sc | (mod & 1 ? SCF_SHIFT : 0) | (mod & 2 ? SCF_ALT : 0) | (mod & 4 ? SCF_CTRL : 0) | 1LL << 62;
    }
  return 1LL << 62;                /* some other key: TempleOS has none like it */
}

/* The next key: FALSE: there is none yet. */
static Bool key(I64 *ch, I64 *sc) {
  U32 c = take();
  if (!c) return FALSE;
  *ch = c;
  I64 mod = 0;
  if (c == CH_ESC && in_num()) {
    if ((*sc = sequence())) {
      *sc &= ~(1LL << 62);
      *ch = (*sc & 255) == SC_TAB ? '\t' : 0;
      return *sc != 0;
    }
    if (!(c = take())) c = CH_ESC;
    else mod = SCF_ALT;
    *ch = c;
  }
  if (c == '\r') *ch = '\n';
  if (c == 127) *ch = CH_BACKSPACE;
  *sc = *ch == '\n' ? SC_ENTER : *ch == CH_BACKSPACE ? SC_BACKSPACE : *ch == '\t' ? SC_TAB : *ch == CH_ESC ? SC_ESC : Char2ScanCode(*ch, 0);
  *sc |= mod;
  return TRUE;
}

/* The task gets the next key, down and up again, if there is one. */
static Bool give(CTask *task) {
  I64 ch, sc;
  if (!key(&ch, &sc)) return FALSE;
  TaskMsg(task, NULL, MSG_KEY_DOWN, ch, sc, 0);
  TaskMsg(task, NULL, MSG_KEY_UP, ch, sc | SCF_KEY_UP, 0);
  key_task = NULL;
  return TRUE;
}

/* job.c, ScanMsg(): the task looks for keys, and has no messages. */
Bool rt_key_wanted(void) {
  in_mode(TRUE);
  if (in_num() && give(Fs)) return TRUE;
  if (ask()) key_task = Fs;
  return FALSE;
}

/* ... and waits for one: there will be none. */
Bool rt_key_end(void) { return in_end && !in_num(); }

RT_INIT_CON(32, ScanMsg) {
  RT_NEED(prog_poll);
  RT_NEED(rt_key_wanted);
  RT_NEED(rt_key_end);
}

/* CPU 0, between two tasks. */
void prog_poll(void) {
  if (!in_num() && !in_end) return;
  if (line_task) line_task->wake_jiffy = 0;
  if (key_task && TaskValidate(key_task)) {
    CTask *t = key_task;
    if (in_num()) give(t);
    else TaskRstAwaitingMsg(t);
    key_task = NULL;
  }
}
