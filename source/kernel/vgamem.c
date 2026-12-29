/* vgamem.c --- text.vga_alias: the screen's memory, for programs that
 * draw in it directly.
 *
 * As at 0xA0000 of a VGA with 16 colors there are 64 KiB, of which the
 * screen shows the first 38400 bytes, a bit for each pixel.  A write to
 * them goes to all the planes that the map mask register names, a read
 * gets the first plane, so they are no memory: each access faults, and is
 * done here.  What most code has, a MOV of a register or a number and
 * [REP] STOS and MOVS (MemSet(), MemCpy()), is done at once.  Any other
 * instruction runs by itself, as a single step, and the register that it
 * has its address from leads it to a copy of the bytes, meanwhile.  If
 * this is no instruction that is known here, there is memory at its
 * address for the time of the step (for all CPUs, so they can lose what
 * they write in that moment); and if it is not known what it writes, it
 * runs twice: the first time over the opposite of each bit that a read
 * gets, then over those bits.  What it left as it was both times it has
 * not written. */
#include "gregs.h"
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include "../tosrun.h"
#include "kernel.h"
#include "../host/host.h"

#define WIN_SIZE 0x10000
#define SCRN_SIZE (GR_WIDTH * GR_HEIGHT / 8)
#define SCRN_PAGES ((SCRN_SIZE + 4095) & ~4095)
#define FL_TF 0x100
#define FL_DF 0x400

static U8 *win;
static U8 win_lock;                /* the memory is there for one CPU at a time; and vga_mem's planes */

/* It is there from the first call on; NULL: the host has no memory. */
U8 *vga_win(void) {
  RT_NEED(vga_step);               /* rt/fault.c */
  RT_NEED(vga_fault);
  if (win) return win;
  U8 *p = mmap(NULL, 3 * WIN_SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) return NULL;
  p += WIN_SIZE;                   /* nothing just before it, nor just behind it */
  madvise(p, SCRN_PAGES, MADV_DONTDUMP);        /* so it stays a mapping of its own: quicker to open and close */
  mprotect(p + SCRN_PAGES, WIN_SIZE - SCRN_PAGES, PROT_READ | PROT_WRITE);       /* what the screen never shows */
  return win = p;
}

Bool vga_has(U64 a, I64 n) { return win && a - (U64)win < WIN_SIZE && n <= (I64)((U64)win + WIN_SIZE - a); }

/* ------------------------------------------------------------ at once */

static inline U64 *reg(greg_t *g, I64 r) {
  static const U8 at[16] = {G_RAX, G_RCX, G_RDX, G_RBX, G_RSP, G_RBP, G_RSI, G_RDI,
                            G_R8, G_R9, G_R10, G_R11, G_R12, G_R13, G_R14, G_R15};
  return (U64 *)&g[at[r]];
}

/* All of it on the screen? */
static inline Bool on_scrn(U64 at, U64 n) { return at < SCRN_SIZE && n <= SCRN_SIZE - at; }

/* MOV [mem],reg or MOV [mem],number. */
static Bool mov_done(greg_t *g) {
  const U8 *p = (U8 *)g[G_RIP];
  I64 size = 4, rex = 0;
  U64 a = 0, v;
  if (*p == 0x66) size = 2, p++;
  if ((*p & 0xF0) == 0x40) rex = *p++;
  const U8 op = *p++;
  if ((op | 1) != 0x89 && (op | 1) != 0xC7) return FALSE;
  const U8 m = *p++, mod = m >> 6, r = m >> 3 & 7;
  U8 base = m & 7;
  if (mod == 3 || (op >= 0xC6 && r) || (!mod && base == 5)) return FALSE;
  if (!(op & 1)) size = 1;
  else if (rex & 8) size = 8;
  if (base == 4) {                 /* a SIB byte */
    const U8 s = *p++;
    const I64 idx = (s >> 3 & 7) | (rex & 2) << 2;
    if (idx != 4) a = *reg(g, idx) << (s >> 6);
    base = s & 7;
  }
  if (!mod && base == 5) a += *(const I32 *)p, p += 4;
  else {
    a += *reg(g, base | (rex & 1) << 3);
    if (mod == 1) a += *(const I8 *)p++;
    else if (mod == 2) a += *(const I32 *)p, p += 4;
  }
  if (op >= 0xC6) {
    if (size == 1) v = *p++;
    else if (size == 2) v = *(const U16 *)p, p += 2;
    else v = *(const I32 *)p, p += 4;
  } else if (size == 1 && !rex && r >= 4) v = *reg(g, r - 4) >> 8;          /* AH, CH, DH, BH */
  else v = *reg(g, r | (rex & 4) << 1);
  a -= (U64)win;
  if (!on_scrn(a, size)) return FALSE;
  spin_lock_bit(&win_lock, 0);
  vga_bits_put(a, (U8 *)&v, size);
  spin_unlock_bit(&win_lock, 0);
  g[G_RIP] = (U64)p;
  return TRUE;
}

