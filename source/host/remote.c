/* remote.c --- instances: each TOS that runs has an ID, and other programs
 * reach it by that: tos send ID, tos list, front ends such as Emacs.
 *
 * A TOS listens on a Unix socket, ID.sock, in a folder that only the user
 * can open: /run/user/UID/tos ($XDG_RUNTIME_DIR), or /tmp/tos-UID.  Both
 * ends are here: a thread for each connection of the TOS that serves, and
 * client_main() for the tos command that asks.
 *
 * The client sends requests, each a line and N bytes of text after it:
 *   NAME A B C D N
 * where A to D are numbers, 0 if NAME has no use for them:
 *   info                     what runs there
 *   code, file               HolyC code, or a file's name, for the next "run"
 *   run A B                  run them; A: somebody types to the program, too;
 *                            B: print answers, as a command line does
 *   type, shot, view ...     the steps of the command line (step_names)
 *   mount A                  the folder in the text, as drive A or the next free
 *   close                    end TOS
 *   attach                   the connection becomes a screen (front.c)
 * TOS answers all but code, file and attach with
 *   T N  or  P N             N bytes of text, or of a PNG picture, follow
 *   = STATUS N               it is done: 0, or 1 and why, in N bytes of text */
#include "../tos.h"
#include "../kernel/kernel.h"
#include "host.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <sys/eventfd.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define ID_MAX 32
#define TEXT_MAX (256LL << 20)

static const char *const step_names[] = {
    [STEP_TYPE] = "type", [STEP_WAIT] = "wait", [STEP_SHOT] = "shot",     [STEP_VIEW] = "view",
    [STEP_READ] = "read", [STEP_SHOW] = "show", [STEP_SCREEN] = "screen", [STEP_WINDOW] = "window",
    [STEP_HIDE] = "hide", [STEP_FRONT] = "front"};

/* ------------------------------------------------------------ the folder */

/* A folder of ours that nobody else can look into, made if it is not there. */
static Bool private_dir(const char *d) {
  struct stat st;
  if (mkdir(d, 0700) && errno != EEXIST) return FALSE;
  return !lstat(d, &st) && S_ISDIR(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 077);
}

/* The folder of the sockets, or NULL. */
static const char *sock_dir(void) {
  static char d[80];               /* a socket's name has 107 characters at most */
  const char *run = getenv("XDG_RUNTIME_DIR");
  if (*d) return d;
  if (run && *run == '/' && strlen(run) <= 107 - ID_MAX - strlen("/tos/.sock")) {
    snprintf(d, sizeof d, "%s/tos", run);
    if (private_dir(d)) return d;
  }
  snprintf(d, sizeof d, "/run/user/%d/tos", (int)geteuid());
  if (private_dir(d)) return d;
  snprintf(d, sizeof d, "/tmp/tos-%d", (int)geteuid());
  if (private_dir(d)) return d;
  *d = 0;
  return NULL;
}

/* The ID's socket, or with ".log" the file of its messages. */
static const char *id_file(char *buf, const char *id, const char *ext) {
  const char *d = sock_dir();
  if (!d) host_die("no private folder for the sockets of TOS (in $XDG_RUNTIME_DIR or /tmp)");
  snprintf(buf, sizeof(((struct sockaddr_un *)0)->sun_path), "%s/%.*s%s", d, ID_MAX, id, ext);
  return buf;
}

Bool id_ok(const char *id) {
  size_t n = strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
  return n && n <= ID_MAX && !id[n] && *id != '-';
}

/* A connection to it, or -1. */
static int id_connect(const char *id) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  id_file(a.sun_path, id, ".sock");
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0 || !connect(fd, (struct sockaddr *)&a, sizeof a)) return fd;
  int e = errno;
  close(fd);
  errno = e;
  return -1;
}

/* ------------------------------------------------------------ both ends */

typedef struct Conn {
  int fd;
  size_t at, have;                 /* read already: buf[at] to buf[have-1] */
  char buf[4096];
} Conn;

/* A reader that is gone is an error here, not a signal. */
Bool sock_send(int fd, const void *p, size_t n) {
  const char *b = p;
  while (n) {
    ssize_t w = send(fd, b, n, MSG_NOSIGNAL);
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) return FALSE;
    b += w;
    n -= (size_t)w;
  }
  return TRUE;
}

static Bool conn_fill(Conn *c) {
  ssize_t n;
  while ((n = read(c->fd, c->buf, sizeof c->buf)) < 0 && errno == EINTR) {}
  c->at = 0;
  c->have = n > 0 ? (size_t)n : 0;
  return n > 0;
}

