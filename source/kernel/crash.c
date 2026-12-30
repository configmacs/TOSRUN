/* crash.c --- report a host fault: where, and the call chain.
 *
 * A fault that TOS does not handle ends the program; before it does,
 * this prints the faulting address, the TempleOS functions on the RBP
 * chain (named through FunSegFind) and a host backtrace.  The host binary
 * is not position independent, so `addr2line -e tos ADDR` names any
 * C address printed here.
 */
#include "gregs.h"
#include <execinfo.h>
#include <unistd.h>
#include <sys/uio.h>

#include "../tos.h"
#include "../hc/hc.h"
#include "kernel.h"

static void say(const char *s) { (void)!write(2, s, strlen(s)); }

static void say_args(U64 rbp) {
  char buf[200];
  U64 *f = (U64 *)rbp;
  snprintf(buf, sizeof buf, "      args: %lx %lx %lx %lx %lx\n", (unsigned long)f[2], (unsigned long)f[3],
           (unsigned long)f[4], (unsigned long)f[5], (unsigned long)f[6]);
  say(buf);
}

static void say_addr(U64 a) {
  char buf[200];
  int n = snprintf(buf, sizeof buf, "  %#018lx", (unsigned long)a);
  U64 start;
  const char *cname;
  if (mem_place(a)) {
    I64 off = 0;
    CHash *h = FunSegFind((U8 *)a, &off);
    if (h && h->str) n += snprintf(buf + n, sizeof buf - n, "  %s+%#lx", (char *)h->str, (unsigned long)off);
  } else if (host_fun_find(a, &start, NULL, &cname))
    n += snprintf(buf + n, sizeof buf - n, "  [C] %s+%#lx", cname, (unsigned long)(a - start));
  snprintf(buf + n, sizeof buf - n, "\n");
  say(buf);
}

/* ------------------------------------------------------------ faults in TempleOS code
 *
 * Privileged instructions are done for the code that has them (priv.c).
 * Any other fault in a task goes where TempleOS sends it: the task
 * "calls" hw_fault() (kdbg.c), which reports it and enters the debugger,
 * then throws, so one bad program does not take the whole system down. */

Bool emulate_priv(greg_t *g);                /* priv.c */
void emulate_ring0(void);
void hw_fault(I64 num, I64 err, U64 addr, U64 rip, U64 rsp);
Bool hw_faulting(CTask *task);
Bool TaskValidate(CTask *task);
Bool irq_trap_sig(greg_t *g);

/* A fault in a command typed in the debugger gets a debugger of its own,
 * this many deep; past that it is just the 'Fault' exception. */
#define HW_FAULT_NEST 8

/* Can n bytes at p be read without a fault?  TempleOS's memory always
 * can; elsewhere the kernel copies them for us and says if it could not.
 * TempleOS maps all of low memory, so its debugger can show the bytes at
 * any address code jumped to; here address 0 is not there. */
Bool mem_readable(const void *p, I64 n) {
  U64 a = (U64)p;
  if (n <= 0) return TRUE;
  if (in_mem(a, (U64)n) || vga_has(a, n)) return TRUE;
  U8 tmp[64];
  while (n > 0) {
    I64 k = n > (I64)sizeof tmp ? (I64)sizeof tmp : n;
    struct iovec l = {tmp, (size_t)k}, r = {(void *)a, (size_t)k};
    if (process_vm_readv(getpid(), &l, 1, &r, 1, 0) != k) return FALSE;
    a += k;
    n -= k;
  }
  return TRUE;
}

/* The code that a fault goes to doesn't have the next one from what the
 * task did to the FPU: exceptions that it wants to have, or the x87 stack
 * as it was in the middle of a calculation, which nobody ends. */
static void fpu_right(ucontext_t *uc) {
  struct _libc_fpstate *fp = uc->uc_mcontext.fpregs;
  if (fp) fp->cwd |= 0x3F, fp->swd = 0, fp->ftw = 0, fp->mxcsr = (fp->mxcsr | 0x1F80) & ~0x3Fu;
}

