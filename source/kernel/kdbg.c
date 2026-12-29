/* kdbg.c --- Kernel/KDbg.HC: pointer checks, stack and caller reports,
 * memory dumps, breakpoints and the debugger.
 *
 * The TempleOS debugger is a nested command line in raw mode: Fault2()
 * reports the fault and Dbg2() runs UserTaskCont() until "G;" clears the
 * prompt flag of its compiler control.  Panic() and Dbg() reach it with
 * INT I_DBG; here they call Fault2() directly.
 *
 * Programs that tosrun -o makes have the reports, but no debugger: rt/fault.c. */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"
#include "../host/host.h"
#include <sys/mman.h>
#include <errno.h>

U8 *SysGetStr2(I64 flags);
Bool Raw(Bool val);
Bool Silent(Bool val);
Bool IsSilent(void);
Bool DbgMode(Bool val);
void Beep(I8 ona, Bool busy);
void Busy(I64 uS);
Bool SingleUser(Bool val);
extern U8 *mem_heap_base, *mem_heap_limit, *mem_mapped_space;

#define STK_BASE(s) ((U8 *)(s) + sizeof(CTaskStk))

/* Is there memory at ptr?  (TempleOS looks at its page tables.) */
static Bool mapped(const void *ptr) {
  U8 *page = (U8 *)((U64)ptr & ~0xFFFULL);
  if (!page) return FALSE;
  if (mem_place((U64)ptr)) return in_mem((U64)ptr, 1);
  return !(msync(page, 1, MS_ASYNC) && errno == ENOMEM);
}

Bool ChkPtr(U8 *ptr) { return (U64)ptr >= 0x1000 && mapped(ptr); }
Bool ChkCodePtr(U8 *ptr) { return (U64)ptr >= 0x1000 && mapped(ptr); }

Bool ChkOnStk(U8 *ptr, CTask *task) {
  if (task) return on_stk(task, (U64)ptr, 0);
  return mem_addr((U64)ptr);
}

I64 UnusedStk(CTask *task) {
  if (!task) task = Fs;
  U8 *sp;
  if (task == Fs)
    sp = (U8 *)__builtin_frame_address(0);
  else
    sp = (U8 *)task->rsp;
  U8 *spare = spare_stk_of(task, (U64)sp);
  return sp - stk_holyc_base(spare ? (CTaskStk *)spare : task->stk);
}

OWN_FRAME U8 *TaskCaller(CTask *task, I64 num, Bool saved_context) {
  U8 **ptr, **rbp;
  if (!task) task = Fs;
  if (!saved_context && task == Fs) return Caller(num + 1);
  if (!TaskValidate(task)) return NULL;
  /* A switched-out task's frame chain starts at the RBP task_switch saved:
   * [rsp] fcw:mxcsr, r11, r10, rdi, rsi, r15, r14, r13, r12, rbx, rbp, ret. */
  if (!ChkOnStk((U8 *)task->rsp, task)) return NULL;
  rbp = (U8 **)((I64 *)task->rsp)[10];
  /* Where it will resume first, then up the stack; the scheduler's own C
   * frames are not visible, so caller 0 is in Yield() or whatever
   * TempleOS function switched away. */
  U8 *rets[64];
  I64 n = 0;
  ptr = (U8 **)&((I64 *)task->rsp)[11];
  if ((rets[n] = ret_shown(*ptr))) n++;
  if (num >= 64) return NULL;
  n += frames_visible(rbp, task, rets + n, num + 1 - n > 0 ? num + 1 - n : 0);
  return n > num ? rets[num] : NULL;
}

/* A recursion that never ends has hundreds of thousands of callers.  Of more
 * than CALLERS_ALL, only the first and the last ones are shown. */
#define CALLERS_ALL   100
#define CALLERS_FIRST 40
#define CALLERS_LAST  20

void CallerRep(U8 **rbp, CTask *task) {
  I64 **ptr, num = 0, n = 0;
  if (!task) task = Fs;
  if (!rbp) {
    if (task == Fs)
      rbp = (U8 **)__builtin_frame_address(0);
    else
      rbp = (U8 **)((I64 *)task->rsp)[10];
  }
  Print((U8 *)"CallerRep:\n");
  for (U8 **f = rbp; f && ChkOnStk((U8 *)f, task); f = frame_up(f, task)) num += ret_shown(f[1]) != NULL;
  for (; rbp && ChkOnStk((U8 *)rbp, task); rbp = frame_up(rbp, task)) {
    ptr = (I64 **)(rbp + 1);
    U8 *ret = ret_shown((U8 *)*ptr);
    if (!ret) continue;
    if (num <= CALLERS_ALL || n < CALLERS_FIRST || n >= num - CALLERS_LAST)
      Print((U8 *)"%08X:%08tX:%P\n", (I64)ptr, (I64)ret, (I64)ret);
    else if (n == CALLERS_FIRST)
      Print((U8 *)"... %d more ...\n", num - CALLERS_FIRST - CALLERS_LAST);
    n++;
  }
}

#define STK_REP_LEN 32

