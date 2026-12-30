/* except.c --- try/catch/throw with TempleOS semantics.
 *
 * TempleOS runs a catch block as a subroutine *before* unwinding: the
 * thrower calls the newest handler; if the handler sets
 * Fs->catch_except, the stack unwinds to the try statement and
 * execution continues after the catch block.  Otherwise the next
 * handler is tried.  (Kernel/KExcept.HC)
 */
#include "../tos.h"
#include "kernel.h"

#define EXCEPT_RUNS (-2LL)      /* in place of hndlr_catch: the catch block runs */

void except_run_catch(CExcept *t, I64 block);
__attribute__((noreturn)) void except_take(CExcept *t);

CExcept *sys_try_alloc(void) { return (CExcept *)MAlloc(sizeof(CExcept), NULL); }

void sys_try_link(CExcept *t) { QueIns(t, Fs->last_except); }

void SysUntry(void) {
  CExcept *t = Fs->last_except;
  if ((CExcept *)&Fs->next_except == t) return;
  QueRem(t);
  if (t->hndlr_catch != EXCEPT_C_FRAME) Free(t);
}

void except_push(ExceptFrame *f) {
  memset(&f->q, 0, sizeof(f->q));
  f->q.hndlr_catch = EXCEPT_C_FRAME;
  QueIns(&f->q, Fs->last_except);
}

void except_pop(ExceptFrame *f) { QueRem(&f->q); }

/* Return address of the n-th caller frame, following RBP links (C is
 * built with frame pointers), counting the frames TempleOS would see: a C
 * function HolyC calls through a thunk is one frame, and C helpers with
 * no TempleOS name are not there (hostsym.c). */
OWN_FRAME U8 *Caller(I64 num) {
  U8 *rets[64];
  if (num < 0) num = 0;
  if (num >= 64) return NULL;
  U8 **frame = __builtin_frame_address(0);
#ifdef TOS_RT                   /* HolyC called it: its thunk is not one of the callers */
  if (is_hc_code((U64)frame[1])) frame = (U8 **)*frame;
#endif
  I64 n = frames_visible(frame, Fs, rets, num + 1);
  return n > num ? rets[num] : NULL;
}

static void except_log(I64 ch) {
  char buf[16] = {0};
  memcpy(buf, &ch, 8);
  for (int i = 0; i < 8; i++)
    if (buf[i] && (buf[i] < 32 || buf[i] > 126)) buf[i] = '?';
  tos_dbg("throw '%s' in task %s", buf, Fs ? (char *)Fs->task_name : "?");
}

static __thread CTask *reporting;            /* it prints an exception's report */

/* Is a in TOS's own code?  (In a program of tos build the linker puts the C
 * code before the HolyC code.) */
static Bool is_c_code(U64 a) {
#ifdef TOS_RT
  extern U8 rt_code[], rt_hc[];
  return a >= (U64)rt_code && a < (U64)rt_hc;
#else
  extern char __executable_start[], etext[];
  return a >= (U64)__executable_start && a < (U64)etext;
#endif
}

/* A try's frame is in the task's own memory: is it still as it was made?
 * What a program wrote over leads nowhere, and a fault in here would end
 * up here again. */
static Bool frame_ok(CExcept *t) {
  if (!in_mem((U64)t, sizeof *t) || t->next != (CExcept *)&Fs->next_except || !in_mem((U64)t->last, 16) ||
      t->last->next != t)
    return FALSE;
  U64 rbp = (U64)t->rbp, rsp = (U64)t->rsp, code = (U64)t->hndlr_untry;
  if (t->hndlr_catch == EXCEPT_C_FRAME) {
    ExceptFrame *f = (ExceptFrame *)t;
    if (!in_mem((U64)t, sizeof *f)) return FALSE;
    rbp = f->jb.rbp;
    rsp = f->jb.rsp;
    code = f->jb.rip;
  } else if (t->hndlr_catch != EXCEPT_RUNS && !is_hc_code((U64)t->hndlr_catch))
    return FALSE;
  return (is_hc_code(code) || is_c_code(code)) && !(rsp & 7) &&
         (!Fs->stk || (on_stk(Fs, rbp, 0) && on_stk(Fs, rsp, 0)));
}

/* An exception that nobody has caught, where the program or the command that
 * threw it ends.  That is to be seen, though it had its output off. */
void except_report(void) {
  LBtr(&Fs->display_flags, DISPLAYf_SILENT);
  PutExcept(TRUE);
}

/* The catch block of t ended.  Is t the newest one again?  A goto out of a
 * try in the block has left others there, and one into a try takes t away. */
static Bool newest_again(CExcept *t) {
  CExcept *e = Fs->last_except;
  while (e != t && e != (CExcept *)&Fs->next_except) e = e->last;
  if (e != t) return FALSE;
  while (Fs->last_except != t) SysUntry();
  return TRUE;
}

