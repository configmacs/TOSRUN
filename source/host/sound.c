/* sound.c --- the PC speaker.
 *
 * TempleOS plays notes by programming PIT channel 2 (ports 0x42/0x43) and
 * gating it to the speaker (port 0x61); io.c turns that into
 * snd_set_period().  A thread here makes the square wave the speaker would,
 * 48000 samples a second, and plays it through PulseAudio or, failing
 * that, ALSA.  The libraries are loaded when TOSRUN starts, so it runs
 * (silently) without them.  --wav FILE records the speaker instead.
 *
 * A program that tosrun -o makes loads no libraries.  It starts one of the
 * players that a desktop has, when it first needs one, and pipes the
 * sound there. */
#ifdef TOSRUN_RT
#include "../kernel/gregs.h"
#endif
#include "../tosrun.h"
#include "host.h"
#include <pthread.h>
#ifdef TOSRUN_RT
#include "../rt/rt.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>
#else
#include <dlfcn.h>
#endif
#include <time.h>

#define PIT_HZ 1193182          /* the PC's timer chip, which drives the speaker */
#define RATE 48000
#define CHUNK 240               /* 5 ms */
#define AMPLITUDE 5000

static volatile U32 snd_step;   /* how much of a period one sample is, times 2^32; 0 = off */
static pthread_t snd_thread;
static volatile Bool snd_quit;

/* A period in ticks of the PIT; 0 is silence, and so is what is too high to hear. */
void snd_set_period(I64 ticks) {
  const U32 step = ticks < 2 * PIT_HZ / RATE + 1 ? 0 : (U32)(((U64)PIT_HZ << 32) / ((U64)ticks * RATE));
  __atomic_store_n(&snd_step, step, __ATOMIC_RELEASE);
#ifdef TOSRUN_RT
  static Bool started;
  if (step && !__atomic_exchange_n(&started, TRUE, __ATOMIC_ACQ_REL)) snd_start();
#endif
}

/* ------------------------------------------------------------ the wave */

static U32 phase;               /* where in the period, times 2^32 */
static I16 level;

/* A square wave that only changes frequency at a period's end, as the PIT
 * does when it is reloaded, and fades in and out over a few samples so
 * that starting and stopping a note does not click. */
static void make_chunk(I16 *buf, int n) {
  const U32 step = __atomic_load_n(&snd_step, __ATOMIC_ACQUIRE);
  static U32 cur_step;
  for (int i = 0; i < n; i++) {
    if (cur_step != step && (!cur_step || phase < cur_step)) {
      cur_step = step;
      phase = 0;
    }
    I16 target = 0;
    if (cur_step) {
      target = (phase & 0x80000000) ? -AMPLITUDE : AMPLITUDE;
      phase += cur_step;
    }
    /* a short ramp toward the target level */
    I32 d = target - level;
    if (d > 2500) d = 2500;
    if (d < -2500) d = -2500;
    level += d;
    buf[i] = level;
  }
}

/* Nothing plays it (any more).  Wait before the next try: longer each time,
 * and until there is something to play. */
static void rest(I64 *_secs) {
  const F64 end = tS() + *_secs;
  const struct timespec ts = {0, 20000000};
  while (!snd_quit && (tS() < end || !__atomic_load_n(&snd_step, __ATOMIC_ACQUIRE))) nanosleep(&ts, NULL);
  *_secs = MinI64(2 * *_secs, 64);
}

#ifdef TOSRUN_RT
/* ------------------------------------------------------------ a program's: another one plays it */

/* Runs argv[0], if there is one: its standard input, or -1. */
static int player(char *const *argv) {
  extern char **environ;
  char path[4200];
  int fds[2];
  for (const char *p = getenv("PATH"), *e; p && *p; p = *e ? e + 1 : e) {
    e = p + strcspn(p, ":");
    snprintf(path, sizeof path, "%.*s/%s", (int)(e - p), p, argv[0]);
    if (access(path, X_OK)) continue;
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds)) return -1;
    pid_t pid = fork();
    if (!pid) {
      struct rlimit l;                       /* what programs expect */
      if (!getrlimit(RLIMIT_NOFILE, &l) && l.rlim_cur > 1024) l.rlim_cur = 1024, setrlimit(RLIMIT_NOFILE, &l);
      int nul = open("/dev/null", O_RDWR);
      dup2(fds[1], 0), dup2(nul, 1), dup2(nul, 2);
      execve(path, argv, environ);
      _exit(127);
    }
    close(fds[1]);
    int room = 2 * CHUNK * 2 * 2;            /* no more than some 20 ms on their way */
    setsockopt(fds[0], SOL_SOCKET, SO_SNDBUF, &room, sizeof room);
    return pid < 0 ? -1 : fds[0];
  }
  return -1;
}

