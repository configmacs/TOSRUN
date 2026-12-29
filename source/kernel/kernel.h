/* kernel.h --- declarations shared inside the TOSRUN kernel. */
#ifndef TOSRUN_KERNEL_H
#define TOSRUN_KERNEL_H
#include "../tosrun.h"
#ifdef TOSRUN_RT
#include "../rt/rt.h"
#else
#define RT_NEED(sym) ((void)0)
#define RT_NEED_HC(name) ((void)0)
#define RT_INIT(num, sym) static void init_##sym(void)     /* somebody calls it */
#define RT_INIT_HC(num, sym) static void init_hc_##sym(void)
#define HC_THUNK(fn, nargs, ret) _Static_assert(1, "")
#define C2HC(fn, args, ret) c2hc(fn, args, ret)
#define HC_TEXT(s) ((U8 *)(s))
#endif

/* A function that looks at its own frame, or counts its callers, is never
 * made part of another one. */
#define OWN_FRAME __attribute__((noinline))

/* What malloc() and such gave, if the host had it. */
static inline void *need_mem(void *p) {
  if (!p) throw_(CH8("OutMem"));
  return p;
}

/* v, which has n things of size bytes, with room for one more: it doubles,
 * from first.  Without memory it stays as it is. */
static inline void *grown(void *v, I64 n, I64 *_cap, I64 first, I64 size) {
  if (n < *_cap) return v;
  const I64 cap = *_cap ? *_cap * 2 : first;
  v = need_mem(realloc(v, cap * size));
  *_cap = cap;
  return v;
}

/* irq.c: for C code that can take long, where it holds nothing.  <CTRL-ALT-c> throws from there. */
void irq_poll(void);
Bool irq_cli(long long *gregs);  /* the code there turns interrupts off.  TRUE: not yet, one comes first */
extern __thread volatile I32 irq_missed;
void tosrun_irq_ret(void);         /* arch.S */
#ifdef TOSRUN_RT
RT_WEAK(irq_poll);
RT_WEAK(irq_cli);
RT_WEAK(tosrun_irq_ret);
#define IRQ_POLL() do { if (irq_poll) irq_poll(); } while (0)
#define IRQ_CLI(g) (irq_cli && irq_cli(g))
#else
#define IRQ_POLL() irq_poll()
#define IRQ_CLI(g) irq_cli(g)
#endif

/* KILL_WAITS: irq_poll() is not to end the task, for C code has something to
 * do first; KILL_DUE: it would have, and the C code is to Yield() soon. */
enum { KILL_WAITS = 1, KILL_DUE };
extern __thread U8 kill_later;     /* sched.c */

/* Is there HolyC code at a? */
static inline Bool is_hc_code(U64 a) {
#ifdef TOSRUN_RT
  extern U8 rt_hc[], rt_hc_end[];  /* the linker's */
  if (a - (U64)rt_hc < (U64)(rt_hc_end - rt_hc)) return TRUE;
#endif
  return in_mem(a, 16);
}

/* str.c */
I64 StrOcc(const U8 *src, I64 ch);
U8 *StrFirstOcc(const U8 *src, const U8 *marker);
U8 *StrLastOcc(const U8 *src, const U8 *marker);
U8 *StrFirstRem(U8 *src, const U8 *marker, U8 *dst);
U8 *StrLastRem(U8 *src, const U8 *marker, U8 *dst);
U8 *StrUtil(U8 *src, I64 flags);
U8 *MStrUtil(const U8 *src, I64 flags, F64 indent_scale_factor);
U8 *ScaleIndent(U8 *src, F64 indent_scale_factor);
U8 *Tabs2Spaces(const U8 *src);
I64 Spaces2Tabs(U8 *dst, const U8 *src);
Bool WildMatch(const U8 *test_str, const U8 *wild_str);
U8 *LstSub(I64 sub, const U8 *lst);
I64 LstMatch(const U8 *needle, const U8 *haystack_lst, I64 flags);
I64 Str2I64(const U8 *st, I64 radix, U8 **_end_ptr);
F64 Str2F64(const U8 *src, U8 **_end_ptr);
extern U32 char_bmp_macro[16];