static void on_fault(int sig, siginfo_t *si, void *uc_) {
  static volatile int busy;
  ucontext_t *uc = uc_;
  greg_t *g = uc->uc_mcontext.gregs;
  if (ac_off(g) || vga_step(sig, uc)) return;
  U64 rip = uc->uc_mcontext.gregs[G_RIP], rbp = uc->uc_mcontext.gregs[G_RBP],
      rsp = uc->uc_mcontext.gregs[G_RSP];
  if (((sig == SIGSEGV && g[G_TRAPNO] == 13) || (sig == SIGBUS && g[G_TRAPNO] == 11)) && emulate_priv(g))
    return;       /* #GP, or #NP for a selector that is not there */
  if (sig == SIGTRAP && irq_trap_sig(g)) return;
  if (sig == SIGSEGV && vga_fault(uc, (U64)si->si_addr)) return;
  if (sig == SIGSEGV) stk_guard_hit((U64)si->si_addr);   /* a stack overflow: a page fault below */
  CTask *t = cur_task;
  const Bool ends = busy || lint_on;            /* tos lint runs no program: it is a fault of its own */
  U64 top = ends ? 0 : fault_stk(t, rsp);       /* where the task goes on */
  if (!top && !ends && task_running()) {        /* its CTask is broken; or it ends another task */
    if (t != task_running()) end_failed = t;
    locks_drop();                               /* tasks_mend() takes some of them */
    tasks_mend();
    t = cur_task = task_running();
    top = fault_stk(t, rsp);
  }
  if (top && hw_fault_depth(t) >= HW_FAULT_NEST) {
    U64 sp = ((top - 256) & ~15ULL) - 8;
    *(U64 *)sp = rip;
    g[G_RSP] = sp;
    g[G_RIP] = (U64)hw_fault_throw;
    g[G_EFL] &= ~0x500ULL;
    fpu_right(uc);
    return;
  }
  if (top) {
    /* The registers at the fault, for the debugger (the task's saved
     * registers in TempleOS).  The scheduler uses only rip and rsp. */
    t->rax = g[G_RAX]; t->rcx = g[G_RCX]; t->rdx = g[G_RDX]; t->rbx = g[G_RBX];
    t->rbp = g[G_RBP]; t->rsi = g[G_RSI]; t->rdi = g[G_RDI];
    t->r8 = g[G_R8]; t->r9 = g[G_R9]; t->r10 = g[G_R10]; t->r11 = g[G_R11];
    t->r12 = g[G_R12]; t->r13 = g[G_R13]; t->r14 = g[G_R14]; t->r15 = g[G_R15];
    t->rflags = g[G_EFL];
    /* As if the faulting instruction had called hw_fault(), so the
     * callers it reports start with the function that faulted. */
    U64 sp = ((top - 256) & ~15ULL) - 8;
    *(U64 *)sp = rip;
    g[G_RSP] = sp;
    g[G_RIP] = (U64)hw_fault;
    g[G_EFL] &= ~0x500ULL;              /* no single steps in there, and strings go up */
    fpu_right(uc);
    emulate_ring0();                    /* the debugger is */
    g[G_RDI] = sig == SIGFPE && g[G_TRAPNO] == 0 ? 0 : g[G_TRAPNO];
    g[G_RSI] = g[G_ERR];
    g[G_RDX] = (U64)si->si_addr;
    g[G_RCX] = rip;
    g[G_R8] = rsp;
    return;
  }
  if (busy > 1) _exit(128 + sig);
  char buf[256];
  snprintf(buf, sizeof buf, "\ntos: %s at rip=%#lx, address %p, rsp=%#lx\n", strsignal(sig), (unsigned long)rip,
           si->si_addr, (unsigned long)rsp);
  if (busy++) {                                /* while it told of another */
    say(buf);
    _exit(128 + sig);
  }
  say(buf);
  say_addr(rip);
  if (t) {
    CTaskStk *s = TaskValidate(t) ? t->stk : NULL;
    snprintf(buf, sizeof buf, "  task %p%s, stack %p", (void *)t, TaskValidate(t) ? "" : " (broken)", (void *)s);
    say(buf);
    if (in_mem((U64)s, sizeof *s)) {
      snprintf(buf, sizeof buf, " to %#lx", (unsigned long)((U64)(s + 1) + s->stk_size));
      say(buf);
    }
    say("\n");
  }
  if (in_mem(rbp, 64)) say_args(rbp);
  if (in_mem(rip - 48, 64)) {   /* objdump -D -b binary -mi386:x86-64 */
    int n = snprintf(buf, sizeof buf, "  code at rip-48:");
    for (int i = -48; i < 16 && n < (int)sizeof buf - 4; i++) n += snprintf(buf + n, sizeof buf - n, " %02x", ((U8 *)rip)[i]);
    snprintf(buf + n, sizeof buf - n, "\n");
    say(buf);
  }
  static const char *names[] = {"r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "rdi",
                                "rsi", "rbp", "rbx", "rdx", "rax", "rcx", "rsp"};
  for (int i = 0; i < 16; i++) {
    snprintf(buf, sizeof buf, "%4s=%016lx%s", names[i], (unsigned long)uc->uc_mcontext.gregs[i], (i & 3) == 3 ? "\n" : " ");
    say(buf);
  }
  say("TempleOS frames (RBP chain):\n");
  for (int i = 0; i < 40 && in_mem(rbp, 16) && !(rbp & 7); i++) {
    U64 *f = (U64 *)rbp;
    say_addr(f[1]);
    if (f[0] <= rbp) break;
    if (i < 8 && in_mem(f[0], 64)) say_args(f[0]);
    rbp = f[0];
  }
  say("Host backtrace:\n");
  void *bt[48];
  int k = backtrace(bt, 48);
  backtrace_symbols_fd(bt, k, 2);
  signal(sig, SIG_DFL);
  raise(sig);
}

