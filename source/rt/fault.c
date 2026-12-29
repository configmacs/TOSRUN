/* fault.c --- faults in a program: a report, and the exception 'Fault'.
 *
 * The same as in TOSRUN with nobody at its debugger (kernel/crash.c,
 * kernel/kdbg.c). */
#include "../kernel/gregs.h"
#include "../tosrun.h"
#include "../kernel/kernel.h"
#include <errno.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

Bool emulate_priv(greg_t *g) __attribute__((weak));     /* priv.c, if the program has such instructions */
RT_WEAK(vga_step);                                      /* kernel/vgamem.c, if it has a screen */
RT_WEAK(vga_fault);
void rt_flush(void) __attribute__((weak));

/* The CPUs' threads, for irq.c. */
static pthread_t cpu_threads[MP_PROCESSORS_NUM];

void crash_cpu_register(I64 num) { cpu_threads[num] = pthread_self(); }

Bool crash_cpu_thread(I64 num, pthread_t *th) {
  *th = cpu_threads[num];
  return *th != 0;
}

/* The kernel looks at an argument's eight bytes before anything else. */
Bool mem_readable(const void *p, I64 n) {
  for (U64 a = (U64)p & ~7, end = (U64)p + n; a < end; a = (a | 4095) + 1)
    if (syscall(SYS_rt_sigprocmask, -1, a, NULL, 8) && errno == EFAULT) return FALSE;
  return TRUE;
}

static __thread struct { I64 num, err; U64 addr, rip, rsp; } at;

/* The task goes on here, as if the instruction had called it. */
static void fault(void) {
  static const char *const names[] = {"Divide Error", "Single Step", "", "Break Point", "Overflow", "Bounds Check",
                                      "Invalid Opcode", "", "Double Fault", "", "Invalid TSS", "Segment Not Present",
                                      "Stack Segment", "General Protection", "Page Fault", "", "Math Fault",
                                      "Alignment Check"};
  const char *name = at.num < (I64)(sizeof names / sizeof *names) ? names[at.num] : "";
  static __thread CTask *reporting;
  const Bool again = reporting == Fs;       /* to print the report faults too, in a key device, say */
  reporting = again ? NULL : Fs;
  if (again) {
    char b[96];
    (void)!write(2, b, snprintf(b, sizeof b, "A fault at %#lx, address %#lx, in the report of a fault.\n", (long)at.rip, (long)at.addr));
    goto thr;
  }
  Print((U8 *)"Task \"%s\"\nFault:0x%02X %s\t\tErr Code:%08X\nRIP:%08X:%P  RSP:%08X\n", (I64)Fs->task_title, at.num, (I64)name,
        at.err, at.rip, at.rip, at.rsp);
  if (at.num == I_PAGE_FAULT) Print((U8 *)"Fault Addr:%08X\n", at.addr);
  extern U8 rt_asm[], rt_hc_end[];           /* the linker's */
  if (at.num == I_PAGE_FAULT && !(mem_prot & PROT_EXEC) &&
      (at.err & 16 || (at.addr >= (U64)rt_asm && at.addr < (U64)rt_hc_end)))
    Print((U8 *)"This system lets no program run code that it compiles or changes.\n");
  reporting = NULL;
thr:;
  void (*volatile thr)(I64) = (void (*)(I64))throw_;      /* not a jump: its caller is looked for */
  thr(CH8("Fault"));
}

static void on_fault(int sig, siginfo_t *si, void *uc) {
  greg_t *g = ((ucontext_t *)uc)->uc_mcontext.gregs;
  if (ac_off(g) || (vga_step && vga_step(sig, uc))) return;
  U64 rsp = g[G_RSP];
  static volatile int busy;
  if (((sig == SIGSEGV && g[G_TRAPNO] == 13) || (sig == SIGBUS && g[G_TRAPNO] == 11)) && emulate_priv && emulate_priv(g)) return;
  if (sig == SIGSEGV && vga_fault && vga_fault(uc, (U64)si->si_addr)) return;
  if (sig == SIGSEGV) stk_guard_hit((U64)si->si_addr);
  U64 top = busy ? 0 : fault_stk(cur_task, rsp);
  if (top) {
    at.num = sig == SIGFPE && g[G_TRAPNO] == 0 ? 0 : g[G_TRAPNO];
    at.err = g[G_ERR];
    at.addr = (U64)si->si_addr;
    at.rip = g[G_RIP];
    at.rsp = rsp;
    U64 sp = ((top - 256) & ~15ULL) - 8;
    *(U64 *)sp = g[G_RIP];
    g[G_RSP] = sp;
    g[G_RIP] = (U64)fault;
    g[G_EFL] &= ~0x500ULL;               /* no single steps, and strings go up */
    struct _libc_fpstate *fp = ((ucontext_t *)uc)->uc_mcontext.fpregs;
    if (fp) fp->cwd |= 0x3F, fp->swd = 0, fp->ftw = 0, fp->mxcsr = (fp->mxcsr | 0x1F80) & ~0x3Fu;     /* see crash.c */
    return;
  }
  if (!busy++) {
    char b[96];
    if (rt_flush) rt_flush();
    (void)!write(2, b, snprintf(b, sizeof b, "signal %d at %#lx, address %#lx\n", sig, (long)g[G_RIP], (long)si->si_addr));
    tosrun_cleanup();
  }
  _exit(128 + sig);
}

/* On each CPU's thread. */
void crash_thread_init(void) {
  static const int sigs[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP};
  stack_t st = {.ss_size = 64 << 10};
  st.ss_sp = malloc(st.ss_size);
  sigaltstack(&st, NULL);
  stks_thread_init(st.ss_sp);
  struct sigaction sa = {.sa_sigaction = on_fault, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER};
  for (int i = 0; i < 5; i++) sigaction(sigs[i], &sa, NULL);
  signal(SIGXFSZ, SIG_IGN);           /* past a limit for files: the write fails */
}