static Bool conn_line(Conn *c, char *l, size_t cap) {
  for (size_t n = 0;;) {
    if (c->at == c->have && !conn_fill(c)) return FALSE;
    char ch = c->buf[c->at++];
    if (ch == '\n') {
      l[n] = 0;
      return TRUE;
    }
    if (n + 1 == cap) return FALSE;
    l[n++] = ch;
  }
}

/* The next n bytes, malloc'ed, with a zero after them. */
static char *conn_bytes(Conn *c, size_t n) {
  char *res = n <= TEXT_MAX ? malloc(n + 1) : NULL;
  for (size_t i = 0; res && i < n;) {
    if (c->at == c->have && !conn_fill(c)) {
      free(res);
      return NULL;
    }
    size_t m = MinI64(n - i, c->have - c->at);
    memcpy(res + i, c->buf + c->at, m);
    c->at += m;
    i += m;
  }
  if (res) res[n] = 0;
  return res;
}

/* ------------------------------------------------------------ TOS's end */

static char my_id[ID_MAX + 1];
static int lsock = -1;
static int ready_fd = -1;          /* to tos start, until this TOS in the background is ready */
static Bool rebooting;
static time_t started;

const char *remote_id(void) { return my_id; }

Bool host_watched(void) { return video_shown() || __atomic_load_n(&fronts, __ATOMIC_RELAXED) > 0; }

/* Is there a client that types, or has something to type later? */
static int typists;
Bool client_types(void) { return __atomic_load_n(&typists, __ATOMIC_RELAXED) > 0; }

static Bool answer(Conn *c, char kind, const void *p, size_t n) {
  char head[40];
  int h = snprintf(head, sizeof head, "%c %zu\n", kind, n);
  return sock_send(c->fd, head, (size_t)h) && sock_send(c->fd, p, n);
}

static Bool done(Conn *c, int status, const char *why) {
  char head[60];
  size_t n = why ? strlen(why) : 0;
  int h = snprintf(head, sizeof head, "= %d %zu\n", status, n);
  return sock_send(c->fd, head, (size_t)h) && sock_send(c->fd, why, n);
}

/* A job that runs for a client, and its text on the way there: the
 * TempleOS task that prints fills buf, the connection's thread empties it.
 * When the client goes away, the job runs on, and its text goes to the
 * log. */
typedef struct Run {
  TextOut out;                         /* first: pipe_put() gets it */
  HostJob job;
  pthread_mutex_t mu;
  char *buf;
  size_t n, cap;
  int ev;                          /* an eventfd: there is text, or the end */
  int refs;                        /* the job and the connection */
  Bool gone, over;
} Run;

#define RUN_BUF (4 << 20)

static void run_free(Run *r) {
  if (__atomic_sub_fetch(&r->refs, 1, __ATOMIC_ACQ_REL)) return;
  for (int i = 0; i < r->job.n; i++) free((char *)r->job.progs[i].str);
  free(r->job.progs);
  free(r->buf);
  close(r->ev);
  free(r);
}

static Bool run_full(TextOut *o) {        /* a client that does not read */
  Run *r = (Run *)o;
  mu_lock(&r->mu);
  const Bool res = r->n > RUN_BUF && !r->gone;
  mu_unlock(&r->mu);
  return res;
}

static void run_put(TextOut *o, const char *s, size_t n) {
  Run *r = (Run *)o;
  mu_lock(&r->mu);
  if (r->gone) {
    mu_unlock(&r->mu);
    out_log.put(&out_log, s, n);
    return;
  }
  if (r->n + n > r->cap) {
    size_t cap = MaxI64(2 * r->cap, r->n + n + 4096);
    char *q = realloc(r->buf, cap);
    if (!q) {
      mu_unlock(&r->mu);
      return;
    }
    r->buf = q;
    r->cap = cap;
  }
  memcpy(r->buf + r->n, s, n);
  r->n += n;
  mu_unlock(&r->mu);
  eventfd_write(r->ev, 1);
}

static void run_over(HostJob *j) {
  Run *r = j->arg;
  mu_lock(&r->mu);
  r->over = TRUE;
  mu_unlock(&r->mu);
  eventfd_write(r->ev, 1);
  run_free(r);
}

/* Run the programs, and pass on their text until they end.  FALSE: the
 * client is gone. */