/* The bytes to write next, at most n; how many there are. */
static I64 string_from(U8 *buf, U64 si, U64 to, I64 n, I64 size) {
  const U64 at = si - (U64)win;
  if (at < WIN_SIZE) {             /* from the screen: byte by byte, so a copy to just past it repeats it */
    if (to - si < (U64)n) n = size;
    if (!on_scrn(at, n)) return 0;
    vga_bits_get(buf, at, n);
    return n;
  }
  struct iovec l = {buf, (size_t)n}, r = {(void *)si, (size_t)n};
  n = syscall(SYS_process_vm_readv, getpid(), &l, 1, &r, 1, 0);          /* it may not be there */
  return n > 0 ? n & -size : 0;
}

/* STOS and MOVS, up to where it can go on. */
static Bool string_done(greg_t *g) {
  const U8 *p = (U8 *)g[G_RIP];
  Bool rep = FALSE;
  I64 size = 4, done = 0, n;
  U8 buf[4096];
  if (*p == 0x66) size = 2, p++;
  if (*p == 0xF3 || *p == 0xF2) rep = TRUE, p++;
  if (*p == 0x66) size = 2, p++;
  if ((*p & 0xF0) == 0x40) size = *p++ & 8 ? 8 : size;
  const U8 op = *p++;
  const Bool movs = (op | 1) == 0xA5;
  if ((!movs && (op | 1) != 0xAB) || g[G_EFL] & FL_DF) return FALSE;
  if (!(op & 1)) size = 1;
  U64 to = g[G_RDI], at = to - (U64)win, cnt = rep ? (U64)g[G_RCX] : 1;
  if (at >= SCRN_SIZE) return FALSE;
  if (cnt > (SCRN_SIZE - at) / size) cnt = (SCRN_SIZE - at) / size;
  if (!movs)
    for (I64 i = 0; i < (I64)sizeof buf; i += size) memcpy(buf + i, &g[G_RAX], size);
  spin_lock_bit(&win_lock, 0);
  for (const I64 all = cnt * size; done < all; done += n) {
    n = MinI64(all - done, sizeof buf);
    if (movs && !(n = string_from(buf, g[G_RSI] + done, to + done, n, size))) break;
    vga_bits_put(at + done, buf, n);
  }
  spin_unlock_bit(&win_lock, 0);
  if (!done) return FALSE;
  g[G_RDI] += done;
  if (movs) g[G_RSI] += done;
  if (rep) g[G_RCX] -= done / size;
  if (!rep || !g[G_RCX]) g[G_RIP] = (U64)p;
  return TRUE;
}

/* ------------------------------------------------------------ as a single step */

/* What it may reach: less than 64 bytes before the address that faulted,
 * if that is the start of its second page, and FXSAVE's 512 behind it. */
#define STEP_BEFORE 64
#define STEP_BYTES 640

static __thread struct {
  I32 run;                         /* 0: none, 2: the last one */
  I32 base;                        /* the register whose value is changed; -1: none, win is open */
  I32 size;                        /* the bytes that it writes from the address on; -1: not known */
  Bool load;                       /* it loads the register, all of it */
  U64 off;                         /* what the register has more than it should */
  I64 at, n, a;                    /* the bytes that it may reach, and the address, as offsets in win */
  U8 *mem;                         /* they are here */
  gregset_t g;                     /* before it */
  U64 blocked;                     /* the signals */
  struct _libc_fpstate fp;
  U8 was[STEP_BYTES], other[STEP_BYTES];     /* what a read gets; what the first run left */
  U8 room[STEP_BYTES + 64] __attribute__((aligned(64)));
} step;

/* Set step.base and step.size for the instruction at RIP: a register
 * that it has its address from and uses for nothing else. */