void StkRep(CTask *task) {
  I64 i, *rsp, my_rsp[STK_REP_LEN];
  if (!task) task = Fs;
  if (!TaskValidate(task)) return;
  CHashTable *old_hash = Fs->hash_table;
  rsp = task == Fs ? (I64 *)__builtin_frame_address(0) : (I64 *)task->rsp;
  for (i = 0; i < STK_REP_LEN; i++)
    my_rsp[i] = ChkOnStk((U8 *)(rsp + i), task) ? rsp[i] : 0;
  Fs->hash_table = task->hash_table;
  for (i = 0; i < STK_REP_LEN; i++)
    Print((U8 *)"%08X [RSP+%04X]: %016X %P\n", (I64)(rsp + i), i * 8, my_rsp[i], my_rsp[i]);
  Print((U8 *)"\n");
  Fs->hash_table = old_hash;
}

/* TempleOS maps all of low memory, so D() can show any address near 0;
 * here those pages are not there, and their bytes show as ??. */
void D(U8 *addr, I64 cnt, Bool show_offset) {
  I64 i, j, ch;
  U8 *ptr = addr, buf[STR_LEN];
  while (cnt) {
    if (show_offset)
      Print((U8 *)"%08X ", (I64)(ptr - addr));
    else
      Print((U8 *)"%010X ", (I64)ptr);
    j = cnt > 16 ? 16 : cnt;
    Bool ok = j <= 0 || mem_readable(ptr, j);
    for (i = 0; i < j; i++)
      if (ok || mem_readable(ptr + i, 1))
        Print((U8 *)"%02X ", (I64)ptr[i]);
      else
        Print((U8 *)"?? ");
    for (; i < 16; i++) Print((U8 *)"   ");
    U8 *b = buf;
    for (i = 0; i < j; i++) {
      ch = ok || mem_readable(ptr + i, 1) ? ptr[i] : '?';
      if (ch < CH_SHIFT_SPACE || ch == CH_BACKSPACE) ch = '.';
      *b++ = ch;
      if (ch == '$') *b++ = ch;
    }
    *b++ = '\n';
    *b = 0;
    PutS(buf);
    cnt -= j;
    ptr += j;
  }
}

void Dm(U8 *addr, I64 cnt) { D(addr, cnt, FALSE); }

void Da(U8 **addr, I64 cnt) {
  while (cnt-- > 0) {
    if (mem_readable(addr, sizeof(U8 *)))
      Print((U8 *)"%08X:%08X,%P\n", (I64)addr, (I64)*addr, (I64)*addr);
    else
      Print((U8 *)"%08X:????????\n", (I64)addr);
    addr++;
  }
}

/* To the raw screen, and wait.  <CTRL-ALT-c> does not leave the screen raw. */
static void raw_out(I64 mS, void (*out)(U8 *arg, I64 cnt), U8 *arg, I64 cnt) {
  Bool old_raw = Raw(TRUE), old_input_filter = LBtr(&Fs->task_flags, TASKf_INPUT_FILTER_TASK);
  volatile Bool thrown = FALSE;
  KTRY {
    out(arg, cnt);
    Busy(mS << 10);
  } KCATCH {
    thrown = TRUE;
  } KEND
  LBEqu(&Fs->task_flags, TASKf_INPUT_FILTER_TASK, old_input_filter);
  Raw(old_raw);
  if (thrown) rethrow();
}

static void out_str(U8 *st, I64 cnt) {
  (void)cnt;
  Print((U8 *)"%s", (I64)st);
}

static void out_dump(U8 *addr, I64 cnt) { D(addr, cnt, TRUE); }

void RawPrint_hc(I64 mS, U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  raw_out(mS, out_str, buf, 0);
  Free(buf);
}

void RawD(I64 mS, U8 *addr, I64 cnt) { raw_out(mS, out_dump, addr, cnt); }
void RawDm(I64 mS, U8 *addr, I64 cnt) { raw_out(mS, Dm, addr, cnt); }

I64 *TaskRegAddr(CTask *task, I64 reg_num) {
  switch (reg_num) {
    case REG_RAX: return &task->rax;
    case REG_RCX: return &task->rcx;
    case REG_RDX: return &task->rdx;
    case REG_RBX: return &task->rbx;
    case REG_RSP: return &task->rsp;
    case REG_RBP: return &task->rbp;
    case REG_RSI: return &task->rsi;
    case REG_RDI: return &task->rdi;
    case 8: return &task->r8;
    case 9: return &task->r9;
    case 10: return &task->r10;
    case 11: return &task->r11;
    case 12: return &task->r12;
    case 13: return &task->r13;
    case 14: return &task->r14;
    case 15: return &task->r15;
  }
  return NULL;
}

void Dr(CTask *task) {
  if (!task) task = Fs;
  for (I64 i = 0; i < 16; i++)
    Print((U8 *)"%3Z:%016X\n", i, (I64)"ST_U64_REGS", *TaskRegAddr(task, i));
  Print((U8 *)"RIP:%016X\n", task->rip);
}

#ifndef TOSRUN_RT
#define RAWDR_COL 40

/* The registers in a box at the right of the raw screen, for the
 * debugger's prompt. */