static Bool conn_run(Conn *c, Prog *progs, int n, Bool attended, Bool answers) {
  Run *r = calloc(1, sizeof *r);
  const int ev = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (!r || ev < 0) {
    if (ev >= 0) close(ev);
    free(r);
    for (int i = 0; i < n; i++) free((char *)progs[i].str);
    free(progs);
    return done(c, 1, "TOS has no memory for that, or too many files open");
  }
  r->out.put = run_put;
  r->out.full = run_full;
  r->job = (HostJob){.progs = progs, .n = n, .out = &r->out, .over = run_over, .arg = r, .attended = attended, .answers = answers};
  r->ev = ev;
  r->refs = 2;
  pthread_mutex_init(&r->mu, NULL);
  job_start(&r->job);
  Bool here = TRUE, over = FALSE, told = FALSE;
  while (here && !over) {
    mu_lock(&r->mu);
    char *b = r->buf;
    size_t len = r->n;
    over = r->over && !len;
    if (len) {
      r->buf = NULL;
      r->n = r->cap = 0;
    }
    mu_unlock(&r->mu);
    if (len) {
      here = answer(c, 'T', b, len);
      free(b);
    } else if (over)
      here = done(c, r->job.status, r->job.status && r->job.alone ? "the main terminal is busy: this ran in one of its own, which "
                                                                  "does not know what was defined there" : NULL);
    else {
      struct pollfd p[2] = {{.fd = c->fd, .events = POLLRDHUP}, {.fd = r->ev, .events = POLLIN}};
      char why[200];
      if (!poll(p, 2, told ? -1 : 3000)) {
        told = TRUE;
        if (job_waits(&r->job, why, sizeof why)) here = answer(c, 'W', why, strlen(why));
      }
      if (p[0].revents) here = FALSE;
      eventfd_t v;
      eventfd_read(r->ev, &v);
    }
  }
  mu_lock(&r->mu);
  r->gone = TRUE;
  if (!here) __atomic_store_n(&r->job.attended, FALSE, __ATOMIC_RELAXED);
  if (r->n) out_log.put(&out_log, r->buf, r->n);
  r->n = 0;
  mu_unlock(&r->mu);
  run_free(r);
  return here;
}

typedef struct Mount { int let; char *dir; } Mount;
static Bool mounted[26];           /* later than at the start */

static void mount_call(void *arg) {
  Mount *m = arg;
  int l = m->let;
  if (!l)
    for (l = 'D'; l <= 'L' && opts.drives[l - 'A']; l++) {}
  if (l < 'D' || l > 'L' || opts.drives[l - 'A'] || !HostDrvMount((U8)l, (U8 *)m->dir)) {
    m->let = -l;
    return;
  }
  opts.drives[l - 'A'] = m->dir;
  mounted[l - 'A'] = TRUE;
  m->let = l;
}

static Bool conn_mount(Conn *c, int let, char *dir) {
  char s[4300];
  Mount m = {let, dir};
  if (!on_cpu0(mount_call, &m, 5)) {
    free(dir);
    return done(c, 1, "TempleOS is busy");
  }
  if (m.let < 0) {
    if (-m.let > 'L' || -m.let < 'D')
      snprintf(s, sizeof s, "no free drive letter");
    else
      snprintf(s, sizeof s, "can't mount %s as %c:%s%s", dir, -m.let, opts.drives[-m.let - 'A'] ? ", which is " : "",
               opts.drives[-m.let - 'A'] ? opts.drives[-m.let - 'A'] : "");
    free(dir);
    return done(c, 1, s);
  }
  int n = snprintf(s, sizeof s, "%c: %s\n", m.let, dir);
  return answer(c, 'T', s, (size_t)n) && done(c, 0, NULL);
}

static const char *what_runs(void) {
  static char s[80];
  const char *n = !opts.nprogs ? "desktop" : opts.progs[0].code ? "HolyC code" : opts.progs[0].str;
  const char *slash = opts.nprogs && !opts.progs[0].code ? strrchr(n, '/') : NULL;
  snprintf(s, sizeof s, "%s", slash ? slash + 1 : n);
  return s;
}

static void conn_close(Conn *c) {
  done(c, 0, NULL);
  tos_close();
}

/* There is no memory for a thread: only tos stop gets what it asks for. */
static void conn_poor(int fd) {
  static Conn c;
  char l[256];
  struct timeval tv = {1, 0};
  c.fd = fd;
  c.at = c.have = 0;
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  if (conn_line(&c, l, sizeof l) && !strncmp(l, "close ", 6)) conn_close(&c);
  close(fd);
}

