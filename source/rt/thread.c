/* thread.c --- how a program starts, and its threads.
 *
 * The kernel gives a new program its arguments on the stack.  A thread is
 * a clone() that shares everything; its stack, its thread-local variables
 * and, where fs points, a word with its own address are one mapping. */
#include "libc.h"
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
void rt_main(int argc, char **argv) __attribute__((noreturn));

/* The linker's: the first values of the thread-local variables. */
extern char rt_tls[], rt_tls_end[], rt_tls_size[], rt_tls_align[];     /* the last two are numbers */

#define ARCH_SET_FS 0x1002

/* The variables go right below the thread pointer. */
static void *tls_make(char *top) {
  size_t align = (size_t)rt_tls_align < 64 ? 64 : (size_t)rt_tls_align;
  void **tp = (void **)((size_t)(top - 64) & ~(align - 1));
  char *vars = (char *)tp - (size_t)rt_tls_size;
  memcpy(vars, rt_tls, rt_tls_end - rt_tls);
  *tp = tp;
  return tp;
}

__asm__(".section .text._start,\"ax\",@progbits\n"
        ".globl _start\n"
        "_start: xor %ebp,%ebp\n"
        "mov %rsp,%rdi\n"
        "and $-16,%rsp\n"
        "call rt_start\n"
        ".previous\n");

__attribute__((used, noreturn)) void rt_start(long *sp) {
  static char tls[1024] __attribute__((aligned(64)));      /* the first thread's */
  char *room = tls + sizeof tls;
  size_t need = (size_t)rt_tls_size + (size_t)rt_tls_align + 192;
  if (need > sizeof tls) {
    long p = SYS(SYS_mmap, 0, need, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if ((unsigned long)p > -4096UL) SYS(SYS_exit_group, 127);
    room = (char *)p + need;
  }
  SYS(SYS_arch_prctl, ARCH_SET_FS, tls_make(room));
  environ = (char **)(sp + 1) + *sp + 1;
  char **e = environ;
  while (*e++) {}
  rt_aux = (const long *)e;
  rt_main((int)*sp, (char **)(sp + 1));
}

/* clone(): in the child the new stack has fn and arg on it. */
int rt_clone(long flags, void *stack, void *ptid, void *ctid, void *tls);
__asm__(".section .text.rt_clone,\"ax\",@progbits\n"
        ".globl rt_clone\n"
        "rt_clone: mov %rcx,%r10\n"
        "mov $56,%eax\n"
        "syscall\n"
        "test %eax,%eax\n"
        "jz 1f\n"
        "ret\n"
        "1: xor %ebp,%ebp\n"
        "pop %rax\n"
        "pop %rdi\n"
        "call *%rax\n"
        "xor %edi,%edi\n"
        "mov $60,%eax\n"
        "syscall\n"
        ".previous\n");

int pthread_attr_init(pthread_attr_t *a) {
  memset(a, 0, sizeof *a);
  return 0;
}
int pthread_attr_destroy(pthread_attr_t *a) { return 0; }
int pthread_attr_setstacksize(pthread_attr_t *a, size_t n) {
  *(size_t *)a = n;
  return 0;
}

int pthread_create(pthread_t *th, const pthread_attr_t *a, void *(*fn)(void *), void *arg) {
  size_t size = (a && *(size_t *)a ? *(size_t *)a : 256 << 10) + (size_t)rt_tls_size;
  char *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
  if (p == MAP_FAILED) return ENOMEM;
  mprotect(p, 4096, PROT_NONE);
  char *tp = tls_make(p + size);
  void **sp = (void **)(tp - (((size_t)rt_tls_size + 127) & ~63UL));
  sp -= 2;
  sp[0] = (void *)fn;
  sp[1] = arg;
  int tid = rt_clone(CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SIGHAND | CLONE_THREAD | CLONE_SYSVSEM | CLONE_SETTLS, sp,
                     NULL, NULL, tp);
  if (tid < 0) {
    munmap(p, size);
    return -tid;
  }
  *th = tid;
  return 0;
}

int pthread_setname_np(pthread_t th, const char *name) { return 0; }
int pthread_attr_setdetachstate(pthread_attr_t *a, int state) { return 0; }        /* nobody waits for one */
pthread_t pthread_self(void) { return (pthread_t)SYS(SYS_gettid); }
int pthread_kill(pthread_t th, int sig) { return (int)-SYS(SYS_tgkill, getpid(), th, sig); }

/* A lock: 0 free, 1 taken, 2 taken and somebody waits. */
void rt_lock(int *l) {
  int v = 0;
  if (__atomic_compare_exchange_n(l, &v, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
  while (__atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE)) SYS(SYS_futex, l, FUTEX_WAIT_PRIVATE, 2, 0);
}
void rt_unlock(int *l) {
  if (__atomic_exchange_n(l, 0, __ATOMIC_RELEASE) == 2) SYS(SYS_futex, l, FUTEX_WAKE_PRIVATE, 1);
}
int pthread_mutex_lock(pthread_mutex_t *m) {
  rt_lock((int *)m);
  return 0;
}
int pthread_mutex_unlock(pthread_mutex_t *m) {
  rt_unlock((int *)m);
  return 0;
}

/* A condition counts its signals. */
static int cond_wait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until) {
  int seq = __atomic_load_n((int *)c, __ATOMIC_ACQUIRE);
  pthread_mutex_unlock(m);
  long r = SYS(SYS_futex, c, FUTEX_WAIT_BITSET_PRIVATE | FUTEX_CLOCK_REALTIME, seq, until, 0, FUTEX_BITSET_MATCH_ANY);
  pthread_mutex_lock(m);
  return r == -ETIMEDOUT ? ETIMEDOUT : 0;
}
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { return cond_wait(c, m, NULL); }
int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until) { return cond_wait(c, m, until); }
int pthread_cond_broadcast(pthread_cond_t *c) {
  __atomic_add_fetch((int *)c, 1, __ATOMIC_RELEASE);
  SYS(SYS_futex, c, FUTEX_WAKE_PRIVATE, INT_MAX);
  return 0;
}
int pthread_cond_signal(pthread_cond_t *c) { return pthread_cond_broadcast(c); }

