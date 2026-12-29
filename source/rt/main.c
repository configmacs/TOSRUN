/* main.c --- a program's own small TempleOS: how it starts and ends.
 *
 * As in TempleOS, Adam is the first task, and stays to serve the others.
 * What the program's kernel needs is set up first, then the statements of
 * TempleOS's that give the program's part of it its variables run, and
 * then the program, in a task of its own. */
#include "../kernel/gregs.h"
#include "../kernel/kernel.h"
#include "../hc/hc.h"
#include "../host/host.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* The linker's tables (source/host/link.c). */
typedef struct RtInit { void *code, *var; I64 conv; } RtInit;      /* conv: size<<8|1: F64 to I64, 2: I64 to F64 */
extern void (*const rt_setup[])(void), (*const rt_setup_end[])(void);
extern const RtInit rt_adam[], rt_adam_end[], rt_program[], rt_program_end[];
extern const struct RtFun { U32 addr, size, name; } rt_funs[], rt_funs_end[];      /* HolyC functions, by address */
extern const char rt_name[];                                       /* what the program was called at first */

void adam_run(void (*fn)(void));   /* sched.c */
void rt_names(void);               /* hash.c: for text that the program runs */
RT_WEAK(rt_names);

int rt_argc;
char **rt_argv;
CTask *rt_task;
U8 tosrun_fix[FIX_NUM];            /* as in the TOSRUN that made the program */
static volatile int status;

/* ------------------------------------------------------------ the end */

#define FNS 16
static void (*fns[FNS])(void);
static int nfns;

/* Have fn called at the end; the last one first. */
void tosrun_at_exit(void (*fn)(void)) {
  if (nfns < FNS) fns[nfns++] = fn;
}

void tosrun_cleanup(void) {
  while (nfns) fns[--nfns]();
}

static volatile I32 ended_by;      /* the signal, and a futex */