static void *conn_main(void *arg) {
  Conn *c = arg;
  char l[256], name[16];
  Prog *progs = NULL;
  int n = 0;
  Bool here = TRUE, typed = FALSE;
  step_client = c->fd;
  while (here && conn_line(c, l, sizeof l)) {
    long v[4] = {0}, len = 0;
    if (sscanf(l, "%15s %ld %ld %ld %ld %ld", name, v, v + 1, v + 2, v + 3, &len) != 6 || len < 0) break;
    if (!strcmp(name, "close")) conn_close(c);
    char *text = conn_bytes(c, (size_t)len);
    if (!text) break;
    if (!strcmp(name, "attach")) {
      free(text);
      front_main(c->fd, c->buf + c->at, c->have - c->at);
      break;
    }
    if (!strcmp(name, "code") || !strcmp(name, "file")) {
      Prog *more = realloc(progs, (n + 1) * sizeof *progs);
      if (!more) {
        free(text);
        break;
      }
      progs = more;
      progs[n++] = (Prog){text, name[0] == 'c'};
      continue;
    }
    if (!strcmp(name, "run")) {
      here = conn_run(c, progs, n, v[0] != 0, v[1] != 0);
      progs = NULL;
      n = 0;
    } else if (!strcmp(name, "info")) {
      char s[200];
      int k = snprintf(s, sizeof s, "%d %ld %s %s", (int)getpid(), (long)(time(NULL) - started),
                       video_shown() ? "window" : __atomic_load_n(&fronts, __ATOMIC_RELAXED) ? "attached" : "none",
                       what_runs());
      here = answer(c, 'T', s, (size_t)k) && done(c, 0, NULL);
    } else if (!strcmp(name, "mount")) {
      here = conn_mount(c, (int)v[0], text);
      text = NULL;
    } else {
      Step s = {.kind = -1, .str = text, .view = {v[0], v[1], v[2], v[3]}};
      for (int i = 0; i < (int)ARRAY_LEN(step_names); i++)
        if (!strcmp(name, step_names[i])) s.kind = i;
      if (s.kind == STEP_TYPE && !typed) {
        typed = TRUE;
        __atomic_fetch_add(&typists, 1, __ATOMIC_RELAXED);
      }
      char *data = NULL;
      size_t dn = 0;
      const char *why = s.kind < 0 ? "this TOS does not know that request; is it an older one?" : step_do(&s, &data, &dn);
      here = (!data || answer(c, s.kind == STEP_SHOT ? 'P' : 'T', data, dn)) && done(c, why != NULL, why);
      free(data);
    }
    free(text);
  }
  if (typed) __atomic_fetch_sub(&typists, 1, __ATOMIC_RELAXED);
  for (int i = 0; i < n; i++) free((char *)progs[i].str);
  free(progs);
  close(c->fd);
  free(c);
  return NULL;
}

static void *listen_main(void *arg) {
  (void)arg;
  for (;;) {
    int fd = accept4(lsock, NULL, NULL, SOCK_CLOEXEC);
    if (fd < 0) {
      if (errno != EINTR && errno != ECONNABORTED) host_sleep(0.1);     /* no more files, for one */
      continue;
    }
    struct ucred u;
    socklen_t n = sizeof u;
    pthread_t t;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &u, &n) || (u.uid != geteuid() && u.uid)) {
      close(fd);
      continue;
    }
    Conn *c = calloc(1, sizeof *c);
    if (c) c->fd = fd;
    if (!c || pthread_create(&t, NULL, conn_main, c)) {
      free(c);
      conn_poor(fd);
      continue;
    }
    pthread_setname_np(t, "tos-client");
    pthread_detach(t);
  }
  return NULL;
}

/* Does tos start still wait?  Then it prints the log, and removes it. */
static Bool start_waits(void) {
  struct pollfd p = {.fd = ready_fd};
  return p.fd >= 0 && !poll(&p, 1, 0);     /* else that command is gone */
}

static void remote_stop(void) {
  char p[sizeof(((struct sockaddr_un *)0)->sun_path)];
  unlink(id_file(p, my_id, ".sock"));
  if (opts.background && !rebooting && !start_waits()) unlink(id_file(p, my_id, ".log"));
}

/* Reboot() starts TOS over in this process: the command line for that, with
 * the arguments of the first one that are to be there again.  It keeps its
 * ID (TOS_REBOOT), its window and its drives. */