/* except.c */
U8 *Caller(I64 num);
void SysUntry(void);
__attribute__((noreturn)) void rethrow(void);  /* in a KCATCH: on to the next one */
void hc_throw(I64 ch, I64 no_log);

/* sched.c --- CPUs, tasks, scheduler */
__attribute__((noreturn)) void task_unhandled_exception(void);
void Yield(void);
void Break(void);
void TaskEndNow(void);
void TaskContextRestore(void);
void Exit(void);
Bool TaskValidate(CTask *task);
void TaskQueIns(CTask *task, CTask *pred);
void TaskQueRem(CTask *task);
void TaskQueInsChild(CTask *task);
CTask *Spawn(void *fp_start_addr, U8 *data, U8 *task_name, I64 target_cpu, CTask *parent, I64 stk_size,
             I64 flags);
Bool Kill(CTask *task, Bool wait, Bool just_break);
Bool Suspend(CTask *task, Bool state);
I64 TaskEnd(void);
void TaskKillDying(void);
void TaskDerivedValsUpdate(CTask *task, Bool update_z_buf);
void WinDerivedValsUpdate(CTask *task);
void SrvTaskCont(void);
void UserTaskCont(void);
void SrvCmdLine(I64 dummy);
void UserCmdLine(I64 dummy);
void core_wake(CCPU *c);
void jiffies_update(void);
void mp_start(I64 n);
extern CCPU cpu_structs[];
#define CPU_NUM ((I64)(Gs - cpu_structs))           /* Gs->num, which programs can write to */
extern CTask *sys_winmgr_task, *sys_task_being_scrn_updated;
extern I64 sys_num_spawned_tasks;

/* canvas.c --- the screen past 640x480 */
Bool canvas_win_inside(CTask *t, I64 x, I64 y, I64 border);
Bool Blink(F64 Hz);                            /* kmisc.c */

/* prog.c --- programs from the host */
struct TextOut;
void prog_poll(void);                          /* CPU 0, between two tasks */
void prog_cmd_line(void);                      /* the task has a command line */
void prog_typed(const U8 *st);                 /* ... and got this there */
void prog_task_end(CTask *task);
void prog_task_threw(CTask *task);
void prog_task_ends(CTask *task);
struct TextOut *prog_out(CTask *task);
U8 *prog_host_file(void);
Bool prog_unattended(void);
Bool prog_first(void);
Bool prog_left(void);
void prog_alone(void);
int prog_dump(char *d, int max);
double cpu0_stuck(void);           /* how long CPU 0 has run the same task, in seconds (irq.c) */

/* mend.c --- what programs write over, put right */
#ifdef TOSRUN_RT                   /* a program is all by itself */
#define book_open() ((void)0)
#define book_close() ((void)0)
#define book_new(t, sys) TRUE
#define book_note(t) ((void)0)
#define book_rsp(t) ((void)0)
static inline Bool book_right(CTask *t, I64 *rsp) {
  if (rsp) *rsp = t->rsp;
  return TRUE;
}
#define book_queued(t) ((void)0)
#define book_unqueued(t) ((void)0)
#define book_child(t) ((void)0)
#define book_gone(t) ((void)0)
#define mend_say() ((void)0)
static inline Bool tasks_mend(void) { return FALSE; }
#define task_mend(t, in_c) ((void)0)
#define winmgr_stuck(secs) ((void)0)
#define task_lists_mend(t) ((void)0)
#define prompt_faults(t, one_more) ((void)(one_more), 0)
#define prompt_read(t) ((void)0)
#define tree_mend() ((void)0)
#define lock_lost(bits, bit) ((void)0)
#else
void book_open(void);
void book_close(void);
Bool book_new(CTask *t, Bool sys);
void book_note(CTask *t);
void book_rsp(CTask *t);
Bool book_right(CTask *t, I64 *rsp);
CTask *task_running(void);
void book_queued(CTask *t);
void book_unqueued(CTask *t);
void book_child(CTask *t);
void book_gone(CTask *t);
void mend_say(void);
Bool tasks_mend(void);
void task_mend(CTask *t, Bool in_c);
void winmgr_stuck(I64 secs);
Bool task_lists_mend(CTask *t);          /* FALSE: it had broken jobs */
I64 prompt_faults(CTask *t, Bool one_more);
void prompt_read(CTask *t);
void tree_mend(void);
void lock_lost(void *bits, I64 bit);
void task_drop(CTask *t);
extern U8 sibling_lock;
extern CTask *volatile tosrun_cpu_task[MP_PROCESSORS_NUM];
Bool sym_mem(const void *p, U64 n);
Bool sym_name_ok(const U8 *s);
#define SYM_CHAIN_MAX 20000        /* more symbols with one hash value: they go round and round */
#endif
/* A lock in a CTask, where programs can write over it. */
static inline void task_lock(void *bits, I64 bit) {
  lock_lost(bits, bit);
  spin_lock_bit(bits, bit);
}

