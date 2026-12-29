/* irq.c --- interrupts for tasks that do not yield.
 *
 * Scheduling is cooperative, as in TempleOS, and TOSRUN takes host input
 * (keyboard, mouse) when CPU 0 passes through its scheduler.  On TempleOS
 * the keyboard and timer interrupts run whatever the CPU is doing, so
 * <CTRL-ALT-c> breaks out of `while (TRUE);`.  Here a thread watches the
 * CPUs.  When one has run the same task for a tick and there is work an
 * interrupt would do (input for CPU 0, a Break for the task), the CPU's
 * thread gets a signal.  If it was in TempleOS code, the handler makes
 * that code "call" tosrun_irq_entry (arch.S), which saves every register
 * and the FPU, runs tosrun_irq() as IRQ_TIMER and IRQKbd would, and
 * returns as IRET does.  In C code nothing happens until that returns to
 * TempleOS code (its thunk looks at irq_missed), or the next tick tries
 * again; and C functions that can take long call irq_poll().  Others go
 * through lists that a program can have broken, and never come back: when
 * every tick for two seconds has found the CPU in C code, that is
 * interrupted too, unless it holds a lock or is in the C library.
 *
 * Break points (INT3) and single steps (the trap flag) come the same
 * way, as SIGTRAP, to the debugger: irq_dbg() (kdbg.c) can go on from
 * there.  A step into C code (a kernel function, through its thunk) is
 * one step: a one-shot INT3 where it returns stops it.
 */
#include <signal.h>
#include <ucontext.h>
#include <pthread.h>
#include <time.h>

enum { I_RIP = REG_RIP, I_RSP = REG_RSP, I_EFL = REG_EFL, I_TRAPNO = REG_TRAPNO };
#undef REG_R8
#undef REG_R9
#undef REG_R10
#undef REG_R11
#undef REG_R12
#undef REG_R13
#undef REG_R14
#undef REG_R15
#undef REG_RDI
#undef REG_RSI
#undef REG_RBP
#undef REG_RBX
#undef REG_RDX
#undef REG_RAX
#undef REG_RCX
#undef REG_RSP
#undef REG_RIP

#include "../tosrun.h"
#include "kernel.h"

Bool task_stack_ok(CTask *t, U64 rsp);
Bool crash_cpu_thread(I64 num, pthread_t *th);
Bool hw_faulting(CTask *task);
CTask *sysf_key_event(CTask *t);
Bool host_irq_pending(void);
void host_irq_poll(void);
void kbd_irq_ret(I64 rip);
void tosrun_irq_entry(void), tosrun_irq_entry_end(void);  /* arch.S */
extern CTask *volatile tosrun_cpu_task[MP_PROCESSORS_NUM];
#ifdef TOSRUN_RT                   /* a program has no debugger, and its HolyC code is not only in TempleOS's memory */
#define irq_dbg(num, frame) ((void)(num))
#define tosrun_code(a) is_hc_code(a)
#define c_code(a) FALSE
#define c_locks() FALSE
#undef SIGRTMIN
#define SIGRTMIN 37
RT_WEAK(host_irq_pending);         /* a program without a window has this for MPInt() */
RT_WEAK(host_irq_poll);
RT_WEAK(kbd_irq_ret);
RT_WEAK(sysf_key_event);
#define HAS_KEYS (host_irq_pending && host_irq_poll && kbd_irq_ret && sysf_key_event)
#else
#define HAS_KEYS TRUE
#endif

#define IRQ_TICK_NS 10000000                    /* 100 Hz */
#define SYSF_KEYS (1 << CTRL_ALT_DEL | 1 << CTRL_ALT_TAB | 1 << CTRL_ALT_X | 1 << CTRL_ALT_C)

#define TF (1ULL << RFLAGf_TRAP)

static int irq_sig;
static __thread volatile int in_irq;
__thread volatile I32 irq_missed;               /* how many in a row came in C code */
#define IRQ_LOST (2000000000 / IRQ_TICK_NS)     /* so many: it doesn't come back from there */
static __thread volatile int irq_late;          /* one came while the task was in the debugger */
static __thread volatile int irq_held;          /* how many came since they are off */
#define IRQ_HELD (200000000 / IRQ_TICK_NS)      /* so many: that is no short lock */
static __thread I64 irq_trap;                   /* I_BPT or I_SINGLE_STEP, for tosrun_irq */
#ifndef TOSRUN_RT
static __thread U64 step_skip;                  /* resumed with TF here: not a step yet */
static struct { U8 *addr; U8 val; CTask *task; } step_bp;     /* the one-shot INT3 */
static I64 step_bp_lock;
#endif