static void step_look(greg_t *g, U64 a) {
  const U8 *p = (U8 *)g[G_RIP];
  I64 rex = 0, size = 4, wr, used = 0;       /* used: a bit for each register that the opcode implies */
  Bool sub = FALSE;                /* the register field is a part of the opcode */
  step.base = step.size = -1;
  step.load = FALSE;
  for (;; p++)
    if (*p == 0x66) size = 2;
    else if (*p != 0xF0 && *p != 0xF2 && *p != 0xF3) break;
  if ((*p & 0xF0) == 0x40) rex = *p++;
  if (rex & 8) size = 8;
  U8 op = *p++;
  if ((op & 0xFC) == 0xA4 || (op & 0xFC) == 0xAC) {      /* MOVS, CMPS, LODS, SCAS: reads */
    const Bool si = vga_has(g[G_RSI], 1), di = vga_has(g[G_RDI], 1);
    if (op >= 0xAE ? !di : op >= 0xAC ? !si : si == di || (di && op <= 0xA5)) return;
    step.base = op >= 0xAE || (op < 0xAC && di) ? 7 : 6;
    step.size = 0;
    return;
  }
  Bool load = FALSE;               /* MOV, MOVZX, MOVSX to 32 or 64 bits */
  if (op == 0x0F) {
    op = *p++;
    load = (op & 0xF6) == 0xB6 && size > 2;
    if (op == 0xAB || op == 0xB3 || op == 0xBB) wr = size;                    /* BTS, BTR, BTC */
    else if (op == 0xBA) sub = TRUE, wr = (*p >> 3 & 7) > 4 ? size : 0;
    else if ((op | 1) == 0xC1) wr = op & 1 ? size : 1;                        /* XADD */
    else if (op == 0xA3 || op == 0xAF || (op & 0xF0) == 0x40 || (op & 0xF6) == 0xB6 || op == 0xB8 || (op | 1) == 0xBD) wr = 0;
    else if ((op >= 0x10 && op <= 0x17) || (op >= 0x28 && op <= 0x2F) || (op >= 0x51 && op <= 0x7F) || op >= 0xD0) wr = -1;
    else return;
  } else {
    const I64 r = *p >> 3 & 7;
    load = (op == 0x8B || op == 0x63) && size > 2;
    if (!(op & 1)) size = 1;
    if (op < 0x40 && (op & 7) < 4) wr = op & 2 || op >= 0x38 ? 0 : size;      /* ADD to CMP */
    else if (op == 0x63 || (op | 2) == 0x6B || (op | 1) == 0x85 || (op | 1) == 0x8B) wr = 0;
    else if (op >= 0x86 && op <= 0x89) wr = size;                             /* XCHG, MOV */
    else if (op >= 0x80 && op <= 0x83) sub = TRUE, wr = r == 7 ? 0 : size;
    else if ((op | 1) == 0xC1 || (op & 0xFC) == 0xD0) sub = TRUE, wr = size, used = 1 << 1;     /* shifts, by CL */
    else if ((op | 1) == 0xC7 && !r) sub = TRUE, wr = size;
    else if ((op | 1) == 0xF7) sub = TRUE, wr = r == 2 || r == 3 ? size : 0, used = r > 3 ? 1 << 0 | 1 << 2 : 0;
    else if ((op | 1) == 0xFF && r < 2) sub = TRUE, wr = size;
    else return;
  }
  const U8 m = *p++, mod = m >> 6;
  I64 base = m & 7, r = (m >> 3 & 7) | (rex & 4) << 1;
  if (mod == 3) return;
  if (base == 4) {
    const I64 idx = (*p >> 3 & 7) | (rex & 2) << 2;
    base = *p & 7;
    if (idx != 4) used |= 1 << idx;
  }
  if (base == 5 && !mod) return;                    /* none, or RIP */
  base |= (rex & 1) << 3;
  if (load && r == base) step.load = TRUE;
  else if (!sub) used |= 1 << r | (rex ? 0 : 1 << (r & 3));          /* and AH, CH, DH, BH */
  if (used >> base & 1) return;
  step.base = (I32)base;
  if (a & 4095) step.size = (I32)wr;                /* else it may start in the page before */
}

static void step_mem(const U8 *from, U8 flip) {
  for (I64 i = 0; i < step.n; i++) step.mem[i] = from[i] ^ flip;
}