/* job.c --- jobs and messages */
void JobDel(CJob *tmpc);
void JobQueDel(CJob *head);
void JobCtrlInit(CJobCtrl *ctrl);
I64 JobRunOne(CJobCtrl *ctrl);
I64 JobsHndlr(I64 run_flags, CTask *task);
CJob *JobQue(void *fp_addr, U8 *data, I64 target_cpu, I64 flags, I64 job_code, U8 *aux_str, I64 aux1, I64 aux2);
void TaskRstAwaitingMsg(CTask *task);
CJob *TaskExe(CTask *srv, CTask *master, U8 *data, I64 flags);
CJob *TaskText(CTask *srv, CTask *master, U8 *data, I64 flags);
CJob *TaskMsg(CTask *_srv, CTask *master, I64 msg_code, I64 arg1, I64 arg2, I64 flags);
void TaskWait(CTask *task, Bool cmd_line_pmt);
void PostMsg(CTask *task, I64 msg_code, I64 arg1, I64 arg2, I64 flags);
I64 ScanMsg(I64 *_arg1, I64 *_arg2, I64 mask, CTask *task);
I64 GetMsg(I64 *_arg1, I64 *_arg2, I64 mask, CTask *task);
I64 FlushMsgs(CTask *task);
I64 GetKey(I64 *_scan_code, Bool echo, Bool raw_cursor);
I64 GetChar(I64 *_scan_code, Bool echo, Bool raw_cursor);

/* kbd.c --- keyboard, mouse, StdOut chain */
Bool desktop_ready(void);        /* booted, and the focus task waits for input */
void host_irq_poll(void);        /* run pending host input "interrupts" (CPU 0) */
void kbd_tick(void);             /* each millisecond, from the timer: keys that are held */
Bool host_irq_pending(void);
void PutKey(I64 ch, I64 sc);
void VGAFlush(void);
#define RAW_ROWS (GR_HEIGHT / FONT_HEIGHT)          /* the raw screen, in characters */
#define RAW_COLS (GR_WIDTH / FONT_WIDTH)
#define HPET_FREQ 1000000000LL
extern I64 HPET_start;
void RawPutChar(I64 ch);
U8 *vga_win(void);                                 /* vgamem.c: the screen's memory, text.vga_alias */
Bool vga_has(U64 a, I64 n);
Bool vga_step(int sig, void *uc);
Bool vga_fault(void *uc, U64 a);
void text_right(void);                             /* the fields of text that never change are right again */
U64 *font_now(void);                               /* text.font, if there is such a font */

/* exports.c --- system globals (the _extern labels of KernelA.HH) */
extern U32 sys_run_level;
extern CTask *sys_focus_task;
extern I64 mp_cnt, mp_cnt_initial, mp_cnt_lock, hc_mp_cnt;
extern CTask *hc_adam_task;
extern CCPU *cpu_structs_ptr;
void sys_bps_right(void);
extern I64 sys_ctrl_alt_flags;
extern CSema sys_semas[];
extern CProgress sys_progresses[];
extern CDate sys_compile_time;
extern I64 sys_cache_line_width;

