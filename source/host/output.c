/* output.c --- the text that programs print, on its way to the host.
 *
 * TempleOS's text ends up in a document on the screen.  What a program
 * prints that came from the host's command line, and what the command
 * lines on the desktop print, goes to a TextOut as well: as UTF-8, and
 * without DolDoc commands (of one with a tag, like $LK,"tag",A="..."$,
 * the tag stays).  A TextOut is stdout, the log, which tosrun --read shows, or
 * a connection to another program (remote.c). */
#include "../kernel/gregs.h"
#include "../tosrun.h"
#include "host.h"
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

U16 tosrun_unicode(U8 ch);

/* A character of the screen as UTF-8: how many bytes. */
int utf8_cell(U8 ch, char *d) {
  U32 u = tosrun_unicode(ch);
  if (u < 0x80) {
    d[0] = (char)u;
    return 1;
  }
  if (u < 0x800) {
    d[0] = (char)(0xC0 | u >> 6);
    d[1] = (char)(0x80 | (u & 0x3F));
    return 2;
  }
  d[0] = (char)(0xE0 | u >> 12);
  d[1] = (char)(0x80 | (u >> 6 & 0x3F));
  d[2] = (char)(0x80 | (u & 0x3F));
  return 3;
}

/* The same for text, with lines and tabs. */
int utf8_put(U8 ch, char *d) {
  if (ch != '\n' && ch != '\t') return utf8_cell(ch, d);
  d[0] = (char)ch;
  return 1;
}

/* ------------------------------------------------------------ a program's text */

typedef struct Chunk { TextOut *o; size_t n; char b[1024]; } Chunk;

static void chunk_flush(Chunk *c) {
  if (c->n) c->o->put(c->o, c->b, c->n);
  c->n = 0;
}

static void chunk_put(Chunk *c, U8 ch) {
  if (c->n + 4 > sizeof c->b) chunk_flush(c);
  c->n += utf8_put(ch, c->b + c->n);
}

/* A DolDoc command shows its tag, if it has one, and nothing else. */
static void command(Chunk *c, const char *cmd, int n) {
  static const char *with_tag[] = {"TX", "LK", "MA", "MU", "BT", "CB", "LS", "TR", "DA", NULL};
  int k = 0;
  while (k < n && cmd[k] != ',' && cmd[k] != '+') k++;
  Bool tag = FALSE;
  for (int i = 0; with_tag[i]; i++)
    if (k == 2 && !strncmp(cmd, with_tag[i], 2)) tag = TRUE;
  if (!tag) {
    if (k == 2 && !strncmp(cmd, "CR", 2)) chunk_put(c, '\n');
    return;
  }
  const char *q = memchr(cmd, '"', n);
  if (!q) return;
  for (q++; q < cmd + n && *q != '"'; q++) {
    if (*q == '\\' && q + 1 < cmd + n) q++;
    chunk_put(c, (U8)*q);
  }
}

/* TempleOS text.  A command can come in pieces. */
void out_text(TextOut *o, const U8 *s, I64 n) {
  Chunk c = {.o = o};
  spin_lock_bit(&o->lock, 0);
  for (I64 i = 0; i < n; i++) {
    U8 ch = s[i];
    if (o->st == 0) {
      if (ch == '$')
        o->st = 1;                /* after a '$' */
      else if (ch != CH_CURSOR)   /* in a document, the cursor's place: not shown */
        chunk_put(&c, ch);
    } else if (o->st == 1 && ch == '$') {
      chunk_put(&c, '$');
      o->st = 0;
    } else {
      if (o->st == 1) o->ncmd = 0;
      o->st = 2;                  /* in a command */
      if (ch == '$') {
        command(&c, o->cmd, o->ncmd);
        o->st = 0;
      } else if (o->ncmd < (int)sizeof o->cmd)
        o->cmd[o->ncmd++] = (char)ch;
    }
  }
  chunk_flush(&c);
  spin_unlock_bit(&o->lock, 0);
}

void out_plain(TextOut *o, const U8 *s, I64 n) {
  Chunk c = {.o = o};
  spin_lock_bit(&o->lock, 0);
  for (I64 i = 0; i < n; i++) chunk_put(&c, s[i]);
  chunk_flush(&c);
  spin_unlock_bit(&o->lock, 0);
}

#ifndef TOSRUN_RT                  /* programs: rt/term.c, rt/gfx.c */
/* ------------------------------------------------------------ the log */

/* The last megabyte. */
#define LOG_MAX (1 << 20)
static pthread_mutex_t log_mu = PTHREAD_MUTEX_INITIALIZER;
static char *log_buf;
static U64 log_in, log_out;         /* bytes that came, and that were read */

static void log_put(TextOut *o, const char *s, size_t n) {
  (void)o;
  mu_lock(&log_mu);
  if (!log_buf) log_buf = malloc(LOG_MAX);
  for (size_t i = 0; log_buf && i < n;) {
    size_t at = log_in % LOG_MAX, m = MinI64(n - i, LOG_MAX - at);
    memcpy(log_buf + at, s + i, m);
    log_in += m;
    i += m;
  }
  mu_unlock(&log_mu);
}

/* What came since the last call, or as much of it as there is still;
 * malloc'ed. */
char *log_take(size_t *_n) {
  mu_lock(&log_mu);
  Bool lost = log_in - log_out > LOG_MAX;
  if (lost) log_out = log_in - LOG_MAX;
  size_t n = log_in - log_out;
  char *res = malloc(n + 1);
  if (res) {
    for (size_t i = 0; i < n; i++) res[i] = log_buf[(log_out + i) % LOG_MAX];
    log_out = log_in;
  } else
    n = 0;
  mu_unlock(&log_mu);
  if (res) res[n] = 0;
  char *nl = lost && res ? strchr(res, '\n') : NULL;
  if (nl) {                         /* from the start of a line */
    n -= nl + 1 - res;
    memmove(res, nl + 1, n + 1);
  }
  *_n = n;
  return res;
}