void RawDr(CTask *task) {
  I64 i, j, old_col = text.raw_col;
  Bool old_raw = Raw(TRUE);
  U8 buf[512];
  if (!task) task = Fs;
  for (i = 0; i < 16; i++) {
    text.raw_col = i * RAW_COLS + RAWDR_COL;
    Print((U8 *)"\xBA%3Z:%016X\n", i, (I64)"ST_U64_REGS", *TaskRegAddr(task, i));
  }
  text.raw_col = i++ * RAW_COLS + RAWDR_COL;
  Print((U8 *)"\xBA" "RIP:%016X\n", task->rip);
  text.raw_col = i++ * RAW_COLS + RAWDR_COL;
  Print((U8 *)"\xBA%-*tp\n", RAW_COLS - (RAWDR_COL + 1) - 1, Fs->rip);
  text.raw_col = i++ * RAW_COLS + RAWDR_COL;
  PutChars(0xBA);
  if (Bt(&sys_run_level, RLf_COMPILER)) {
    U8 *rip = (U8 *)Fs->rip;
    Ui(buf, &rip, 64, NULL, TRUE);
    Print((U8 *)"%s", (I64)buf);
  } else
    PutChars('\n');
  text.raw_col = i * RAW_COLS + RAWDR_COL;
  PutChars(0xC8);
  for (j = 0; j < RAW_COLS - RAWDR_COL - 1; j++) PutChars(0xCD);
  text.raw_col = old_col;
  Raw(old_raw);
}

/* ------------------------------------------------------------ breakpoints */

CBpt *BptFind(U8 *needle_addr, CTask *haystack_task, Bool rem) {
  CBpt *res = NULL, *tmpb, **tmpb1, *tmpb2;
  if (!haystack_task) haystack_task = Fs;
  tmpb1 = &haystack_task->bpt_lst;
  tmpb = haystack_task->bpt_lst;
  while (tmpb) {
    tmpb2 = tmpb->next;
    if (tmpb->addr == needle_addr) {
      res = tmpb;
      if (rem)
        *tmpb1 = tmpb2;
      else
        tmpb1 = &tmpb->next;
    } else
      tmpb1 = &tmpb->next;
    tmpb = tmpb2;
  }
  return res;
}

Bool BptS(U8 *addr, CTask *task, Bool live) {
  CBpt *tmpb;
  Bool res = TRUE;
  if (!task) task = Fs;
  if (!(tmpb = BptFind(addr, task, FALSE))) {
    tmpb = CAlloc(sizeof(CBpt), task);
    tmpb->addr = addr;
    tmpb->val = *addr;
    res = FALSE;
    tmpb->next = task->bpt_lst;
    task->bpt_lst = tmpb;
    if (task == Fs && live) *addr = OC_BPT;
  }
  return res;
}

Bool BptR(U8 *addr, CTask *task, Bool live, Bool rem) {
  CBpt *tmpb;
  Bool res = FALSE;
  if (!task) task = Fs;
  if ((tmpb = BptFind(addr, task, rem))) {
    if (task == Fs && live) *tmpb->addr = tmpb->val;
    res = TRUE;
    if (rem) Free(tmpb);
  }
  return res;
}

Bool B(U8 *addr, CTask *task, Bool live) {
  if (BptFind(addr, task, FALSE)) {
    BptR(addr, task, live, TRUE);
    return TRUE;
  }
  BptS(addr, task, live);
  return FALSE;
}

I64 B2(CTask *task, Bool live) {
  I64 res = 0;
  CBpt *tmpb, *tmpb1;
  if (!task) task = Fs;
  tmpb = task->bpt_lst;
  task->bpt_lst = NULL;
  while (tmpb) {
    tmpb1 = tmpb->next;
    if (task == Fs && live) *tmpb->addr = tmpb->val;
    Free(tmpb);
    tmpb = tmpb1;
    res++;
  }
  return res;
}

void G(U8 *ip, CTask *task) {
  if (!task) task = Fs;
  if (ip != (U8 *)INVALID_PTR) task->rip = (I64)ip;
  if (BptFind((U8 *)task->rip, task, FALSE))
    Print((U8 *)"\nDo one of the following, first:\n"
                ">S;\t\t\t//Single step\n"
                ">B2;\t\t\t//Clear all break points\n"
                ">G2;\t\t\t//Clear all break points and Go\n\n"
                "After resuming, <CTRL-ALT-n> next focus task\n"
                "After resuming, <CTRL-ALT-v> flushes scrn VGA cache\n");
  else {
    LBtr(&task->task_flags, TASKf_DISABLE_BPTS);
    LBtr(&task->rflags, RFLAGf_TRAP);
    Suspend(task, FALSE);
    if (task == Fs) {
      if (IsDbgMode() && task->next_cc != (CCmpCtrl *)&task->next_cc) {
        Print((U8 *)"Exit Dbg\n");
        Btr(&task->last_cc->flags, CCf_PMT);
      }
    } else
      Exit();
  }
}

void G2(U8 *ip, CTask *task) {
  if (!task) task = Fs;
  B2(task, TRUE);
  if (sys_extern_table[EXT_WIN_FOCUS]) hc_call1((void *)sys_extern_table[EXT_WIN_FOCUS], (I64)dbg.focus_task);
  VGAFlush();
  G(ip, task);
}