static void *snd_main(void *arg) {
  static char *const players[][12] = {
      {"pacat", "--playback", "--format=s16le", "--rate=48000", "--channels=1", "--latency-msec=30"},
      {"aplay", "-q", "-t", "raw", "-f", "S16_LE", "-r", "48000", "-c", "1", "--buffer-time=40000"},
      {"pw-cat", "--playback", "--raw", "--format=s16", "--rate=48000", "--channels=1", "--latency=30ms", "-"}};
  I16 buf[CHUNK];
  signal(SIGCHLD, SIG_IGN);                  /* nobody waits for them */
  I64 secs = 2;
  for (int i = 0;; i++) {
    if (i == (int)ARRAY_LEN(players)) rest(&secs), i = 0;
    int fd = player(players[i]);
    if (fd < 0) continue;
    const F64 t0 = tS();
    for (Bool ok = TRUE; ok;) {              /* until it ends: there may be no sound server for it */
      make_chunk(buf, CHUNK);
      for (size_t n = 0; ok && n < sizeof buf;) {
        ssize_t k = send(fd, (char *)buf + n, sizeof buf - n, MSG_NOSIGNAL);
        if (k > 0) n += k;
        else if (errno != EINTR) ok = FALSE;
      }
    }
    close(fd);
    if (tS() - t0 > 2) secs = 2, i = -1;     /* it has played: the server went away, and may be back */
  }
  return NULL;
}

void snd_start(void) { pthread_create(&snd_thread, NULL, snd_main, NULL); }
#else
U8 *snd_wav_filename;
static Bool snd_running;

/* ------------------------------------------------------------ PulseAudio */

typedef struct {
  I32 format;
  U32 rate;
  U8 channels;
} pa_sample_spec;
typedef struct {
  U32 maxlength, tlength, prebuf, minreq, fragsize;
} pa_buffer_attr;
#define PA_SAMPLE_S16LE 3
#define PA_STREAM_PLAYBACK 1

static void *(*pa_simple_new_)(const char *, const char *, int, const char *, const char *, const pa_sample_spec *,
                               const void *, const pa_buffer_attr *, int *);
static int (*pa_simple_write_)(void *, const void *, size_t, int *);
static void (*pa_simple_free_)(void *);

static void *pulse_open(void) {
  static void *lib;
  if (!lib && !(lib = dlopen("libpulse-simple.so.0", RTLD_NOW))) return NULL;
  pa_simple_new_ = dlsym(lib, "pa_simple_new");
  pa_simple_write_ = dlsym(lib, "pa_simple_write");
  pa_simple_free_ = dlsym(lib, "pa_simple_free");
  if (!pa_simple_new_ || !pa_simple_write_ || !pa_simple_free_) return NULL;
  pa_sample_spec ss = {PA_SAMPLE_S16LE, RATE, 1};
  pa_buffer_attr ba = {(U32)-1, CHUNK * 2 * 4, (U32)-1, CHUNK * 2, (U32)-1};   /* about 20 ms */
  int err;
  return pa_simple_new_(NULL, "TOSRUN", PA_STREAM_PLAYBACK, NULL, "PC speaker", &ss, NULL, &ba, &err);
}

/* ------------------------------------------------------------ ALSA */

static int (*snd_pcm_open_)(void **, const char *, int, int);
static int (*snd_pcm_set_params_)(void *, int, int, unsigned, unsigned, int, unsigned);
static long (*snd_pcm_writei_)(void *, const void *, unsigned long);
static int (*snd_pcm_recover_)(void *, int, int);
static int (*snd_pcm_close_)(void *);
#define SND_PCM_STREAM_PLAYBACK 0
#define SND_PCM_FORMAT_S16_LE 2
#define SND_PCM_ACCESS_RW_INTERLEAVED 3

