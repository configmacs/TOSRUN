/* steps.c --- the steps of the command line (--type, --wait, --shot ...):
 * done one after the other, once the program starts, or without one, once
 * the desktop is up.  A client's steps (tosrun --to ID) come from remote.c,
 * and go through step_do() as well. */
#include "../tosrun.h"
#include "host.h"
#include "../kernel/kernel.h"
#include <errno.h>
#include <time.h>

static pthread_mutex_t go_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t go_cv = PTHREAD_COND_INITIALIZER;
static Bool go;
Bool steps_failed;
volatile Bool steps_over;          /* all are done */

void host_sleep(double secs) {
  struct timespec ts = {(time_t)secs, (long)((secs - (double)(time_t)secs) * 1e9)};
  while (nanosleep(&ts, &ts) && errno == EINTR)
    ;
}

/* Wait until the window manager has drawn n frames.  It may draw none, in
 * the debugger or when a program keeps the CPU to itself: then not long. */
void frames_wait(int n) {
  U32 at = __atomic_load_n(&vga_frames, __ATOMIC_ACQUIRE), to = at + (U32)n;
  for (int still = 0; (I32)(to - at) > 0 && still < 50; still++) {
    host_sleep(0.005);
    U32 now = __atomic_load_n(&vga_frames, __ATOMIC_ACQUIRE);
    if (now != at) still = 0;
    at = now;
  }
}

/* The program started. */
void steps_go(void) {
  mu_lock(&go_mu);
  go = TRUE;
  pthread_cond_broadcast(&go_cv);
  mu_unlock(&go_mu);
}

/* Wait for the program, or for the desktop to be waiting for input. */
void steps_wait_ready(void) {
  if (opts.nprogs) {
    mu_lock(&go_mu);
    while (!go) pthread_cond_wait(&go_cv, &go_mu);
    mu_unlock(&go_mu);
    return;
  }
  for (int calm = 0; calm < 10; host_sleep(0.01)) calm = desktop_ready() ? calm + 1 : 0;
}

/* Do a step in this TOSRUN.  What it gives, a picture or text, is in *_data,
 * malloc'ed.  Why it could not be done, or NULL. */
const char *step_do(const Step *s, char **_data, size_t *_n) {
  const char *why = NULL;
  *_n = 0;
  if (s->kind == STEP_SHOT || s->kind == STEP_SCREEN) frames_wait(3);     /* with all that was printed before */
  switch (s->kind) {
    case STEP_TYPE: key_script(s->str); break;
    case STEP_WAIT: host_sleep(s->num); break;
    case STEP_VIEW:
      view_fit = !s->view.w;
      if (!view_fit) view_set(s->view.x, s->view.y, s->view.w, s->view.h);
      frames_wait(3);                 /* the text of a frame shows in the next one */
      break;
    case STEP_SHOT: {
      HostFrame f = {0};
      Bool ok = scrn_get(&f) && (*_data = scrn_png_mem(&f, 6, _n));
      free(f.px);
      if (!ok) return "not enough memory for a picture";
      break;
    }
    case STEP_SCREEN:
      if (!(*_data = scrn_text())) return "TempleOS does not draw its screen; it is busy";
      *_n = strlen(*_data);
      break;
    case STEP_READ: *_data = log_take(_n); break;
    case STEP_SHOW: why = video_show(s->str); break;
    case STEP_HIDE: return video_hide();
    case STEP_FRONT: return front_connect(s->str, FALSE);
    case STEP_WINDOW: why = video_place(s->view); break;
  }
  if (view_fit && (s->kind == STEP_SHOW || s->kind == STEP_WINDOW)) frames_wait(4);
  return why;
}

/* What the step gave, where the command line wants it. */
Bool step_result(const Step *s, const char *data, size_t n) {
  if (s->kind != STEP_SHOT || !strcmp(s->str, "-")) {
    std_write(data, n);
    if (s->kind != STEP_SHOT && n && data[n - 1] != '\n') std_write("\n", 1);     /* it ended with a prompt */
    return TRUE;
  }
  FILE *f = fopen(s->str, "wb");
  Bool ok = f && fwrite(data, 1, n, f) == n;
  int e = errno;
  if (f && fclose(f) && ok) {
    ok = FALSE;
    e = errno;
  }
  if (!ok) host_log("tosrun: can't write %s: %s", s->str, strerror(e));
  return ok;
}

static void *steps_thread(void *arg) {
  (void)arg;
  steps_wait_ready();
  for (int i = 0; i < opts.nsteps; i++) {
    const Step *s = &opts.steps[i];
    char *data = NULL;
    size_t n;
    const char *why = step_do(s, &data, &n);
    if (why) host_log("tosrun: %s", why);
    if (why || !step_result(s, data, n)) steps_failed = TRUE;
    free(data);
  }
  steps_over = TRUE;
  background_ready();
  return NULL;
}

void steps_start(void) {
  pthread_t th;
  if (!opts.nsteps && !opts.background) return;
  if (pthread_create(&th, NULL, steps_thread, NULL)) host_die("can't start a thread");
  pthread_setname_np(th, "tosrun-steps");
  pthread_detach(th);
}