void S(U8 *ip, CTask *task) {
  if (!task) task = Fs;
  if (ip != (U8 *)INVALID_PTR) task->rip = (I64)ip;
  LBts(&task->task_flags, TASKf_DISABLE_BPTS);
  LBts(&task->rflags, RFLAGf_TRAP);
  Suspend(task, FALSE);
  if (task == Fs) {
    if (IsDbgMode() && task->next_cc != (CCmpCtrl *)&task->next_cc) Btr(&task->last_cc->flags, CCf_PMT);
  } else
    Exit();
}

void DbgHelp(void) {
  Print((U8 *)"\n"
              "The cmd line is basically the same as normal.	Here are some common\n"
              "debugging commands.\n\n"
              ">EdLite(\"FileName\");\t\t//Edit file.\n"
              ">Dm(Fs,sizeof(CTask));\t\t//Dump current task record.\n"
              ">ClassRep(Fs,\"CTask\",1);\t//Dump current task record.\n"
              ">ClassRep(Fs,,1);\t\t//(It knows lastclass.)\n"
              ">CallerRep;\t\t\t//Stack trace report.\n"
              ">Da(_RSP);\t\t\t//Dump stk.\n"
              ">Dr;\t\t\t\t//Dump Regs.\n"
              ">1+2*3+&Print;\t\t\t//Show calculation res.\n"
              ">_RAX=0x1234;\t\t\t//Set RAX to 0x1234.\n"
              ">_RIP=&Break;\t\t\t//Set RIP.\n"
              ">I64 i;\t\t\t\t//Declare variable.\n"
              ">i=_RCX+_RDX;\t\t\t//Assign to variable.\n"
              ">U(&Print+0x8);\t\t\t//Unassemble Print.\n"
              ">Uf(\"Print\");\t\t\t//Unassemble function \"Print\".\n"
              ">Man(\"Print\");\t\t\t//Edit Src for \"Print\".\n"
              ">E(_RIP);\t\t\t//Edit Src Code.\n"
              ">Fix;\t\t\t\t//Edit Last Err Src Code.\n"
              ">B(&Main+0x20);\t\t\t//Toggle break point.\n"
              ">B2;\t\t\t\t//Clear all break points.\n"
              ">S;\t\t\t\t//Single step.\n"
              ">G;\t\t\t\t//Resume execution.\n"
              ">G2;\t\t\t\t//B2;VGAFlush;WinFocus;G;\n"
              ">Exit;\t\t\t\t//Exit (kill) task.\n\n"
              "After resuming, <CTRL-ALT-n> next focus task.\n"
              "After resuming, <CTRL-ALT-v> flushes scrn VGA cache.\n\n");
}

static __thread struct { I64 num; F64 at; } key_wait = {-1, 0};

/* For irq.c: the task is to end, but it waits for a key, or did a moment
 * ago.  So it hears of that from dbg_waits(), and may go on to where it
 * lets others run. */
Bool dbg_tells(void) {
  return key_wait.num == Fs->task_num && tS() < key_wait.at + 0.5;
}

/* It waits for a key.  <CTRL-ALT-c> gives up the command that stands there,
 * as at every other prompt.  And perhaps whoever typed has gone: the client
 * that did, or the window; or all is typed that was to be.  Nothing else goes on as long
 * as it waits: so, after a while, it does what G does, or G2 at a break
 * point.  In the background that is longer: people type there with one
 * tosrun --to ID after the other.  *since: when nobody was there first, 0 at
 * the start.
 *
 * A program can wait here too, with EdLite(), or as it has turned the modes
 * on itself.  It gets a <SHIFT-ESC> when nobody is there, or when its task
 * is to end: that is up to it but once.  TRUE: there is one. */
Bool dbg_waits(F64 *since) {
  static __thread I64 told = -1;           /* the last task that was to end */
  const Bool prog = !hw_faulting(Fs);
  if (prog && !modes_mine()) return FALSE; /* it stands here only as another task has stopped it */
  if (prog && told != Fs->task_num) {
    key_wait.num = Fs->task_num;
    key_wait.at = tS();
  }
  if (LBtr(&sys_ctrl_alt_flags, CTRL_ALT_C)) {
    if (!prog) throw_(CH8("Break"));
    if (LBtr(&Fs->task_flags, TASKf_BREAK_LOCKED)) LBts(&Fs->task_flags, TASKf_PENDING_BREAK);
    else Break();
  }
  if (prog && LBtr(&sys_ctrl_alt_flags, CTRL_ALT_X)) LBts(&Fs->task_flags, TASKf_KILL_TASK);
  if (prog && Bt(&Fs->task_flags, TASKf_KILL_TASK)) {
    if (told == Fs->task_num) Exit();
    told = Fs->task_num;
    return TRUE;
  }
  if (!prog_left()) {
    *since = 0;
    return FALSE;
  }
  if (!*since) *since = tS();
  if (tS() < *since + (opts.background ? 60 : 10)) return FALSE;
  if (prog) {
    host_log("tosrun: %s waits for a key with all others stopped, and nobody is there: it gets <SHIFT-ESC>", Fs->task_name);
    *since = 0;
    return TRUE;
  }
  Print((U8 *)"\nNobody is at the debugger any more: the program goes on.\n");
  if (BptFind((U8 *)Fs->rip, Fs, FALSE)) B2(Fs, TRUE);
  else if (mem_readable((U8 *)Fs->rip, 1) && *(U8 *)Fs->rip == OC_BPT) Fs->rip++;     /* an INT3 in the program */
  prog_alone();
  G((U8 *)INVALID_PTR, Fs);
  throw_(DBG_LEFT);                        /* half a command may stand there */
}