/* kdatatypes.c */
void LinkedLstDel(U8 **_lst);
U8 *LinkedLstCopy(U8 **_lst, CTask *mem_task);
I64 LinkedLstCnt(U8 **_lst);
I64 LinkedLstSize(U8 **_lst);
void QueDel(CQue *head, Bool querem);
CQue *QueCopy(CQue *head, CTask *mem_task);
I64 QueCnt(CQue *head);
I64 QueSize(CQue *head);
CQueVectU8 *QueVectU8New(I64 min_idx);
void QueVectU8Put(CQueVectU8 *v, I64 idx, U8 ch);
void QueVectU8Del(CQueVectU8 *v);
I64 QueVectU8Get(CQueVectU8 *v, I64 idx);
CFifoU8 *FifoU8New(I64 size, CTask *mem_task);
void FifoU8Del(CFifoU8 *f);
Bool FifoU8Ins(CFifoU8 *f, U8 b);
Bool FifoU8Rem(CFifoU8 *f, U8 *_b);
Bool FifoU8Peek(CFifoU8 *f, U8 *_b);
void FifoU8Flush(CFifoU8 *f);
I64 FifoU8Cnt(CFifoU8 *f);
CFifoI64 *FifoI64New(I64 size, CTask *mem_task);
void FifoI64Del(CFifoI64 *f);
Bool FifoI64Ins(CFifoI64 *f, I64 q);
Bool FifoI64Rem(CFifoI64 *f, I64 *_q);
Bool FifoI64Peek(CFifoI64 *f, I64 *_q);
void FifoI64Flush(CFifoI64 *f);
I64 FifoI64Cnt(CFifoI64 *f);

/* glbls.c --- kernel globals (Kernel/KGlbls.HC) */
extern CJob sys_macro_head;
extern CTask *sys_macro_task;
extern CDoc *sys_clip_doc;
extern U8 *rev_bits_table, *set_bits_table;
extern CDate local_time_offset;
extern F64 *pow10_I64, sys_os_version;
/* x87.c: TempleOS's x87 math */
F64 x87_pow10(F64 d), x87_log10(F64 d), x87_log2(F64 d), x87_pow(F64 base, F64 power);
I64 x87_mul_trunc(F64 a, F64 b), x87_div_trunc(F64 a, F64 b), x87_i64_mul_div_trunc(I64 i, F64 m, F64 d);
F64 x87_add(F64 a, F64 b), x87_sub(F64 a, F64 b), x87_mul(F64 a, F64 b), x87_div(F64 a, F64 b);
F64 x87_fprem(F64 a, F64 b), x87_add_half(F64 d, F64 p), x87_i64_mul(I64 i, F64 p);
I64 trunc_i64(F64 d);   /* print.c: CVTTSD2SI, as FISTTP: out of range and NaN give I64_MIN */
Bool mem_readable(const void *p, I64 n);   /* crash.c */
U8 *stk_holyc_base(CTaskStk *s);            /* sched.c: C code has its share below that */
Bool stk_guard_hit(U64 addr);
Bool stk_there(U64 a, I64 n);
Bool stk_in_use(CTask *t, U64 rsp);
U64 stk_deep(void);
I64 stk_go_on(void *fn, const I64 *a, U64 *_deep);
/* At the start of a function T fn(a, b) that calls itself for each folder in
 * a folder, say: STK_MORE(T, fn, (I64)a, (I64)b);  It goes on on a new stack
 * where the task's is nearly used up. */
#define STK_MORE(T, fn, ...) do { \
    U64 deep_ = stk_deep(); \
    if (__builtin_expect((U64)__builtin_frame_address(0) < deep_, 0)) \
      return (T)stk_go_on((void *)fn, (I64[6]){__VA_ARGS__}, &deep_); \
  } while (0)