/* ------------------------------------------------------------ signals */

typedef struct KSigaction { void (*fn)(int); unsigned long flags; void (*restorer)(void); unsigned long mask; } KSigaction;
#define SA_RESTORER_ 0x04000000

void rt_sigreturn(void);
__asm__(".section .text.rt_sigreturn,\"ax\",@progbits\n"
        ".globl rt_sigreturn\n"
        "rt_sigreturn: mov $15,%eax\n"
        "syscall\n"
        ".previous\n");

int sigaction(int sig, const struct sigaction *sa, struct sigaction *old) {
  KSigaction k, was;
  if (sa) k = (KSigaction){sa->sa_handler, (unsigned long)(unsigned)sa->sa_flags | SA_RESTORER_, rt_sigreturn, *(unsigned long *)&sa->sa_mask};
  long r = SYS(SYS_rt_sigaction, sig, sa ? &k : NULL, old ? &was : NULL, 8);
  if (!r && old) {
    memset(old, 0, sizeof *old);
    old->sa_handler = was.fn;
    old->sa_flags = (int)(was.flags & ~SA_RESTORER_);
  }
  return (int)rt_ret(r);
}
__sighandler_t signal(int sig, __sighandler_t fn) {
  struct sigaction sa = {.sa_handler = fn, .sa_flags = SA_RESTART}, old;
  return sigaction(sig, &sa, &old) ? SIG_ERR : old.sa_handler;
}
int sigaltstack(const stack_t *st, stack_t *old) { return (int)rt_ret(SYS(SYS_sigaltstack, st, old)); }
int kill(pid_t pid, int sig) { return (int)rt_ret(SYS(SYS_kill, pid, sig)); }
int pthread_sigmask(int how, const sigset_t *set, sigset_t *old) { return (int)-SYS(SYS_rt_sigprocmask, how, set, old, 8); }
int raise(int sig) { return kill(getpid(), sig); }
int sigemptyset(sigset_t *s) {
  memset(s, 0, sizeof *s);
  return 0;
}
int sigfillset(sigset_t *s) {
  memset(s, -1, sizeof *s);
  return 0;
}