static void Dbg2(void) {
  Bool old_win_inhibit, old_waiting_msg, old_single;
  void *old_getstr2;
  if (dbg.panic) {
    if (IsRaw()) {
      U8 buf[512], *rip = (U8 *)Fs->rip;
      Ui(buf, &rip, 64, NULL, FALSE);
      Print((U8 *)"%s", (I64)buf);
    } else
      U((U8 *)Fs->rip, 1, 64);
  } else
    dbg.panic = TRUE;
  old_waiting_msg = LBtr(&Fs->task_flags, TASKf_AWAITING_MSG);
  old_win_inhibit = Fs->win_inhibit;
  Fs->win_inhibit = WIG_USER_TASK_DFT;
  sys_focus_task = Fs;
  kbd.scan_code = 0;
  old_getstr2 = fp_getstr2;
  fp_getstr2 = c2hc(SysGetStr2, "i", 'i');
  old_single = SingleUser(FALSE);
  while (!ms_hard.install_attempts) Yield();
  SingleUser(old_single);
  UserTaskCont();
  fp_getstr2 = old_getstr2;
  Fs->win_inhibit = old_win_inhibit;
  LBEqu(&Fs->task_flags, TASKf_AWAITING_MSG, old_waiting_msg);
}

static void Fault3(I64 fault_num, Bool alone) {
  if (!alone) {
    Print((U8 *)"\n\tTOSRUN Debugger\n\n>Help;\t//For help.\n\n");
    Beep(62, TRUE);
  }
  if (fault_num == I_DBG) {
    if (dbg.msg) {
      Print((U8 *)"\n!!! %s", (I64)dbg.msg);
      if (dbg.msg_num) Print((U8 *)"%016X", dbg.msg_num);
      Print((U8 *)" !!!\n\n");
    }
  }
  if (dbg.panic) CallerRep(NULL, NULL);
  if (alone)
    Print((U8 *)"\nNobody is at the debugger: the program goes on.\n");
  else
    Dbg2();
}

static U64 fault_addr;      /* CR2 of the last page fault */

/* With nobody there a program can fault at the same place for ever.  Is
 * that known by now? */
#define REPORTS_SAME 20
static Bool same_again(I64 fault_num) {
  static __thread CTask *task;
  static __thread I64 task_num, rip, n;
  if (task != Fs || task_num != Fs->task_num || rip != Fs->rip) n = 0;
  task = Fs;
  task_num = Fs->task_num;
  rip = Fs->rip;
  if (n == REPORTS_SAME)
    host_log("tosrun: %s: Fault 0x%02lX at the same place again and again: no more reports of that", Fs->task_name, fault_num);
  return n++ >= REPORTS_SAME;
}

/* Back from behind the INT3 to the instruction that it stands for.  With
 * nobody there the break point is gone, or the program would come to it for
 * ever.  The program can have an INT3 of its own: how much to skip. */
static I64 bpt_back(Bool alone) {
  Fs->rip--;
  return alone && !BptR((U8 *)Fs->rip, Fs, FALSE, TRUE);
}

void Fault2(I64 fault_num, I64 fault_err_code) {
  /* With nobody there it is only a report.  The other tasks go on: another
   * CPU may do nothing but fault. */
  const Bool alone = prog_unattended();
  I64 skip = 0;
  if (alone) LBtr(&Fs->rflags, RFLAGf_TRAP);       /* nobody steps */
  if (alone && !Fs->dbg_task && same_again(fault_num)) {
    if (fault_num == I_BPT) Fs->rip += bpt_back(alone);
    if (LBtr(&Fs->task_flags, TASKf_KILL_AFTER_DBG)) Exit();
    return;
  }
  Bool was_raw, was_single_user = FALSE, was_silent, was_in_dbg = FALSE;
  I64 old_raw_flags = text.raw_flags;
  if (!alone) {
    was_single_user = SingleUser(TRUE);
    if (!IsDbgMode()) dbg.focus_task = sys_focus_task;
    sys_focus_task = NULL;
  }
  if (fault_num == I_BPT) skip = bpt_back(alone);
  if (Fs->dbg_task) {
    if (sys_extern_table[EXT_DBG_RESUME])
      hc_call2((void *)sys_extern_table[EXT_DBG_RESUME], fault_num, fault_err_code);
  } else {
    was_raw = Raw(TRUE);
    was_silent = Silent(FALSE);
    text.raw_flags |= RWF_SHOW_DOLLAR | RWF_SCROLL;
    Print((U8 *)"Task \"%s\"\n", (I64)Fs->task_title);
    Print((U8 *)"Fault:0x%02X %Z\t\tErr Code:%08X\n", fault_num, fault_num, (I64)"ST_INT_NAMES", fault_err_code);
    if (!alone) was_in_dbg = DbgMode(TRUE);
    Print((U8 *)"RIP:%08X:%p  RSP:%08X\n", Fs->rip, Fs->rip, Fs->rsp);
    if (fault_num == I_PAGE_FAULT) Print((U8 *)"Fault Addr:%08X:%p\n", fault_addr, fault_addr);
    Fault3(fault_num, alone);
    if (!alone) DbgMode(was_in_dbg);
    Silent(was_silent);
    Raw(was_raw);
    text.raw_flags = old_raw_flags;
  }
  if (alone) VGAFlush();           /* the report off the screen */
  else SingleUser(was_single_user);
  Fs->rip += skip;
  if (LBtr(&Fs->task_flags, TASKf_KILL_AFTER_DBG)) Exit();
}