extern CAutoCompleteDictGlbls acd;
extern CAutoCompleteGlbls ac;
extern CBlkDevGlbls blkdev;
extern CCntsGlbls cnts;
extern CDbgGlbls dbg;
extern CDevGlbls dev;
extern CGridGlbls ms_grid;
extern CMsStateGlbls ms, ms_last;
extern CKbdStateGlbls kbd;
extern CKeyDevGlbls keydev;
extern CMsHardStateGlbls ms_hard, ms_hard_last;
extern CScrnCastGlbls scrncast;
extern CTextGlbls text;
extern void *fp_getstr2, *fp_update_ctrls, *fp_doc_put, *fp_set_std_palette;   /* HolyC functions */
extern U64 sys_font_std[256], sys_font_cyrillic[256];
void glbls_init(void);

I64 k_call_ext_str(U8 *name, I64 argc, I64 *argv);   /* CallExtStr */
I64 k_call_ext_str0(const char *name);

/* kmisc.c */
Bool IsDbgMode(void);
Bool IsSingleUser(void);
Bool modes_mine(void);
void modes_end(CTask *task);
void Reboot(void);
#ifdef TOSRUN_RT
#define reboot(progs) Reboot()
#else
void reboot(Bool progs);
#endif
extern I64 (*sys_extern_table[])();
/* Debugging aids (Doc/DbgOverview.DD): fill new heap blocks, and new
 * variables, with a value. */
extern U8 sys_heap_init_flag, sys_heap_init_val, sys_var_init_flag, sys_var_init_val;

/* define.c */
U8 *Define(const U8 *dname);
U8 *DefineSub(I64 sub, const U8 *dname);
I64 DefineCnt(const U8 *dname);
I64 DefineMatch(const U8 *needle, const U8 *haystack_lst_dname, I64 flags);
CHashDefineStr *DefineLoad(const U8 *dname, const U8 *st);
CHashDefineStr *DefineLstLoad(const U8 *dname, const U8 *lst);

/* print.c */
U8 *StrPrintFunSeg(U8 *buf, void *addr, I64 field_len, I64 flags);
F64 Pow10I64(I64 i);

/* fix.c --- patches to F64 arithmetic (tosrun_fix[]) */
#define DEC_DIGITS 800
typedef struct DecNum { I64 n, e; char d[DEC_DIGITS]; } DecNum;   /* start with n=e=0 */
void dec_digit(DecNum *d, I64 ch, Bool frac);
F64 dec_f64(DecNum *d, I64 e);                  /* times 10^e */
extern F64 pow10_tab[618];
void pow10_table(void);
F64 rt_pow(F64 x, F64 y), rt_pow10(F64 d);
F64 big_sin(F64 d), big_cos(F64 d), big_tan(F64 d);
I64 FloorI64(I64 num, I64 to);
CHash *FunSegFind(U8 *addr, I64 *_offset);
extern I64 local_time_offset;

