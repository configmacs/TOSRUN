/* rt.h --- TOSRUN's kernel in the programs that tosrun -o makes.
 *
 * Such a program has no TOSRUN around it, so it brings the parts of the
 * kernel that it uses: the C code of source/kernel and source/hc, compiled
 * a second time with TOSRUN_RT defined, and that of source/rt, which takes
 * the place of source/host and of the C library.  source/host/link.c picks
 * the parts, function by function, by what refers to what.  These macros
 * tell it more than the code itself does. */
#ifndef TOSRUN_RT_H
#define TOSRUN_RT_H

/* The function this is in needs sym, though the code does not show it:
 * other files call sym only if the program has it (RT_WEAK). */
#define RT_NEED(sym) __asm__ volatile(".reloc ., R_X86_64_NONE, " #sym)
/* ... and a HolyC function of TempleOS's. */
#define RT_NEED_HC(name) __asm__ volatile(".reloc ., R_X86_64_NONE, \"hc." name "\"")
/* This file calls the function sym, but that does not put it in the
 * program; it is NULL there without. */
#define RT_WEAK(sym) __typeof__(sym) sym __attribute__((weak))

/* A string that is HolyC code: the program gets what its words name, as
 * for the strings of HolyC code. */
#define HC_TEXT(s) ((U8 *)("\x1F\x1F" s) + 2)

/* Done before the program starts, in the order of the numbers, if sym is
 * in it; _HC: if its HolyC code refers to sym; _CON: if it is one without
 * graphics; _FUN: if it has TempleOS's HolyC function sym. */
#define RT_INIT_(num, how, sym, fn)                                                                     \
  static void fn(void);                                                                                 \
  static void (*const fn##_p)(void) __attribute__((used, section(".rtinit." #num "." how #sym))) = fn;  \
  static void fn(void)
#define RT_INIT(num, sym) RT_INIT_(num, "", sym, init_##sym)
#define RT_INIT_HC(num, sym) RT_INIT_(num, "+", sym, init_hc_##sym)
#define RT_INIT_CON(num, sym) RT_INIT_(num, "-", sym, init_con_##sym)
#define RT_INIT_FUN(num, sym) RT_INIT_(num, "=", sym, init_fun_##sym)

/* C2HC(): what c2hc() makes at run time, for a function of up to six
 * integers.  HC_THUNK() goes with the function, which needs `used` if it
 * is static; ret: how to widen the result. */
#define HC_THUNK(fn, nargs, ret)                                                                        \
  __asm__(".pushsection .text.hc_" #fn ",\"ax\",@progbits\n"                                            \
          ".globl hc_" #fn "\n.type hc_" #fn ",@function\nhc_" #fn ":\n"                                \
          " push %rbp\n mov %rsp,%rbp\n push %rsi\n push %rdi\n push %r10\n push %r11\n and $-16,%rsp\n" \
          " .if " #nargs " > 0\n mov 16(%rbp),%rdi\n .endif\n"                                          \
          " .if " #nargs " > 1\n mov 24(%rbp),%rsi\n .endif\n"                                          \
          " .if " #nargs " > 2\n mov 32(%rbp),%rdx\n .endif\n"                                          \
          " .if " #nargs " > 3\n mov 40(%rbp),%rcx\n .endif\n"                                          \
          " .if " #nargs " > 4\n mov 48(%rbp),%r8\n .endif\n"                                           \
          " .if " #nargs " > 5\n mov 56(%rbp),%r9\n .endif\n"                                           \
          " xor %eax,%eax\n call " #fn "\n" HC_RET_##ret                                                \
          " lea -32(%rbp),%rsp\n pop %r11\n pop %r10\n pop %rdi\n pop %rsi\n pop %rbp\n ret $8*" #nargs "\n" \
          ".size hc_" #fn ",.-hc_" #fn "\n.popsection")
#define HC_RET_v ""
#define HC_RET_i ""
#define HC_RET_p ""
#define HC_RET_B " movzbl %al,%eax\n"
#define C2HC(fn, args, ret) ({ extern U8 hc_##fn[]; hc_##fn; })

/* ------------------------------------------------------------ what programs do without */

/* The debugger, break points, interrupts between CPUs. */
static inline Bool hw_faulting(CTask *task) { return FALSE; }
static inline void hw_fault_unwound(void *rbp) {}
static inline void bpts_live(CTask *t, Bool on) {}
static inline void Dbg_hook(void) {}
/* Jobs from the host's command line. */
static inline U8 *prog_host_file(void) { return NULL; }
static inline void prog_cmd_line(void) {}
static inline void prog_typed(const U8 *st) {}
static inline Bool prog_unattended(void) { return TRUE; }
#define tosrun_dbg(...) ((void)0)

/* ------------------------------------------------------------ source/rt */

extern CTask *rt_task;             /* the program's */
void rt_timer(void);               /* sched.c: jiffies tick by themselves from now on */
void rt_tsc(void);                 /* glbls.c: measure cnts.time_stamp_freq */
void rt_show(void);                /* x11.c: there is something new to show */
void rt_signals(void);             /* main.c: one that ends the program goes through tosrun_exit() from now on */
const U8 *rt_fun_at(const U8 *addr, I64 *off);     /* the HolyC function there, or NULL */
void *rt_fun(const U8 *name);      /* ... of that name */
#endif