/* ------------------------------------------------------------ hardware faults
 *
 * crash.c sends a fault in a task here, on the task's own stack, with
 * the faulting instruction as the return address.  TempleOS would enter
 * the debugger and, on G, go back and fault again; here G (or anything
 * that leaves the debugger) throws instead, to the task's nearest catch:
 * the command line, for a program run from it. */
/* The tasks in the debugger, each with the frame of the hw_fault() or
 * Panic_hc() that took it there.  A command typed in the debugger can
 * fault in turn and gets a debugger of its own, as on TempleOS, up to
 * HW_FAULT_NEST deep (crash.c).  An entry goes when its call returns,
 * when a throw lands above its frame and when its task ends
 * (hw_fault_unwound()), so a task that left the
 * debugger by a throw or by Exit is not left marked as in it.  Read
 * without a lock: the signal handlers ask too. */
#define FAULTING_SLOTS 64
typedef struct FaultingSlot {
  CTask *task;
  void *frame;
  /* What Fault2() changes for the whole system, as it was before. */
  I64 depth, raw_flags;
  Bool raw, silent, dbg, single, panic;
  void *getstr2;
} FaultingSlot;
static FaultingSlot faulting[FAULTING_SLOTS];

Bool hw_faulting(CTask *task) {
  for (int i = 0; i < FAULTING_SLOTS; i++)
    if (__atomic_load_n(&faulting[i].task, __ATOMIC_ACQUIRE) == task) return TRUE;
  return FALSE;
}

/* A task that is in the debugger, which has stopped the others, or NULL.  From any thread. */
CTask *dbg_task(void) {
  CTask *t = NULL;
  for (int i = 0; i < FAULTING_SLOTS && !t && IsDbgMode(); i++) t = __atomic_load_n(&faulting[i].task, __ATOMIC_ACQUIRE);
  return t;
}

I64 hw_fault_depth(CTask *task) {
  I64 n = 0;
  for (int i = 0; i < FAULTING_SLOTS; i++)
    if (__atomic_load_n(&faulting[i].task, __ATOMIC_ACQUIRE) == task) n++;
  return n;
}

/* Is a task of another CPU in the debugger? */
static Bool faulting_elsewhere(void) {
  for (int i = 0; i < FAULTING_SLOTS; i++) {
    CTask *t = __atomic_load_n(&faulting[i].task, __ATOMIC_ACQUIRE);
    if (t && t->gs != Gs) return TRUE;
  }
  return FALSE;
}

/* Fault2() changes modes of the whole system, and puts them back as they
 * were.  Two CPUs in there at a time would leave them wrong for good, so
 * one waits: for a report not long, but for somebody at the debugger. */
static I64 faulting_add(void *frame) {
  static U8 lock;
  const F64 t0 = tS();
  const I64 depth = hw_fault_depth(Fs);
  for (;;) {
    spin_lock_bit(&lock, 0);
    if (!faulting_elsewhere() || (prog_unattended() && tS() > t0 + 5)) break;
    spin_unlock_bit(&lock, 0);
    I64 at = Gs->swap_cnter;
    Yield();
    if (Gs->swap_cnter == at) host_sleep(0.001);
  }
  I64 res = -1;
  for (I64 i = 0; i < FAULTING_SLOTS && res < 0; i++) {
    void *expect = NULL;
    if (__atomic_compare_exchange_n(&faulting[i].frame, &expect, frame, FALSE, __ATOMIC_ACQ_REL,
                                    __ATOMIC_RELAXED)) {
      FaultingSlot *s = &faulting[i];
      s->depth = depth;
      s->raw_flags = text.raw_flags;
      s->raw = IsRaw(), s->silent = IsSilent(), s->dbg = IsDbgMode(), s->single = IsSingleUser(), s->panic = dbg.panic;
      s->getstr2 = fp_getstr2;
      __atomic_store_n(&faulting[i].task, Fs, __ATOMIC_RELEASE);
      res = i;
    }
  }
  spin_unlock_bit(&lock, 0);
  return res;
}

static void faulting_free(I64 i) {
  __atomic_store_n(&faulting[i].task, NULL, __ATOMIC_RELAXED);
  __atomic_store_n(&faulting[i].frame, NULL, __ATOMIC_RELEASE);
}

static void faulting_end(I64 i, void *frame) {
  if (i >= 0 && __atomic_load_n(&faulting[i].task, __ATOMIC_ACQUIRE) == Fs &&
      __atomic_load_n(&faulting[i].frame, __ATOMIC_ACQUIRE) == frame)
    faulting_free(i);
}

Bool rbp_chain_has(void *fp, void *frame);   /* kbd.c */