/* SIGABRT: the host's libc has found something broken.  Say where. */
static void on_abort(int sig, siginfo_t *si, void *uc_) {
  (void)si;
  U64 rbp = ((ucontext_t *)uc_)->uc_mcontext.gregs[G_RBP];
  CTask *t = cur_task;
  char buf[200];
  snprintf(buf, sizeof buf, "\ntos: aborted, in task %p \"%s\"\nHost backtrace:\n", (void *)t,
           in_mem((U64)t, sizeof(CTask)) ? (char *)t->task_name : "?");
  say(buf);
  void *bt[48];
  int k = backtrace(bt, 48);
  backtrace_symbols_fd(bt, k, 2);
  say("TempleOS frames (RBP chain):\n");
  for (int i = 0; i < 40 && in_mem(rbp, 16) && !(rbp & 7); i++) {
    U64 *f = (U64 *)rbp;
    say_addr(f[1]);
    if (f[0] <= rbp) break;
    rbp = f[0];
  }
  signal(sig, SIG_DFL);
  raise(sig);
}

/* ------------------------------------------------------------ where is every CPU? */

#include <pthread.h>
#include <time.h>

static pthread_t cpu_threads[MP_PROCESSORS_NUM];
static volatile int cpu_has_thread[MP_PROCESSORS_NUM];
static volatile int dump_done;
static ucontext_t *volatile quit_at;      /* a SIGQUIT asked: what its thread was doing before that */
static pthread_t quit_thread;
extern __thread CTask *cur_task;

/* SIGUSR2 on a CPU's thread: say what it is running. */
static void on_dump(int sig, siginfo_t *si, void *uc_) {
  (void)sig; (void)si;
  ucontext_t *uc = quit_at && pthread_equal(quit_thread, pthread_self()) ? quit_at : uc_;
  U64 rip = uc->uc_mcontext.gregs[G_RIP], rbp = uc->uc_mcontext.gregs[G_RBP];
  char buf[256];
  CTask *t = cur_task;
  snprintf(buf, sizeof buf, "CPU%02X task %p \"%s\" rip=%#lx\n", Gs ? (int)CPU_NUM : -1, (void *)t,
           in_mem((U64)t, sizeof(CTask)) ? (char *)t->task_name : "?", (unsigned long)rip);
  say(buf);
  if (mem_place(rip)) say_addr(rip);
  else {
    void *a = (void *)rip;
    backtrace_symbols_fd(&a, 1, 2);
  }
  for (int i = 0; i < 24 && in_mem(rbp, 16) && !(rbp & 7); i++) {
    U64 *f = (U64 *)rbp;
    say_addr(f[1]);
    if (f[0] <= rbp) break;
    rbp = f[0];
  }
  dump_done = 1;
}

void crash_cpu_register(I64 num) {
  if (num < 0 || num >= MP_PROCESSORS_NUM) return;
  cpu_threads[num] = pthread_self();
  cpu_has_thread[num] = 1;
}