/* ------------------------------------------------------------ MPInt
 *
 * An interrupt sent to a CPU, by vector: the CPU runs the handler
 * IntEntrySet() gave it at once, on whatever task it is running: here
 * the signal below makes it take it at once, in tosrun_irq(), or the CPU
 * takes it when it next schedules, or wakes from halt. */
extern U8 *tosrun_idt[256];
void tosrun_int_call(U8 *hndlr);              /* arch.S */
void core_wake(CCPU *c);
static U64 ipi_pending[MP_PROCESSORS_NUM][4];

Bool irq_ipi_pending(I64 cpu) {
  U64 *p = ipi_pending[cpu];
  return (__atomic_load_n(&p[0], __ATOMIC_RELAXED) | __atomic_load_n(&p[1], __ATOMIC_RELAXED) |
          __atomic_load_n(&p[2], __ATOMIC_RELAXED) | __atomic_load_n(&p[3], __ATOMIC_RELAXED)) != 0;
}

/* Run the handlers of the interrupts sent to this CPU. */
void irq_ipi_run(void) {
  I64 n = CPU_NUM;
  for (int w = 0; w < 4; w++) {
    U64 bits = __atomic_exchange_n(&ipi_pending[n][w], 0, __ATOMIC_ACQ_REL);
    while (bits) {
      int b = __builtin_ctzll(bits);
      bits &= bits - 1;
      U8 *h = __atomic_load_n(&tosrun_idt[w * 64 + b], __ATOMIC_ACQUIRE);
      if (h) tosrun_int_call(h);
    }
  }
}

void irq_ipi(I64 vec, I64 cpu) {
  vec &= 255;
  __atomic_fetch_or(&ipi_pending[cpu][vec >> 6], 1ULL << (vec & 63), __ATOMIC_ACQ_REL);
  if (cpu == CPU_NUM) {
    irq_ipi_run();
    return;
  }
  core_wake(&cpu_structs[cpu]);
  pthread_t th;
  if (irq_sig && crash_cpu_thread(cpu, &th)) pthread_kill(th, irq_sig);
}

/* ------------------------------------------------------------ CLI
 *
 * TempleOS has interrupts off while it holds one of its short locks:
 * PUSHFD, CLI, the lock, POPFD.  A Break or a kill in there would leave it
 * locked for ever.  CLI traps, and priv.c tells it here; POPFD doesn't.
 * But until then the flags that PUSHFD saved are where it put them, and all
 * else that the code has on the stack is below.  An interrupt that comes in
 * there waits for POPFD; the next CLI is the first that is heard of that. */
#define CLIS 4                                  /* one in another */
static __thread struct { CTask *task; U64 sp, fl; } clis[CLIS];
static __thread volatile int clis_num;

static Bool cli_on(int i, CTask *t, U64 rsp) {
  return clis[i].task == t && rsp <= clis[i].sp && stk_in_use(t, clis[i].sp) && *(U64 *)clis[i].sp == clis[i].fl;
}

static void redirect(greg_t *g, U64 rip);

/* Can the task be interrupted there at all? */
static Bool irq_can(CTask *t, greg_t *g) {
  return !in_irq && !irq_trap && !(g[I_EFL] & TF) && task_stack_ok(t, g[I_RSP]) && !hw_faulting(t);
}

/* TRUE: an interrupt has waited, and comes first; then the code gets to its CLI again. */
Bool irq_cli(greg_t *g) {
  CTask *t = cur_task;
  const U64 rsp = g[I_RSP];
  if (!stk_in_use(t, rsp)) return FALSE;
  const U64 fl = *(U64 *)rsp;
  if ((fl & 0x202) != 0x202 || fl >> 22) return FALSE;          /* no PUSHFD before it */
  while (clis_num > 0 && (!cli_on(clis_num - 1, t, rsp) || clis[clis_num - 1].sp == rsp)) clis_num--;
  if (!clis_num && irq_held && irq_can(t, g)) {
    redirect(g, g[I_RIP]);
    return TRUE;
  }
  if (clis_num == CLIS) clis_num--;
  clis[clis_num].task = t;
  clis[clis_num].sp = rsp;
  clis[clis_num].fl = fl;
  clis_num++;
  return FALSE;
}

