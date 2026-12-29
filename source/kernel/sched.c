/* sched.c --- CPUs, tasks and the scheduler (Kernel/KTask.HC,
 * Kernel/Sched.HC, Kernel/MultiProc.HC).
 *
 * TempleOS is multi-core.  Each CPU has its own circular task queue headed
 * by its Seth task (Adam on CPU 0), and multitasking on a CPU is
 * cooperative: a task runs until it calls Yield() (directly, or through
 * Sleep, GetKey, ...).  The scheduler goes round the queue from the
 * current task and resumes the first one that is ready: not suspended, not
 * waiting for a message, and past its wake_jiffy.  When it passes the Seth
 * task without having run anything for a whole lap, the CPU halts until
 * the next interrupt.  Work reaches other CPUs as jobs (JobQue, Spawn with
 * a target CPU) and an interrupt wakes them.
 *
 * In TOSRUN every TempleOS CPU is a host thread, so TempleOS programs run
 * on all the host's cores.  CPU 0 is the thread that boots (Adam).  Each
 * task has its own stack, in its data heap, and task_switch() (arch.S) swaps
 * register sets within a thread.  A Seth task runs on its thread's own
 * stack.  A halt becomes a futex wait that other CPUs can cut short. */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <sys/mman.h>

#ifdef TOSRUN_RT                   /* a program without a keyboard has none of these */
RT_WEAK(host_irq_poll);
RT_WEAK(host_irq_pending);
RT_WEAK(kbd_tick);
RT_WEAK(prog_poll);                /* rt/term.c */
void rt_flush(void) __attribute__((weak));
#define host_irq_poll() (host_irq_poll ? host_irq_poll() : (void)0)
#define host_irq_pending() (host_irq_pending && host_irq_pending())
#define kbd_tick() (kbd_tick ? kbd_tick() : (void)0)
#define prog_poll() (rt_flush ? rt_flush() : (void)0, prog_poll ? prog_poll() : (void)0)
#define TASK_HASH 16               /* few names, if any, are looked up at run time */
#define ADAM_HASH 256
#else
#define TASK_HASH TASK_HASH_TABLE_SIZE
#define ADAM_HASH 4096
#endif

void task_switch(I64 *save_rsp, I64 new_rsp);
void task_entry_tramp(void);
void stack_run(I64 sp, void (*fn)(void));

__thread CTask *cur_task;
__thread CCPU *cur_cpu;
static __thread CTask *running;     /* the task whose stack we are on */
I32 tls_off_task, tls_off_cpu;

CTask *adam_task;
CCPU cpu_structs[MP_PROCESSORS_NUM];
I64 sys_num_spawned_tasks;
CTask *sys_winmgr_task, *sys_task_being_scrn_updated;
CHashTable *asm_hash;     /* internal types and keywords, after Adam's table */

static CTask idle_tasks[MP_PROCESSORS_NUM];
static I32 wake_seq[MP_PROCESSORS_NUM];      /* futex per CPU */
static struct timespec boot_ts;

static I64 thread_pointer(void) {
  I64 tp;
  __asm__("mov %%fs:0,%0" : "=r"(tp));
  return tp;
}

void tls_offsets_init(void) {
  I64 tp = thread_pointer();
  I64 a = (I64)&cur_task - tp, b = (I64)&cur_cpu - tp;
  if (tls_off_task || tls_off_cpu) {
    if (a != tls_off_task || b != tls_off_cpu) Panic("TLS offsets differ between threads");
    return;
  }
  if (a < I32_MIN || a > I32_MAX || b < I32_MIN || b > I32_MAX) Panic("TLS offsets out of range");
  tls_off_task = (I32)a;
  tls_off_cpu = (I32)b;
}

/* ------------------------------------------------------------ waking */

static long futex(I32 *uaddr, int op, I32 val, const struct timespec *ts) {
  return syscall(SYS_futex, uaddr, op, val, ts, NULL, 0);
}

/* Like an IPI: make a CPU look at its tasks again. */
void core_wake(CCPU *c) {
  if (!c || c == Gs) return;
  I64 n = c->num;
  if (n < 0 || n >= MP_PROCESSORS_NUM) return;
  __atomic_add_fetch(&wake_seq[n], 1, __ATOMIC_SEQ_CST);
  futex(&wake_seq[n], FUTEX_WAKE_PRIVATE, 1, NULL);
}

void irq_ipi(I64 vec, I64 cpu);              /* irq.c */
Bool irq_ipi_pending(I64 cpu);
void irq_ipi_run(void);
#ifdef TOSRUN_RT                   /* with MPInt() */
RT_WEAK(irq_ipi_pending);
RT_WEAK(irq_ipi_run);
#define irq_ipi_pending(cpu) (irq_ipi_pending && irq_ipi_pending(cpu))
#endif

/* Interrupt vector num on a CPU (TempleOS: an IPI through the local
 * APIC): it runs the handler IntEntrySet() gave, and wakes if halted. */
void MPInt(I64 num, I64 cpu_num) {
  if (cpu_num < 0 || cpu_num >= mp_cnt) throw_(CH8("MultCore"));
  irq_ipi(num, cpu_num);
}

/* ... on every CPU but this one. */
void MPIntAll(I64 num) {
  LBtr(&Fs->task_flags, TASKf_IDLE);
  for (I64 i = 0; i < mp_cnt; i++)
    if (i != CPU_NUM) irq_ipi(num, i);
}

void MPNMInt(void) { MPIntAll(0); }
void MPHalt(void) {}