/* except.c: a throw is about to land in the frame at rbp; sched.c: the
 * task ends (NULL).  So the calls of Fault2() below that don't return. */
void hw_fault_unwound(void *rbp) {
  FaultingSlot first = {.task = NULL};
  for (I64 i = 0; i < FAULTING_SLOTS; i++)
    if (__atomic_load_n(&faulting[i].task, __ATOMIC_ACQUIRE) == Fs &&
        !(rbp && rbp_chain_has(rbp, __atomic_load_n(&faulting[i].frame, __ATOMIC_ACQUIRE)))) {
      if (!first.task || faulting[i].depth < first.depth) first = faulting[i];
      faulting_free(i);
    }
  if (!first.task) return;
  text.raw_flags = first.raw_flags;
  Raw(first.raw);
  Silent(first.silent);
  DbgMode(first.dbg);
  dbg.panic = first.panic;
  fp_getstr2 = first.getstr2;
  SingleUser(first.single);
}


#ifdef TOSRUN_RT
#define after_fault(rip) ((void)0)
#else
__thread CTask *end_failed;

/* Before anything else that could come to the same place. */
static void after_fault(U64 rip) {
  if (Fs == adam_task && !Bt(&sys_run_level, RLf_RAW)) no_start("a fault");     /* boot(): nothing to report it with yet */
  locks_drop();
  if (end_failed) task_drop(end_failed);
  end_failed = NULL;
  tasks_mend();
  task_mend(Fs, !is_hc_code(rip));
  if (Fs == sys_winmgr_task && sys_task_being_scrn_updated != Fs) task_mend(sys_task_being_scrn_updated, FALSE);
}
#endif

/* A program can catch its faults and do nothing else but fault.  It never
 * yields, and is hardly ever where the timer could interrupt it: so what
 * waits for that, a key or that it is to end, comes here. */
static void fault_over(void) {
#ifndef TOSRUN_RT
  if (task_ending) return;         /* there is a catch for that: Exit() would come to the same place again */
#endif
  IRQ_POLL();
  if (Bt(&Fs->task_flags, TASKf_KILL_TASK) && Fs != Gs->seth_task) Exit();
}

void hw_fault(I64 num, I64 err, U64 addr, U64 rip, U64 rsp) {
  after_fault(rip);
  void *frame = __builtin_frame_address(0);
  I64 slot = faulting_add(frame);
  I64 saved_rip = Fs->rip;
  Fs->rip = rip;
  fault_addr = addr;
  I64 saved_rsp = Fs->rsp;
  Fs->rsp = rsp;
  Bool old_panic = dbg.panic;
  dbg.panic = TRUE;          /* show the callers */
  dbg.msg = NULL;
  extern U8 hc_call_there[];
  if (rip == (U64)hc_call_there) rip = Fs->r12;
  hooks_threw(CH8("Fault"), TRUE, rip);    /* before the report: to print it may call the same function */
  Fault2(num, err);
  dbg.panic = old_panic;
  Fs->rsp = saved_rsp;
  Fs->rip = saved_rip;
  faulting_end(slot, frame);
  fault_over();
  /* Through a pointer: a noreturn call last in the function would leave a
   * return address that is the start of the next one. */
  void (*volatile thr)(I64) = (void (*)(I64))throw_;
  thr(CH8("Fault"));
}

#ifndef TOSRUN_RT
/* The C compiler's check: somebody has written over the stack of the C
 * function that would return now. */
__attribute__((noreturn)) void __stack_chk_fail(void) {
  if (!task_running()) abort();
  hw_fault(12, 0, 0, (U64)__builtin_return_address(0), (U64)__builtin_frame_address(0));    /* Stk Segment Fault */
  abort();
}
#endif

/* The frame of the thunk through which HolyC code called into C, or NULL. */
static I64 *thunk_frame(U8 **f) {
  for (; f && ChkOnStk((U8 *)f, Fs); f = frame_up(f, Fs))
    if (thunk_ret(f[1])) return (I64 *)f[0];
  return NULL;
}

/* Panic(): regs are R12 to R15 as they were where it was called.
 *
 * TempleOS reaches the debugger with INT I_DBG, and all registers are in
 * the CTask then, and go on as the debugger leaves them.  Here those that
 * a function keeps for its caller are, and RIP is where Dbg() or Panic()
 * was called; the stack begins with the return address and the arguments. */
