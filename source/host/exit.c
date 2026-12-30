/* exit.c --- the end of TOS, from any thread. */
#include "../kernel/gregs.h"
#include "../tos.h"
#include "host.h"
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#define FNS 16
static void (*fns[FNS])(void);
static int nfns;

/* Have fn called when TOS ends; the last one first. */
void tos_at_exit(void (*fn)(void)) {
  if (nfns < FNS) fns[nfns++] = fn;
}

void tos_cleanup(void) {
  while (nfns) fns[--nfns]();
}

static sigset_t ends;               /* the signals that end TOS */
static volatile int ended_by;
static volatile Bool hurry;        /* somebody wants the end: no more waiting for who reads stdout */

/* End TOS.  The other threads still run, TempleOS's CPUs and the window's,
 * so the exit handlers of the C library and of others are skipped: they
 * would take things away from under them.  Clean-up that hangs or faults
 * does not keep TOS from ending; a reader of stdout that takes its time
 * does (tos FILE.HC | less), until a signal comes or the window is closed. */
void tos_exit(int status) {
  static pthread_t by;
  static volatile int by_set;
  static int busy;
  if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQ_REL)) {
    if (by_set && pthread_equal(by, pthread_self())) _exit(status);
    for (;;) pause();
  }
  by = pthread_self();
  by_set = 1;
  for (int i = 0; !std_wait(0.1) && i < 10; i += hurry) {}
  signal(SIGALRM, SIG_DFL);
  alarm(10);
  tos_cleanup();
  std_wait(hurry ? 0.1 : 1);
  if (std_failed && !status) status = 1;
  std_end();
  if (ended_by) {                   /* as whoever sent the signal expects */
    sigaddset(&ends, ended_by);
    signal(ended_by, SIG_DFL);
    pthread_sigmask(SIG_UNBLOCK, &ends, NULL);
    raise(ended_by);
  }
  _exit(status);
}

/* TempleOS did not come up, and will not. */
void no_start(const char *why) {
  size_t n;
  char *said = opts.background ? log_take(&n) : NULL;       /* else it is on stdout */
  if (said && n) fprintf(stderr, "%s%s", said, said[n - 1] == '\n' ? "" : "\n");
  host_log("tos: TempleOS did not start: %s", why);
  tos_exit(1);
}

/* The user closes it. */
void tos_close(void) {
  hurry = TRUE;
  tos_exit(0);
}

void tos_exit_sig(int sig) {
  ended_by = sig;
  hurry = TRUE;
  tos_exit(128 + sig);
}

static void *signal_main(void *arg) {
  int sig;
  (void)arg;
  while (sigwait(&ends, &sig)) {}
  tos_exit_sig(sig);
  return NULL;
}

/* Ctrl-C in the terminal, kill, and the terminal's end: TOS ends as when
 * its window is closed.  One thread waits for them; called before there
 * are others, which inherit that they don't get them. */
void signals_init(void) {
  static const int sigs[] = {SIGINT, SIGTERM, SIGHUP};
  pthread_t t;
  sigemptyset(&ends);
  for (int i = 0; i < 3; i++) {
    struct sigaction sa;
    if (!sigaction(sigs[i], NULL, &sa) && sa.sa_handler != SIG_IGN) sigaddset(&ends, sigs[i]);     /* nohup */
  }
  pthread_sigmask(SIG_BLOCK, &ends, NULL);
  if (pthread_create(&t, NULL, signal_main, NULL)) {
    pthread_sigmask(SIG_UNBLOCK, &ends, NULL);
    return;
  }
  pthread_setname_np(t, "tos-signals");
  pthread_detach(t);
}

/* Before an exec, which would keep them blocked. */
void signals_undo(void) {
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, NULL);
}

/* A reader of ours that goes away is an error, not the end. */
void signals_no_pipe(void) { signal(SIGPIPE, SIG_IGN); }

/* Past a limit for files a write fails, and that is enough. */
void signals_no_limit(void) { signal(SIGXFSZ, SIG_IGN); }