/* Find a catch for Fs->except_ch; out: it comes out of a report. */
__attribute__((noreturn)) static void throw_on(Bool out) {
  Fs->except_rbp = (I64)__builtin_frame_address(0);
  Fs->catch_except = FALSE;
  while ((CExcept *)&Fs->next_except != Fs->last_except) {
    CExcept *t = Fs->last_except;
    if (!frame_ok(t)) {
      QueInit(&Fs->next_except);
      break;
    }
    if (t->hndlr_catch == EXCEPT_C_FRAME) {
      ExceptFrame *f = (ExceptFrame *)t;
      QueRem(t);
      doc_locks_unwound((void *)f->jb.rbp);
      DIRS_UNWOUND((void *)f->jb.rbp);
      doc_out_unwound((void *)f->jb.rbp);
      hw_fault_unwound((void *)f->jb.rbp);
      stks_unwound(f->jb.rbp);
      except_longjmp(&f->jb);
    }
    /* It stays in the queue while its catch block runs: a return in the
     * block removes it.  But a throw there goes on to the next try out.  (In
     * TempleOS it comes back to the same block until the stack runs out.
     * TempleOS code never throws in a catch block.) */
    const I64 block = t->hndlr_catch;
    if (block != EXCEPT_RUNS) {
      t->hndlr_catch = EXCEPT_RUNS;
      doc_locks_unwound((void *)t->rbp);     /* now: the window manager's catch block sleeps for 3 seconds */
      DIRS_UNWOUND((void *)t->rbp);
      except_run_catch(t, block);
      if (!newest_again(t)) continue;
      if (Fs->catch_except) {
        doc_out_unwound((void *)t->rbp);
        hw_fault_unwound((void *)t->rbp);
        stks_unwound(t->rbp);
        except_take(t);                 /* the untry label removes it */
      }
    }
    QueRem(t);
    Free(t);
  }
#ifndef TOS_RT                  /* TempleOS doesn't start: there may be nothing to print with yet */
  if (Fs == adam_task && !Bt(&sys_run_level, RLf_ADAM_SERVER)) out = TRUE;
#endif
  if (!out) except_report();
  task_unhandled_exception();
}

/* frame: that of the function which was called to throw. */
__attribute__((noreturn)) static void throw_from(U8 **frame, I64 ch, Bool no_log) {
  U8 *callers[TASK_EXCEPT_CALLERS + 1] = {NULL}, **who = callers;
  frames_visible(frame, Fs, callers, TASK_EXCEPT_CALLERS + 1);
#ifdef TOS_RT                   /* the thunk of throw(), or of a C function that throws */
  if (*who && thunk_ret(*who)) who++;
#endif
  Fs->except_ch = ch;
  for (int i = 0; i < TASK_EXCEPT_CALLERS; i++) Fs->except_callers[i] = who[i];
  const Bool out = reporting == Fs;         /* out of a report: another would do the same */
  reporting = NULL;
#ifndef TOS_RT
  hooks_threw(ch, out, ~0UL);
  if (!no_log) except_log(ch);
#endif
  throw_on(out);
}

OWN_FRAME void throw_ex(I64 ch, Bool no_log) { throw_from(__builtin_frame_address(0), ch, no_log); }
OWN_FRAME void throw_(I64 ch) { throw_from(__builtin_frame_address(0), ch, FALSE); }

/* The report keeps the callers of the function that threw. */
void rethrow(void) { throw_on(FALSE); }

/* HolyC: U0 throw(I64 ch=0,Bool no_log=FALSE) */
OWN_FRAME void hc_throw(I64 ch, I64 no_log) { throw_from(__builtin_frame_address(0), ch, (Bool)no_log); }

/* An exception's code is up to eight characters; but a small number, say,
 * would do to the document what those keys do. */
static Bool code_is_text(U64 ch) {
  for (; ch; ch >>= 8)
    if ((ch & 255) < ' ' || (ch & 255) == '$' || (ch & 255) == 127) return FALSE;
  return TRUE;
}

void PutExcept(Bool catch_it) {
  I64 ch = Fs->except_ch;
  reporting = Fs;
  Print((U8 *)(tos_fix[FIX_EXCEPT_CODE] && !code_is_text((U64)ch) ? "Except:%d:" : "Except:%c:"), ch);
  Print((U8 *)"%P:%P:%P:%P:%P:%P\n", Fs->except_callers[0], Fs->except_callers[1],
        Fs->except_callers[2], Fs->except_callers[3], Fs->except_callers[4],
        Fs->except_callers[5]);
  reporting = NULL;
  Fs->catch_except = catch_it;
}