__attribute__((used)) static void panic_dbg(U8 *msg, I64 msg_num, Bool panic, I64 *regs) {
  dbg.msg = msg;
  dbg.msg_num = msg_num;
  dbg.panic = panic;
  if (hw_faulting(Fs)) {               /* the debugger is for what it was entered for */
    Fault2(I_DBG, 0);
    return;
  }
  CTask *t = Fs;
  void *frame = __builtin_frame_address(0);
  const I64 saved_rip = t->rip, saved_rsp = t->rsp, slot = faulting_add(frame);
  I64 *thunk = thunk_frame(frame), *const kept[] = {&t->rsi, &t->rdi, &t->r10, &t->r11};      /* as the thunk pushes them */
  I64 go_on;
  t->rip = go_on = (I64)Caller(1);
  t->rax = t->rcx = t->rdx = t->rbx = t->r8 = t->r9 = 0;
  for (int i = 0; i < 4; i++) *kept[i] = thunk ? thunk[-1 - i] : 0;
  for (int i = 0; i < 4; i++) *TaskRegAddr(t, 12 + i) = regs[i];
  t->rbp = (I64)(thunk ? thunk : (I64 *)frame);
  t->rsp = t->rbp + 8;
  bpts_live(t, FALSE);
  Fault2(I_DBG, 0);
  if (!Bt(&t->task_flags, TASKf_DISABLE_BPTS)) bpts_live(t, TRUE);
  for (int i = 0; thunk && i < 4; i++) thunk[-1 - i] = *kept[i];
  for (int i = 0; i < 4; i++) regs[i] = *TaskRegAddr(t, 12 + i);
  if (LBtr(&t->rflags, RFLAGf_TRAP)) {     /* S: stop back in the HolyC code */
    U8 *rets[16];
    I64 n = frames_visible(frame, t, rets, 16);
    for (I64 i = 0; i < n; i++)
      if (in_mem((U64)rets[i], 16) && !thunk_fn(rets[i], NULL, NULL)) {
        irq_step_at(rets[i]);
        break;
      }
  }
  if (t->rip == go_on || !is_hc_code((U64)t->rip)) go_on = 0;
  else go_on = t->rip;
  t->rip = saved_rip;
  t->rsp = saved_rsp;
  faulting_end(slot, frame);
  if (go_on) hc_call0((void *)go_on);      /* _RIP=&Break; */
}

__attribute__((naked)) void Panic_hc(U8 *msg, I64 msg_num, Bool panic) {
  __asm__("push %rbp\n mov %rsp,%rbp\n push %r15\n push %r14\n push %r13\n push %r12\n"
          " mov %rsp,%rcx\n call panic_dbg\n"
          " pop %r12\n pop %r13\n pop %r14\n pop %r15\n pop %rbp\n ret");
}

/* A fault deeper than HW_FAULT_NEST debuggers (crash.c): no more of
 * them, just the exception. */
void hw_fault_throw(void) {
  after_fault(0);
  fault_over();
  void (*volatile thr)(I64) = (void (*)(I64))throw_;
  thr(CH8("Fault"));
}

/* A task's break points are in its code while it runs: TASK_CONTEXT_SAVE
 * takes them out, _TASK_CONTEXT_RESTORE puts them back. */
void bpts_live(CTask *t, Bool on) {
  I64 n = 0;
  for (CBpt **p = &t->bpt_lst, *b; (b = *p); p = &b->next) {
#ifndef TOSRUN_RT
    if (!in_mem((U64)b, sizeof(CBpt)) || !in_mem((U64)b->addr, 1) || n++ > 10000) {
      *p = NULL;                       /* the list was written over */
      return;
    }
#endif
    *b->addr = on ? OC_BPT : b->val;
  }
}

/* The registers tosrun_irq_entry saved (irq.c), by TempleOS number. */
static U64 *frame_reg(U64 *frame, I64 i) {
  static const signed char slot[16] = {-2, -3, -4, -5, 2, 0, -6, -7, -8, -9, -10, -11, -12, -13, -14, -15};
  return frame + slot[i];
}

/* The debugger for a break point, a single step or <CTRL-ALT-d>, from
 * irq.c, which stopped the code with its registers in frame.  G goes on
 * from Fs->rip, with the registers as the debugger left them (but RSP:
 * our scheduler keeps the stack in Fs->rsp); S steps one instruction. */
void irq_dbg(I64 num, U64 *frame) {
  CTask *t = Fs;
  I64 i, saved_rip = t->rip, saved_rsp = t->rsp, saved_rflags = t->rflags;
  for (i = 0; i < 16; i++) *TaskRegAddr(t, i) = *frame_reg(frame, i);
  t->rip = frame[1] + (num == I_BPT);       /* as INT3 leaves it: Fault2 backs up */
  t->rflags = frame[-1];
  void *self = __builtin_frame_address(0);
  I64 slot = faulting_add(self);
  bpts_live(t, FALSE);
  Bool old_panic = dbg.panic;
  U8 *old_msg = dbg.msg;
  dbg.panic = TRUE;
  dbg.msg = NULL;
  Fault2(num, 0);
  dbg.panic = old_panic;
  dbg.msg = old_msg;
  if (!Bt(&t->task_flags, TASKf_DISABLE_BPTS)) bpts_live(t, TRUE);
  for (i = 0; i < 16; i++)
    if (i != REG_RSP) *frame_reg(frame, i) = *TaskRegAddr(t, i);
  frame[1] = t->rip;
  frame[-1] = t->rflags;
  if (Bt(&t->rflags, RFLAGf_TRAP)) irq_step_skip(t->rip);
  t->rip = saved_rip;
  t->rsp = saved_rsp;
  t->rflags = saved_rflags;
  faulting_end(slot, self);
}

void Dbg_hc(U8 *msg, I64 msg_num) { Panic_hc(msg, msg_num, FALSE); }

void Dbg_hook(void) { Dbg_hc(NULL, 0); }
#endif /* TOSRUN_RT */

void DocUnlock_hook(CDoc *doc) {
  I64 a = (I64)doc;
  k_call_ext_str((U8 *)"DocUnlock", 1, &a);
}