/* FALSE: there is no way to do it. */
static Bool step_begin(ucontext_t *uc, U64 addr) {
  greg_t *g = uc->uc_mcontext.gregs;
  U64 *mask = (U64 *)&uc->uc_sigmask;
  step.a = addr - (U64)win;
  step_look(g, addr);
  step.at = MaxI64(step.a - STEP_BEFORE, 0);
  step.n = MinI64(SCRN_PAGES - step.at, step.size < 0 ? STEP_BYTES : STEP_BEFORE + 8);
  const I64 shown = ClampI64(SCRN_SIZE - step.at, 0, step.n);
  if (shown < step.n) step.base = step.size = -1;   /* what does not show is memory, in win */
  if (step.base < 0) {
    if (mprotect(win, SCRN_PAGES, PROT_READ | PROT_WRITE)) return FALSE;
    step.mem = win + step.at;
    memcpy(step.was + shown, step.mem + shown, step.n - shown);
  } else step.mem = step.room + (step.at & 63);
  vga_bits_get(step.was, step.at, shown);
  memcpy(step.g, g, sizeof step.g);
  if (uc->uc_mcontext.fpregs) step.fp = *uc->uc_mcontext.fpregs;
  step.blocked = *mask;
  *mask |= ~(1UL << (SIGSEGV - 1) | 1UL << (SIGBUS - 1) | 1UL << (SIGFPE - 1) | 1UL << (SIGILL - 1) | 1UL << (SIGTRAP - 1));
  g[G_EFL] |= FL_TF;
  step.off = (U64)step.mem - ((U64)win + step.at);
  if (step.base >= 0) *reg(g, step.base) += step.off;
  step.run = step.size < 0 ? 1 : 2;
  step_mem(step.was, step.run == 1 ? 0xFF : 0);
  return TRUE;
}

/* The signal of a fault, or the trap at the end of a step.  TRUE: it was
 * no more than that. */
Bool vga_step(int sig, void *uc_) {
  if (!step.run) return FALSE;
  ucontext_t *uc = uc_;
  greg_t *g = uc->uc_mcontext.gregs;
  if (step.run++ == 1) {           /* or a fault: then the second run has it too, if it is one */
    memcpy(step.other, step.mem, step.n);
    step_mem(step.was, 0);
    memcpy(g, step.g, sizeof step.g);
    g[G_EFL] |= FL_TF;
    if (step.base >= 0) *reg(g, step.base) += step.off;
    if (uc->uc_mcontext.fpregs) *uc->uc_mcontext.fpregs = step.fp;
    return TRUE;
  }
  const Bool done = sig == SIGTRAP && g[G_TRAPNO] == 1;
  const I64 shown = ClampI64(SCRN_SIZE - step.at, 0, step.n);
  if (step.base >= 0 && !(step.load && done)) *reg(g, step.base) -= step.off;
  if (step.size > 0 && done) vga_bits_put(step.a, step.mem + step.a - step.at, step.size);
  else if (step.size < 0)
    for (I64 i = 0, k; i < shown; i = k + 1) {
      for (k = i; k < shown && (step.other[k] != (U8)~step.was[k] || step.mem[k] != step.was[k]); k++);
      if (k > i) vga_bits_put(step.at + i, step.mem + i, k - i);
    }
  if (step.base < 0) mprotect(win, SCRN_PAGES, PROT_NONE);
  step.run = 0;
  spin_unlock_bit(&win_lock, 0);
  *(U64 *)&uc->uc_sigmask = step.blocked;
  if (step.g[G_EFL] & FL_TF) return FALSE;       /* it is one for the debugger, too */
  g[G_EFL] &= ~FL_TF;
  return done;
}

/* A page fault at a.  TRUE: it goes on. */
Bool vga_fault(void *uc_, U64 a) {
  ucontext_t *uc = uc_;
  greg_t *g = uc->uc_mcontext.gregs;
  if (!win || a - (U64)win >= SCRN_PAGES || g[G_TRAPNO] != 14 || g[G_ERR] & 16) return FALSE;      /* 16: code there */
  if (!(g[G_EFL] & FL_TF) && (mov_done(g) || string_done(g))) return TRUE;
  spin_lock_bit(&win_lock, 0);
  if (step_begin(uc, a)) return TRUE;
  spin_unlock_bit(&win_lock, 0);
  return FALSE;
}