void jiffies_update(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  I64 ns = (ts.tv_sec - boot_ts.tv_sec) * 1000000000LL + (ts.tv_nsec - boot_ts.tv_nsec);
  /* A program that sets cnts.jiffies moves everybody's time forward, as in
   * TempleOS, but not back: whoever sleeps would do so for so much longer. */
  static I64 last;
  I64 j = ns / 1000000, old = __atomic_load_n(&last, __ATOMIC_RELAXED);
  while (j > old)
    if (__atomic_compare_exchange_n(&last, &old, j, TRUE, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
      I64 now = __atomic_add_fetch(&cnts.jiffies, j - old, __ATOMIC_RELAXED);
      while (now < j && !__atomic_compare_exchange_n(&cnts.jiffies, &now, j, TRUE, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
      break;
    }
  cnts.timer = (I64)((__int128)ns * SYS_TIMER_FREQ / 1000000000LL);
}

/* Which CPUs are halted in idle_wait(), for the timer's load samples. */
static volatile U8 cpu_halted[MP_PROCESSORS_NUM];

/* The timer interrupt: jiffies tick even while every CPU is busy.  Like
 * TempleOS's IRQ handler it also samples each CPU, counting the ticks
 * that find it idle: the window manager turns those into the CPU load. */
static void *timer_thread(void *arg) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  for (;;) {
    ts.tv_nsec += 1000000;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
    jiffies_update();
    kbd_tick();
    for (I64 i = 0; i < mp_cnt; i++) {
      CCPU *c = &cpu_structs[i];
      __atomic_add_fetch(&c->total_jiffies, 1, __ATOMIC_RELAXED);
      if (cpu_halted[i]) __atomic_add_fetch(&c->idle_pt_hits, 1, __ATOMIC_RELAXED);
    }
  }
  return NULL;
}

static void timer_start(void) {
  pthread_t th;
  if (pthread_create(&th, NULL, timer_thread, NULL)) Panic("can't start a thread");
  pthread_setname_np(th, "tosrun-timer");
}

#ifdef TOSRUN_RT
/* Without it jiffies move when a CPU has nothing to run, which does for
 * programs that don't look at them.  (Sleep() does it too.) */
void rt_timer(void) {
  static Bool runs;
  if (!runs) timer_start();
  runs = TRUE;
}
RT_INIT_HC(60, cnts) {
  rt_tsc();
  rt_timer();
}
#endif

/* Somebody else has the lock.  If nobody gives it back for two seconds,
 * whoever had it is gone, or a program has written over it: then it is
 * this one's.  The host may stop the thread that has it, or all of them
 * (^Z), for longer: so not much counts of the time between two looks. */
void spin_lock_wait(U8 *b, U8 m) {
  I64 waited = 0, last = 0;
  for (U32 n = 1; __atomic_load_n(b, __ATOMIC_RELAXED) & m || __atomic_fetch_or(b, m, __ATOMIC_ACQUIRE) & m; n++) {
    cpu_pause();
    if (n & 0xFFFF) continue;
    usleep(50);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const I64 now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    if (last) waited += MinI64(now - last, 20);
    last = now;
    if (waited > 2000) break;
  }
}

/* ------------------------------------------------------------ queues */

Bool TaskValidate(CTask *task) {
  if (!in_mem((U64)task, sizeof(CTask)) || task->addr != task ||
      task->task_signature != TASK_SIGNATURE_VAL)
    return FALSE;
  return TRUE;
}

/* Is it in the ring of its CPU's tasks, with others?  (Out of it, the
 * task still has the links that it had.) */
static Bool task_queued(CTask *task) {
  CTask *next = task->next_task, *last = task->last_task;
  return next != task && TaskValidate(next) && next->last_task == task && TaskValidate(last) && last->next_task == task;
}

/* A program can call these two for any task.  A ring that is broken, or
 * has a task twice, or another CPU's, is the end of everything. */
void TaskQueIns(CTask *task, CTask *pred) {
  if (!pred) pred = Fs;
  if (task == pred || !TaskValidate(task) || !TaskValidate(pred) || pred->gs != task->gs || task_queued(task)) return;
  CTask *last = pred->last_task;
  book_open();
  last->next_task = pred->last_task = task;
  task->last_task = last;
  task->next_task = pred;
  book_queued(task);
  book_close();
}

/* The book (mend.c) is open for this. */
static void task_unlink(CTask *task) {
  CTask *next = task->next_task, *last = task->last_task;
  last->next_task = next;
  next->last_task = last;
  book_unqueued(task);
}

void TaskQueRem(CTask *task) {
  if (!TaskValidate(task) || !task_queued(task) || task == task->gs->seth_task) return;
  book_open();
  task_unlink(task);
  book_close();
}

static CTask *child_head(CTask *t) {
  return (CTask *)((U8 *)&t->next_child_task - offsetof(CTask, next_sibling_task));
}

/* Children of a task can be on other CPUs: one lock for all sibling lists. */
U8 sibling_lock;

void TaskQueInsChild(CTask *task) {
  book_open();
  spin_lock_bit(&sibling_lock, 0);
  CTask *pred = task->parent_task->last_child_task;
  CTask *last = pred->last_sibling_task;
  last->next_sibling_task = pred->last_sibling_task = task;
  task->last_sibling_task = last;
  task->next_sibling_task = pred;
  book_child(task);
  spin_unlock_bit(&sibling_lock, 0);
  book_close();
}

/* ------------------------------------------------------------ creation */

/* C code needs more stack than HolyC: the compiler is recursive, and
 * libc likes its stack too.  Every task gets this much on top. */
#define C_STK_EXTRA 0x40000
#define C_STK_ALLOC (C_STK_EXTRA + (I64)sizeof(CTaskStk) + 4096)   /* and a page above it */
#define STK_BASE(s) ((U8 *)(s) + sizeof(CTaskStk))   /* CTaskStk.stk_base (a U0 member) */
#define DYING_JIFFIES (JIFFY_FREQ / 5)
/* Adam compiles all of Adam at boot: the compiler recurses deeply. */
#define ADAM_STK (16 << 20)

static CTaskStk *stk_init(CTaskStk *s) {
  s->next_stk = NULL;
  s->stk_ptr = 0;
  s->stk_size = MSize(s) - sizeof(CTaskStk);
  return s;
}

CTaskStk *TaskStkNew(I64 stk_size, CTask *task) {
  return stk_init(stk_alloc(stk_size + C_STK_EXTRA + sizeof(CTaskStk), task));
}

/* ------------------------------------------------------------ stack guards
 *
 * TempleOS's task stacks are plain MAlloc()s: deep recursion runs on over
 * whatever is below one, and takes the machine down with it.  Here a page
 * near the bottom of each task stack is not mapped, so running into it
 * faults first: on_fault() maps it back and the task gets a page fault,
 * the debugger or the 'Fault' exception as for any other fault, with the
 * stack below the guard to run them on.  The guard is made again once the
 * task's stack is well above it.
 *
 * A text that is too long for its buffer runs on the other way: over what
 * its own task has on the stack, and then into what is above it, mostly
 * the stack of another task.  So the page above the top isn't there
 * either; that one is never mapped back. */
#define STK_PAGE      4096
#define STK_GUARD_OFF 0x20000          /* the stack below the guard */
#define STK_REARM     0x10000          /* rsp this far above it: guard again */
#define STK_GUARDS_NUM 4096

typedef struct {
  U8 *page, *top;                      /* top: the stack's top */
  U8 *above;                           /* the page there, or NULL */
  CTask *owner;                        /* NULL: the stack waits for a new task */
  CTaskStk *stk;
  Bool std;                            /* a task's first one, of MEM_DFT_STK */
  volatile Bool down;                  /* mapped again after an overflow */
} StkGuard;
static StkGuard stk_guards[STK_GUARDS_NUM];
static I64 stk_guards_top;             /* those in use are below ... */
static I64 stk_guards_free;            /* ... and below this one there are no others */
static I64 stk_guards_lock;
static volatile I64 stk_guards_down;

/* A stack and its guard are work for the host: so some wait for the next tasks. */
#define STKS_KEPT 32
static StkGuard *kept_stks[STKS_KEPT];
static I64 kept_num;

static U8 *stk_guard_page(CTaskStk *s) {
  U64 g = ((U64)STK_BASE(s) + STK_GUARD_OFF + STK_PAGE - 1) & ~(U64)(STK_PAGE - 1);
  if (g + STK_PAGE + STK_REARM * 2 > (U64)STK_BASE(s) + s->stk_size) return NULL;
  return (U8 *)g;
}

/* ------------------------------------------------------------ lost stacks
 *
 * A wild jump or write can leave a task with a stack pointer that leads
 * nowhere, and nothing can run on that.  on_fault() then gives it a spare
 * stack: the fault is told and thrown from there, and goes on at the
 * task's nearest catch, on the task's own stack, which still is as it was. */
#define SPARE_STKS 4
#define SPARE_STK  (1 << 20)
static U8 *spare_stks;
static CTask *spare_users[SPARE_STKS];
static __thread U64 thread_sp, alt_stk;     /* a CPU's thread: where its stacks are */

/* crash_thread_init(): signal handlers run on the 64 KB at alt. */
void stks_thread_init(void *alt) {
  thread_sp = (U64)__builtin_frame_address(0);
  alt_stk = (U64)alt;
}

static void spare_stks_init(void) {
  spare_stks = pages_alloc(SPARE_STKS * SPARE_STK, SPARE_STKS * SPARE_STK, MEM_SYS);
  for (I64 i = 0; spare_stks && i < SPARE_STKS; i++) page_guard(spare_stks + i * SPARE_STK, TRUE);
}

/* The bottom of t's spare stack that a is on, or NULL. */
U8 *spare_stk_of(CTask *t, U64 a) {
  U64 i = (a - (U64)spare_stks) / SPARE_STK;
  return spare_stks && a >= (U64)spare_stks && i < SPARE_STKS && __atomic_load_n(&spare_users[i], __ATOMIC_ACQUIRE) == t
             ? spare_stks + i * SPARE_STK : NULL;
}

/* t faulted with rsp, which is on none of its stacks: the top of a spare
 * one for it.  0 if there is none left, or it is not t that faulted. */
static U64 spare_stk_get(CTask *t, U64 rsp) {
  if (!TaskValidate(t) || !t->stk || !spare_stks || rsp - alt_stk <= 1 << 16 || rsp - thread_sp + (8 << 20) < 9 << 20) return 0;
  for (I64 i = 0; i < SPARE_STKS; i++) {
    CTask *nobody = NULL;
    if (__atomic_compare_exchange_n(&spare_users[i], &nobody, t, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
      return (U64)spare_stks + (i + 1) * SPARE_STK;
  }
  return 0;
}

/* Is a on one of the task's stacks, with room bytes below it?
 * CallStkGrow() puts a new one in front of the others. */
Bool on_stk(CTask *t, U64 a, I64 room) {
  I64 n = 0;
  for (CTaskStk *s = t->stk; in_mem((U64)s, sizeof(CTaskStk)) && n < 1000; s = s->next_stk, n++)
    if (a >= (U64)STK_BASE(s) + room && a <= (U64)STK_BASE(s) + s->stk_size) return TRUE;
  U8 *b = spare_stk_of(t, a);
  return b && a >= (U64)b + STK_PAGE + room;
}

/* Which of the task's stacks has the address: 1 is the newest, but for a
 * spare one, 0.  -1: none. */
static I64 stk_num(CTask *t, U64 a) {
  I64 n = 1;
  for (CTaskStk *s = t->stk; in_mem((U64)s, sizeof(CTaskStk)) && n < 1000; s = s->next_stk, n++)
    if (a >= (U64)STK_BASE(s) && a <= (U64)STK_BASE(s) + s->stk_size) return n;
  return spare_stk_of(t, a) ? 0 : -1;
}

/* Was the function with that frame called after the one with the frame at
 * rbp?  FALSE too if nobody knows. */
Bool frame_later(CTask *t, U64 frame, U64 rbp) {
  const I64 f = stk_num(t, frame), r = stk_num(t, rbp);
  return f >= 0 && r >= 0 && (f == r ? frame < rbp : f < r);
}

/* Can the task's fault be handled on its stack at rsp? */
#define STK_FAULT_ROOM 0x8000
Bool task_stack_ok(CTask *t, U64 rsp) { return TaskValidate(t) && on_stk(t, rsp, STK_FAULT_ROOM); }

static void stk_set(CTask *t, CTaskStk *s) {
  book_open();
  t->stk = s;
  book_note(t);
  book_close();
}

/* The stacks that a throw has left.  It still ran on one of them when it
 * landed: they are freed when the task yields, or needs a new one.  What
 * finds no room in here goes with the task. */
#define LEFT_STKS 128
static struct { CTask *task; CTaskStk *stk; } left_stks[LEFT_STKS];
static volatile I64 left_num;
static I64 left_lock;

static void left_add(CTaskStk *s, CTaskStk *end) {
  spin_lock_bit(&left_lock, 0);
  for (; s != end && left_num < LEFT_STKS; s = s->next_stk) {
    left_stks[left_num].task = Fs;
    left_stks[left_num++].stk = s;
  }
  spin_unlock_bit(&left_lock, 0);
}

/* One of the task's that it isn't on; that one is off the list then. */
static CTaskStk *left_take(CTask *t, Bool gone) {
  const U64 here = (U64)__builtin_frame_address(0);
  CTaskStk *s = NULL;
  spin_lock_bit(&left_lock, 0);
  for (I64 i = 0; i < left_num && !s; i++)
    if (left_stks[i].task == t && (gone || here - (U64)STK_BASE(left_stks[i].stk) > (U64)left_stks[i].stk->stk_size)) {
      s = left_stks[i].stk;
      left_stks[i] = left_stks[--left_num];
    }
  spin_unlock_bit(&left_lock, 0);
  return s;
}

static void stk_unguard(CTaskStk *s);
static void left_free(void) {
  for (CTaskStk *s; (s = left_take(Fs, FALSE));) {
    stk_unguard(s);
    Free(s);
  }
}

/* except.c: a throw is about to land in the frame at rbp.  The stacks
 * below are done with. */
void stks_unwound(U64 rbp) {
  for (I64 i = 0; i < SPARE_STKS; i++)
    if (__atomic_load_n(&spare_users[i], __ATOMIC_RELAXED) == Fs && spare_stk_of(Fs, rbp) != spare_stks + i * SPARE_STK)
      __atomic_store_n(&spare_users[i], NULL, __ATOMIC_RELEASE);
  I64 n = 0;                       /* what is in a stack can have been written over */
  for (CTaskStk *s = Fs->stk; in_mem((U64)s, sizeof(CTaskStk)) && n < 1000; s = s->next_stk, n++)
    if (rbp >= (U64)STK_BASE(s) && rbp <= (U64)STK_BASE(s) + s->stk_size) {
      if (s != Fs->stk) {
        left_add(Fs->stk, s);
        stk_set(Fs, s);
      }
      break;
    }
}

static void stks_task_gone(CTask *task) {
  for (I64 i = 0; i < SPARE_STKS; i++)
    if (__atomic_load_n(&spare_users[i], __ATOMIC_RELAXED) == task) __atomic_store_n(&spare_users[i], NULL, __ATOMIC_RELEASE);
  while (left_num && left_take(task, TRUE))
    ;
}

/* The lowest address the stack can use before its guard, or, while that
 * is open after an overflow, before its real bottom. */
static U8 *stk_usable_base(CTaskStk *s) {
  U8 *g = stk_guard_page(s);
  if (!g) return STK_BASE(s);
  if (__atomic_load_n(&stk_guards_down, __ATOMIC_RELAXED))
    for (I64 i = 0; i < stk_guards_top; i++)
      if (__atomic_load_n(&stk_guards[i].page, __ATOMIC_ACQUIRE) == g) {
        if (stk_guards[i].down) return STK_BASE(s);
        break;
      }
  return g + STK_PAGE;
}

/* The bottom of what was asked for: what UnusedStk() counts down to.
 * Programs that watch their stack print and throw when 0x200 bytes are
 * left (::/Demo/WebLogDemo/WebLogRep.HC), and CallStkGrow() makes a new
 * stack then: the C code that does so has C_STK_EXTRA for it. */
U8 *stk_holyc_base(CTaskStk *s) { return STK_BASE(s) + C_STK_EXTRA; }

/* One that has been kept, or NULL. */
static CTaskStk *stk_kept(CTask *task) {
  StkGuard *e = NULL;
  if (!kept_num || sys_heap_init_flag) return NULL;
  spin_lock_bit(&stk_guards_lock, 0);
  if (kept_num && block_join(kept_stks[kept_num - 1]->stk, MEM_DFT_STK + C_STK_ALLOC, task->data_heap)) {
    e = kept_stks[--kept_num];
    e->owner = task;
  }
  spin_unlock_bit(&stk_guards_lock, 0);
  if (!e) return NULL;
  stk_init(e->stk)->stk_size = e->top - STK_BASE(e->stk);
  return e->stk;
}

static CTaskStk *stk_new_guarded(I64 stk_size, CTask *task) {
  CTaskStk *s = stk_init(stk_alloc(stk_size + C_STK_ALLOC, task));
  U8 *g = stk_guard_page(s);
  if (!g) return s;                    /* a small one.  Else it has its pages to itself. */
  U8 *above = (U8 *)(((U64)s + MSize(s) - 1) & ~(U64)(STK_PAGE - 1));
  spin_lock_bit(&stk_guards_lock, 0);
  I64 i = stk_guards_free;
  while (i < STK_GUARDS_NUM && stk_guards[i].page) i++;
  stk_guards_free = i;
  if (i < STK_GUARDS_NUM && page_guard(g, TRUE)) {
    StkGuard *e = &stk_guards[i];
    e->above = page_guard(above, TRUE) ? above : NULL;
    if (e->above) s->stk_size = above - STK_BASE(s);
    e->top = STK_BASE(s) + s->stk_size;
    e->owner = task;
    e->stk = s;
    e->std = FALSE;
    e->down = FALSE;
    __atomic_store_n(&e->page, g, __ATOMIC_RELEASE);
    if (i >= stk_guards_top) __atomic_store_n(&stk_guards_top, i + 1, __ATOMIC_RELEASE);
  }
  spin_unlock_bit(&stk_guards_lock, 0);
  return s;
}

/* The stack that a task starts on. */
static CTaskStk *stk_first(I64 stk_size, CTask *task) {
  CTaskStk *s = stk_size == MEM_DFT_STK ? stk_kept(task) : NULL;
  if (s) return s;
  s = stk_new_guarded(stk_size, task);
  if (stk_size != MEM_DFT_STK) return s;
  spin_lock_bit(&stk_guards_lock, 0);
  for (I64 i = 0; i < stk_guards_top; i++)
    if (stk_guards[i].stk == s && stk_guards[i].page) stk_guards[i].std = TRUE;
  spin_unlock_bit(&stk_guards_lock, 0);
  return s;
}

static void guard_drop(StkGuard *e) {          /* under stk_guards_lock */
  if (e->down)
    __atomic_sub_fetch(&stk_guards_down, 1, __ATOMIC_RELAXED);
  else
    page_guard(e->page, FALSE);
  if (e->above) page_guard(e->above, FALSE);
  e->owner = NULL;
  __atomic_store_n(&e->page, NULL, __ATOMIC_RELEASE);
  stk_guards_free = MinI64(stk_guards_free, e - stk_guards);
  while (stk_guards_top && !stk_guards[stk_guards_top - 1].page) stk_guards_top--;
}

/* Before a guarded stack is freed. */
static void stk_unguard(CTaskStk *s) {
  U8 *g = stk_guard_page(s);
  if (!g) return;
  spin_lock_bit(&stk_guards_lock, 0);
  for (I64 i = 0; i < stk_guards_top; i++)
    if (stk_guards[i].page == g) {
      guard_drop(&stk_guards[i]);
      break;
    }
  spin_unlock_bit(&stk_guards_lock, 0);
}

/* Before a task's memory goes back: all of its guards. */
static void task_unguard(CTask *task) {
  spin_lock_bit(&stk_guards_lock, 0);
  for (I64 i = 0; i < stk_guards_top; i++) {
    StkGuard *e = &stk_guards[i];
    if (!e->page || e->owner != task) continue;
    if (e->std && !e->down && kept_num < STKS_KEPT && block_leave(e->stk)) {
      e->owner = NULL;
      kept_stks[kept_num++] = e;
    } else
      guard_drop(e);
  }
  spin_unlock_bit(&stk_guards_lock, 0);
}

/* There is no memory: what waits for new tasks goes.  FALSE: nothing does. */
static Bool kept_drop(void) {
  spin_lock_bit(&stk_guards_lock, 0);
  const Bool some = kept_num > 0;
  while (kept_num) {
    StkGuard *e = kept_stks[--kept_num];
    CTaskStk *s = e->stk;
    guard_drop(e);
    block_drop(s);
  }
  spin_unlock_bit(&stk_guards_lock, 0);
  return some;
}

/* on_fault(): a fault at addr.  If it is in a guard, a stack ran into it:
 * the page is mapped again and the answer is TRUE.  (A signal handler: no
 * lock.  A task's own guards change only on its CPU, or once it is gone.) */
Bool stk_guard_hit(U64 addr) {
  for (I64 i = 0, top = __atomic_load_n(&stk_guards_top, __ATOMIC_ACQUIRE); i < top; i++) {
    U8 *g = __atomic_load_n(&stk_guards[i].page, __ATOMIC_ACQUIRE);
    if (g && addr - (U64)g < STK_PAGE && !stk_guards[i].down) {
      if (!page_guard(g, FALSE)) return FALSE;
      stk_guards[i].down = TRUE;
      __atomic_add_fetch(&stk_guards_down, 1, __ATOMIC_RELAXED);
      return TRUE;
    }
  }
  return FALSE;
}

/* Are the n bytes at a there, on the stack of code that priv.c does an
 * instruction for?  If not it is a fault, and not one in the handler. */
Bool stk_there(U64 a, I64 n) { return !stk_guard_hit(a) && !stk_guard_hit(a + n - 1) && in_mem(a, n); }

/* The same for what comes often: is it above the guard of a stack of t? */
Bool stk_in_use(CTask *t, U64 rsp) { return TaskValidate(t) && !(rsp & 7) && on_stk(t, rsp, STK_GUARD_OFF + 2 * STK_PAGE); }

/* t faulted at rsp: where it goes on, with its report.  That needs some
 * stack, and if the guard is near it is opened now.  0: nowhere. */
U64 fault_stk(CTask *t, U64 rsp) {
  Bool ok = task_stack_ok(t, rsp);
  for (I64 i = 0; ok && i <= STK_FAULT_ROOM; i += STK_PAGE) ok = !page_guarded(rsp - 1 - i) || stk_guard_hit(rsp - 1 - i);
  return ok ? rsp : spare_stk_get(t, rsp);
}

/* t is about to run: make its open guards again, where it is far above. */
static void stk_rearm(CTask *t) {
  spin_lock_bit(&stk_guards_lock, 0);
  for (I64 i = 0; i < stk_guards_top; i++) {
    StkGuard *e = &stk_guards[i];
    if (e->page && e->down && e->owner == t && (U64)t->rsp > (U64)e->page + STK_PAGE + STK_REARM &&
        (U64)t->rsp <= (U64)e->top && page_guard(e->page, TRUE)) {
      e->down = FALSE;
      __atomic_sub_fetch(&stk_guards_down, 1, __ATOMIC_RELAXED);
    }
  }
  spin_unlock_bit(&stk_guards_lock, 0);
}

/* ------------------------------------------------------------ CallStkGrow
 *
 * argpop I64 CallStkGrow(I64 stk_size_threshold,I64 stk_size,
 *                        I64 (*fp_addr)(...),...)   (Kernel/KTask.HC)
 * Calls fp_addr with the remaining arguments; first, if less than the
 * threshold of stack is left, it moves to a new stack of stk_size.  With
 * enough stack it is a plain tail call, so it costs no frame, and deep
 * recursion through it stays cheap.  It takes a variable number of
 * arguments and pops them all, so it is assembly: on entry
 * [rsp]=return [rsp+8]=threshold [+16]=stk_size [+24]=fp [+32]=argc
 * [+40...]=the arguments. */
I64 UnusedStk(CTask *task);

__attribute__((used)) static I64 csg_enough(I64 threshold) { return UnusedStk(NULL) >= threshold; }

/* A new stack in front of the task's, with the arguments on top of it.
 * It is twice the size asked for: callers size it by TempleOS frames
 * (::/Demo/StkGrow.HC even counts 16 bytes a call where TempleOS itself
 * uses 24), and on bare TempleOS running past the end mostly goes
 * unnoticed, while here the heap is right below.  Pages that are never
 * touched cost nothing. */
__attribute__((used)) static U64 *csg_new_stk(I64 stk_size, I64 *argv, I64 argc) {
  CTask *t = Fs;
  if (left_num) left_free();
  CTaskStk *old = t->stk, *ns = stk_new_guarded(stk_size * 2, t);
  ns->next_stk = old;
  old->stk_ptr = (I64)__builtin_frame_address(0);
  U64 *top = (U64 *)(((U64)STK_BASE(ns) + ns->stk_size) & ~15ULL);
  for (I64 i = argc - 1; i >= 0; i--) *--top = argv[i];
  stk_set(t, ns);
  return top;
}

__attribute__((used)) static void csg_free_stk(void) {
  CTask *t = Fs;
  CTaskStk *ns = t->stk;
  stk_set(t, ns->next_stk);
  stk_unguard(ns);
  Free(ns);
}

__asm__(".pushsection .text\n"
        ".globl tosrun_call_stk_grow\n"
        ".type tosrun_call_stk_grow,@function\n"
        "tosrun_call_stk_grow:\n"
        " push %rbp\n mov %rsp,%rbp\n"
        " push %rsi\n push %rdi\n push %r10\n push %r11\n"   /* HolyC callers keep these */
        " sub $16,%rsp\n and $-16,%rsp\n"                      /* -40(%rbp): the result */
        " mov 16(%rbp),%rdi\n call csg_enough\n"
        " test %rax,%rax\n jz 1f\n"
        /* Enough stack: become a call of fp with the arguments. */
        " lea -32(%rbp),%rsp\n pop %r11\n pop %r10\n pop %rdi\n pop %rsi\n pop %rbp\n"
        " pop %rax\n add $16,%rsp\n pop %rbx\n add $8,%rsp\n push %rax\n jmp *%rbx\n"
        "1:\n"
        " mov 24(%rbp),%rdi\n lea 48(%rbp),%rsi\n mov 40(%rbp),%rdx\n call csg_new_stk\n"
        " mov -8(%rbp),%rsi\n mov -16(%rbp),%rdi\n mov -24(%rbp),%r10\n mov -32(%rbp),%r11\n"
        " mov %rax,%rsp\n call *32(%rbp)\n"                    /* fp pops its arguments */
        " mov %rax,-40(%rbp)\n lea -48(%rbp),%rsp\n and $-16,%rsp\n call csg_free_stk\n"
        " mov -40(%rbp),%rax\n mov 40(%rbp),%rcx\n"
        " lea -32(%rbp),%rsp\n pop %r11\n pop %r10\n pop %rdi\n pop %rsi\n pop %rbp\n"
        " pop %rdx\n lea 32(%rsp,%rcx,8),%rsp\n jmp *%rdx\n"   /* pop all the arguments */
        ".size tosrun_call_stk_grow,.-tosrun_call_stk_grow\n"
        ".popsection\n");

/* C code that calls itself for each level of what it is given, as the
 * compiler does, asks where it is getting deep: below this address.  0:
 * this is not the task's stack. */
#define STK_LEFT 0x18000
U64 stk_deep(void) {
  CTaskStk *s = Fs ? Fs->stk : NULL;
  const U64 here = (U64)__builtin_frame_address(0);
  if (!s || here < (U64)STK_BASE(s) || here > (U64)STK_BASE(s) + s->stk_size) return 0;
  return (U64)stk_usable_base(s) + STK_LEFT;
}

/* fn(a[0],...a[5]) on a new stack, twice as large as the last; *_deep is
 * for that one while it runs. */
I64 stk_go_on(void *fn, const I64 *a, U64 *_deep) {
  const U64 deep = *_deep;
  I64 r;
  U64 *top = csg_new_stk(MaxI64(Fs->stk->stk_size, 1 << 20), NULL, 0);
  *_deep = (U64)stk_usable_base(Fs->stk) + STK_LEFT;
  __asm__ volatile("mov %%rsp,%%rbx\n mov %2,%%rsp\n"
                   " mov (%1),%%rdi\n mov 8(%1),%%rsi\n mov 16(%1),%%rdx\n mov 24(%1),%%rcx\n mov 32(%1),%%r8\n mov 40(%1),%%r9\n"
                   " call *%3\n mov %%rbx,%%rsp"
                   : "=&a"(r) : "r"(a), "r"(top), "r"(fn)
                   : "rbx", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "memory", "cc",
                     "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7",
                     "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
  *_deep = deep;
  csg_free_stk();
  return r;
}

void Seed(I64 seed, CTask *task);
U8 DrvTextAttrGet(U8 drv_let);

static void task_init(CTask *task, I64 stk_size) {
  task->addr = task->next_task = task->last_task = task->next_input_filter_task =
      task->last_input_filter_task = task;
  task->task_num = __atomic_fetch_add(&sys_num_spawned_tasks, 1, __ATOMIC_RELAXED);
  task->rflags = RFLAGG_NORMAL;
  task->win_inhibit = WIG_TASK_DFT;
  task->next_child_task = task->last_child_task = child_head(task);
  JobCtrlInit(&task->srv_ctrl);
  QueInit(&task->next_cc);
  QueInit(&task->next_except);
  QueInit(&task->next_ctrl);
  QueInit(&task->next_ode);
  task->fpu_mmx = CAllocAligned(sizeof(CFPU), 0x10, task, 0);
  task->hash_table = HashTableNew(TASK_HASH, task);
  if (stk_size >= 0) {
    if (!stk_size) stk_size = MEM_DFT_STK;
    task->stk = stk_first(stk_size, task);
    task->rsp = ((I64)STK_BASE(task->stk) + task->stk->stk_size) & ~15;
  } else
    task->stk = CAlloc(sizeof(CTaskStk), task);   /* runs on a host thread's stack */
  task->text_attr = WHITE << 4 | BLUE;
  task->border_src = BDS_CONST;
  task->border_attr = DrvTextAttrGet(':');
  task->title_src = TTS_CONST;
  task->win_left = 1;
  task->win_right = RAW_COLS - 2;
  task->win_top = 13;
  task->win_bottom = RAW_ROWS - 2;
  if (blkdev.home_dir) {
    task->cur_dv = blkdev.let_to_drv[*blkdev.home_dir - 'A'];
    task->cur_dir = StrNew(blkdev.home_dir + 2, task);
  } else
    task->cur_dir = StrNew((U8 *)"/Home", task);
  Seed(0, task);
}

/* The stack a new task starts on: what task_switch() pops, then
 * task_entry_tramp as the return address. */
static void task_stk_setup(CTask *task, void *fp, U8 *data) {
  I64 *sp = (I64 *)task->rsp;
  *--sp = 0;                          /* keeps the frame 16-aligned */
  *--sp = (I64)task_entry_tramp;      /* ret */
  *--sp = 0;                          /* rbp */
  *--sp = 0;                          /* rbx */
  *--sp = (I64)data;                  /* r12 */
  *--sp = (I64)fp;                    /* r13 */
  *--sp = 0;                          /* r14 */
  *--sp = 0;                          /* r15 */
  *--sp = 0;                          /* rsi */
  *--sp = 0;                          /* rdi */
  *--sp = 0;                          /* r10 */
  *--sp = 0;                          /* r11 */
  *--sp = 0x037F00001F80LL;           /* fcw:mxcsr */
  task->rsp = (I64)sp;
}

static void dying_hurry(void);
void TaskDel(CTask *task);

static void task_init_or_del(CTask *task, I64 stk_size) {
  KTRY {
    task_init(task, stk_size);
  } KCATCH {                       /* no memory */
    TaskDel(task);
    rethrow();
  } KEND
}

/* As in TempleOS: one for code, and one for data, which can be the same. */
static void heaps_new(CTask *task, int what) {
  KTRY {
    task->code_heap = heap_new(task, what | MEM_CODE);
    task->data_heap = mem_data.base ? heap_new(task, what) : task->code_heap;
  } KCATCH {                       /* no memory */
    heap_del(task->code_heap);
    Free(task);
    rethrow();
  } KEND
}

/* Before there is anything of the new task: no memory there is a fault.
 * One that is a task no more has no children: then it is as with NULL. */
static CTask *parent_of(CTask *parent) {
  if (!parent) return NULL;
  (void)*(volatile U32 *)&parent->task_signature;
  return TaskValidate(parent) ? parent : NULL;
}

static CTask *task_new(void *fp_start_addr, U8 *data, U8 *task_name, CTask *parent, I64 stk_size, I64 flags) {
  dying_hurry();
  parent = parent_of(parent);
  CTask *task = CAlloc(sizeof(CTask), (CTask *)adam_task->code_heap);
  task->task_signature = TASK_SIGNATURE_VAL;
  if (!task_name) task_name = (U8 *)"Unnamed Task";
  if (!parent) parent = Gs->seth_task;
  task->parent_task = parent;
  task->gs = Gs;
  /* These are the system; the rest, terminals too, is programs. */
  const Bool sys = !strncmp((char *)task_name, "Seth Task", 9) || !strcmp((char *)task_name, "Window Mgr");
  heaps_new(task, sys ? MEM_SYS : 0);
  heap_set_start(task->code_heap, fp_start_addr);
  task_init_or_del(task, stk_size);
  task->rip = (I64)fp_start_addr;
  task_stk_setup(task, fp_start_addr, data);         /* NULL: it faults, and that's that */
  task->hash_table->next = parent->hash_table;
  strncpy((char *)task->task_name, (char *)task_name, TASK_NAME_LEN - 1);
  task->task_name[TASK_NAME_LEN - 1] = 0;
  StrCpy(task->task_title, task->task_name);
  task->title_src = TTS_TASK_NAME;
  book_open();
  const Bool booked = book_new(task, sys || !strcmp((char *)task_name, "Idle Task"));
  book_close();
  if (!booked) {
    TaskDel(task);
    throw_(CH8("OutMem"));
  }
  if (Bt(&flags, JOBf_ADD_TO_QUE)) {
    TaskQueInsChild(task);
    TaskQueIns(task, NULL);
  }
  return task;
}

CTask *SpawnQue(void *fp_addr, U8 *data, U8 *task_name, I64 target_cpu, CTask *parent, I64 stk_size,
                I64 flags);

/* fp_start_addr is a HolyC function (see c2hc()). */
CTask *Spawn(void *fp_start_addr, U8 *data, U8 *task_name, I64 target_cpu, CTask *parent, I64 stk_size,
             I64 flags) {
  if (target_cpu >= 0 && target_cpu != CPU_NUM)
    return SpawnQue(fp_start_addr, data, task_name, target_cpu, parent_of(parent), stk_size, flags);
  return task_new(fp_start_addr, data, task_name, parent, stk_size < 0 ? 0 : stk_size, flags);
}

CTask *SpawnQue(void *fp_addr, U8 *data, U8 *task_name, I64 target_cpu, CTask *parent, I64 stk_size,
                I64 flags) {
  CJob *tmpc = JobQue(fp_addr, data, target_cpu, flags, JOBT_SPAWN_TASK, task_name, (I64)parent, stk_size);
  while (!Bt(&tmpc->flags, JOBf_DONE)) {
    LBts(&Fs->task_flags, TASKf_IDLE);
    Yield();
  }
  LBtr(&Fs->task_flags, TASKf_IDLE);
  CTask *res = tmpc->spawned_task;
  CJobCtrl *ctrl = tmpc->ctrl;
  task_lock(&ctrl->flags, JOBCf_LOCKED);
  QueRem(tmpc);
  spin_unlock_bit(&ctrl->flags, JOBCf_LOCKED);
  JobDel(tmpc);
  return res;
}

static __thread CTask *left;        /* the task that this CPU switched from */

/* First C code of a new task (from task_entry_tramp). */
void task_entry_c(U8 *data, void *fp) {
  book_rsp(left);
  Fs->rip = 0;
  KTRY {
    hc_call1(fp, (I64)data);
  } KCATCH {
    except_report();
  } KEND
  Exit();
}

/* ------------------------------------------------------------ scheduler */

/* Work is queued for a task that waits for messages: in its own queue
 * or, for a pop-up, which reads its parent's messages, in the parent's.
 * A task that finds its queue empty and then sets TASKf_AWAITING_MSG
 * (SrvTaskCont(), GetMsg()) misses a job or message that another CPU
 * queues in between: TempleOS has the same window, but there nothing
 * can stop a CPU inside it; a host thread can be stopped anywhere. */
static Bool work_waiting(CTask *t) {
  for (int i = 0; i < 8 && t; i++) {
    if (__atomic_load_n(&t->srv_ctrl.next_waiting, __ATOMIC_ACQUIRE) != (CJob *)&t->srv_ctrl.next_waiting)
      return TRUE;
    CTask *p = t->parent_task;
    if (!p || p->popup_task != t) break;
    t = p;
  }
  return FALSE;
}

/* Waits for messages, with work waiting: as TaskRstAwaitingMsg() does. */
static Bool missed_wake(CTask *t) {
  if ((t->task_flags & (1 << TASKf_AWAITING_MSG | 1 << TASKf_SUSPENDED | 1 << TASKf_KILL_TASK)) !=
          1 << TASKf_AWAITING_MSG ||
      !work_waiting(t))
    return FALSE;
  LBtr(&t->task_flags, TASKf_AWAITING_MSG);
  return TRUE;
}

static Bool task_ready(CTask *t) {
  missed_wake(t);
  return !(t->task_flags & (1 << TASKf_AWAITING_MSG | 1 << TASKf_SUSPENDED | 1 << TASKf_KILL_TASK)) &&
         t->wake_jiffy <= cnts.jiffies;
}

/* The next one in the ring of this CPU. */
static CTask *next_of(CTask *t) {
  CTask *n = t->next_task;
  if (TaskValidate(n) && n->gs == Gs && n->last_task == t) return n;
  tasks_mend();
  return Gs->seth_task;
}

/* Like HLT: sleep until a task on this CPU can wake, or another CPU or
 * the input thread pokes us. */
static void idle_wait(void) {
  I64 n = CPU_NUM;
  I32 seq = __atomic_load_n(&wake_seq[n], __ATOMIC_SEQ_CST);
  jiffies_update();
  I64 now = cnts.jiffies, wake = now + 50;
  CTask *t = Gs->seth_task;
  do {
    if (Bt(&t->task_flags, TASKf_KILL_TASK) || missed_wake(t)) return;
    if (!(t->task_flags & (1 << TASKf_AWAITING_MSG | 1 << TASKf_SUSPENDED)) && t->wake_jiffy < wake)
      wake = t->wake_jiffy;
    t = next_of(t);
  } while (t != Gs->seth_task);
  if (wake <= now || irq_ipi_pending(n)) return;
  if (!n) {
    host_irq_poll();
    if (host_irq_pending()) return;
  }
  struct timespec ts = {(wake - now) / 1000, (wake - now) % 1000 * 1000000L};
  cpu_halted[n] = 1;
  futex(&wake_seq[n], FUTEX_WAIT_PRIVATE, seq, &ts);
  cpu_halted[n] = 0;
  jiffies_update();
}

static void resume_hooks(void) {
  /* A redirection set while we were away (Break, task_end_cb).  In the
   * debugger rip is the faulting instruction, for show (kdbg.c). */
  I64 r = running->rip;
  if (r && !hw_faulting(running)) {
    running->rip = 0;
    hc_call0((void *)r);
  }
}

/* The task each CPU runs, for irq.c's watcher. */
CTask *volatile tosrun_cpu_task[MP_PROCESSORS_NUM];

CTask *task_running(void) { return running; }

static void switch_to(CTask *t, I64 rsp) {
  LBts(&Gs->cpu_flags, CPUf_RAN_A_TASK);
  Gs->swap_cnter++;
  t->swap_cnter++;
  cur_task = t;
  tosrun_cpu_task[CPU_NUM] = t;
  if (t == running) {
    resume_hooks();
    return;
  }
  CTask *self = running;
  running = t;
  if (self->bpt_lst) bpts_live(self, FALSE);
  if (stk_guards_down) stk_rearm(t);
  left = self;
  task_switch(&self->rsp, rsp);
  /* Back on self's stack.  What is in the registers comes from there, and
   * a program may have written over it: running is right. */
  self = running;
  book_rsp(left);
  cur_task = self;
  tosrun_cpu_task[CPU_NUM] = self;
  if (self->bpt_lst && !Bt(&self->task_flags, TASKf_DISABLE_BPTS)) bpts_live(self, TRUE);
  resume_hooks();
}

void TaskFocusNext(void) {
  CTask *task, *_task = sys_focus_task;
  sys_focus_task = NULL;
  if (!_task) _task = adam_task;
  task = _task->next_task;
  do {
    if (!Bt(&task->win_inhibit, WIf_SELF_FOCUS)) {
      sys_focus_task = task;
      if (sys_extern_table[EXT_WIN_TO_TOP]) hc_call2((void *)sys_extern_table[EXT_WIN_TO_TOP], (I64)task, TRUE);
      return;
    }
    task = task->next_task;
  } while (task != _task);
}

I64 TaskEnd(void);

/* When a task last got a <CTRL-ALT-c>: one that catches that goes on. */
static CTask *broken;
static F64 broken_at;
F64 break_time(CTask *t) { return t == broken ? broken_at : 0; }

static void break_task(CTask *f) {
  broken = f;
  broken_at = tS();
  if (LBtr(&f->task_flags, TASKf_BREAK_LOCKED)) {
    LBts(&f->task_flags, TASKf_PENDING_BREAK);
    return;
  }
  f->rip = (I64)C2HC(Break, "", 'v');
  if (!Bt(&f->task_flags, TASKf_BREAK_TO_SHIFT_ESC)) f->wake_jiffy = 0;
  TaskRstAwaitingMsg(f);           /* TempleOS: not for <SHIFT-ESC>; but there GetMsg() doesn't sleep */
}

/* The window manager goes through the controls of every window in each
 * frame.  They are in the program's memory: a broken list, or a function
 * of a control that throws, would keep it from all the rest. */
static CTask *volatile ctrls_task;     /* whose it is at */

static Bool ctrls_ok(CTask *t) {
  CCtrl *head = (CCtrl *)&t->next_ctrl, *last = head;
  I64 n = 0;
  for (CCtrl *c = t->next_ctrl; c != head; last = c, c = c->next) {
    if (!in_mem((U64)c, sizeof(CCtrl)) || c->last != last || ++n > 10000) return FALSE;
    const U64 fun[] = {(U64)c->draw_it, (U64)c->update_derived_vals, (U64)c->inside_ctrl,
                       (U64)c->left_click, (U64)c->right_click, (U64)c->wheel_chg};
    for (int i = 0; i < 6; i++)
      if (fun[i] && !is_hc_code(fun[i])) return FALSE;
  }
  return TRUE;
}

static void ctrls_drop(CTask *t) {
  if (!TaskValidate(t)) return;
  QueInit(&t->next_ctrl);
  host_log("tosrun: %s: the controls of its window don't work: it has none any more", t->task_name);
}

/* The task that the window manager is at, or NULL. */
CTask *winmgr_at(void) {
  CTask *t = ctrls_task ? ctrls_task : sys_task_being_scrn_updated;
  return t && TaskValidate(t) ? t : NULL;
}

/* The window manager threw.  It goes through the controls of the window with
 * the focus for the mouse, too. */
I64 winmgr_throws;                     /* how often it did: its catch waits for 3 seconds */

void ctrls_threw(void) {
  CTask *t = ctrls_task, *f = sys_focus_task;
  ctrls_task = NULL;
  winmgr_throws++;
  if (t) ctrls_drop(t);
  else if (f && TaskValidate(f) && !ctrls_ok(f)) ctrls_drop(f);
}

/* A key for the task with the focus, while another one has kept the CPU to
 * itself for a while (irq.c): so nothing would come of it, and everything
 * stands still.  TempleOS hangs; here the key is for that task.  Is there
 * one? */
static Bool hog_key(I64 key) {
  if (!irq_hog()) return FALSE;
  if (Fs == sys_focus_task || hw_faulting(Fs)) return FALSE;
  if (Fs == sys_winmgr_task) {     /* in what a program draws its window with */
    CTask *u = ctrls_task ? ctrls_task : sys_task_being_scrn_updated;
    if (!TaskValidate(u)) return FALSE;
    if (ctrls_task) ctrls_threw();
    else u->draw_it = NULL;
    break_task(u);
    Fs->rip = (I64)C2HC(Break, "", 'v');       /* its own catch goes on with the next window */
  } else if (Fs == adam_task || Fs == Gs->seth_task || key == CTRL_ALT_C)
    break_task(Fs);
  else
    LBts(&Fs->task_flags, TASKf_KILL_TASK);
  return TRUE;
}

/* Ctrl-Alt keys the keyboard handler flagged (HANDLE_SYSF_KEY_EVENT,
 * only on CPU 0).  Returns the task to continue the scan from. */
CTask *sysf_key_event(CTask *t) {
  tasks_mend();                    /* what follows goes through the tasks */
  if (LBtr(&sys_ctrl_alt_flags, CTRL_ALT_DEL)) reboot(TRUE);
  if (LBtr(&sys_ctrl_alt_flags, CTRL_ALT_TAB)) {
    TaskFocusNext();
    return t;
  }
  if (LBtr(&sys_ctrl_alt_flags, CTRL_ALT_X)) {
    if (hog_key(CTRL_ALT_X)) return t;
    CTask *f = sys_focus_task;
    TaskFocusNext();
    if (!f) return Gs->seth_task;
    if (!Bt(&f->win_inhibit, WIf_SELF_FOCUS) && f != adam_task) {
      LBts(&f->task_flags, TASKf_KILL_TASK);
      core_wake(f->gs);
    }
    return t;
  }
  if (LBtr(&sys_ctrl_alt_flags, CTRL_ALT_C)) {
    if (hog_key(CTRL_ALT_C)) return t;
    CTask *f = sys_focus_task;
    if (!f) return Gs->seth_task;
    if (!Bt(&f->win_inhibit, WIf_SELF_FOCUS)) break_task(f);
    return t;
  }
  return t;
}

#ifdef TOSRUN_RT
static CTask *(*key_event)(CTask *t);        /* only with a window are there such keys */
RT_INIT(60, rt_gfx) { key_event = sysf_key_event; }
#define sysf_key_event(t) (key_event ? key_event(t) : (t))
#endif

/* The tasks that have ended on each CPU: their memory goes a while later.
 * TempleOS has them in CCPU.next_dying, by links in their CTasks, which a
 * program that doesn't know that the task has ended goes on writing to.
 * It looks at them only when the window manager draws, on CPU 0, or when
 * the CPU gets a job: here the scheduler does it. */
typedef struct Dying {
  struct Dying *next;
  CTask *task;
  CHeapCtrl *code_heap, *data_heap;
  I64 wake_jiffy;
} Dying;
typedef struct DyingLst { Dying *first, *last; } DyingLst;
static DyingLst dying[MP_PROCESSORS_NUM];      /* in the order of their time */
static DyingLst in_use[MP_PROCESSORS_NUM];     /* and those that something in the system still leads to */

static void dying_put(DyingLst *l, Dying *d, I64 jiffies) {
  d->next = NULL;
  d->wake_jiffy = cnts.jiffies + jiffies;
  if (l->first) l->last->next = d;
  else l->first = d;
  l->last = d;
}

static void dying_add(CTask *task) {
  RT_NEED(mem_hurry);
  Dying *d = malloc(sizeof *d);
  if (!d) return;
  *d = (Dying){.task = task, .code_heap = task->code_heap, .data_heap = task->data_heap};
  dying_put(&dying[CPU_NUM], d, DYING_JIFFIES);
}

/* When somebody finds no memory it has to go sooner: one frame must be enough then. */
#define DYING_HURRY (DYING_JIFFIES - JIFFY_FREQ / 50)
static volatile I64 hurry_till;
static I64 dying_ahead(void) { return cnts.jiffies < hurry_till ? DYING_HURRY : 0; }

/* For the scheduler: is it time? */
static Bool dying_due(void) {
  const Dying *d = dying[CPU_NUM].first, *u = in_use[CPU_NUM].first;
  return (d && d->wake_jiffy - dying_ahead() < cnts.jiffies) || (u && u->wake_jiffy < cnts.jiffies);
}

static I64 dying_reap(I64 ahead);

#ifdef TOSRUN_RT
static CTask *end_other(CTask *t) {
  cur_task = t;                    /* TaskEnd() works on Fs */
  t = (CTask *)TaskEnd();
  cur_task = running;
  return t;
}
#define dying_clear() ((void)dying_reap(dying_ahead()))
#else
__thread CTask *task_ending;       /* TaskEnd() is at it */

/* The scheduler does something for another task, while the running one
 * waits for its turn.  When something in the other one is so broken that
 * this faults, that is not for the running one to know: what it has
 * caught itself stays as it was.  FALSE: it threw. */
static Bool for_other(void (*fn)(void *arg), void *arg) {
  CTask *self = running;
  struct { I64 rbp, ch, callers[TASK_EXCEPT_CALLERS]; Bool caught; } was = {self->except_rbp, self->except_ch, {0},
                                                                            self->catch_except};
  volatile Bool res = TRUE;
  memcpy(was.callers, self->except_callers, sizeof was.callers);
  KTRY {
    fn(arg);
  } KCATCH {
    res = FALSE;
    self->except_rbp = was.rbp;
    self->except_ch = was.ch;
    memcpy(self->except_callers, was.callers, sizeof was.callers);
    self->catch_except = was.caught;
  } KEND
  return res;
}

static void end_it(void *next) {
  cur_task = task_ending;
  *(CTask **)next = (CTask *)TaskEnd();
  cur_task = running;
}

static CTask *end_other(CTask *t) {
  CTask *next = Gs->seth_task;
  task_ending = t;
  if (!for_other(end_it, &next) && TaskValidate(t)) task_drop(t);      /* else kdbg.c has done that */
  task_ending = NULL;
  return next;
}

static void clear_it(void *arg) { (void)arg, dying_reap(dying_ahead()); }
static void dying_clear(void) { for_other(clear_it, NULL); }
#endif

/* What the tasks had that have ended is to be given back: but not from
 * the stack of one of them. */
static void dying_look(void) {
  if (TaskValidate(running)) dying_clear();
  else LBtr(&Gs->seth_task->task_flags, TASKf_AWAITING_MSG);
}

/* RESTORE_RSI_TASK: run the first ready task from t on. */
static void sched_from(CTask *t) {
  Bool mended = FALSE;
  for (;;) {
    if (!TaskValidate(t) || t->gs != Gs) {     /* a program has written over the links */
      tasks_mend();
      t = Gs->seth_task;
    }
    mend_say();
    if (irq_ipi_pending(CPU_NUM)) irq_ipi_run();    /* MPInt */
    if (!CPU_NUM) {
      host_irq_poll();
      prog_poll();
      if (sys_ctrl_alt_flags & (1 << CTRL_ALT_DEL | 1 << CTRL_ALT_TAB | 1 << CTRL_ALT_X | 1 << CTRL_ALT_C))
        t = sysf_key_event(t);
    }
    if (Bt(&t->task_flags, TASKf_KILL_TASK)) {
      t = end_other(t);
      continue;
    }
    if (t == Gs->seth_task && dying_due()) dying_look();
    if (task_ready(t)) {
      I64 rsp = 0;
      if (t == running || book_right(t, &rsp) || mended) {
        switch_to(t, rsp);
        return;
      }
      mended = TRUE;
      tasks_mend();
      t = Gs->seth_task;
      continue;
    }
    t = next_of(t);
    if (t == Gs->seth_task && !LBtr(&Gs->cpu_flags, CPUf_RAN_A_TASK)) idle_wait();
  }
}

__thread U8 kill_later;            /* kernel.h */

void Yield(void) {
  if (__builtin_expect(left_num, 0)) left_free();
  if (sys_semas[SEMA_SINGLE_USER].val & 1 && !CPU_NUM) return;
  sched_from(running->next_task);
}

/* ------------------------------------------------------------ ending */

/* Is f true of t, or of a task below it?  A broken list counts as yes. */
static Bool any_task_below(CTask *t, Bool (*f)(CTask *t, void *arg), void *arg) {
  if (f(t, arg)) return TRUE;
  CTask *head = child_head(t);
  for (CTask *c = head->next_sibling_task; c != head; c = c->next_sibling_task)
    if (!TaskValidate(c) || any_task_below(c, f, arg)) return TRUE;
  return FALSE;
}

/* Is f true of any task?  It must not wait for anything. */
Bool any_task(Bool (*f)(CTask *t, void *arg), void *arg) {
  Bool res = FALSE;
  spin_lock_bit(&sibling_lock, 0);
  for (I64 i = 0; i < mp_cnt && !res; i++) res = any_task_below(cpu_structs[i].seth_task, f, arg);
  spin_unlock_bit(&sibling_lock, 0);
  return res;
}

#ifdef TOSRUN_RT
RT_WEAK(prs_task_gone);
#define HAS_PRS (prs_task_gone != NULL)
#else
#define HAS_PRS TRUE
#endif

void TaskDel(CTask *task) {
  CHeapCtrl *c = task->code_heap, *d = task->data_heap;
  if (HAS_PRS) prs_task_gone(task);
  task_unguard(task);
  stks_task_gone(task);
  doc_out_task_gone(task);
  heap_del(c);
  if (d != c) heap_del(d);
  Free(task);
}

void DrvsRelease(void);
void BlkDevsRelease(void);
void VGAFlush(void);
Bool SingleUser(Bool val);
Bool Suspend(CTask *task, Bool state);

/* Called with Fs the task to end.  Returns the task to run next. */
I64 TaskEnd(void) {
  CTask *task = Fs, *tmpt, *tmpt1;
  if (!book_right(task, NULL)) tasks_mend();
  task_lists_mend(task);
  tree_mend();
  if (task == sys_task_being_scrn_updated) {
    LBts(&task->task_flags, TASKf_KILL_TASK);
    return (I64)task->next_task;
  }
  if (task->task_end_cb) {
    task->wake_jiffy = 0;
    LBtr(&task->task_flags, TASKf_KILL_TASK);
    TaskRstAwaitingMsg(task);
    Suspend(task, FALSE);
    task->rip = (I64)task->task_end_cb;
    task->task_end_cb = NULL;
    return (I64)task;
  }
  if (task->parent_task && task->parent_task->popup_task == task) {
    task->parent_task->popup_task = NULL;
    Kill(task->parent_task, FALSE, FALSE);
    return (I64)task->parent_task;
  }
  prog_task_end(task);      /* tosrun file.HC ends with its task */
  doc_locks_end(task);
  DrvsRelease();
  BlkDevsRelease();
  tmpt1 = child_head(task);
  spin_lock_bit(&sibling_lock, 0);
  tmpt = tmpt1->next_sibling_task;
  if (tmpt != tmpt1) {
    do {
      LBts(&tmpt->task_flags, TASKf_KILL_TASK);
      core_wake(tmpt->gs);
      tmpt = tmpt->next_sibling_task;
    } while (tmpt != tmpt1);
    spin_unlock_bit(&sibling_lock, 0);
    return (I64)task->next_task;
  }
  spin_unlock_bit(&sibling_lock, 0);
  if (LBtr(&task->display_flags, DISPLAYf_SHOW)) LBts(&sys_semas[SEMA_UPDATE_WIN_Z_BUF], 0);
  task_lock(&task->task_flags, TASKf_TASK_LOCK);
  task_lock(&task->srv_ctrl.flags, JOBCf_LOCKED);
  JobQueDel((CJob *)&task->srv_ctrl.next_waiting);
  JobQueDel((CJob *)&task->srv_ctrl.next_done);
  hw_fault_unwound(NULL);
  modes_end(task);
  if (IsRaw()) VGAFlush();
  if (sys_focus_task == task) {
    if (!CPU_NUM) SingleUser(FALSE);
    sys_focus_task = NULL;
    if (fp_set_std_palette) hc_call0((void *)fp_set_std_palette);
  }
  book_open();
  task->task_signature = 0;
  tmpt = task->next_input_filter_task;
  tmpt1 = task->last_input_filter_task;
  tmpt1->next_input_filter_task = tmpt;
  tmpt->last_input_filter_task = tmpt1;
  spin_lock_bit(&sibling_lock, 0);
  tmpt = task->next_sibling_task;
  tmpt1 = task->last_sibling_task;
  tmpt1->next_sibling_task = tmpt;
  tmpt->last_sibling_task = tmpt1;
  spin_unlock_bit(&sibling_lock, 0);
  tmpt = task->next_task;
  task_unlink(task);
  book_gone(task);
  book_close();
  if (task == sys_winmgr_task) {   /* Adam's functions go through all tasks from here back to here */
    sys_winmgr_task = adam_task;
    sys_task_being_scrn_updated = NULL;
  }
  spin_unlock_bit(&task->srv_ctrl.flags, JOBCf_LOCKED);
  spin_unlock_bit(&task->task_flags, TASKf_TASK_LOCK);
  dying_add(task);
  return (I64)tmpt;
}

#ifdef TOSRUN_RT                   /* only where a task can have functions of its own */
RT_WEAK(task_left_in_use);
#define HAS_LEFT (task_left_in_use != NULL)
#else
#define HAS_LEFT TRUE
#endif

/* Those whose time has come, or comes in so many jiffies.  How long it is
 * until the next one's, or -1 if there is none. */
static I64 lst_reap(DyingLst *l, I64 ahead) {
  for (Dying *d; (d = l->first);) {
    const I64 wait = d->wake_jiffy - ahead - cnts.jiffies;
    if (wait >= 0) return wait;
    l->first = d->next;
    dying_put(&in_use[CPU_NUM], d, JIFFY_FREQ);       /* in case that this throws */
    CTask *task = d->task;
    task->code_heap = d->code_heap;
    task->data_heap = d->data_heap;
    if (HAS_LEFT && task_left_in_use(task)) continue;
    Dying **p = &in_use[CPU_NUM].first, *last = NULL;
    for (; *p != d; p = &(*p)->next) last = *p;
    if (!(*p = d->next)) in_use[CPU_NUM].last = last;
    free(d);
    TaskDel(task);
  }
  return -1;
}

static I64 dying_reap(I64 ahead) {
  lst_reap(&in_use[CPU_NUM], 0);
  return lst_reap(&dying[CPU_NUM], ahead);
}

void TaskKillDying(void) {
  if (Gs->kill_jiffy >= cnts.jiffies) return;
  Gs->kill_jiffy = cnts.jiffies + DYING_JIFFIES;
  dying_reap(0);
}

/* mem.c: there is no memory.  Does some come back, from tasks that have ended? */
Bool mem_hurry(void) {
  if (kept_drop()) return TRUE;
  const I64 before = mem_in_use(), end = cnts.jiffies + JIFFY_FREQ / 10;
  Bool some = FALSE;
  hurry_till = end;
  for (I64 i = 0; i < mp_cnt; i++)
    if (__atomic_load_n(&dying[i].first, __ATOMIC_RELAXED)) {
      some = TRUE;
      if (i != CPU_NUM) core_wake(&cpu_structs[i]);
    }
  while (some && cnts.jiffies < end) {
    if (TaskValidate(running)) dying_reap(DYING_HURRY);
    if (mem_in_use() < before) return TRUE;
    usleep(1000);
    jiffies_update();
  }
  return FALSE;
}

/* A program that starts one short task after the other comes to the end of
 * the memory before the first ones have given theirs back. */
static void dying_hurry(void) {
  I64 wait;
  while (mem_left() < 128 << 20 && (wait = dying_reap(DYING_HURRY)) >= 0 && mem_left() < 16 << 20) {
    struct timespec ts = {0, MinI64(wait + 1, JIFFY_FREQ / 2) * (1000000000 / JIFFY_FREQ)};
    clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, NULL);
    jiffies_update();
  }
}

/* End the running task: it never runs again. */
void TaskEndNow(void) {
  CTask *self = running;
  if (self == Gs->seth_task) throw_(CH8("SethExit"));
#ifndef TOSRUN_RT
  prog_task_ends(self);
#endif
  for (;;) {
    cur_task = self;
#ifdef TOSRUN_RT
    CTask *next = (CTask *)TaskEnd();
#else
    CTask *volatile next = Gs->seth_task;
    task_ending = self;
    KTRY {
      next = (CTask *)TaskEnd();
    } KCATCH {
      task_drop(self);
    } KEND
    task_ending = NULL;
#endif
    cur_task = self;
    if (next == self) {
      /* TaskEnd() redirected us (task_end_cb): run it here. */
      I64 r = self->rip;
      self->rip = 0;
      if (r) hc_call0((void *)r);
      LBts(&self->task_flags, TASKf_KILL_TASK);
      continue;
    }
    /* If we are still queued (children dying first), the scheduler ends
     * us when it meets us again; either way we do not come back. */
    sched_from(next);
  }
}

void Exit(void) {
  if (running == Gs->seth_task) throw_(CH8("SethExit"));    /* Seth tasks don't end */
  if (!CPU_NUM && !IsDbgMode()) SingleUser(FALSE);
  LBts(&Fs->task_flags, TASKf_KILL_TASK);
  TaskEndNow();
}

void TaskContextRestore(void) { Yield(); }

Bool Kill(CTask *task, Bool wait, Bool just_break) {
  if (TaskValidate(task)) {
    if (just_break) {              /* TempleOS mixes the two up, and breaks the one that calls it */
      if (task == Fs)
        Break();
      else if (!Bt(&task->win_inhibit, WIf_SELF_FOCUS)) {    /* else <CTRL-ALT-c> is not for it */
        sys_focus_task = task;
        LBts(&sys_ctrl_alt_flags, CTRL_ALT_C);
        core_wake(cpu_structs);
        return TRUE;
      }
    } else {
      if (task != sys_winmgr_task) {
        for (I64 i = 0; i < mp_cnt; i++)
          if (task == cpu_structs[i].seth_task) return FALSE;
#ifdef TOSRUN_RT
        irq_init();                /* it may never yield */
#endif
        LBts(&task->task_flags, TASKf_KILL_TASK);
        core_wake(task->gs);
        if (wait) {
          do Yield();
          while (TaskValidate(task) && Bt(&task->task_flags, TASKf_KILL_TASK));
        }
        return TRUE;
      }
    }
  }
  return FALSE;
}

Bool Suspend(CTask *task, Bool state) {
  if (!task) task = Fs;
  if (TaskValidate(task)) {
    Bool res = LBEqu(&task->task_flags, TASKf_SUSPENDED, state);
    if (!state) core_wake(task->gs);
    return res;
  }
  return FALSE;
}

Bool IsSuspended(CTask *task) {
  if (!task) task = Fs;
  if (TaskValidate(task)) return Bt(&task->task_flags, TASKf_SUSPENDED);
  return FALSE;
}

I64 BirthWait(CTask **_task, I64 task_num) {
  while (!TaskValidate(*_task) || (*_task)->task_num == task_num) Yield();
  return (*_task)->task_num;
}

void XTalk_c(CTask *task, const char *st);

void DeathWait(CTask **_task, Bool send_exit) {
  if (send_exit && TaskValidate(*_task)) {
    TaskWait(*_task, TRUE);
    XTalk_c(*_task, (char *)HC_TEXT("Exit;\n"));
  }
  while (TaskValidate(*_task)) Yield();
}

HC_THUNK(Break, 0, v);
void Break(void) {
  if (Bt(&Fs->task_flags, TASKf_BREAK_TO_SHIFT_ESC))
    PostMsg(Fs, MSG_KEY_DOWN, CH_SHIFT_ESC, 0x20100000201LL, 0);
  else {
    Fs->wake_jiffy = 0;
    TaskRstAwaitingMsg(NULL);
    DrvsRelease();
    BlkDevsRelease();
    FlushMsgs(NULL);
    tasks_mend();                  /* why it didn't come to an end */
    task_mend(Fs, TRUE);
    throw_(CH8("Break"));
  }
}

Bool BreakLock(CTask *task) {
  if (!task) task = Fs;
  return !LBts(&task->task_flags, TASKf_BREAK_LOCKED);
}

Bool BreakUnlock(CTask *task) {
  if (!task) task = Fs;
  Bool res = LBtr(&task->task_flags, TASKf_BREAK_LOCKED);
  if (LBtr(&task->task_flags, TASKf_PENDING_BREAK)) {
    if (task == Fs)
      Break();
    else {
      task->rip = (I64)C2HC(Break, "", 'v');
      TaskRstAwaitingMsg(task);
    }
  }
  return res;
}

/* ------------------------------------------------------------ windows */

/* Far outside of the canvas.  The window manager draws the border and the
 * back of a window cell by cell: with what a program has written there by
 * mistake it would do that for years. */
#define WIN_FAR 0x20000
static I64 win_near(I64 x) { return ClampI64(x, -WIN_FAR, WIN_FAR); }

void WinDerivedValsUpdate(CTask *task) {
  if (!task) task = Fs;
  task->win_left = win_near(task->win_left);
  task->win_right = win_near(task->win_right);
  task->win_top = win_near(task->win_top);
  task->win_bottom = win_near(task->win_bottom);
  task->win_width = task->win_right - task->win_left + 1;
  task->win_height = task->win_bottom - task->win_top + 1;
  task->pix_left = FONT_WIDTH * task->win_left;
  task->pix_right = FONT_WIDTH * (task->win_right + 1) - 1;
  task->pix_width = task->pix_right - task->pix_left + 1;
  task->pix_top = FONT_HEIGHT * task->win_top;
  task->pix_bottom = FONT_HEIGHT * (task->win_bottom + 1) - 1;
  task->pix_height = task->pix_bottom - task->pix_top + 1;
}

void TaskDerivedValsUpdate(CTask *task, Bool update_z_buf) {
  if (!task) task = Fs;
  task_lock(&task->task_flags, TASKf_TASK_LOCK);
  WinDerivedValsUpdate(task);
  spin_unlock_bit(&task->task_flags, TASKf_TASK_LOCK);
  if (fp_update_ctrls) {
    if (!ctrls_ok(task)) ctrls_drop(task);
    if (Fs == sys_winmgr_task) ctrls_task = task;
    hc_call1((void *)fp_update_ctrls, (I64)task);
    if (Fs == sys_winmgr_task) ctrls_task = NULL;
  }
  if (update_z_buf && Bt(&task->display_flags, DISPLAYf_SHOW)) LBts(&sys_semas[SEMA_UPDATE_WIN_Z_BUF], 0);
}

Bool WinInside(I64 x, I64 y, CTask *task, I64 border) {
  if (!task) task = Fs;
  if (TaskValidate(task) && Bt(&task->display_flags, DISPLAYf_SHOW)) {
    if (Bt(&task->display_flags, DISPLAYf_NO_BORDER)) border = 0;
    if (x < 0 || x >= GR_WIDTH || y < 0 || y >= GR_HEIGHT) return canvas_win_inside(task, x, y, border);
    if (task->pix_left - border <= x && x <= task->pix_right + border && task->pix_top - border <= y &&
        y <= task->pix_bottom + border)
      return TRUE;
  }
  return FALSE;
}

/* ------------------------------------------------------------ server loops */

static void srv_task_loop(void) {
  for (;;) {
    if (JobsHndlr(RFLAGG_NORMAL, NULL) && Fs->title_src == TTS_TASK_NAME)
      memcpy(Fs->task_title, Fs->task_name, TASK_NAME_LEN);
    FlushMsgs(NULL);
    LBts(&Fs->task_flags, TASKf_IDLE);
    LBts(&Fs->task_flags, TASKf_AWAITING_MSG);
    Yield();
  }
}

void SrvTaskCont(void) {
  FlushMsgs(NULL);
  while (Fs == Gs->seth_task) {       /* Adam goes on whatever a job, or a program's <CTRL-ALT-c>, throws at it */
    KTRY {
      srv_task_loop();
    } KCATCH {
      KTRY {
        except_report();
      } KCATCH {
      } KEND
    } KEND
  }
  srv_task_loop();
}

void DocUnlock_hook(CDoc *doc);

/* A line can fault, and the next one is read.  But when what the prompt
 * needs is broken for good, there is no next one: the task would do nothing
 * but fault. */
#define PROMPT_FAULTS 20

void UserTaskCont(void) {
  volatile Bool cont = TRUE, broken = FALSE;
  do {
    CCmpCtrl *volatile cc = CmpCtrlNew(NULL, CCF_CMD_LINE | CCF_PMT | CCF_QUESTION_HELP, NULL);
    QueIns(cc, Fs->last_cc);
    KTRY {
      Lex(cc);
      ExeCmdLine(cc);
      cont = Bt(&cc->flags, CCf_PMT);
      QueRem(cc);
      CmpCtrlDel(cc);
    } KCATCH {
      CDoc *doc = Fs->put_doc;
      if (doc && doc->doc_signature == DOC_SIGNATURE_VAL) DocUnlock_hook(doc);
      LBtr(&Fs->task_flags, TASKf_CMD_LINE_PMT);     /* thrown out of the prompt */
      if (prompt_faults(Fs, Fs->except_ch == CH8("Fault")) > PROMPT_FAULTS) {
        Fs->catch_except = TRUE;
        cont = FALSE;
        broken = !hw_faulting(Fs) && Fs != Gs->seth_task;    /* out of the debugger first */
      } else
#ifndef TOSRUN_RT
      if (Fs->except_ch == DBG_LEFT) {
        Fs->catch_except = TRUE;
        cont = FALSE;
      } else
#endif
        except_report();
    } KEND
  } while (cont);
  if (broken) {
    host_log("tosrun: %s: its command line doesn't work any more: it ends", Fs->task_name);
    Exit();
  }
}

void Dbg_hook(void);

/* What ::/Home/HomeSys.HC has for a new task with a window.  In a program
 * it is a plain one (rt/gfx.c), if it has windows. */
#ifdef TOSRUN_RT
void rt_terminal(Bool whole_screen) __attribute__((weak));
#define task_start(name) (rt_terminal ? rt_terminal(FALSE) : (void)0)
#else
#define task_start(name) k_call_ext_str0(name)
#endif

HC_THUNK(SrvCmdLine, 1, v);
void SrvCmdLine(I64 dummy) {
  Fs->win_inhibit = WIG_USER_TASK_DFT;
  task_start("SrvStartUp");
  SrvTaskCont();
}

HC_THUNK(UserCmdLine, 1, v);
void UserCmdLine(I64 dummy) {
  Fs->win_inhibit = WIG_USER_TASK_DFT;
  task_start("UserStartUp");
  if (!LBts(&Fs->display_flags, DISPLAYf_SHOW)) Dbg_hook();
  UserTaskCont();
}

CTask *User_hc(U8 *fmt, I64 argc, I64 *argv) {
  CTask *task = Spawn(C2HC(UserCmdLine, "i", 'v'), NULL, NULL, -1, NULL, 0, 1 << JOBf_ADD_TO_QUE);
  TaskWait(task, FALSE);
  if (fmt) {
    U8 *st = StrPrintJoin(NULL, fmt, argc, argv);
    XTalk_c(task, (char *)st);
    Free(st);
  }
  return task;
}

/* ------------------------------------------------------------ CPUs */

static void cpu_struct_init(I64 num, CCPU *c, CTask *seth) {
  memset(c, 0, sizeof(CCPU));
  c->addr = c;
  c->num = num;
  c->idle_factor = 0.01;
  c->next_dying = c->last_dying = (CTaskDying *)&c->next_dying;
  CTask *idle = &idle_tasks[num];
  idle->addr = idle;
  idle->task_signature = TASK_SIGNATURE_VAL;
  idle->gs = c;
  idle->next_task = idle->last_task = idle;
  idle->task_flags = 1 << TASKf_IDLE;
  strcpy((char *)idle->task_name, "Idle Task");
  c->idle_task = idle;
  c->seth_task = seth;
}

/* TempleOS's CPUStructInit: a CPU's idle task, a whole task that is
 * never queued (TempleOS switches to it to halt; TOSRUN halts in
 * idle_wait()).  Until mp_start() makes them, the CPU's is a stub. */
static CTask *idle_task_new(I64 num) {
  CTask *t = task_new(NULL, NULL, (U8 *)"Idle Task", adam_task, 0, 0);
  LBts(&t->task_flags, TASKf_IDLE);
  book_open();
  t->gs = &cpu_structs[num];
  book_note(t);
  book_close();
  return t;
}

#ifdef TOSRUN_RT                   /* TempleOS's reports look at it */
static void idle_new(void) {
  if (!mem_addr((U64)cpu_structs[0].idle_task)) cpu_structs[0].idle_task = idle_task_new(0);
}
RT_INIT_FUN(14, MemRepTask) { idle_new(); }
RT_INIT_FUN(14, ProfTimerInt) { idle_new(); }
#endif

/* What a Seth task does on CPUs other than 0: run jobs, else halt. */
static void core_ap_seth_task(void) {
  CJobCtrl *ctrl = &Fs->srv_ctrl;
  for (;;) {
    for (;;) {
      TaskKillDying();
      task_lock(&ctrl->flags, JOBCf_LOCKED);
      if (ctrl->next_waiting == (CJob *)&ctrl->next_waiting) break;
      JobRunOne(ctrl);          /* unlocks */
    }
    LBts(&Fs->task_flags, TASKf_AWAITING_MSG);
    spin_unlock_bit(&ctrl->flags, JOBCf_LOCKED);
    LBts(&Fs->task_flags, TASKf_IDLE);
    Yield();
    LBtr(&Fs->task_flags, TASKf_IDLE);
  }
}

static void core_seth_main(void) {
  for (;;) {
    KTRY {
      core_ap_seth_task();
    } KCATCH {
      except_report();     /* a job threw: report it and keep serving */
    } KEND
  }
}

static I32 cores_go;               /* futex: the CPUs have their Seth tasks */

static void *core_thread(void *arg) {
  CCPU *c = arg;
  while (!__atomic_load_n(&cores_go, __ATOMIC_ACQUIRE)) futex(&cores_go, FUTEX_WAIT_PRIVATE, 0, NULL);
  cur_cpu = c;
  cur_task = running = c->seth_task;
  tls_offsets_init();
  crash_thread_init();
  crash_cpu_register(c->num);
  stack_run(c->seth_task->rsp, core_seth_main);
  return NULL;
}

CTSS *TSSNew(I64 cpu_num);

/* Core0StartMP: one Seth task and host thread per extra CPU, as far as
 * the host lets TOSRUN have so many threads. */
void mp_start(I64 n) {
  n = ClampI64(n, 1, MP_PROCESSORS_NUM);
  cpu_structs[0].tss = TSSNew(0);
  cpu_structs[0].idle_task = idle_task_new(0);
  for (I64 i = 1; i < n; i++) {
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 16 << 20);
    pthread_t th;
    const int e = pthread_create(&th, &at, core_thread, &cpu_structs[i]);
    pthread_attr_destroy(&at);
    if (e) {
      host_log("tosrun: can't start CPU%02X: %s", (int)i, strerror(e));
      n = i;
      break;
    }
    char nm[16];
    snprintf(nm, sizeof nm, "tosrun-cpu%02X", (int)i);
    pthread_setname_np(th, nm);
  }
  for (I64 i = 1; i < n; i++) {
    U8 buf[STR_LEN];
    snprintf((char *)buf, sizeof buf, "Seth Task CPU%02X", (int)i);
    CTask *seth = task_new(NULL, NULL, buf, adam_task, MEM_DFT_STK, 0);
    cpu_struct_init(i, &cpu_structs[i], seth);
    cpu_structs[i].tss = TSSNew(i);
    cpu_structs[i].idle_task = idle_task_new(i);
    book_open();
    seth->gs = &cpu_structs[i];
    book_note(seth);
    book_close();
    seth->next_sibling_task = seth->last_sibling_task = (CTask *)&seth->next_sibling_task;
  }
  __atomic_store_n(&cores_go, 1, __ATOMIC_RELEASE);
  futex(&cores_go, FUTEX_WAKE_PRIVATE, I32_MAX, NULL);
  /* Make sure they're all up and running. */
  for (I64 i = 1; i < n; i++)
    while (!Bt(&cpu_structs[i].seth_task->task_flags, TASKf_AWAITING_MSG)) usleep(100);
  hc_mp_cnt = mp_cnt = mp_cnt_initial = n;
}

#ifdef TOSRUN_RT                   /* a program that uses them (host/link.c, wants_cpus()) */
int rt_cpus;                       /* tosrun -o --cpus N */
RT_INIT(12, mp_start) { mp_start(rt_cpus ? rt_cpus : sysconf(_SC_NPROCESSORS_ONLN)); }
#endif

void adam_task_create(void) {
  clock_gettime(CLOCK_MONOTONIC, &boot_ts);
  tls_offsets_init();
  crash_cpu_register(0);
  CHeapCtrl *hc = heap_new(NULL, MEM_SYS | MEM_CODE);
  CTask *t = CAlloc(sizeof(CTask), (CTask *)hc);
  t->code_heap = t->data_heap = hc;
  if (mem_data.base) t->data_heap = heap_new(t, MEM_SYS);
  hc->mem_task = t;
  t->task_signature = TASK_SIGNATURE_VAL;
  cpu_struct_init(0, &cpu_structs[0], t);
  cur_cpu = &cpu_structs[0];
  t->gs = cur_cpu;
  hc_adam_task = adam_task = cur_task = running = t;
  /* TaskInit, minus what Adam doesn't need: Adam runs on the host's stack. */
  t->addr = t->next_task = t->last_task = t->next_input_filter_task = t->last_input_filter_task = t;
  t->task_num = sys_num_spawned_tasks++;
  t->rflags = RFLAGG_NORMAL;
  t->win_inhibit = WIG_TASK_DFT;
  t->next_child_task = t->last_child_task = child_head(t);
  t->next_sibling_task = t->last_sibling_task = (CTask *)&t->next_sibling_task;
  JobCtrlInit(&t->srv_ctrl);
  QueInit(&t->next_cc);
  QueInit(&t->next_except);
  QueInit(&t->next_ctrl);
  QueInit(&t->next_ode);
  t->fpu_mmx = CAllocAligned(sizeof(CFPU), 0x10, t, 0);
  t->stk = stk_new_guarded(ADAM_STK, t);     /* boot moves onto it (adam_run) */
  spare_stks_init();
  t->rsp = ((I64)STK_BASE(t->stk) + t->stk->stk_size) & ~15;
  t->text_attr = WHITE << 4 | BLUE;
  t->border_attr = WHITE << 4 | BLUE;
  t->title_src = TTS_TASK_NAME;
  strcpy((char *)t->task_name, "Adam Task CPU00");
  strcpy((char *)t->task_title, (char *)t->task_name);
  t->win_left = 1;
  t->win_right = 78;
  t->win_top = 14;
  t->win_bottom = 58;
  asm_hash = HashTableNew(1024, t);
  t->hash_table = HashTableNew(ADAM_HASH, t);
  t->hash_table->next = asm_hash;
  book_open();
  if (!book_new(t, TRUE)) Panic("not enough memory to start");
  book_close();
  sys_focus_task = t;
  jiffies_update();
#ifndef TOSRUN_RT
  timer_start();
#endif
}

/* Run the rest of the boot on Adam's stack. */
void adam_run(void (*fn)(void)) { stack_run(adam_task->rsp, fn); }

__attribute__((noreturn)) void task_unhandled_exception(void) {
  prog_task_threw(running);
  if (running != Gs->seth_task) Exit();
#ifndef TOSRUN_RT
  if (running == adam_task && !Bt(&sys_run_level, RLf_ADAM_SERVER))
    no_start(running->except_ch == CH8("OutMem") ? "there is not enough memory" : "an exception");
#endif
  host_log("tosrun: unhandled exception in %s", (char *)running->task_name);
  if (CPU_NUM) {
    /* A Seth task: go back to waiting for jobs. */
    core_ap_seth_task();
  }
  if (Bt(&sys_run_level, RLf_ADAM_SERVER)) SrvTaskCont();       /* the catch in there was written over */
  tosrun_exit(3);
}

/* Core0StartMP: the other CPUs started at boot (mp_start). */
void core0_start_mp(void) {}