char **remote_reboot(char **args) {
  static char drv[26][4200];
  static char *res[1024];
  int n = 0;
  rebooting = TRUE;
  setenv("TOS_REBOOT", my_id, 1);
  res[n++] = "tos";
  res[n++] = opts.background ? "start" : "run";
  if (opts.background) {
    background_ready();
    if (video_shown()) res[n++] = "--show";
  }
  for (int i = 0; i < 26; i++)
    if (mounted[i]) {
      snprintf(drv[i], sizeof drv[i], "--mount=%c:%s", 'A' + i, opts.drives[i]);
      res[n++] = drv[i];
    }
  for (char **a = args; *a && n < (int)ARRAY_LEN(res) - 1; a++) res[n++] = *a;
  res[n] = NULL;
  return res;
}

static Bool claim(const char *id) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  id_file(a.sun_path, id, ".sock");
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (s < 0) return FALSE;
  if (bind(s, (struct sockaddr *)&a, sizeof a)) {
    int fd = errno == EADDRINUSE ? id_connect(id) : -1;
    if (fd >= 0) {
      close(fd);
      close(s);
      errno = EADDRINUSE;
      return FALSE;
    }
    if (errno == ECONNREFUSED) unlink(a.sun_path);      /* its TOS is gone */
    if (bind(s, (struct sockaddr *)&a, sizeof a)) {
      close(s);
      return FALSE;
    }
  }
  if (listen(s, 32)) {
    close(s);
    return FALSE;
  }
  lsock = s;
  snprintf(my_id, sizeof my_id, "%s", id);
  started = time(NULL);
  return TRUE;
}

/* Take an ID: --id's, the one from before Reboot(), or a random one that is
 * free. */
void remote_claim(void) {
  const Bool must = opts.background;
  const char *id = opts.id ? opts.id : opts.rebooted && *opts.rebooted ? opts.rebooted : NULL;
  if (!sock_dir()) {
    if (must) host_die("no private folder for the sockets of TOS (in $XDG_RUNTIME_DIR or /tmp)");
    return;
  }
  if (id && !claim(id) && must) host_die(errno == EADDRINUSE ? "there is a TOS with the ID %s already" : "can't use the ID %s", id);
  for (int i = 0; lsock < 0 && i < 100; i++) {
    static const char set[] = "abcdefghijkmnpqrstuvwxyz23456789";      /* 32, none of them alike */
    U8 r[4];
    char id[5] = {0};
    if (getrandom(r, sizeof r, 0) != sizeof r) break;
    for (int k = 0; k < 4; k++) id[k] = set[r[k] & 31];
    if (id[0] >= '2' && id[0] <= '9') continue;
    claim(id);
  }
  if (lsock < 0 && must) host_die("can't make a socket in %s: %s", sock_dir(), strerror(errno));
  if (lsock < 0) return;
  tos_at_exit(remote_stop);
  atexit(remote_stop);                     /* host_die() */
}

/* Listen. */
void remote_start(void) {
  pthread_t t;
  if (lsock < 0) return;
  if (pthread_create(&t, NULL, listen_main, NULL)) {
    if (opts.background) host_die("can't start a thread");
    return;
  }
  pthread_setname_np(t, "tos-remote");
  pthread_detach(t);
}

/* ------------------------------------------------------------ tos start */

/* Go on in a process of its own, without the terminal this command runs
 * in; the command waits until background_ready() and prints the ID. */
void background(void) {
  int p[2];
  char log[sizeof(((struct sockaddr_un *)0)->sun_path)], b;
  signals_no_pipe();
  if (opts.rebooted) return;             /* it is there already */
  id_file(log, my_id, ".log");
  if (pipe2(p, O_CLOEXEC)) host_die("can't go to the background: %s", strerror(errno));
  fflush(NULL);
  pid_t pid = fork();
  if (pid < 0) host_die("can't go to the background: %s", strerror(errno));
  if (pid) {
    close(p[1]);
    ssize_t n;
    while ((n = read(p[0], &b, 1)) < 0 && errno == EINTR) {}
    if (n == 1) {
      puts(my_id);
      fflush(stdout);
      if (b == 's') host_log("tos: TempleOS rebooted before all steps were done");
      _exit(b == 's');
    }
    FILE *f = fopen(log, "r");             /* it ended: with these messages */
    for (int ch; f && (ch = fgetc(f)) != EOF;) fputc(ch, stderr);
    unlink(log);
    host_log("tos: TempleOS ended before it was ready");
    _exit(1);
  }
  setsid();
  close(p[0]);
  ready_fd = p[1];
  int null = open("/dev/null", O_RDWR | O_CLOEXEC);
  int err = open(log, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0600);
  dup2(null, 0);
  dup2(null, 1);
  dup2(err >= 0 ? err : null, 2);
}