static Bool irqs_off(CTask *t, U64 rsp) {
  if (irq_held < IRQ_HELD)
    for (int i = 0; i < clis_num; i++)
      if (cli_on(i, t, rsp)) return TRUE;
  return FALSE;
}

/* How many ticks each CPU has run the same task. */
static volatile I64 stuck[MP_PROCESSORS_NUM];

double cpu0_stuck(void) { return (double)stuck[0] * IRQ_TICK_NS / 1e9; }

/* It has for a second, and may be in a list of tasks that a program wrote
 * over, where it goes round and round. */
static volatile Bool mend_due[MP_PROCESSORS_NUM];

static void irq_take(U64 rip) {
  const Bool later = kill_later == KILL_WAITS;
  kill_later = 0;
  irq_missed = irq_late = irq_held = 0;
  if (mend_due[CPU_NUM]) {
    mend_due[CPU_NUM] = FALSE;
    (void)tasks_mend();
    if (Fs == sys_winmgr_task) winmgr_stuck((stuck[CPU_NUM] + 1) * IRQ_TICK_NS / 1000000000);
  }
  if (irq_ipi_pending(CPU_NUM)) irq_ipi_run();
  in_irq = 1;
  if (!CPU_NUM && HAS_KEYS) {                   /* IRQKbd, IRQ_TIMER on core 0 */
    kbd_irq_ret(rip);                           /* keydev.ctrl_alt_ret_addr, for <CTRL-ALT-d> */
    host_irq_poll();
    kbd_irq_ret(0);
    if (sys_ctrl_alt_flags & SYSF_KEYS) sysf_key_event(Fs);
  }
  in_irq = 0;
#ifndef TOSRUN_RT
  const Bool ends = Bt(&Fs->task_flags, TASKf_KILL_TASK) && !dbg_tells();
#else
  const Bool ends = Bt(&Fs->task_flags, TASKf_KILL_TASK);
#endif
  if (ends && later) {
    kill_later = KILL_DUE;
    return;
  }
  if (ends) Yield();                            /* ended there */
  I64 r = Fs->rip;                              /* RESTORE_RSI_TASK: CTask.rip=&Break */
  if (r && !hw_faulting(Fs)) {
    Fs->rip = 0;
    hc_call0((void *)r);
  }
}

/* The interrupt, on the interrupted task's stack. */
void tosrun_irq(void) {
  U64 *frame = *(U64 **)__builtin_frame_address(0);    /* tosrun_irq_entry's */
  if (irq_trap) {
    I64 num = irq_trap;
    irq_trap = 0;
    irq_dbg(num, frame);
    if (!irq_late) return;
  }
  irq_take(frame[1]);
}

/* In C code, where it can be interrupted, and a Break can end it. */
void irq_poll(void) {
  if ((irq_missed || irq_late) && !in_irq && !irq_trap && !hw_faulting(Fs) && !irqs_off(Fs, (U64)__builtin_frame_address(0)))
    irq_take((U64)__builtin_return_address(0));
}

#ifndef TOSRUN_RT
static Bool tosrun_code(U64 a) { return mem_place(a); }

/* ------------------------------------------------------------ locks (tosrun.h) */

__thread HeldLock locks_held[LOCKS_MAX];
__thread I32 locks_num;

static Bool c_locks(void) { return locks_num > 0; }

/* Not the last one that was taken; or HolyC code took it. */
void lock_given_back(void *at, I64 bit) {
  for (I32 i = (locks_num < LOCKS_MAX ? locks_num : LOCKS_MAX) - 1; i >= 0; i--)
    if (locks_held[i].at == at && locks_held[i].bit == bit) {
      memmove(&locks_held[i], &locks_held[i + 1], (LOCKS_MAX - 1 - i) * sizeof(HeldLock));
      locks_num--;
      return;
    }
}