void tosrun_exit(int st) {
  static I32 by;
  I32 nobody = 0, me = (I32)pthread_self();
  if (!__atomic_compare_exchange_n(&by, &nobody, me, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
    if (nobody != me) usleep(5000000);           /* two CPUs at once; else it is clean-up that ends in here */
    _exit(st);
  }
  tosrun_cleanup();
  if (ended_by) {                   /* as whoever sent the signal expects */
    signal(ended_by, SIG_DFL);
    raise(ended_by);
    usleep(1000000);
  }
  _exit(st);
}

static void *signal_main(void *arg) {
  while (!ended_by) syscall(SYS_futex, &ended_by, FUTEX_WAIT_PRIVATE, 0, NULL, NULL, 0);
  syscall(SYS_alarm, 10);           /* clean-up that hangs does not keep the program from ending */
  tosrun_exit(128 + ended_by);
}

static void on_signal(int sig) {
  I32 none = 0;
  if (__atomic_compare_exchange_n(&ended_by, &none, sig, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
    syscall(SYS_futex, &ended_by, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
}

/* The program has something to put back at its end: a signal that ends it
 * is no reason to leave that out. */
void rt_signals(void) {
  static const int sigs[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGPIPE};
  static U8 done;
  pthread_t th;
  if (LBts(&done, 0) || pthread_create(&th, NULL, signal_main, NULL)) return;
  for (int i = 0; i < (int)ARRAY_LEN(sigs); i++) {
    struct sigaction sa = {.sa_handler = on_signal, .sa_flags = SA_RESTART | SA_ONSTACK}, was;
    if (!sigaction(sigs[i], NULL, &was) && was.sa_handler != SIG_IGN) sigaction(sigs[i], &sa, NULL);     /* nohup */
  }
}

static void err_put(TextOut *o, const char *s, size_t n) { fwrite(s, 1, n, stderr); }
TextOut out_err = {.put = err_put};

void host_log(const char *fmt, ...) {
  va_list ap;
  char *s;
  va_start(ap, fmt);
  if (vasprintf(&s, fmt, ap) >= 0) fprintf(stderr, "%s\n", !strncmp(s, "tosrun: ", 8) ? s + 8 : s);
  va_end(ap);
}

void Panic(const char *fmt, ...) {
  va_list ap;
  char *s;
  va_start(ap, fmt);
  if (vasprintf(&s, fmt, ap) >= 0) fprintf(stderr, "%s: %s\n", rt_name, s);
  tosrun_exit(2);
}

void host_die(const char *fmt, ...) {
  va_list ap;
  char *s;
  va_start(ap, fmt);
  if (vasprintf(&s, fmt, ap) >= 0) fprintf(stderr, "%s: %s\n", rt_name, s);
  tosrun_exit(1);
}

/* What the program calls in place of something that is not in it. */
__attribute__((used)) void rt_missing(const char *name) {
  Print((U8 *)"%s: programs have no %s()\n", (I64)rt_name, (I64)name);
  throw_(CH8("Missing"));
}

void Reboot(void) { tosrun_exit(status); }

/* A whole file, with a 0 after it; malloc'ed. */
U8 *host_file_get(const char *path, I64 *_size) {
  int fd = open(path, O_RDONLY);
  struct stat st;
  U8 *b = NULL;
  I64 n = 0;
  if (fd < 0) return NULL;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && (b = malloc(st.st_size + 1)))
    for (I64 k; n < st.st_size && (k = read(fd, b + n, st.st_size - n)) > 0;) n += k;
  close(fd);
  if (b) b[n] = 0;
  if (_size) *_size = n;
  return b;
}

/* There is no debugger to stop in. */
void Panic_hc(U8 *msg, I64 num, Bool panic) {
  Print((U8 *)"\n!!! %s", (I64)(msg ? msg : (U8 *)"Dbg"));
  if (num) Print((U8 *)"%016X", num);
  Print((U8 *)" !!!\n%P:%P:%P:%P\n", (I64)Caller(1), (I64)Caller(2), (I64)Caller(3), (I64)Caller(4));
}
void Dbg_hc(U8 *msg, I64 num) { Panic_hc(msg, num, FALSE); }

/* ------------------------------------------------------------ who is where */

/* The HolyC function at addr. */
const U8 *rt_fun_at(const U8 *addr, I64 *off) {
  U64 a = (U64)addr;
  I64 lo = 0, hi = rt_funs_end - rt_funs;
  while (lo < hi) {
    I64 mid = (lo + hi) / 2;
    if (rt_funs[mid].addr + rt_funs[mid].size <= a) lo = mid + 1;
    else hi = mid;
  }
  if (rt_funs + lo == rt_funs_end || a < rt_funs[lo].addr) return NULL;
  *off = a - rt_funs[lo].addr;
  return (U8 *)(U64)rt_funs[lo].name;
}

void *rt_fun(const U8 *name) {
  for (const struct RtFun *f = rt_funs; f < rt_funs_end; f++)
    if (!strcmp((char *)(U64)f->name, (const char *)name)) return (void *)(U64)f->addr;
  return NULL;
}

/* Reports show the program's functions, not what is below them. */
U8 *ret_shown(U8 *ret) { return is_hc_code((U64)ret) ? ret : NULL; }

I64 frames_visible(U8 **rbp, CTask *task, U8 **out, I64 max) {
  I64 n = 0;
  while (n < max && on_stk(task, (U64)rbp, 0)) {
    if ((out[n] = ret_shown(rbp[1]))) n++;
    if (!(rbp = frame_up(rbp, task))) break;
  }
  return n;
}

/* ------------------------------------------------------------ the program */

static void run(const RtInit *i, const RtInit *end) {
  for (; i < end; i++) {
    I64 r = hc_call0(i->code);
    if (!i->var) continue;
    if ((i->conv & 255) == 1) r = trunc_i64(i2f(r));
    if ((i->conv & 255) == 2) r = f2i((F64)r);
    memcpy(i->var, &r, i->conv >> 8);
  }
}

static void end(void) { tosrun_exit(status); }

/* sched.c: a task is about to end. */
void prog_task_end(CTask *task) {
  if (task == rt_task) end();
}

/* ... and nobody caught what it threw. */
void prog_task_threw(CTask *task) {
  if (task == rt_task) status = 1;
}

HC_THUNK(program, 1, v);
__attribute__((used)) static void program(I64 dummy) {
  rt_task = Fs;
  Fs->win_inhibit = WIG_USER_TASK_DFT;
  extern void rt_terminal(Bool whole_screen) __attribute__((weak));        /* gfx.c: a window for it */
  if (rt_terminal) rt_terminal(TRUE);
  else LBts(&Fs->display_flags, DISPLAYf_NOT_RAW);
  if (rt_names) rt_names();
  if (blkdev.let_to_drv['D' - 'A']) {            /* it starts in D:/ */
    Fs->cur_dv = blkdev.let_to_drv['D' - 'A'];
    Free(Fs->cur_dir);
    Fs->cur_dir = StrNew((U8 *)"/", NULL);
  }
  KTRY {
    run(rt_program, rt_program_end);
  } KCATCH {
    if (Fs->except_ch != CH8("EOF")) {      /* rt/term.c: a key was wanted, and there are no more */
      status = 1;
      except_report();
    }
  } KEND
  end();
}

static void adam_loop(void) {
  extern void rt_adam_idle(void) __attribute__((weak));
  for (;;) {
    JobsHndlr(RFLAGG_NORMAL, NULL);
    if (rt_adam_idle) rt_adam_idle();
    LBts(&Fs->task_flags, TASKf_IDLE);
    LBts(&Fs->task_flags, TASKf_AWAITING_MSG);
    Yield();
  }
}

static void adam(void) {
  extern void rt_desktop(void) __attribute__((weak));      /* gfx.c: the window manager, and a window */
  for (void (*const *f)(void) = rt_setup; f < rt_setup_end; f++) (*f)();
  run(rt_adam, rt_adam_end);
  if (rt_desktop) rt_desktop();
  LBts(&sys_run_level, RLf_ADAM_SERVER);
  Spawn(C2HC(program, "i", 'v'), NULL, (U8 *)rt_name, 0, NULL, 4 << 20, 1 << JOBf_ADD_TO_QUE);
  for (;;) {                       /* whatever a job throws */
    KTRY {
      adam_loop();
    } KCATCH {
      KTRY {
        except_report();
      } KCATCH {
      } KEND
    } KEND
  }
}

__attribute__((noreturn)) void rt_main(int argc, char **argv) {
  int fd;
  while ((fd = open("/dev/null", O_RDWR)) >= 0 && fd < 3) {}         /* one that is closed would be the next file */
  if (fd > 2) close(fd);
  struct rlimit l;                 /* as many files as the host has for whoever asks */
  if (!getrlimit(RLIMIT_NOFILE, &l)) {
    l.rlim_cur = l.rlim_max;
    setrlimit(RLIMIT_NOFILE, &l);
  }
  rt_argc = argc;
  rt_argv = argv;
  mem_init();
  extern U8 rt_asm[], rt_hc_end[];           /* the linker's: assembled code may have its variables in it */
  U64 at = (U64)rt_asm & ~4095ull, end = (U64)rt_hc_end;
  if (end > (U64)rt_asm) mprotect((void *)at, end - at, PROT_READ | PROT_WRITE | PROT_EXEC);
  adam_task_create();
  crash_thread_init();
  adam_run(adam);
  _exit(0);
}