/* file.c */
U8 *FileRead(const U8 *filename, I64 *_size, I64 *_attr);
I64 FileWrite(const U8 *filename, const void *fbuf, I64 size, I64 cdt, I64 attr);
U8 *FileNameAbs(const U8 *filename, I64 fuf_flags);
U8 *ExtDft(const U8 *filename, const U8 *extension);
U8 *ExtChg(const U8 *filename, const U8 *extension);
Bool FileFind(const U8 *filename, CDirEntry *de, I64 fuf_flags);
U8 *host_path(const U8 *tosrun_abs_name);  /* TempleOS absolute name -> host path, or NULL */
U8 *DirCur(CTask *task, CTask *mem_task);
CDrv *Let2Drv(I64 drv_let, Bool except);
U8 Drv2Let(CDrv *dv);
Bool Drv(I64 drv_let);
U8 *FileExtDot(const U8 *src);
U8 *FileExtRem(U8 *src, U8 *dst);
Bool IsDotZ(const U8 *filename);
Bool IsDotC(const U8 *filename);
U8 *DirNameAbs(const U8 *dirname);
Bool Cd(const U8 *dirname, Bool make_dirs);
Bool IsDir(const U8 *dir_name);
I64 FileAttr(const U8 *name, I64 attr);
Bool FileNameChk(const U8 *filename);
Bool host_names_ok(const U8 *abs);
Bool CFileNameTo(U8 *dst, const U8 *src);
Bool FilesFindMatch(const U8 *_test_name, const U8 *files_find_mask, I64 fuf_flags);
CDirEntry *FilesFind(U8 *files_find_mask, I64 fuf_flags);
Bool AreYouSure(void);
void DirEntryDel(CDirEntry *tmpde);
void DirTreeDel(CDirEntry *tmpde);
CDirContext *DirContextNew(const U8 *_mask, Bool make_mask, Bool make_dirs, Bool no_mask);
void DirContextDel(CDirContext *dirc, Bool restore);
#define ST_ERR_ST "$LTRED$$BK,1$ERROR:$FG$$BK,0$ "
#define ST_WARN_ST "$RED$$BK,1$WARNING:$FG$$BK,0$ "
void PrintErr(const U8 *fmt, ...);
void PrintErr_hc(U8 *fmt, I64 argc, I64 *argv);
void PrintWarn_hc(U8 *fmt, I64 argc, I64 *argv);
void GetOutOfDollar(void);
void Dbg_hc(U8 *msg, I64 msg_num);          /* Dbg(): enter the debugger */
void Panic_hc(U8 *msg, I64 msg_num, Bool panic);
CBlkDev *Let2BlkDev(U8 drv_let, Bool except);
CDrv *DrvChk(CDrv *dv, Bool except);
CBlkDev *BlkDevChk(CBlkDev *bd, Bool except);
CBlkDev *BlkDevNextFreeSlot(U8 first_drv_let, I64 type);
CDrv *DrvMakeFreeSlot(U8 drv_let);
U8 DrvNextFreeLet(U8 first_drv_let);
Bool DrvLock(CDrv *dv);
Bool DrvUnlock(CDrv *dv, Bool rst);
void BlkDevDel(CBlkDev *bd);
I64 blkdev_slot(const CBlkDev *bd);         /* or -1 */
I64 drv_slot(const CDrv *dv);
U8 Let2Let(U8 drv_let);
CDrv *drv_in_slot(U8 drv_let);
Bool drv_is_folder(const CDrv *dv);
I64 fd_io(Bool out, int fd, U8 *buf, I64 n, I64 at, Bool own);
void blks_count(I64 *cnt, I64 size);
Bool HostDrvMount(U8 drv_let, U8 *host_dir);
I64 HostDrvUnused(U8 drv_let);
I64 HostDrvChk(U8 drv_let);
CFile *FOpen(const U8 *filename, const U8 *flags, I64 cnt);
void FClose(CFile *f);
/* redsea.c: drives in memory, and in ISO.C files. */
Bool is_redsea(CDrv *dv);
Bool BlkRead(CDrv *dv, U8 *buf, I64 blk, I64 cnt);
Bool BlkWrite(CDrv *dv, U8 *buf, I64 blk, I64 cnt);
void ram_drv_mount(U8 drv_let, I64 blks);
void redsea_ready(CDrv *dv);
void redsea_changed(CDrv *dv);
void redsea_places_drop(const CDrv *dv);
void redsea_dev_del(const CBlkDev *bd);
I64 rs_dir_clus(CDrv *dv, const U8 *dirname, Bool parent);
I64 rs_dir_read(CDrv *dv, const U8 *dirname, char **_entries, I64 *_n);
Bool rs_file_find(CDrv *dv, const U8 *cur_dir, const U8 *name, CDirEntry *res, I64 fuf_flags);
Bool rs_cd(CDrv *dv, const U8 *cur_dir, const U8 *name);
Bool rs_is_dir(CDrv *dv, const U8 *dirname);
Bool rs_dir_new(CDrv *dv, const U8 *cur_dir, CDirEntry *de, Bool free_old);
U8 *rs_file_read(CDrv *dv, const U8 *cur_dir, const U8 *name, I64 *_size, I64 *_attr);
I64 rs_files_del(CDrv *dv, const U8 *cur_dir, const U8 *mask, I64 fuf_flags, Bool del_dir, Bool print_msg);
void rs_file_room(CDrv *dv, const U8 *cur_dir, CDirEntry *de);
I64 rs_file_write(CDrv *dv, const U8 *cur_dir, const U8 *name, const U8 *buf, I64 size, I64 cdt, I64 attr);
Bool rs_mkdir(CDrv *dv, const U8 *cur_dir, const U8 *name, I64 entry_cnt);
void TosrunDocPutS(CDoc *doc, U8 *st);
void TosrunDocInsDoc(CDoc *doc, CDoc *doc2);
void doc_out_unwound(void *rbp);
void doc_out_task_gone(CTask *task);
Bool hw_faulting(CTask *task);              /* kdbg.c: tasks in the debugger */
void hw_fault_unwound(void *rbp);
I64 hw_fault_depth(CTask *task);
void hw_fault_throw(void);
#define DBG_LEFT CH8("DbgLeft")            /* its prompt catches that */
Bool dbg_waits(F64 *since);
Bool dbg_tells(void);
CTask *dbg_task(void);
extern __thread CTask *end_failed;   /* TaskEnd() faulted on that one */
void file_init(void);