/* The file of a TOS in the background is in the small memory that the
 * desktop has for its sockets, and a program can make TOS say the same
 * thing for ever.  Only the last messages stay. */
#define LOG_FILE_MAX (1 << 20)
void background_log_cut(void) {
  static char last[LOG_FILE_MAX / 16];
  static U8 busy;
  struct stat st;
  char p[sizeof(((struct sockaddr_un *)0)->sun_path)];
  if (!opts.background || !*my_id || fstat(2, &st) || !S_ISREG(st.st_mode) || st.st_size < LOG_FILE_MAX ||
      LBts(&busy, 0))
    return;
  int fd = open(id_file(p, my_id, ".log"), O_RDONLY | O_CLOEXEC);
  ssize_t n = fd < 0 ? 0 : pread(fd, last, sizeof last, st.st_size - sizeof last);
  if (fd >= 0) close(fd);
  const char *s = n > 0 ? memchr(last, '\n', n) : NULL;
  if (!ftruncate(2, 0) && s) (void)!write(2, s + 1, last + n - s - 1);
  LBtr(&busy, 0);
}

/* TempleOS is up, and the steps are done; or a program reboots it, and nobody
 * does those that are left. */
void background_ready(void) {
  const int fd = __atomic_exchange_n(&ready_fd, -1, __ATOMIC_ACQ_REL);
  if (fd < 0) return;
  if (write(fd, opts.nsteps && !steps_over ? "s" : "r", 1) < 0) tos_exit(1);   /* the command was broken off */
  close(fd);
}

/* ------------------------------------------------------------ the client's end */

static Bool ask(Conn *c, const char *name, const I64 *v, const char *text, size_t n) {
  static const I64 none[4];
  char l[160];
  if (!v) v = none;
  int k = snprintf(l, sizeof l, "%s %ld %ld %ld %ld %zu\n", name, (long)v[0], (long)v[1], (long)v[2], (long)v[3], n);
  return sock_send(c->fd, l, (size_t)k) && (!n || sock_send(c->fd, text, n));
}

/* What TOS answers, to its "=".  Text goes to stdout, or to *_data if
 * that is not NULL, as a picture does.  The status, or -1 if TOS is gone. */
static int get(Conn *c, char **_data, size_t *_n) {
  char l[80];
  for (;;) {
    if (!conn_line(c, l, sizeof l)) return -1;
    long status, len;
    if (l[0] == '=') {
      if (sscanf(l + 1, "%ld %ld", &status, &len) != 2) return -1;
      char *why = conn_bytes(c, (size_t)len);
      if (!why) return -1;
      if (*why) host_log("tos: %s", why);
      free(why);
      return (int)status;
    }
    if (sscanf(l + 1, "%ld", &len) != 1) return -1;
    char *b = conn_bytes(c, (size_t)len);
    if (!b) return -1;
    if (l[0] == 'W') {
      host_log("tos: %s", b);
      free(b);
      continue;
    }
    if (_data) {
      free(*_data);
      *_data = b;
      *_n = (size_t)len;
      continue;
    }
    fwrite(b, 1, (size_t)len, stdout);
    fflush(stdout);
    free(b);
  }
}

static void to_connect(Conn *c, const char *id) {
  c->fd = id_connect(id);
  if (c->fd < 0) host_die("no TOS with the ID %s; tos list shows those that run", id);
}

static int gone(const char *id) {
  host_log("tos: %s ended", id);
  return 1;
}

/* Is text the whole of a statement, a definition or a # line, with
 * nothing open?  1, 0, or -1 if there is nothing in it. */
