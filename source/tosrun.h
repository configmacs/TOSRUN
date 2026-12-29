/* tosrun.h --- shared declarations for TOSRUN, the TempleOS
 * Compatibility Layer: a TempleOS-on-Linux runtime.
 *
 * TOSRUN runs TempleOS programs as a Linux process.  It has its own
 * HolyC compiler (source/hc), its own kernel (source/kernel) and Adam core
 * (source/adam), and a host layer for the screen, keyboard, mouse and PC
 * speaker (source/host).  Every structure HolyC code can see uses the
 * byte-exact layouts in gen/tosrun.h, generated from the TempleOS headers.
 */
#ifndef TOSRUN_H
#define TOSRUN_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "gen/tosrun.h"

#define TRUE  1
#define FALSE 0

#define likely(x)   __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* TempleOS multi-character constants like 'Compiler': the first char is
 * the low byte of the I64 (C's 'ab' would be truncated and reversed). */
#define CH8_(s, i) (sizeof(s) > (i) + 1 ? (U64)(U8)(s)[i] << (8 * (i)) : 0)
#define CH8(s) ((I64)(CH8_(s, 0) | CH8_(s, 1) | CH8_(s, 2) | CH8_(s, 3) | CH8_(s, 4) | CH8_(s, 5) | CH8_(s, 6) | CH8_(s, 7)))

static inline I64 MinI64(I64 a, I64 b) { return a < b ? a : b; }
static inline I64 MaxI64(I64 a, I64 b) { return a > b ? a : b; }
static inline I64 ClampI64(I64 n, I64 lo, I64 hi) {   /* as _CLAMP_I64: when lo>hi, hi wins */
  if (n < lo) n = lo;
  return n > hi ? hi : n;
}

/* ------------------------------------------------------------ globals */

/* Each TempleOS CPU is a host thread, so the current task and CPU are
 * thread-local.  HolyC code reads them FS-relative at the same offsets
 * (tls_off_task, tls_off_cpu): the program's static TLS block sits at a
 * fixed offset from the thread pointer in every thread. */
extern __thread CTask *cur_task;          /* HolyC "Fs" */
extern __thread CCPU *cur_cpu;            /* HolyC "Gs" */
extern I32 tls_off_task, tls_off_cpu;
#define Fs cur_task
#define Gs cur_cpu
void tls_offsets_init(void);              /* computes and checks the offsets */

static inline void cpu_pause(void) { __builtin_ia32_pause(); }
/* A TempleOS-style spinlock on one bit (LBts/LBtr with PAUSE).  The locks
 * that a thread has are written down: C code that has one isn't
 * interrupted (irq.c), and a fault in it gives them back (locks_drop()). */
#ifndef TOSRUN_RT
typedef struct HeldLock {
  void *at;                          /* NULL: it waits for that one */
  I64 bit;                           /* -1: a pthread_mutex_t */
} HeldLock;
#define LOCKS_MAX 16
extern __thread HeldLock locks_held[LOCKS_MAX];
extern __thread I32 locks_num;
void lock_given_back(void *at, I64 bit);
void locks_drop(void);
static inline HeldLock *lock_wanted(void) {
  HeldLock *h = &locks_held[locks_num < LOCKS_MAX ? locks_num : LOCKS_MAX - 1];
  h->at = NULL;
  locks_num++;
  return h;
}
static inline void lock_back(void *at, I64 bit) {
  I32 i = locks_num - 1;
  if (i >= 0 && i < LOCKS_MAX && locks_held[i].at == at && locks_held[i].bit == bit) locks_num = i;
  else lock_given_back(at, bit);
}
#else
#define locks_drop() ((void)0)
#endif
void spin_lock_wait(U8 *b, U8 m);    /* sched.c */
static inline void spin_lock_bit(void *bits, I64 bit) {
  U8 *b = (U8 *)bits + (bit >> 3), m = (U8)(1 << (bit & 7));
#ifndef TOSRUN_RT
  HeldLock *h = lock_wanted();
#endif
  if (__builtin_expect(__atomic_fetch_or(b, m, __ATOMIC_ACQUIRE) & m, 0)) spin_lock_wait(b, m);
#ifndef TOSRUN_RT
  h->bit = bit;
  h->at = bits;
#endif
}
/* The same where nobody changes the other bits of the byte. */
static inline void spin_unlock_only(void *bits, I64 bit) {
  U8 *b = (U8 *)bits + (bit >> 3), m = (U8)(1 << (bit & 7));
#ifndef TOSRUN_RT
  lock_back(bits, bit);
#endif
  __atomic_store_n(b, (U8)(__atomic_load_n(b, __ATOMIC_RELAXED) & ~m), __ATOMIC_RELEASE);
}
static inline void spin_unlock_bit(void *bits, I64 bit) {
  U8 *b = (U8 *)bits + (bit >> 3), m = (U8)(1 << (bit & 7));
#ifndef TOSRUN_RT
  lock_back(bits, bit);
#endif
  __atomic_fetch_and(b, (U8)~m, __ATOMIC_RELEASE);
}

extern CTask *adam_task;
extern int tosrun_verbose;
extern Bool tosrun_tee;        /* copy every task's text to stdout */

/* Fixes for bugs of TempleOS's kernel and compiler, which are C here:
 * built-in patches (host/install.c), on unless the command line says
 * otherwise. */
enum { FIX_FLOAT_LITERALS, FIX_FLOAT_COMPARE, FIX_LARGE_ANGLES, FIX_POW, FIX_DECEMBER, FIX_ROOT_DIR,
       FIX_EXCEPT_CODE,
       FIX_NUM };
extern U8 tosrun_fix[FIX_NUM];

/* ------------------------------------------------------------ memory (kernel/mem.c) */

/* TempleOS's memory is in two regions: one for code heaps, below 2 GiB
 * (abs32 addressing), and one for data heaps, above 4 GiB. */
typedef struct MemRegion {
  U64 base, limit;                 /* 0: there is no such region */
  U64 low_end, high_base;          /* so far there is memory up to the one, and from the other on */
  U64 page0;                       /* the number of its first page; those of all regions are in a row */
  I64 used;                        /* bytes that are handed out */
} MemRegion;
extern MemRegion mem_code, mem_data;
static inline const MemRegion *mem_region(U64 a) { return a >> 32 ? &mem_data : &mem_code; }
static inline U64 mem_page(U64 a) { const MemRegion *m = mem_region(a); return ((a - m->base) >> 12) + m->page0; }
/* Can a be in TempleOS's memory, and is it now? */
static inline Bool mem_place(U64 a) { const MemRegion *m = mem_region(a); return a - m->base < m->limit - m->base; }
static inline Bool mem_addr(U64 a) {
  const MemRegion *m = mem_region(a);
  return (a >= m->base && a < m->low_end) || (a >= m->high_base && a < m->limit);
}
#define RT_VARS_END 0x70000000UL   /* what a program of tosrun -o has itself ends below that */

void mem_init(void);
extern int mem_prot;               /* the PROT_ flags of TempleOS's memory */
/* 4 KiB aligned, RWX; so much of it is wanted, the rest is only room.
 * Without what: a program's data.  All of it is zero, unless somebody wrote
 * to what he had freed: what is wanted, with MEM_ZERO, for certain.
 * MEM_THIN: most of it will never be written to.  MEM_LITTLE: for a heap
 * that has little. */
enum { MEM_SYS = 1, MEM_CODE = 2, MEM_ZERO = 4, MEM_THIN = 8, MEM_LITTLE = 16 };
void *pages_alloc(I64 size, I64 want, int what);
Bool host_mem_left(I64 size);             /* for C code that needs much */
void *host_need(void *p);                 /* p; without memory (NULL) TOSRUN ends: for tosrun -o */
Bool pages_free(void *p, I64 used);       /* used: more than that was not written to; ALL_USED: who knows */
#define ALL_USED I64_MAX
Bool page_guard(U8 *page, Bool on);       /* a page below a stack, which can't be read */
extern U64 *page_guards;
static inline Bool page_guarded(U64 a) { const U64 n = mem_page(a); return page_guards[n >> 6] >> (n & 63) & 1; }
Bool in_mem_long(U64 a, U64 n);
/* Are there n bytes of TempleOS's memory at a, which can be read? */
static inline Bool in_mem(U64 a, U64 n) {
  const MemRegion *m = mem_region(a);
  if (!((a >= m->base && a <= m->low_end && n <= m->low_end - a) || (a >= m->high_base && a <= m->limit && n <= m->limit - a)))
    return FALSE;
  return n > 4096 ? in_mem_long(a, n) : !page_guarded(a) && !page_guarded(a + n - (n > 0));
}
U8 *disk_mem_new(I64 size);               /* for a RAM disk; or it throws 'OutMem' */
void disk_mem_del(U8 *p, I64 size);
Bool mem_for_data(U64 a, U64 n, Bool one);         /* are there n bytes at a that are a program's? */
void *low_mem_first(void);                /* a page of low memory, or NULL; once */
CHeapCtrl *heap_new(CTask *task, int what);
void heap_del(CHeapCtrl *hc);
CHeapCtrl *heap_of(void *task_or_heap);   /* NULL -> Fs->data_heap */

void *MAlloc(I64 size, CTask *mem_task);
void *CAlloc(I64 size, CTask *mem_task);
void Free(void *addr);
/* A new block for the pointer at _p in place of its old one: made first, for
 * without memory for it the pointer stays, and what it leads to. */
static inline void renew(void *_p, void *new) {
  void *old = *(void **)_p;
  *(void **)_p = new;
  Free(old);
}
I64 MSize(void *src);
I64 MSize2(void *src);
CHeapCtrl *MHeapCtrl(void *src);
void *MAllocIdent(void *src, CTask *mem_task);
void *CAllocAligned(I64 size, I64 alignment, CTask *mem_task, I64 misalignment);
void *MAllocAligned(I64 size, I64 alignment, CTask *mem_task, I64 misalignment);
U8 *StrNew(const U8 *buf, CTask *mem_task);
U8 *AStrNew(const U8 *buf);
void *ACAlloc(I64 size);
void *AMAlloc(I64 size);
void *AMAllocIdent(void *src);

/* C-side shorthands: allocate on the current task's heap */
#define kmalloc(n)  MAlloc((n), NULL)
#define kcalloc(n)  CAlloc((n), NULL)
#define kstrdup(s)  StrNew((const U8 *)(s), NULL)

/* ------------------------------------------------------------ tasks/arch (kernel/task.c, kernel/arch.S) */

/* Call HolyC code from C: args pushed so that args[0] is at [RBP+16]. */
I64 hc_call(void *fn, I64 argc, const I64 *args);
static inline I64 hc_call0(void *fn) { return hc_call(fn, 0, NULL); }
static inline I64 hc_call1(void *fn, I64 a) { return hc_call(fn, 1, &a); }
static inline I64 hc_call2(void *fn, I64 a, I64 b) { I64 v[2] = {a, b}; return hc_call(fn, 2, v); }
static inline I64 hc_call3(void *fn, I64 a, I64 b, I64 c) { I64 v[3] = {a, b, c}; return hc_call(fn, 3, v); }
static inline I64 hc_call4(void *fn, I64 a, I64 b, I64 c, I64 d) { I64 v[4] = {a, b, c, d}; return hc_call(fn, 4, v); }

/* ------------------------------------------------------------ exceptions (kernel/except.c) */

/* Exceptions.  HolyC `try` pushes a TempleOS CExcept on the current
 * task (SysTry).  C code uses KTRY, which queues the same kind of record
 * with hndlr_catch==EXCEPT_C_FRAME and a JmpBuf to resume at. */
typedef struct JmpBuf { U64 rip, rsp, rbp, rbx, r12, r13, r14, r15, rsi, rdi, r10, r11; } JmpBuf;
typedef struct ExceptFrame { CExcept q; JmpBuf jb; } ExceptFrame;
#define EXCEPT_C_FRAME (-1LL)
I64 except_setjmp(JmpBuf *j) __attribute__((returns_twice));
__attribute__((noreturn)) void except_longjmp(JmpBuf *j);
void except_push(ExceptFrame *f);
void except_pop(ExceptFrame *f);
__attribute__((noreturn)) void throw_(I64 ch);
__attribute__((noreturn)) void throw_ex(I64 ch, Bool no_log);
void PutExcept(Bool catch_it);
void except_report(void);

/* KTRY { ... } KCATCH { ... } KEND -- C-level try.  A throw unwinds to
 * the KCATCH block (Fs->except_ch holds the code); rethrow with
 * throw_(Fs->except_ch) to pass it on. */
#define KTRY { ExceptFrame _kf; except_push(&_kf); \
               if (!except_setjmp(&_kf.jb)) {
#define KCATCH except_pop(&_kf); } else {
#define KEND } }

/* ------------------------------------------------------------ printing (kernel/print.c) */

U8 *StrPrintJoin(U8 *dst, const U8 *fmt, I64 argc, const I64 *argv);
U8 *StrPrint(U8 *dst, const U8 *fmt, ...);     /* C varargs: every arg is 8 bytes */
U8 *MStrPrint(const U8 *fmt, ...);
U8 *CatPrint(U8 *dst, const U8 *fmt, ...);
void Print(const U8 *fmt, ...);
void PutS(const U8 *st);
void PutChars(U64 ch);
U8 *kfmt(const char *fmt, ...);                /* printf-style, on task heap */
#define I(x) ((I64)(x))                         /* cast helper for varargs */
I64 f2i(F64 d);
F64 i2f(I64 i);

/* ------------------------------------------------------------ strings (kernel/str.c) */

I64 StrLen(const U8 *s);
I64 StrCmp(const U8 *a, const U8 *b);
I64 StrICmp(const U8 *a, const U8 *b);
I64 StrNCmp(const U8 *a, const U8 *b, I64 n);
I64 StrNICmp(const U8 *a, const U8 *b, I64 n);
U8 *StrCpy(U8 *dst, const U8 *src);
U8 *StrFind(const U8 *needle, const U8 *haystack, I64 flags);
U8 *StrIMatch(const U8 *needle, const U8 *haystack);
U8 *StrMatch(const U8 *needle, const U8 *haystack);
I64 ToUpper(I64 ch);
I64 ToLower(I64 ch);
extern U32 char_bmp_alpha[16], char_bmp_alpha_numeric[16], char_bmp_alpha_numeric_no_at[16],
    char_bmp_word[16], char_bmp_dec_numeric[16], char_bmp_hex_numeric[16],
    char_bmp_white_space[16], char_bmp_non_eol_white_space[16], char_bmp_non_eol[16],
    char_bmp_printable[16], char_bmp_displayable[16], char_bmp_safe_dollar[16],
    char_bmp_zero_cr_nl_cursor[16], char_bmp_zero_tab_cr_nl_cursor[16],
    char_bmp_zero_tab_cr_nl_cursor_dollar[16], char_bmp_filename[16],
    char_bmp_lst[16], char_bmp_dec_numeric_dot[16];
static inline int Bt(const void *bits, I64 bit) { return (((const U8 *)bits)[bit >> 3] >> (bit & 7)) & 1; }
static inline int Bts(void *bits, I64 bit) { int r = Bt(bits, bit); ((U8 *)bits)[bit >> 3] |= 1 << (bit & 7); return r; }
static inline int Btr(void *bits, I64 bit) { int r = Bt(bits, bit); ((U8 *)bits)[bit >> 3] &= ~(1 << (bit & 7)); return r; }
static inline int Btc(void *bits, I64 bit) { int r = Bt(bits, bit); ((U8 *)bits)[bit >> 3] ^= 1 << (bit & 7); return r; }
I64 LBts(void *bits, I64 bit);
I64 LBtr(void *bits, I64 bit);
I64 LBtc(void *bits, I64 bit);
static inline I64 BEqu(void *bits, I64 bit, I64 val) { return val ? Bts(bits, bit) : Btr(bits, bit); }
static inline I64 LBEqu(void *bits, I64 bit, I64 val) { return val ? LBts(bits, bit) : LBtr(bits, bit); }
U64 BFieldExtU32(U8 *bf, I64 bit, I64 size);

/* ------------------------------------------------------------ hash tables (kernel/hash.c) */

CHashTable *HashTableNew(I64 size, CTask *mem_task);
I64 HashStr(const U8 *st);
CHash *HashFind(const U8 *needle, CHashTable *table, I64 mask, I64 instance);
CHash *HashSingleTableFind(const U8 *needle, CHashTable *table, I64 mask, I64 instance);
CHash **HashBucketFind(const U8 *needle, CHashTable *table);
void HashAdd(CHash *h, CHashTable *table);
void HashAddAfter(CHash *h, CHash *pred, CHashTable *table);
I64 HashRemDel(CHash *h, CHashTable *table, I64 instance);
void HashDel(CHash *h);
void HashTableDel(CHashTable *table);
I64 HashTablePurge(CHashTable *table);
CHashGeneric *HashGenericAdd(const U8 *name, I64 type, I64 v0, I64 v1, I64 v2, CTask *task);
I64 HashTypeNum(CHash *h);
I64 HashVal(CHash *h);

/* ------------------------------------------------------------ queues */

static inline void QueInit(void *h) { CQue *q = h; q->next = q->last = q; }
static inline void QueIns(void *e, void *pred) {
  CQue *en = e, *p = pred, *n = p->next;
  en->next = n; en->last = p; p->next = en; n->last = en;
}
static inline void QueInsRev(void *e, void *succ) {
  CQue *en = e, *s = succ, *p = s->last;
  en->next = s; en->last = p; p->next = en; s->last = en;
}
static inline void QueRem(void *e) {
  CQue *en = e, *n = en->next, *p = en->last;
  p->next = n; n->last = p;
}

/* ------------------------------------------------------------ misc */

__attribute__((noreturn)) void Panic(const char *msg, ...);
__attribute__((noreturn)) void tosrun_exit(int status);  /* from any thread */
__attribute__((noreturn)) void tosrun_close(void);     /* the same, but the user wants it */
__attribute__((noreturn)) void tosrun_exit_sig(int sig);
__attribute__((noreturn)) void no_start(const char *why);
void tosrun_at_exit(void (*fn)(void));
void tosrun_cleanup(void);
void signals_init(void);
void signals_undo(void);
void signals_no_pipe(void);
void signals_no_limit(void);
void tosrun_dbg(const char *fmt, ...);        /* to stderr when verbose */
F64 tS(void);
I64 GetTSC(void);
void host_log(const char *fmt, ...);            /* always to stderr */

#endif