static void *alsa_open(void) {
  static void *lib;
  void *pcm;
  if (!lib && !(lib = dlopen("libasound.so.2", RTLD_NOW))) return NULL;
  snd_pcm_open_ = dlsym(lib, "snd_pcm_open");
  snd_pcm_set_params_ = dlsym(lib, "snd_pcm_set_params");
  snd_pcm_writei_ = dlsym(lib, "snd_pcm_writei");
  snd_pcm_recover_ = dlsym(lib, "snd_pcm_recover");
  snd_pcm_close_ = dlsym(lib, "snd_pcm_close");
  if (!snd_pcm_open_ || !snd_pcm_set_params_ || !snd_pcm_writei_ || !snd_pcm_recover_ || !snd_pcm_close_) return NULL;
  if (snd_pcm_open_(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0) < 0) return NULL;
  if (snd_pcm_set_params_(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, RATE, 1, 30000) < 0) {
    snd_pcm_close_(pcm);
    return NULL;
  }
  return pcm;
}

/* ------------------------------------------------------------ WAV file */

static void wav_header(FILE *f, U32 data_bytes) {
  U8 h[44];
  memcpy(h, "RIFF", 4);
  *(U32 *)(h + 4) = 36 + data_bytes;
  memcpy(h + 8, "WAVEfmt ", 8);
  *(U32 *)(h + 16) = 16;
  *(U16 *)(h + 20) = 1;            /* PCM */
  *(U16 *)(h + 22) = 1;            /* mono */
  *(U32 *)(h + 24) = RATE;
  *(U32 *)(h + 28) = RATE * 2;
  *(U16 *)(h + 32) = 2;
  *(U16 *)(h + 34) = 16;
  memcpy(h + 36, "data", 4);
  *(U32 *)(h + 40) = data_bytes;
  fseek(f, 0, SEEK_SET);
  fwrite(h, 1, 44, f);
}

/* ------------------------------------------------------------ the thread */

static void record(FILE *wav) {
  I16 buf[CHUNK];
  U32 bytes = 0;
  struct timespec next;
  wav_header(wav, 0);
  clock_gettime(CLOCK_MONOTONIC, &next);
  while (!snd_quit) {
    make_chunk(buf, CHUNK);
    fwrite(buf, 1, sizeof(buf), wav);
    bytes += sizeof(buf);
    next.tv_nsec += 1000000000LL * CHUNK / RATE;     /* keep real time */
    if (next.tv_nsec >= 1000000000) {
      next.tv_nsec -= 1000000000;
      next.tv_sec++;
    }
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
  }
  wav_header(wav, bytes);
  fclose(wav);
}

static void *snd_main(void *arg) {
  (void)arg;
  I16 buf[CHUNK];
  if (snd_wav_filename) {
    FILE *wav = fopen((char *)snd_wav_filename, "wb");
    if (wav) record(wav);
    return NULL;
  }
  for (I64 secs = 2; !snd_quit; rest(&secs)) {       /* the server may go away, and come back */
    void *pa = pulse_open(), *pcm = pa ? NULL : alsa_open();
    if (!pa && !pcm) tosrun_dbg("sound: no PulseAudio or ALSA device; the PC speaker is silent\n");
    const F64 t0 = tS();
    for (Bool ok = pa || pcm; ok && !snd_quit;) {
      make_chunk(buf, CHUNK);
      if (pa) {
        int err;
        ok = pa_simple_write_(pa, buf, sizeof(buf), &err) >= 0;
      } else {
        long r = snd_pcm_writei_(pcm, buf, CHUNK);
        ok = r >= 0 || snd_pcm_recover_(pcm, (int)r, 1) >= 0;
      }
    }
    if (pa) pa_simple_free_(pa);
    if (pcm) snd_pcm_close_(pcm);
    if (tS() - t0 > 2) secs = 2;
  }
  return NULL;
}

void snd_start(void) {
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 1 << 20);
  if (!pthread_create(&snd_thread, &a, snd_main, NULL)) {
    pthread_setname_np(snd_thread, "tosrun-snd");
    snd_running = TRUE;
  }
  pthread_attr_destroy(&a);
}

/* At exit: finish the WAV file.  Nobody waits for a sound server. */
void snd_stop(void) {
  struct timespec ts;
  snd_quit = TRUE;
  if (!snd_running || !snd_wav_filename) return;
  clock_gettime(CLOCK_REALTIME, &ts);
  ts.tv_sec++;
  pthread_timedjoin_np(snd_thread, NULL, &ts);
  snd_running = FALSE;
}
#endif
