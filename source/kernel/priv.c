/* priv.c --- what TempleOS code does that a user process may not.
 *
 * TempleOS runs everything at ring 0.  Here the privileged instructions
 * that it may use (port I/O for the emulated PC, CLI/STI, HLT, ...) fault,
 * and the signal handler (crash.c, rt/fault.c) has them done here. */
#include "gregs.h"
#include "../tosrun.h"
#include "kernel.h"

I64 port_in(I64 port, I64 size);
void port_out(I64 port, I64 val, I64 size);

#ifdef TOSRUN_RT
extern U8 *tosrun_idt[256] __attribute__((weak));
#define IDT(n) (&tosrun_idt[0] ? tosrun_idt[n] : NULL)
#else
extern U8 *tosrun_idt[256];        /* irq.c: what IntEntrySet() gave */
#define IDT(n) tosrun_idt[n]
#endif

/* INT n for a vector with a handler (IntEntrySet): what the CPU does,
 * with the user mode selectors, so the handler's IRET comes back. */
static Bool emulate_int(greg_t *g) {
  U8 *ip = (U8 *)g[G_RIP];
  if (ip[0] != 0xCD || (g[G_ERR] & 7) != 2 || (U64)(g[G_ERR] >> 3) != ip[1]) return FALSE;
  U8 *hndlr = IDT(ip[1]);
  if (!hndlr) return FALSE;
  U64 *sp = (U64 *)(g[G_RSP] & ~15ULL);
  if (!stk_there((U64)(sp - 5), 40)) return FALSE;
  *--sp = 0x2B;                       /* SS: __USER_DS */
  *--sp = g[G_RSP];
  *--sp = g[G_EFL];
  *--sp = 0x33;                       /* CS: __USER_CS */
  *--sp = g[G_RIP] + 2;
  g[G_RSP] = (U64)sp;
  g[G_RIP] = (U64)hndlr;
  return TRUE;
}

/* ------------------------------------------------------------ rings
 *
 * TempleOS runs at ring 0, and so does its code here, as far as it can
 * tell.  Demo/Lectures/Ring3.HC goes to ring 3 and back by IRETQ with
 * TempleOS's GDT selectors, which mean nothing to Linux: the IRETQ
 * faults and is done here, and the ring it went to is kept per CPU.  In
 * ring 3, CLI, STI and LTR raise #GP as on the CPU: through the handler
 * IntEntrySet() gave, on the TSS's ring 0 stack. */
static __thread int vcpl;

static Bool ring0_gp(greg_t *g) {
  U8 *hndlr = IDT(13);
  if (!hndlr) return FALSE;
  CTSS *tss = Gs ? Gs->tss : NULL;
  U64 *sp = (U64 *)((tss && tss->rsp0 ? (U64)tss->rsp0 : g[G_RSP] - 256) & ~15ULL);
  if (!stk_there((U64)(sp - 6), 48)) return FALSE;
  *--sp = offsetof(CGDT, ds_ring3) + 3;           /* SS */
  *--sp = g[G_RSP];
  *--sp = g[G_EFL];
  *--sp = offsetof(CGDT, cs64_ring3) + 3;         /* CS */
  *--sp = g[G_RIP];                               /* the instruction that faulted */
  *--sp = 0;                                      /* error code */
  g[G_RSP] = (U64)sp;
  g[G_RIP] = (U64)hndlr;
  vcpl = 0;
  return TRUE;
}

static Bool iretq(greg_t *g) {
  U64 *sp = (U64 *)g[G_RSP];
  if (!stk_there((U64)sp, 40)) return FALSE;
  U64 rip = sp[0], cs = sp[1], fl = sp[2], rsp = sp[3];
  if (!is_hc_code(rip)) return FALSE;     /* back into TempleOS code only */
  vcpl = cs & 3;
  g[G_RIP] = rip;
  g[G_RSP] = rsp;
  g[G_EFL] = (g[G_EFL] & ~0xCD5ULL) | (fl & 0xCD5);       /* arithmetic flags and DF */
  return TRUE;
}

/* TRUE: done, and RIP moved past it (or to where it goes). */
Bool emulate_priv(greg_t *g) {
  U8 *ip = (U8 *)g[G_RIP];
  if (!is_hc_code((U64)ip)) return FALSE;                 /* TempleOS code only */
  if (emulate_int(g)) return TRUE;
  I64 n = 0, opsz = 4, port, rex = 0;
  U64 mask;
  if (ip[n] == 0x66) { opsz = 2; n++; }
  if ((ip[n] & 0xF0) == 0x40) rex = ip[n++];                             /* REX */
  mask = opsz == 2 ? 0xFFFF : 0xFFFFFFFF;
  switch (ip[n++]) {
    case 0xCF:                                                           /* IRETQ */
      return rex & 8 ? iretq(g) : FALSE;
    case 0x8E:                                                           /* MOV Sreg,r16 */
      if (ip[n++] >> 6 != 3) return FALSE;
      break;                     /* a TempleOS selector: no segment to load */
    case 0xE4: port = ip[n++]; goto in8;                                 /* IN AL,imm8 */
    case 0xEC: port = g[G_RDX] & 0xFFFF;                                 /* IN AL,DX */
    in8:
      g[G_RAX] = (g[G_RAX] & ~0xFFULL) | (port_in(port, 1) & 0xFF);
      break;
    case 0xE5: port = ip[n++]; goto in_wide;                             /* IN eAX,imm8 */
    case 0xED: port = g[G_RDX] & 0xFFFF;                                 /* IN eAX,DX */
    in_wide:
      if (opsz == 2)
        g[G_RAX] = (g[G_RAX] & ~0xFFFFULL) | (port_in(port, 2) & 0xFFFF);
      else
        g[G_RAX] = (U32)port_in(port, 4);
      break;
    case 0xE6: port_out(ip[n++], g[G_RAX] & 0xFF, 1); break;             /* OUT imm8,AL */
    case 0xE7: port_out(ip[n++], g[G_RAX] & mask, opsz); break;          /* OUT imm8,eAX */
    case 0xEE: port_out(g[G_RDX] & 0xFFFF, g[G_RAX] & 0xFF, 1); break;   /* OUT DX,AL */
    case 0xEF: port_out(g[G_RDX] & 0xFFFF, g[G_RAX] & mask, opsz); break;
    case 0xFA: case 0xFB:                                                /* CLI, STI */
      if (vcpl == 3) return ring0_gp(g);
      if (ip[n - 1] == 0xFA && IRQ_CLI(g)) return TRUE;
      break;
    case 0xF4: break;                                                    /* HLT: an IRQ came */
    case 0x0F:
      switch (ip[n++]) {
        case 0x00:                                                       /* LTR r16 */
          if ((ip[n] >> 3 & 7) != 3 || ip[n] >> 6 != 3) return FALSE;
          n++;
          if (vcpl == 3) return ring0_gp(g);
          break;
        case 0x08: case 0x09: break;                                     /* INVD, WBINVD */
        case 0x30: break;                                                /* WRMSR */
        case 0x32: g[G_RAX] = 0; g[G_RDX] = 0; break;                    /* RDMSR */
        default: return FALSE;
      }
      break;
    default: return FALSE;
  }
  g[G_RIP] += n;
  return TRUE;
}

void emulate_ring0(void) { vcpl = 0; }