/* hash.c */
CHashGeneric *HashPublic(const U8 *st, I64 mask, I64 val);
I64 HashLstAdd(const U8 *lst, I64 type, CHashTable *table);
I64 HashDefineLstAdd(const U8 *dname, I64 type, CHashTable *table);

/* date.c */
I64 Now(void);
void Date2Struct(CDateStruct *ds, I64 cdt);
I64 Struct2Date(CDateStruct *ds);
void NowDateTimeStruct(CDateStruct *ds);

/* compress.c */
U8 *ExpandBuf(CArcCompress *arc, CTask *mem_task);
CArcCtrl *ArcCtrlNew(Bool expand, I64 compression_type);
void ArcExpandBuf(CArcCtrl *c);
void ArcCtrlDel(CArcCtrl *c);
CArcCompress *CompressBuf(const U8 *src, I64 size, CTask *mem_task);

/* task.c */
void adam_task_create(void);
extern CHashTable *asm_hash;

/* io.c */
I64 port_in(I64 port, I64 size);
void port_out(I64 port, I64 val, I64 size);

/* misc.c */
Bool IsRaw(void);

/* klabels.c */
void klabels_init(void);
void kernel_file(const CBinFile *bfh);
extern I64 kernel_end;

/* crash.c */
void crash_init(void);
void crash_thread_init(void);
Bool irq_hog(void);                         /* irq.c */

/* mem.c */
#define HEAP_DOCS 8
typedef struct HeldDoc { CDoc *doc; void *frame; } HeldDoc;       /* and the frame of the function that locked it */
extern CBlkPool *sys_code_bp, *sys_data_bp;  /* the second is NULL where there is one pool for all */
void heap_set_start(CHeapCtrl *hc, void *f);
I64 mem_left(void);
I64 mem_in_use(void);
Bool mem_hurry(void);
void *heap_start_of(CHeapCtrl *hc);
void heap_code_here(void *code);
Bool heap_code_in(CHeapCtrl *hc);
HeldDoc *heap_docs(CHeapCtrl *hc);
#define HEAP_DIRS 8
typedef struct HeldDir { CDirContext *dirc; void *frame, *ret; } HeldDir;         /* file.c */
HeldDir *heap_dirs(CHeapCtrl *hc);
Bool heap_ok(CHeapCtrl *hc);
U32 heap_num(CHeapCtrl *hc);                 /* 0: there is no such heap */
U32 heap_num_at(U64 a);                      /* that of the heap that has the memory at a */
Bool heap_block_at(CHeapCtrl *hc, U64 a);
Bool in_block_of(void *p, U64 a);
void *stk_alloc(I64 size, CTask *task);
Bool block_leave(void *p);
Bool block_join(void *p, I64 size, CHeapCtrl *hc);
void block_drop(void *p);
Bool mem_is_free(U64 a);
Bool mem_of_program(U64 a);                  /* or the system's? */
Bool mem_of_system(U64 a);