/* ------------------------------------------------------------ stdout */

/* It waits here for a thread that writes it: a reader that is slow, or has
 * stopped, holds up the task that prints, and not TempleOS. */
#define STD_MAX (1 << 20)
static pthread_mutex_t std_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t std_more = PTHREAD_COND_INITIALIZER, std_done = PTHREAD_COND_INITIALIZER;
static char *std_buf;
static size_t std_n, std_cap;
static Bool std_busy, std_gone;    /* it is being written; nobody reads it any more */
static Bool std_direct;            /* no thread: whoever prints writes it */
Bool std_failed;

/* With SIGPIPE blocked.  0, or errno.  A stdout that doesn't block, as
 * whoever shares it can make it, is only full for now. */
static int std_out(const char *p, size_t n) {
  while (n) {
    const ssize_t w = write(1, p, n);
    if (w > 0) p += w, n -= (size_t)w;
    else if (!w) return EIO;
    else if (errno == EAGAIN) {
      struct pollfd pf = {1, POLLOUT, 0};
      poll(&pf, 1, -1);
    } else if (errno != EINTR)
      return errno;
  }
  return 0;
}

static sigset_t pipe_block(void) {
  sigset_t pipe, was;
  sigemptyset(&pipe);
  sigaddset(&pipe, SIGPIPE);
  pthread_sigmask(SIG_BLOCK, &pipe, &was);
  return was;
}

static void std_lost(int e) {
  std_failed = std_gone = TRUE;
  if (e != EPIPE) host_log("tosrun: stdout: %s", strerror(e));
  else if (!opts.background && !host_watched()) tosrun_exit_sig(SIGPIPE);    /* tosrun FILE.HC | head */
}

static void *std_main(void *arg) {
  char *b = NULL;
  size_t cap = 0;
  pipe_block();
  mu_lock(&std_mu);
  for (;;) {
    while (!std_n) {
      std_busy = FALSE;
      pthread_cond_broadcast(&std_done);
      pthread_cond_wait(&std_more, &std_mu);
    }
    char *p = std_buf;
    size_t n = std_n, c = std_cap;
    std_buf = b, std_cap = cap, std_n = 0;
    b = p, cap = c;
    std_busy = TRUE;
    mu_unlock(&std_mu);
    const int e = std_out(p, n);
    mu_lock(&std_mu);
    if (!e) continue;
    std_gone = TRUE;
    std_n = 0;
    mu_unlock(&std_mu);
    std_lost(e);
    mu_lock(&std_mu);
  }
  return NULL;
}

/* Before all the CPUs start, which take what threads there are. */
void std_start(void) {
  static Bool done;
  mu_lock(&std_mu);
  if (!done && !opts.to) {
    pthread_t t;
    done = TRUE;
    if (!pthread_create(&t, NULL, std_main, NULL)) pthread_setname_np(t, "tosrun-stdout"), pthread_detach(t);
    else std_direct = TRUE;
  }
  mu_unlock(&std_mu);
}

void std_write(const char *s, size_t n) {
  if (opts.to) {                    /* a client has nothing else to do, and ends without tosrun_exit() */
    fwrite(s, 1, n, stdout);
    fflush(stdout);
    return;
  }
  std_start();
  if (std_direct) {
    if (std_gone) return;
    const sigset_t was = pipe_block();
    const int e = std_out(s, n);
    if (e) std_lost(e);
    pthread_sigmask(SIG_SETMASK, &was, NULL);
    return;
  }
  mu_lock(&std_mu);
  if (!std_gone && std_n + n > std_cap) {
    size_t cap = MaxI64(2 * std_cap, std_n + n + 4096);
    char *b = realloc(std_buf, cap);
    if (b) std_buf = b, std_cap = cap;
  }
  if (!std_gone && std_n + n <= std_cap) {
    memcpy(std_buf + std_n, s, n);
    std_n += n;
    pthread_cond_signal(&std_more);
  }
  mu_unlock(&std_mu);
}

Bool std_wait(double secs) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  I64 ns = ts.tv_nsec + (I64)(secs * 1e9);
  ts.tv_sec += ns / 1000000000, ts.tv_nsec = ns % 1000000000;
  mu_lock(&std_mu);
  Bool waits;
  while ((waits = !std_gone && (std_n || std_busy)))
    if (pthread_cond_timedwait(&std_done, &std_mu, &ts)) break;
  mu_unlock(&std_mu);
  return !waits;
}

/* Nothing that comes from now on is written. */
void std_end(void) {
  mu_lock(&std_mu);
  std_gone = TRUE;
  mu_unlock(&std_mu);
}

static Bool std_full(TextOut *o) {
  (void)o;
  return __atomic_load_n(&std_n, __ATOMIC_RELAXED) > STD_MAX;
}

static void std_put(TextOut *o, const char *s, size_t n) {
  std_write(s, n);
  log_put(o, s, n);
}

TextOut out_std = {.put = std_put, .full = std_full}, out_log = {.put = log_put};
#endif

/* A character of raw mode, the debugger's. */
void out_raw(TextOut *o, U8 ch) {
  char b[4];
  if (ch == CH_BACKSPACE)
    o->put(o, "\b \b", 3);
  else
    o->put(o, b, utf8_put(ch, b));
}