/* An exception comes out of the C code that took them: only a fault does that. */
void locks_drop(void) {
  while (locks_num > 0) {
    HeldLock h = locks_held[--locks_num < LOCKS_MAX ? locks_num : LOCKS_MAX - 1];
    if (!h.at || locks_num >= LOCKS_MAX) continue;
    if (h.bit < 0) pthread_mutex_unlock(h.at);
    else __atomic_fetch_and((U8 *)h.at + (h.bit >> 3), (U8) ~(1 << (h.bit & 7)), __ATOMIC_RELEASE);
  }
}

/* TOSRUN's own: it is compiled without a red zone, for redirect(). */
static Bool c_code(U64 a) {
  extern char __executable_start[], etext[];
  return a >= (U64)__executable_start && a < (U64)etext;
}
#endif

/* The interrupted code "calls" tosrun_irq_entry.  Its frame goes well
 * below RSP, as the CPU's would: [sp] = RIP, [sp+8] = RSP. */
static void redirect(greg_t *g, U64 rip) {
  U64 rsp = g[I_RSP], *sp = (U64 *)(((rsp - 256) & ~15ULL) - 16);
  sp[0] = rip;
  sp[1] = rsp;
  g[I_RSP] = (U64)sp;
  g[I_RIP] = (U64)tosrun_irq_entry;
  g[I_EFL] &= ~TF;
}


static void on_irq(int sig, siginfo_t *si, void *uc_) {
  (void)sig;
  (void)si;
  greg_t *g = ((ucontext_t *)uc_)->uc_mcontext.gregs;
  U64 rip = g[I_RIP];
  CTask *t = cur_task;
  if (hw_faulting(t)) irq_late = 1;
  if (!irq_can(t, g)) return;
  if (irqs_off(t, g[I_RSP])) irq_held++;                        /* it comes again */
  else if (tosrun_code(rip) || (irq_missed > IRQ_LOST && !c_locks() && c_code(rip))) redirect(g, rip);
  else irq_missed++;
}

#ifndef TOSRUN_RT
/* ------------------------------------------------------------ break points, single steps */

void irq_step_skip(U64 rip) { step_skip = rip; }

/* Stop the task when it gets to addr: a one-shot INT3. */
void irq_step_at(U8 *addr) {
  if (!tosrun_code((U64)addr)) return;
  spin_lock_bit(&step_bp_lock, 0);
  if (step_bp.addr) *step_bp.addr = step_bp.val;
  step_bp.addr = addr;
  step_bp.val = *addr;
  step_bp.task = cur_task;
  *addr = OC_BPT;
  spin_unlock_bit(&step_bp_lock, 0);
}

/* Did a CALL just put this return address on the stack? */
static Bool after_call(U8 *ret) {
  return tosrun_code((U64)ret - 8) && (ret[-5] == 0xE8 || ret[-2] == 0xFF || ret[-3] == 0xFF || ret[-3] == 0x41 ||
                                    ret[-6] == 0xFF || ret[-7] == 0xFF);
}

static Bool thunk_start(U8 *ip) {    /* exe.c native_thunk_raw()'s prologue */
  static const U8 pro[14] = {0x55, 0x48, 0x89, 0xE5, 0x56, 0x57, 0x41, 0x52, 0x41, 0x53, 0x48, 0x83, 0xE4, 0xF0};
  return !memcmp(ip, pro, sizeof pro);
}