/* left.c */
void doc_locks_end(CTask *task);
void doc_locks_unwound(void *rbp);
void dirs_unwound(void *rbp);                /* file.c */
#ifdef TOSRUN_RT
RT_WEAK(dirs_unwound);
#define DIRS_UNWOUND(rbp) do { if (dirs_unwound) dirs_unwound(rbp); } while (0)
#else
#define DIRS_UNWOUND(rbp) dirs_unwound(rbp)
#endif
Bool task_left_in_use(CTask *task);
void hooks_check(void);
void ctrls_threw(void);
extern I64 winmgr_throws;
Bool is_block(void *p);
extern __thread CTask *task_ending;
CTask *winmgr_at(void);
void hooks_threw(I64 ch, Bool out, U64 rip);     /* rip: of a fault */
Bool any_task(Bool (*f)(CTask *t, void *arg), void *arg);               /* sched.c */
Bool job_leads(I64 cpu, Bool (*f)(void *arg, U64 a), void *arg);        /* job.c */
void KeyDevRem(CKeyDevEntry *tmpk);
Bool BreakLock(CTask *task);
Bool BreakUnlock(CTask *task);
/* sched.c: a task's stacks, the spare ones for faults included */
void stks_thread_init(void *alt);
U8 *spare_stk_of(CTask *t, U64 a);
U64 fault_stk(CTask *t, U64 rsp);
Bool on_stk(CTask *t, U64 a, I64 room);
Bool frame_later(CTask *t, U64 frame, U64 rbp);
F64 break_time(CTask *t);
Bool task_stack_ok(CTask *t, U64 rsp);
void stks_unwound(U64 rbp);
/* The next frame up, or NULL: further up on the same stack, from a spare one
 * to the task's own, or from one that CallStkGrow() made to one before. */
static inline U8 **frame_up(U8 **rbp, CTask *task) {
  U8 **up = (U8 **)*rbp;
  return up > rbp || (spare_stk_of(task, (U64)rbp) && !spare_stk_of(task, (U64)up)) || frame_later(task, (U64)rbp, (U64)up)
             ? up
             : NULL;
}
void crash_cpu_register(I64 num);
void crash_dump_cpus(void);
void crash_dump_all(void);

/* hostsym.c */
void host_syms_init(void);
Bool host_fun_find(U64 addr, U64 *start, const char **tname, const char **cname);
U8 *ret_shown(U8 *ret);
/* The return address of a thunk's call into C: mov r11,imm64; call r11. */
#define THUNK_CALL 13
static inline Bool thunk_ret(const U8 *ret) {
  return ret[-3] == 0x41 && ret[-2] == 0xFF && ret[-1] == 0xD3 && ret[-13] == 0x49 && ret[-12] == 0xBB;
}
I64 frames_visible(U8 **rbp, CTask *task, U8 **out, I64 max);
void exports_each_fun(void (*cb)(const char *name, void *addr));

/* uasm.c: the unassembler (Compiler/UAsm.HC) */
void UAsmHashLoad(void);
void Ui(U8 *buf, U8 **_rip, I64 seg_size, I64 *_jmp_dst, Bool just_ins);
U8 *U(U8 *rip, I64 cnt, I64 seg_size);
I64 Un(U8 *rip, I64 cnt, I64 seg_size);

/* irq.c: interrupts for tasks that do not yield */
void irq_init(void);
int irq_signal(void);

/* kdbg.c, irq.c: break points and single steps */
void bpts_live(CTask *t, Bool on);
void irq_dbg(I64 num, U64 *frame);
void irq_step_skip(U64 rip);
void irq_step_at(U8 *addr);

/* hc/exe.c: the C function a thunk calls */
void *thunk_fn(U8 *addr, U8 **_start, const char **_name);
U8 *thunk_of(void *fn);

#endif