Bool crash_cpu_thread(I64 num, pthread_t *th) {
  if (num < 0 || num >= MP_PROCESSORS_NUM || !cpu_has_thread[num]) return FALSE;
  *th = cpu_threads[num];
  return TRUE;
}

/* Print, one after the other, what every CPU is doing. */
void crash_dump_cpus(void) {
  static I64 lock;
  spin_lock_bit(&lock, 0);
  say("\ntos: where the CPUs are\n");
  for (int i = 0; i < MP_PROCESSORS_NUM; i++) {
    if (!cpu_has_thread[i]) continue;
    dump_done = 0;
    if (pthread_kill(cpu_threads[i], SIGUSR2)) continue;
    for (int k = 0; k < 2000 && !dump_done; k++) {
      struct timespec ts = {0, 1000000};
      nanosleep(&ts, NULL);
    }
    if (!dump_done) {
      char buf[64];
      snprintf(buf, sizeof buf, "CPU%02X: no answer\n", i);
      say(buf);
    }
  }
  spin_unlock_bit(&lock, 0);
}

/* Every task that is switched out: where it stopped.  task_switch()
 * left its registers on its stack: rbp at rsp+80, the return at rsp+88. */
extern CCPU cpu_structs[MP_PROCESSORS_NUM];
static void dump_tasks(void) {
  char buf[256];
  CTask *old_task = cur_task;
  if (!cur_task) cur_task = adam_task;     /* FunSegFind looks in Fs's hash table */
  say("\ntos: the tasks\n");
#ifndef TOS_RT
  char jobs[1000];
  (void)!write(2, jobs, (size_t)prog_dump(jobs, sizeof jobs - 1));
#endif
  for (int i = 0; i < MP_PROCESSORS_NUM; i++) {
    if (!cpu_has_thread[i]) continue;
    CTask *seth = cpu_structs[i].seth_task, *t = seth;
    for (int n = 0; t && n < 200; n++) {
      snprintf(buf, sizeof buf, "CPU%02X %p \"%s\" flags=%#lx%s\n", i, (void *)t, (char *)t->task_name,
               (unsigned long)t->task_flags, t == cpu_structs[i].seth_task ? " (seth)" : "");
      say(buf);
      U64 rsp = t->rsp;
      if (in_mem(rsp, 96) && t != cur_task) {
        U64 rbp = ((U64 *)rsp)[10];
        say_addr(((U64 *)rsp)[11]);
        for (int k = 0; k < 16 && in_mem(rbp, 16) && !(rbp & 7); k++) {
          U64 *f = (U64 *)rbp;
          say_addr(f[1]);
          if (f[0] <= rbp) break;
          rbp = f[0];
        }
      }
      t = t->next_task;
      if (t == seth) break;
    }
  }  cur_task = old_task;
}

static void on_quit_sig(int sig, siginfo_t *si, void *uc) {
  (void)sig; (void)si;
  quit_thread = pthread_self();
  quit_at = uc;
  crash_dump_cpus();
  quit_at = NULL;
  dump_tasks();
}

void crash_dump_all(void) {
  crash_dump_cpus();
  dump_tasks();
}

/* Each thread that runs TempleOS code calls this: an alternate stack,
 * so a stack overflow is reported too. */
void crash_thread_init(void) {
  stack_t ss = {.ss_sp = malloc(1 << 16), .ss_size = 1 << 16, .ss_flags = 0};
  if (ss.ss_sp) sigaltstack(&ss, NULL);
  stks_thread_init(ss.ss_sp);
}

void crash_init(void) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGSEGV, &sa, NULL);
  sigaction(SIGBUS, &sa, NULL);
  sigaction(SIGILL, &sa, NULL);
  sigaction(SIGFPE, &sa, NULL);
  sigaction(SIGTRAP, &sa, NULL);
  sa.sa_sigaction = on_abort;
  sigaction(SIGABRT, &sa, NULL);
  sa.sa_sigaction = on_dump;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
  sigaction(SIGUSR2, &sa, NULL);
  sa.sa_sigaction = on_quit_sig;      /* kill -QUIT: show where every CPU is */
  sigaction(SIGQUIT, &sa, NULL);
  crash_thread_init();
}