/* SIGTRAP (crash.c): TRUE if it was ours. */
Bool irq_trap_sig(greg_t *g) {
  U64 rip = g[I_RIP];
  CTask *t = cur_task;
  if (g[I_TRAPNO] == I_BPT) {                   /* INT3: RIP is past the 0xCC */
    U8 *bp = (U8 *)rip - 1;
    if (step_bp.addr && step_bp.addr == bp) {
      CTask *owner = NULL;
      spin_lock_bit(&step_bp_lock, 0);
      if (step_bp.addr == bp) {
        *bp = step_bp.val;
        step_bp.addr = NULL;
        owner = step_bp.task;
      }
      spin_unlock_bit(&step_bp_lock, 0);
      g[I_RIP] = (U64)bp;                       /* the one-shot is gone: go on there */
      if (owner == t && !in_irq && task_stack_ok(t, g[I_RSP]) && !hw_faulting(t)) {
        irq_trap = I_SINGLE_STEP;               /* the step over the call ends here */
        redirect(g, (U64)bp);
      }
      return TRUE;
    }
    if (!tosrun_code((U64)bp) || in_irq || !task_stack_ok(t, g[I_RSP]) || hw_faulting(t)) return FALSE;
    irq_trap = I_BPT;
    redirect(g, (U64)bp);           /* irq_dbg gives Fault2 RIP past it */
    return TRUE;
  }
  if (g[I_TRAPNO] != I_SINGLE_STEP || !(g[I_EFL] & TF)) return FALSE;
  if (rip >= (U64)tosrun_irq_entry && rip < (U64)tosrun_irq_entry_end) return TRUE;  /* on the way back */
  if (rip == step_skip) {                       /* the jump back from tosrun_irq_entry */
    step_skip = 0;
    return TRUE;
  }
  if (!tosrun_code(rip) || thunk_start((U8 *)rip)) {   /* stepped into C: step over it */
    U8 *ret = *(U8 **)g[I_RSP];
    g[I_EFL] &= ~TF;
    if (after_call(ret)) irq_step_at(ret);
    return TRUE;
  }
  if (in_irq || !task_stack_ok(t, g[I_RSP]) || hw_faulting(t)) {
    g[I_EFL] &= ~TF;
    return TRUE;
  }
  irq_trap = I_SINGLE_STEP;
  redirect(g, rip);
  return TRUE;
}

#endif

/* In an interrupt: has the running task kept the CPU to itself for half a second? */
Bool irq_hog(void) { return in_irq && !CPU_NUM && stuck[0] * IRQ_TICK_NS > 500000000; }

/* Work an interrupt would do for CPU num, now. */
static Bool irq_work(I64 num) {
  if (!num && HAS_KEYS && (host_irq_pending() || sys_ctrl_alt_flags & SYSF_KEYS)) return TRUE;
  if (irq_ipi_pending(num) || mend_due[num]) return TRUE;
  CTask *t = tosrun_cpu_task[num];
  return t && (t->rip || Bt(&t->task_flags, TASKf_KILL_TASK));
}

static void *irq_thread(void *arg) {
  (void)arg;
  U64 last[MP_PROCESSORS_NUM] = {0};
  struct timespec ts = {0, IRQ_TICK_NS};
  for (;;) {
    nanosleep(&ts, NULL);
    for (I64 i = 0; i < mp_cnt && i < MP_PROCESSORS_NUM; i++) {
      U64 n = __atomic_load_n(&cpu_structs[i].swap_cnter, __ATOMIC_RELAXED);
      pthread_t th;
      stuck[i] = n == last[i] ? stuck[i] + 1 : 0;
#ifndef TOSRUN_RT
      if (stuck[i] % (1000000000 / IRQ_TICK_NS) == 99 && tosrun_cpu_task[i] && !hw_faulting(tosrun_cpu_task[i])) mend_due[i] = TRUE;
#endif
      if (n != last[i])                         /* it is scheduling: nothing stuck */
        last[i] = n;
      else if (irq_work(i) && crash_cpu_thread(i, &th))
        pthread_kill(th, irq_sig);
    }
  }
  return NULL;
}

int irq_signal(void) { return irq_sig; }

/* After the CPUs are started. */
void irq_init(void) {
#ifdef TOSRUN_RT
  RT_NEED(irq_poll);
  RT_NEED(irq_cli);
  RT_NEED(tosrun_irq_ret);
#endif
  if (irq_sig) return;
  irq_sig = SIGRTMIN + 3;
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_irq;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
  sigemptyset(&sa.sa_mask);
  sigaction(irq_sig, &sa, NULL);
  pthread_t th;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  sigset_t all, old;
  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, &old);       /* the watcher takes no signals */
  if (pthread_create(&th, &at, irq_thread, NULL))
    host_log("tosrun: can't start a thread: no interrupts for tasks that don't yield");
  pthread_sigmask(SIG_SETMASK, &old, NULL);
  pthread_attr_destroy(&at);
}

/* Programs need it for their window's keys and mouse, and for MPInt(). */
#ifdef TOSRUN_RT
RT_INIT(62, rt_gfx) { irq_init(); }
RT_INIT(62, irq_ipi) { irq_init(); }
#endif