static int whole(const char *s) {
  int depth = 0, last = 0;
  Bool start = TRUE, hash = FALSE;     /* of a line; in a # line */
  for (; *s; s++) {
    if (*s == '\n') {
      start = TRUE;
      if (hash) last = ';';
      hash = FALSE;
    } else if (start && *s == '#') {
      start = FALSE;
      hash = TRUE;
      if (!strncmp(s, "#if", 3)) depth++;
      if (!strncmp(s, "#endif", 6)) depth--;
      last = '#';
    } else if (*s == '/' && s[1] == '/') {
      while (s[1] && s[1] != '\n') s++;
    } else if (*s == '/' && s[1] == '*') {
      const char *e = strstr(s + 2, "*/");
      if (!e) return 0;
      s = e + 1;
    } else if (*s == '"' || *s == '\'') {
      const char q = *s;
      while (s[1] && s[1] != q) s += s[1] == '\\' && s[2] ? 2 : 1;
      if (!s[1]) return 0;
      s++;
      last = q;
    } else if (strchr("([{", *s)) {
      depth++;
      last = *s;
    } else if (strchr(")]}", *s)) {
      depth--;
      last = *s;
    } else if (!strchr(" \t\r", *s))
      last = *s;
    if (!strchr(" \t\r\n", *s)) start = FALSE;
  }
  return !last ? -1 : depth <= 0 && (last == ';' || last == '}');
}

/* tos send ID and nothing else: each line of stdin runs, and more lines go
 * with it while something in it is open. */
static int talk_main(const char *id) {
  static Conn c;
  const Bool tty = isatty(0) && isatty(1);
  char *line = NULL, *text = NULL;
  size_t cap = 0, n = 0;
  ssize_t got = 0;
  int res = 0;
  to_connect(&c, id);
  while (got >= 0) {
    if (tty) {
      printf("%s%s", id, n ? "...  " : "> ");
      fflush(stdout);
    }
    got = getline(&line, &cap, stdin);
    if (got > 0) {
      if (!(text = realloc(text, n + (size_t)got + 1))) host_die("out of memory");
      memcpy(text + n, line, (size_t)got + 1);
      n += (size_t)got;
    }
    int w = n ? whole(text) : -1;
    if (!w && got >= 0) continue;
    if (n && w >= 0) {
      const I64 v[4] = {0, tty};
      int st = ask(&c, "code", NULL, text, strlen(text)) && ask(&c, "run", v, NULL, 0) ? get(&c, NULL, NULL) : -1;
      if (st < 0) return gone(id);
      res = st;
    }
    n = 0;
  }
  if (tty) putchar('\n');
  return res;
}

static void *get_main(void *arg) { return (void *)(I64)get(arg, NULL, NULL); }

/* A file by a name that means the same in TOS's folder; or, if there is
 * none, as it is: one on TempleOS's drives. */
static char *full_name(const char *file) {
  char *r = realpath(file, NULL);
  return r ? r : host_need(strdup(file));
}

/* tos send ID: mount, start the programs, do the steps while they run, and
 * wait for the programs to end. */
static int send_main(const char *id) {
  static Conn jobs, steps;
  pthread_t th;
  int res = 0;
  Bool any = opts.nprogs || opts.nsteps || opts.nmounts;
  for (int i = 0; i < 26; i++) any |= opts.drives[i] != NULL;
  if (!any) return talk_main(id);
  to_connect(&steps, id);
  for (int i = 0; i < 26 + opts.nmounts; i++) {
    const char *dir = i < 26 ? opts.drives[i] : opts.mounts[i - 26];
    if (!dir) continue;
    I64 v[4] = {i < 26 ? 'A' + i : 0};
    int st = ask(&steps, "mount", v, dir, strlen(dir)) ? get(&steps, NULL, NULL) : -1;
    if (st < 0) return gone(id);
    if (st) return 1;
  }
  if (opts.nprogs) {
    Bool ok = TRUE;
    I64 v[4] = {0};
    for (int i = 0; i < opts.nsteps; i++) v[0] |= opts.steps[i].kind == STEP_TYPE;
    /* It has something to type, but perhaps not at once: TOS is to know. */
    if (v[0] && (!ask(&steps, "type", NULL, NULL, 0) || get(&steps, NULL, NULL) < 0)) return gone(id);
    to_connect(&jobs, id);
    for (int i = 0; i < opts.nprogs; i++) {
      Prog *p = &opts.progs[i];
      char *name = p->code ? NULL : full_name(p->str);
      const char *s = p->code ? p->str : name;
      ok &= ask(&jobs, p->code ? "code" : "file", NULL, s, strlen(s));
      free(name);
    }
    if (!ok || !ask(&jobs, "run", v, NULL, 0)) return gone(id);
    if (pthread_create(&th, NULL, get_main, &jobs)) host_die("can't start a thread");
  }
  for (int i = 0; i < opts.nsteps; i++) {
    Step *s = &opts.steps[i];
    char *data = NULL, *env = s->kind == STEP_SHOW ? video_env() : NULL;
    const char *text = env ? env : s->kind == STEP_TYPE || s->kind == STEP_FRONT ? s->str : "";
    size_t n = 0;
    if (s->kind == STEP_WAIT) {
      host_sleep(s->num);
      continue;
    }
    I64 v[4] = {s->view.x, s->view.y, s->view.w, s->view.h};
    int st = ask(&steps, step_names[s->kind], v, text, strlen(text)) ? get(&steps, &data, &n) : -1;
    free(env);
    if (st < 0) return gone(id);
    if (st || !step_result(s, data, n)) res = 1;
    free(data);
  }
  close(steps.fd);                         /* nothing more to type */
  if (opts.nprogs) {
    void *st;
    pthread_join(th, &st);
    if ((I64)st < 0) return gone(id);
    res |= (int)(I64)st;
  }
  return res;
}

