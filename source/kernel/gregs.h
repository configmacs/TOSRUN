/* gregs.h --- the registers in a signal's ucontext_t.  Goes before tosrun.h. */
#ifndef TOSRUN_GREGS_H
#define TOSRUN_GREGS_H
#include <signal.h>
#include <ucontext.h>

/* glibc names the saved registers REG_RIP ...; TempleOS's REG_ defines
 * (in tosrun.h) use the same names for other things.  Keep the indices. */
enum {
  G_RBP = REG_RBP, G_RSP = REG_RSP, G_RIP = REG_RIP, G_RAX = REG_RAX, G_RCX = REG_RCX, G_RDX = REG_RDX,
  G_RSI = REG_RSI, G_RDI = REG_RDI, G_R8 = REG_R8, G_TRAPNO = REG_TRAPNO, G_ERR = REG_ERR, G_EFL = REG_EFL,
  G_RBX = REG_RBX, G_R9 = REG_R9, G_R10 = REG_R10, G_R11 = REG_R11, G_R12 = REG_R12, G_R13 = REG_R13,
  G_R14 = REG_R14, G_R15 = REG_R15
};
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

/* The AC flag does nothing at ring 0, where TempleOS runs, and a POPFD of
 * any number can set it.  At ring 3 each access that is not aligned is a
 * fault then, in C code and in a signal handler too: so it is taken back
 * at the first one.  TRUE: that was this fault. */
#define FL_AC 0x40000ULL
static inline int ac_off(greg_t *g) {
  if (!(g[G_EFL] & FL_AC)) return 0;
  __builtin_ia32_writeeflags_u64(__builtin_ia32_readeflags_u64() & ~FL_AC);
  g[G_EFL] &= ~FL_AC;
  return g[G_TRAPNO] == 17;
}
#endif