/* tos stop ID */
static int stop_main(const char *id) {
  Conn c = {0};
  char *s = NULL;
  size_t n;
  to_connect(&c, id);
  struct timeval tv = {15, 0};             /* tos_exit() gives its clean-up 10 seconds */
  setsockopt(c.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  Bool ok = ask(&c, "close", NULL, NULL, 0) && get(&c, &s, &n) >= 0;
  errno = 0;
  while (ok && conn_fill(&c)) {}           /* until it is gone */
  const Bool late = !ok || errno == EAGAIN;
  free(s);
  close(c.fd);
  if (late) {
    host_log("tos: %s does not answer", id);
    return 1;
  }
  return 0;
}

static int by_name(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }

/* The IDs that have a socket, up to max of them. */
static int ids_get(char **ids, int max) {
  int n = 0;
  DIR *d = sock_dir() ? opendir(sock_dir()) : NULL;
  for (struct dirent *e; d && (e = readdir(d));) {
    size_t l = strlen(e->d_name);
    if (l > 5 && !strcmp(e->d_name + l - 5, ".sock") && n < max && (ids[n] = strndup(e->d_name, l - 5))) n++;
  }
  if (d) closedir(d);
  qsort(ids, n, sizeof *ids, by_name);
  return n;
}

/* tos stop all */
static int stop_all(void) {
  char *ids[1000];
  int n = ids_get(ids, ARRAY_LEN(ids)), res = 0;
  for (int i = 0; i < n; i++) {
    int fd = id_connect(ids[i]);
    if (fd < 0) continue;                  /* it is gone already */
    close(fd);
    res |= stop_main(ids[i]);
  }
  return res;
}

/* tos list */
static int list_main(void) {
  char *ids[1000], p[sizeof(((struct sockaddr_un *)0)->sun_path)];
  int n = ids_get(ids, ARRAY_LEN(ids));
  Bool head = FALSE;
  for (int i = 0; i < n; i++) {
    Conn c = {.fd = id_connect(ids[i])};
    char *s = NULL, how[32] = "", what[100] = "";
    size_t len;
    long pid = 0, up = 0;
    if (c.fd < 0) {
      if (errno != ECONNREFUSED) continue;
      struct stat st;                      /* it crashed, or was killed */
      unlink(id_file(p, ids[i], ".sock"));
      id_file(p, ids[i], ".log");
      if (!stat(p, &st) && st.st_size)
        host_log("tos: %s ended without a goodbye; its last messages are in %s", ids[i], p);
      else
        unlink(p);
      continue;
    }
    struct timeval tv = {3, 0};
    setsockopt(c.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (!head) printf("%-8s %8s %9s  %-10s  %s\n", "ID", "PID", "UP", "SCREEN", "RUNS");
    head = TRUE;
    if (ask(&c, "info", NULL, NULL, 0) && !get(&c, &s, &len) && s &&
        sscanf(s, "%ld %ld %31s %99[^\n]", &pid, &up, how, what) >= 3)
      printf("%-8s %8ld %3ld:%02ld:%02ld  %-10s  %s\n", ids[i], pid, up / 3600, up / 60 % 60, up % 60, how, what);
    else
      printf("%-8s does not answer\n", ids[i]);
    free(s);
    close(c.fd);
  }
  return 0;
}

int client_main(void) {
  int res = 0;
  if (opts.cmd == CMD_SEND) return send_main(opts.words[0]);
  if (opts.cmd == CMD_LIST) return list_main();
  for (int i = 0; i < opts.nwords; i++) res |= strcmp(opts.words[i], "all") ? stop_main(opts.words[i]) : stop_all();
  return res;
}
