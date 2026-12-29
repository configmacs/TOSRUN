/* gen.c --- x86-64 code for HolyC, made when all of a function is known.
 *
 * Values are calculated in registers that a HolyC function may change:
 * RAX, RBX, R8 and R9 (the pool; RCX and RDX only help within one
 * operation), and F64s in XMM0-XMM7.  Variables may be in RSI, RDI and
 * R10-R15 (regs.c), which a function keeps for its caller, and F64s in
 * XMM8-XMM15, which nobody keeps (xvars_out()).
 *
 * g(n, r) calculates n in register r, and gx(n, x) in XMM register x.
 * p->busy are the registers of the pool that hold something: what is
 * calculated meanwhile leaves them alone.  A node says how many registers
 * it needs (look()), and if fewer are left, those that are busy go to the
 * stack for as long as that takes (room()).  So there is always one when
 * a function here takes one.
 *
 * The order of things is TempleOS's, as far as it can be told:  a op b
 * calculates a, then b.  But a variable, or memory whose address needs no
 * calculation, is part of the instruction that does op, so it is read
 * after b is calculated (late()): i+(i=5) is 10.  And a variable in a
 * register has 64 bits, whatever its class.  Which are in registers in
 * TempleOS is known (tvar), and what depends on it goes by that. */
#include "emit.h"
#include <math.h>

#define POOL (BIT(RAX) | BIT(RBX) | BIT(R8) | BIT(R9))
#define XPOOL 0xFFu

/* ------------------------------------------------------------ runtime helpers */

static U8 *rt_pow_t, *big_sin_t, *big_cos_t, *big_tan_t;
/* Made once, by whichever CPU compiles the first use. */
static void *helper(U8 **slot, void *fn, I64 nargs, const char *at, char rt) {
  U8 *t = __atomic_load_n(slot, __ATOMIC_ACQUIRE), *none = NULL;
  if (t) return t;
  t = native_thunk_raw(fn, nargs, at, rt, nargs * 8);
  if (!__atomic_compare_exchange_n(slot, &none, t, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return none;
  return t;   /* (a thunk that loses the race stays unused) */
}
extern U8 *intrin_helper(I64 ic);   /* exe.c */

/* ------------------------------------------------------------ nodes */

static Bool sgn(CHashClass *c) {
  I64 r = cls_raw(c);
  return r == RT_I8 || r == RT_I16 || r == RT_I32 || r == RT_I64;
}
static Bool isf(CHashClass *c) { return !c->ptr_stars_cnt && cls_raw(c) == RT_F64; }
static Bool isu(CHashClass *c) { I64 r = cls_raw(c); return r != RT_F64 && (r & RTF_UNSIGNED); }
static Bool node_uns(Node *n) { I64 r = node_raw(n); return r != RT_F64 && (r & RTF_UNSIGNED); }

/* How many bytes one in memory has: 1, 2, 4 or 8.  A variable that is in
 * a register in TempleOS has 64 bits, also where it is not in one here,
 * and x(U16) all of them. */
static I64 msize(Node *n) { return n->tvar ? 8 : cls_val_size(n->cls); }
/* And how many are stored: of a U0 it is 4, as in TempleOS. */
static I64 store_size(Node *n) { return !n->tvar && cls_raw(n->cls) <= RT_U0 ? 4 : msize(n); }

/* A typecast of a value changes nothing in it. */
static Node *strip(Node *n) {
  while (n->kind == N_CAST) n = n->a;
  return n;
}
/* The same for all that nothing is left of in TempleOS's code: ToI64(x) of
 * a smaller x that is in a register there, too. */
static Node *skip_nops(Node *n) {
  while (n->kind == N_CAST && n->op == IC_NOP1) n = n->a;
  return n->kind == N_INTRIN && n->op == IC_TO_I64 && n->args[0]->tvar ? n->args[0] : n;
}

static I64 const_bits(Node *n) { return n->kind == N_FNUM ? f2i(n->fval) : n->kind == N_STR ? (I64)n->str : n->ival; }
/* A constant that is an address: that of the thing at const_base(). */
static I64 const_base(Node *n) { return n->kind == N_STR ? (I64)n->str : n->kind == N_NUM && n->is_addr ? n->base : 0; }
static Bool is_const(Node *n) { return n->kind == N_NUM || n->kind == N_FNUM || n->kind == N_STR; }
static Bool is_imm(Node *n) { return is_const(n) && fits32(const_bits(n)); }
static Bool is_num(Node *n) { return n->kind == N_NUM && !n->is_addr; }

/* A variable or memory whose value is wanted, not its address. */
static Bool is_scalar(Node *n) { return node_is_lval(n) && !by_address(n); }
/* One that an instruction of 64 bits can use as it is. */
static Bool is_mem64(Node *n) { return is_scalar(n) && !n->rvar && !n->xvar && msize(n) == 8; }

/* The bit of a variable's register in rd and wr, or 0. */
static U32 var_bit(Node *n) { return n->rvar ? BIT(n->rvar) : n->xvar ? BIT(16 + n->xvar) : 0; }

/* v as a variable of this class holds it. */
static I64 extended(I64 v, CHashClass *cls) {
  switch (cls_val_size(cls)) {
    case 1: return sgn(cls) ? (I64)(I8)v : (I64)(U8)v;
    case 2: return sgn(cls) ? (I64)(I16)v : (I64)(U16)v;
    case 4: return sgn(cls) ? (I64)(I32)v : (I64)(U32)v;
    default: return v;
  }
}

/* Is the value 0 or 1? */
static Bool is_bool(Node *n) {
  switch (n->kind) {
    case N_CMP: case N_CMPCHAIN: case N_LAND: case N_LOR: case N_LXOR: case N_TOBOOL: return TRUE;
    case N_NOT: return TRUE;
  }
  return FALSE;
}

/* The node that n, one of F64s, is calculated in the same kind of register as.  NULL: that is by n itself. */
static Node *as_xmm(Node *n) {
  switch (n->kind) {
    case N_NEG: return isf(n->cls) ? n->a : NULL;
    case N_ASSIGN: return isf(n->a->cls) && !n->a->rvar && !n->a->xvar ? n->b : NULL;
    case N_INTRIN: return n->op == IC_ABS || (n->op == IC_TO_F64 && isf(n->args[0]->cls)) ? n->args[0] : NULL;
  }
  return NULL;
}

/* Is it calculated in an XMM register? */
static Bool in_xmm(Node *n) {
  Node *m = n = strip(n);
  for (Node *a; !m->xmm && (a = as_xmm(m)); m = strip(a)) {}
  if (!m->xmm) {
    const Bool sum = m->op == IC_ADD || m->op == IC_SUB || m->op == IC_MUL || m->op == IC_DIV;
    Bool res = FALSE;
    switch (m->kind) {
      case N_I2F: res = TRUE; break;
      case N_LOCAL: res = m->xvar != 0; break;
      case N_ASSIGN: res = m->a->xvar != 0; break;
      case N_BIN: res = isf(m->cls) && sum; break;
      case N_OPASSIGN: res = isf(m->a->cls) && !m->a->rvar && sum; break;
      case N_PREINC: case N_PREDEC: case N_POSTINC: case N_POSTDEC: res = isf(m->a->cls) && !m->a->rvar; break;
      case N_INTRIN: res = m->op == IC_TO_F64; break;
    }
    m->xmm = res ? XMM_YES : XMM_NO;
  }
  for (; n != m; n = strip(as_xmm(n))) n->xmm = m->xmm;       /* each node of a long chain asks */
  return m->xmm == XMM_YES;
}

/* ------------------------------------------------------------ what TempleOS's code reads when */

/* A variable that is in a register in TempleOS, and not a copy of it, as &*p
 * makes one. */
static Bool in_reg(Node *n) { return n->kind == N_LOCAL && n->tvar && !n->amp && !n->by_ref && !n->recast; }

/* One that [reg] and [reg+disp] can be: TempleOS doesn't use these two there. */
static Bool is_base(Node *n) { return in_reg(n) && n->tvar != R12 && n->tvar != R13; }

/* An index register for TempleOS: a variable, times 1, 2, 4 or 8. */
static Bool is_index(Node *n) {
  n = skip_nops(n);
  if (n->kind == N_BIN && is_num(n->b) &&
      (n->op == IC_SHL ? n->b->ival >= 0 && n->b->ival <= 3
                       : n->op == IC_MUL && (n->b->ival == 1 || n->b->ival == 2 || n->b->ival == 4 || n->b->ival == 8)))
    n = skip_nops(n->a);
  return in_reg(n) && (rawt(n->cls) == RT_I64 || isP(n->cls));
}

/* A constant that is an address: not &x of a variable x, which TempleOS
 * copies to a register first. */
static Bool is_glbl(Node *a) {
  while (!a->amp && (a->kind == N_CAST || (a->kind == N_BIN && a->op == IC_ADD && is_num(a->b)))) a = a->a;
  return !a->amp && (a->kind == N_NUM || (a->kind == N_ADDR && a->a->kind == N_GLOBAL && !a->a->by_ref));
}

/* The address a without the constants that are added to it, which go to
 * *_off.  NULL: it comes from an &, and is calculated. */
static Node *base_of(Node *a, I64 *_off) {
  while (TRUE) {
    a = skip_nops(a);
    if (a->amp) return NULL;
    if (is_glbl(a)) return a;
    if (a->kind == N_ADDR && (a->a->by_ref || a->a->recast)) return NULL;
    if (a->kind == N_ADDR && a->a->kind == N_DEREF) {                 /* p->arr */
      *_off += a->a->ival;
      a = a->a->a;
    } else if (a->kind == N_BIN && a->op == IC_ADD && is_num(a->b)) {
      *_off += a->b->ival;
      a = a->a;
    } else if (a->kind == N_BIN && a->op == IC_ADD && is_glbl(a->a)) {    /* bytes[i] is like i[bytes] */
      Node *i = skip_nops(a->b);
      if (i->kind == N_BIN && i->op == IC_MUL && is_num(i->b) && i->b->ival == 1) i = skip_nops(i->a);
      if (i->kind == N_BIN && i->op == IC_ADD && is_num(i->b)) i = skip_nops(i->a);
      if (!in_reg(i)) return a;
      *_off = 1;
      return i;
    } else
      return a;
  }
}

/* Does TempleOS address lv, which is in memory, right in the instruction
 * that uses it, or, st, that changes it (ICF_BY_VAL)?  (OptPass4.HC) */
static Bool direct(Node *lv, Bool st) {
  if (lv->by_ref || lv->recast) return FALSE;
  if (lv->kind == N_LOCAL) return TRUE;
  if (lv->kind == N_GLOBAL) return fits32((I64)lv->gaddr);
  I64 off = lv->ival;
  Node *a = base_of(lv->a, &off);
  if (!a) return FALSE;
  if (a->kind == N_BIN && a->op == IC_ADD && !is_glbl(a)) {
    if (!is_index(a->b)) return FALSE;
    I64 disp = 0;
    a = base_of(a->a, &disp);
    if (!a) return FALSE;
    if (is_glbl(a)) return TRUE;
    if (off) return FALSE;
    return a->kind == N_ADDR || (disp ? is_base(a) : in_reg(a));
  }
  return a->kind == N_ADDR || is_glbl(a) || (is_base(a) && (off || !st));
}

/* Is n read by the instruction that uses it? */
static Bool late(Node *n) {
  while (TRUE) {
    n = skip_nops(n);
    switch (n->kind) {
      case N_NUM: case N_FNUM: case N_STR: case N_FUNADDR: return TRUE;
      case N_ADDR: return n->a->kind != N_DEREF && !n->amp;
      case N_LOCAL: return direct(n, FALSE) && !n->amp;
      case N_GLOBAL: case N_DEREF: return !by_address(n) && direct(n, FALSE);
      case N_I2F: case N_F2I: n = n->a; continue;
    }
    return FALSE;
  }
}

/* Is lv's address read by the instruction that changes lv? */
static Bool late_addr(Node *lv) {
  return direct(lv, FALSE) || (lv->kind == N_DEREF && !lv->ival && late(lv->a));
}

/* v=p[i].a; with v in a register, where it has 64 bits: does TempleOS read
 * only as many as the type of v has?  It does if it first calculates the
 * address and then reads what is there (ICDeref), but not in v=p->a;, and not
 * if it adds a constant to the address last. */
static Bool cuts(Node *v, Node *n) {
  if (!v->tvar || !is_scalar(n) || isf(n->cls) || cls_raw(v->cls) >= cls_raw(n->cls) || direct(n, FALSE) || n->recast || n->by_ref == 2) return FALSE;
  if (n->by_ref) return TRUE;
  I64 off = n->ival;
  Node *a = base_of(n->a, &off);
  if (!a) return !off;
  if (a->kind == N_BIN && a->op == IC_ADD && is_glbl(a->a)) return FALSE;
  return !off || in_reg(a);                    /* R12 or R13, or it would be direct */
}

/* A small integer in memory that TempleOS compares there, in a condition.
 * Not one that it comes to by way of its address: *&x, (&x)->a. */
static Bool used_in_mem(Node *n) {
  n = skip_nops(n);
  return is_scalar(n) && !n->by_ref && !isf(n->cls) && msize(n) < 8 && !n->tvar && direct(n, FALSE);
}

/* ------------------------------------------------------------ a look at the nodes first */

/* In a op b, is b calculated before a?  If it changes something, a may
 * have to be first; else that with more to do goes first. */
static Bool b_first(Node *a, Node *b) {
  if (b->eff) return late(a) || !(a->eff || a->mem || a->rd & b->wr);
  return !a->eff && b->need > a->need;
}

static void info(Node *n, Node *a) {
  n->eff |= a->eff;
  n->mem |= a->mem;
  n->rd |= a->rd;
  n->wr |= a->wr;
  if (a->need > n->need) n->need = a->need;
}

/* An operand that is no work, or the registers it takes. */
static I64 work(Node *n) {
  n = strip(n);
  return is_imm(n) || n->rvar ? 0 : n->need;
}

static U8 cap(I64 n) { return (U8)MinI64(n, 100); }

static void info2(Node *n, Node *a, Node *b) {
  info(n, a);
  info(n, b);
  n->bf = b_first(a, b);
  /* b, if it goes first, is not calculated where the result goes. */
  n->need = cap(n->bf ? MaxI64(b->need, 1 + MaxI64(work(a), 1)) : MaxI64(a->need, 1 + work(b)));
  if (n->kind == N_LXOR) n->need = MaxI64(n->need, 2);       /* one for each truth value */
}

/* Does the inline function only calculate? */
static Bool is_pure(I64 ic) {
  switch (ic) {
    case IC_ABS: case IC_ABS_I64: case IC_SIGN_I64: case IC_MAX_I64: case IC_MAX_U64: case IC_MIN_I64: case IC_MIN_U64:
    case IC_SQR: case IC_SQR_I64: case IC_SQR_U64: case IC_SQRT: case IC_SIN: case IC_COS: case IC_TAN: case IC_ATAN:
    case IC_TO_BOOL: case IC_TO_F64: case IC_TO_I64: case IC_TOUPPER: case IC_BSF: case IC_BSR:
    case IC_BT: case IC_FS: case IC_GS: case IC_GET_RBP: return TRUE;
  }
  return FALSE;
}

/* An lvalue *p++ or *p-- (through typecasts: *p(I64 *)++). */
static Bool deref_postincdec(Node *lv) {
  if (lv->kind != N_DEREF) return FALSE;
  Node *a = strip(lv->a);
  return a->kind == N_POSTINC || a->kind == N_POSTDEC;
}

static void look(Prs *p, Node *n) {
  if (DEEP(p)) {
    deeper(p, look, (I64)n);
    return;
  }
  Node *a = n->a, *b = n->b;
  n->need = 1;
  switch (n->kind) {
    case N_NUM: case N_FNUM: case N_STR: case N_FUNADDR: case N_RIP: return;
    case N_GLOBAL: n->mem = TRUE; return;
    case N_LOCAL:
      n->mem = TRUE;
      if (by_address(n)) return;
      for (I64 i = 0; i < p->nvars; i++)
        if (p->vars[i].off == n->ival) {
          n->tvar = (U8)p->vars[i].treg;
          n->rvar = (U8)p->vars[i].reg;
          n->xvar = (U8)p->vars[i].xreg;
          n->rd = var_bit(n);
          n->mem = !n->rd;
        }
      return;
    case N_ADDR:
      look(p, a);
      if (a->kind != N_DEREF) return;
      info(n, a->a);
      return;
    case N_ASSIGN: case N_OPASSIGN: {
      look(p, a);
      look(p, b);
      Node *ad = a->kind == N_DEREF ? a->a : a;
      info(n, a);
      info(n, b);
      /* The address is calculated first if that changes something, or if
       * it is not late and the value changes something. */
      n->bf = deref_postincdec(a) || !(ad->eff || (b->eff && !late_addr(a) && (ad->mem || ad->rd & b->wr)));
      n->need = a->kind != N_DEREF ? b->need : cap(n->bf ? MaxI64(b->need, 1 + ad->need) : MaxI64(ad->need, 1 + b->need));
      n->wr |= var_bit(a);
      if (n->kind == N_OPASSIGN) n->need = MaxI64(n->need, 4);
      n->eff = n->mem = TRUE;
      return;
    }
    case N_PREINC: case N_PREDEC: case N_POSTINC: case N_POSTDEC:
      look(p, a);
      info(n, a);
      n->need = cap(n->need + 1);
      n->wr |= var_bit(a);
      n->eff = TRUE;
      return;
    case N_CALL: case N_INTRIN: case N_CMPCHAIN:
      if (n->kind == N_CALL && a) {            /* through a pointer: it may pop more than it gets, or less */
        look(p, a);
        info(n, a);
        p->rsp_kept = FALSE;
      }
      for (I64 i = 0; i < n->nargs; i++) {
        look(p, n->args[i]);
        info(n, n->args[i]);
      }
      if (n->kind == N_CALL || (n->kind == N_INTRIN && !is_pure(n->op))) {
        n->eff = n->mem = TRUE;
        if (n->kind == N_INTRIN && n->op == IC_CARRY) p->carry = TRUE;
        if (n->kind == N_INTRIN && (n->op == IC_PUSH || n->op == IC_POP || n->op == IC_SET_RSP || n->op == IC_SET_RBP)) p->rsp_kept = FALSE;
      } else if (n->kind == N_INTRIN && n->op == IC_BT)
        n->mem = TRUE;
      if (n->kind == N_CMPCHAIN) n->bf = b_first(n->args[0], n->args[1]);
      else if (n->kind == N_INTRIN && n->nargs == 2) n->bf = b_first(n->args[1], n->args[0]);    /* the last argument first */
      n->need = cap(n->need + 2);
      return;
    case N_BIN: case N_CMP: case N_LXOR:
      look(p, a);
      look(p, b);
      info2(n, a, b);
      if (n->kind == N_BIN && (n->op == IC_POWER || (n->op == IC_MOD && isf(n->cls)))) n->need = MaxI64(n->need, 4);
      return;
    case N_LAND: case N_LOR: case N_COMMA:
      look(p, a);
      look(p, b);
      info(n, a);
      info(n, b);
      return;
    default:
      look(p, a);
      info(n, a);
      if (n->kind == N_DEREF) n->mem = TRUE;
  }
}

/* ------------------------------------------------------------ registers */

static void put_label(Prs *p, Label *l) { l->pos = p->code->len; }

static Bool in_pool(int r) { return r >= 0 && POOL & BIT(r); }
static void hold(Prs *p, int r) { if (in_pool(r)) p->busy |= (U16)BIT(r); }
static void drop(Prs *p, int r) { if (in_pool(r)) p->busy &= (U16)~BIT(r); }
static void hold_x(Prs *p, int x) { p->xbusy |= (U16)BIT(x); }
static void drop_x(Prs *p, int x) { if (x >= 0) p->xbusy &= (U16)~BIT(x); }

/* One of the pool that is not busy, and not the one to avoid. */
static int free_reg(Prs *p, int avoid) {
  static const U8 order[] = {RAX, RBX, R8, R9};
  for (size_t i = 0; i < ARRAY_LEN(order); i++)
    if (order[i] != avoid && !(p->busy & BIT(order[i]))) return order[i];
  LexExcept(p->cc, (U8 *)"Internal: out of registers at ");
}
static int free_x(Prs *p, int avoid) {
  for (int x = 0; x < 8; x++)
    if (x != avoid && !(p->xbusy & BIT(x))) return x;
  LexExcept(p->cc, (U8 *)"Internal: out of registers at ");
}

/* The variables in XMM registers go to their places in memory: what is
 * called now may change these registers.  And they come back. */
static void xvars_out(Prs *p) {
  for (I64 i = 0; i < p->nvars; i++)
    if (p->vars[i].xreg && p->vars[i].set) movsd_mx(p->code, mem_reg(RBP, p->vars[i].off), p->vars[i].xreg);
}
static void xvars_in(Prs *p) {
  for (I64 i = 0; i < p->nvars; i++)
    if (p->vars[i].xreg) movsd_xm(p->code, p->vars[i].xreg, mem_reg(RBP, p->vars[i].off));
}

/* Call a function of TOSRUN's. */
static void call_out(Prs *p, const void *fn) {
  xvars_out(p);
  call_abs(p->code, fn);
  xvars_in(p);
}

/* All that are busy go to the stack. */
static U32 push_busy(Prs *p) {
  Code *c = p->code;
  const U32 saved = p->busy | (U32)p->xbusy << 16;
  for (int r = 0; r < 16; r++)
    if (p->busy & BIT(r)) push_r(c, r);
  for (int x = 0; x < 16; x++)
    if (p->xbusy & BIT(x)) {
      lea(c, RSP, mem_reg(RSP, -8));
      movsd_mx(c, mem_reg(RSP, 0), x);
    }
  p->busy = p->xbusy = 0;
  return saved;
}

/* Back again.  The flags stay. */
static void pop_busy(Prs *p, U32 saved) {
  Code *c = p->code;
  p->busy = (U16)saved;
  p->xbusy = (U16)(saved >> 16);
  for (int x = 15; x >= 0; x--)
    if (p->xbusy & BIT(x)) {
      movsd_xm(c, x, mem_reg(RSP, 0));
      lea(c, RSP, mem_reg(RSP, 8));
    }
  for (int r = 15; r >= 0; r--)
    if (p->busy & BIT(r)) pop_r(c, r);
}

/* Are there so many registers left?  r, which is not busy, may be one of
 * them. */
static Bool enough(Prs *p, I64 need, int r) {
  const int left = __builtin_popcount(POOL & ~p->busy) + (r >= 0 && !in_pool(r));
  return left >= MinI64(need, 4) && __builtin_popcount(XPOOL & ~p->xbusy) >= 3;
}
static U32 room(Prs *p, I64 need, int r) { return enough(p, need, r) ? 0 : push_busy(p); }

/* ------------------------------------------------------------ operands */

static void g(Prs *p, Node *n, int r);
static void gen_op(Prs *p, Node *n, int r);
static void gx(Prs *p, Node *n, int x);
static void gen_void(Prs *p, Node *n);

/* An address: x+y*scale+disp, or with fp RBP+(x or y*scale)+disp. */
typedef struct Addr {
  Node *x, *y;            /* still to calculate, or NULL */
  U8 scale;
  Bool fp;
  Bool swap;              /* y is on the left */
  Bool bf;                /* the right one goes first */
  I64 disp, of;           /* of: disp is an address, in the thing there */
} Addr;

static Bool disp_add(Addr *a, I64 k) {
  I64 d;
  if (__builtin_add_overflow(a->disp, k, &d) || !fits32(d)) return FALSE;
  a->disp = d;
  return TRUE;
}

/* A term of the address: its constants go to the displacement.  What is
 * left, or NULL. */
static Node *term(Node *n, Addr *a) {
  while (TRUE) {
    n = strip(n);
    Node *lv = n->kind == N_ADDR ? n->a : node_is_lval(n) && by_address(n) ? n : NULL;
    if (n->kind == N_NUM || n->kind == N_STR) {
      const I64 of = const_base(n);
      if ((of && a->of) || !disp_add(a, const_bits(n))) return n;
      if (of) a->of = of;
      return NULL;
    }
    if (lv) {
      if (lv->kind == N_LOCAL && !a->fp && disp_add(a, lv->ival)) {
        a->fp = TRUE;
        return NULL;
      }
      if (lv->kind == N_GLOBAL && !a->of && fits32((I64)lv->gaddr) && disp_add(a, (I64)lv->gaddr)) {
        a->of = lv->base;
        return NULL;
      }
      if (lv->kind != N_DEREF || !disp_add(a, lv->ival)) return n;
      n = lv->a;
    } else if (n->kind == N_BIN && !isf(n->cls) && is_num(n->b) &&
               (n->op == IC_ADD || (n->op == IC_SUB && n->b->ival != I64_MIN)) &&
               disp_add(a, n->op == IC_ADD ? n->b->ival : -n->b->ival))
      n = n->a;
    else
      return n;
  }
}

/* Is n something times 2, 4 or 8?  Then it is the index. */
static Bool index_of(Node *n, Addr *a) {
  n = strip(n);
  if (n->kind != N_BIN || isf(n->cls) || !is_num(n->b)) return FALSE;
  const I64 k = n->b->ival, s = n->op == IC_SHL && 0 < k && k < 4 ? 1LL << k : n->op == IC_MUL ? k : 0;
  if (s != 2 && s != 4 && s != 8) return FALSE;
  Addr t = {.of = 1};
  Node *y = term(n->a, &t);
  a->scale = (U8)s;
  if (y && !t.fp && t.of == 1 && fits32(t.disp * s) && disp_add(a, t.disp * s)) a->y = y;
  else a->y = n->a;
  return TRUE;
}

static void split(Node *n, Addr *a) {
  a->scale = 1;
  n = term(n, a);
  if (!n) return;
  if (n->kind != N_BIN || n->op != IC_ADD || isf(n->cls)) {
    a->x = n;
    return;
  }
  a->bf = n->bf;
  Node *x = n->a;
  if (index_of(n->b, a)) ;
  else if (index_of(x, a)) {
    x = n->b;
    a->swap = TRUE;
  } else
    a->y = term(n->b, a);
  a->x = term(x, a);
}

/* The registers for the address; want: one that may be used for it, or -1. */
static Mem addr_mem(Prs *p, Addr *a, int want) {
  Code *c = p->code;
  Mem m = {.base = -1, .index = -1, .scale = a->scale, .of = a->of};
  I64 disp = a->disp;
  Node *v[2] = {a->x ? strip(a->x) : NULL, a->y ? strip(a->y) : NULL};
  int r[2] = {-1, -1};
  if (v[0] && !v[1] && !a->fp && (v[0]->kind == N_POSTINC || v[0]->kind == N_POSTDEC || v[0]->kind == N_PREINC || v[0]->kind == N_PREDEC) &&
      v[0]->a->rvar && fits32(v[0]->ival)) {               /* *p++: p moves, and then it is behind it */
    const I64 k = v[0]->kind == N_POSTINC || v[0]->kind == N_PREINC ? v[0]->ival : -v[0]->ival;
    const Bool post = v[0]->kind == N_POSTINC || v[0]->kind == N_POSTDEC;
    if (fits32(disp - k)) {
      add_ri(c, v[0]->a->rvar, k);
      m.base = (I8)v[0]->a->rvar;
      m.disp = (I32)(post ? disp - k : disp);
      return m;
    }
  }
  int i = a->bf != a->swap;                    /* the one that goes first */
  for (int k = 0; k < 2; k++, i ^= 1) {
    if (!v[i]) continue;
    /* A variable is as it was before the other one changed it: 5+w+w++.
     * (In w+w++ the other one goes first.) */
    if (v[i]->rvar && !(!k && v[1 - i] && v[1 - i]->wr & BIT(v[i]->rvar))) r[i] = v[i]->rvar;
    else {
      r[i] = want >= 0 && !(in_pool(want) && p->busy & BIT(want)) ? want : free_reg(p, -1);
      want = -1;
      g(p, v[i], r[i]);
      hold(p, r[i]);
    }
  }
  m.disp = (I32)disp;
  m.base = (I8)(a->fp ? RBP : r[0]);
  m.index = (I8)(a->fp && !v[1] ? r[0] : r[1]);
  return m;
}

/* The operand for an lvalue that is in memory. */
static Mem mem_of(Prs *p, Node *n, int want) {
  Code *c = p->code;
  if (n->kind == N_LOCAL && fits32(n->ival)) return mem_reg(RBP, n->ival);
  if (n->kind == N_GLOBAL && fits32((I64)n->gaddr)) return mem_abs((I64)n->gaddr, n->base);
  if (n->kind == N_DEREF && fits32(n->ival)) {
    Addr a = {.disp = n->ival};
    split(n->a, &a);
    return addr_mem(p, &a, want);
  }
  const int r = want >= 0 ? want : free_reg(p, -1);
  if (n->kind == N_GLOBAL) mov_ri(c, r, (I64)n->gaddr);
  else {
    if (n->kind == N_DEREF) g(p, n->a, r);
    else mov_rr(c, r, RBP);
    mov_ri(c, RCX, n->ival);
    alu_rr(c, ALU_ADD, r, RCX);
  }
  hold(p, r);
  return mem_reg(r, 0);
}

/* The same for an address and some bytes. */
static Mem mem_at(Prs *p, Node *n, I64 disp) {
  Node t = {.kind = N_DEREF, .a = n, .ival = disp};
  return mem_of(p, &t, -1);
}

static void drop_m(Prs *p, Mem *m) {
  drop(p, m->base);
  drop(p, m->index);
}

/* The operand in one register, and in none that v changes, for v is
 * calculated before it is used. */
static Mem mem_keep(Prs *p, Mem m, Node *v) {
  const U32 vars = (m.base >= 0 ? BIT(m.base) : 0) | (m.index >= 0 ? BIT(m.index) : 0);
  if (m.index < 0 && !(vars & v->wr)) return m;
  drop_m(p, &m);
  const int r = in_pool(m.base) ? m.base : in_pool(m.index) ? m.index : free_reg(p, -1);
  lea(p->code, r, m);
  hold(p, r);
  return mem_reg(r, 0);
}

/* The right operand of an instruction. */
enum { V_IMM = 1, V_REG = 2, V_MEM = 4 };
typedef struct Val { U8 kind; I8 r; Mem m; I64 i, of; } Val;

static void drop_v(Prs *p, Val *v) {
  if (v->kind == V_REG) drop(p, v->r);
  else if (v->kind == V_MEM) drop_m(p, &v->m);
}

static Bool is_change(Node *n) {
  return n->kind == N_ASSIGN || n->kind == N_OPASSIGN || n->kind == N_PREINC || n->kind == N_PREDEC;
}

/* Calculate n, a value of 64 bits: it is in a register, or, as far as ok
 * says, a constant or in memory.  next, if not NULL, comes between this
 * and its use.  avoid: a register that is not to be taken for it. */
static Val val(Prs *p, Node *n, int ok, Node *next, int avoid) {
  Val v = {.kind = V_REG, .r = -1};
  const U32 wr = next ? next->wr : 0;
  n = strip(n);
  if (ok & V_IMM && is_imm(n)) {
    v.kind = V_IMM;
    v.i = const_bits(n);
    v.of = const_base(n);
    return v;
  }
  if (is_change(n) && n->a->rvar && !(wr & BIT(n->a->rvar)) && enough(p, n->need, -1)) {      /* x=.. in a register */
    v.r = (I8)n->a->rvar;
    gen_op(p, n, v.r);
    return v;
  }
  if (n->rvar && !(wr & BIT(n->rvar))) {
    v.r = (I8)n->rvar;
    return v;
  }
  if (ok & V_MEM && is_mem64(n) && !(next && next->eff)) {
    v.kind = V_MEM;
    v.m = mem_of(p, n, -1);
    return v;
  }
  v.r = (I8)free_reg(p, avoid);
  g(p, n, v.r);
  hold(p, v.r);
  return v;
}

/* The same for an F64: in an XMM register (x), or in memory (x<0).  It may
 * be a variable's register: whoever gets it doesn't change it. */
typedef struct XVal { int x; Mem m; } XVal;

static XVal xval(Prs *p, Node *n, Bool mem, Node *next, int avoid) {
  XVal v = {.x = -1};
  const U32 wr = next ? next->wr : 0;
  n = strip(n);
  if (is_change(n) && n->a->xvar && !(wr & var_bit(n->a)) && enough(p, n->need, -1)) {       /* x=.. */
    v.x = n->a->xvar;
    gx(p, n, v.x);
    return v;
  }
  if (n->xvar && !(wr & var_bit(n))) {
    v.x = n->xvar;
    return v;
  }
  if (mem && n->kind == N_FNUM) {
    v.m = (Mem){.base = -1, .index = -1, .data = TRUE, .disp = (I32)code_const(p->code, f2i(n->fval))};
    return v;
  }
  if (mem && is_mem64(n) && !(next && next->eff)) {
    v.m = mem_of(p, n, -1);
    return v;
  }
  v.x = free_x(p, avoid);
  gx(p, n, v.x);
  hold_x(p, v.x);
  return v;
}
static void drop_xv(Prs *p, XVal *v) {
  if (v->x >= 0) drop_x(p, v->x);
  else drop_m(p, &v->m);
}

static void sse(Code *c, U32 op, int x, XVal *v) {
  if (v->x >= 0) op_r(c, op, x, v->x, 0, 0);
  else op_m(c, op, x, v->m, 0, 0);
}

/* ------------------------------------------------------------ integers */

static void alu_v(Code *c, int op, int r, Val *v) {
  switch (v->kind) {
    case V_REG: alu_rr(c, op, r, v->r); return;
    case V_MEM: alu_rm(c, op, r, v->m); return;
  }
  if (v->of) alu_ra(c, op, r, v->i, v->of);
  else if (op == ALU_ADD) add_ri(c, r, v->i);
  else if (op == ALU_SUB && v->i != I32_MIN) add_ri(c, r, -v->i);
  else alu_ri(c, op, r, v->i);
}

/* r = v */
static void mov_rv(Code *c, int r, Val *v) {
  switch (v->kind) {
    case V_REG: mov_rr(c, r, v->r); return;
    case V_MEM: mov_rm(c, r, v->m, 8, FALSE); return;
  }
  mov_ra(c, r, v->i, v->of);
}

/* r = v*k, k being no power of 2 (they are shifts) or a class' size */
static void mul_rv(Code *c, int r, Val *v, I64 k) {
  if ((k == 3 || k == 5 || k == 9) && v->kind == V_REG) {
    lea(c, r, (Mem){.base = v->r, .index = v->r, .scale = (U8)(k - 1)});
    return;
  }
  if (k > 0 && !(k & (k - 1))) {
    mov_rv(c, r, v);
    shift_ri(c, SH_L, r, __builtin_ctzll(k));
    return;
  }
  const U32 op = fits8(k) ? 0x6B | OP_W : 0x69 | OP_W;
  if (v->kind == V_REG) op_r(c, op, r, v->r, fits8(k) ? 1 : 4, k);
  else op_m(c, op, r, v->m, fits8(k) ? 1 : 4, k);
}

/* RAX, if it is busy and not r, stays as it is: it goes to a register that
 * is free, or to the stack (0).  -1: that is not needed. */
static int rax_save(Prs *p, int r) {
  if (r == RAX || !(p->busy & BIT(RAX))) return -1;
  for (int i = RBX; i <= R9; i++)
    if (i != r && POOL & ~p->busy & BIT(i)) {
      mov_rr(p->code, i, RAX);
      return i;
    }
  push_r(p->code, RAX);
  return 0;
}
static void rax_back(Prs *p, int saved) {
  if (saved > 0) mov_rr(p->code, RAX, saved);
  else if (!saved) pop_r(p->code, RAX);
}

/* The number m for a constant d>1:  the upper 64 bits of n*m, shifted right
 * by *_shift, are n/d.  *_add: m has one more bit, which is 1.  For signed
 * numbers m is one, too, and a negative n needs 1 more.
 * (Hacker's Delight, 10-1 and 10-2.) */
static U64 magic(U64 d, Bool uns, int *_shift, Bool *_add) {
  const U64 top = 1ULL << 63, nc = uns ? -1ULL - -d % d : top - 1 - top % d;
  U64 q1 = top / nc, r1 = top % nc, q2 = (top - uns) / d, r2 = (top - uns) % d, delta;
  int s = -1;
  *_add = FALSE;
  do {
    s++;
    const Bool c1 = r1 >= nc - r1, c2 = r2 + uns >= d - r2;
    q1 = 2 * q1 + c1;
    r1 = 2 * r1 - (c1 ? nc : 0);
    if (uns && q2 >= top - c2) *_add = TRUE;
    q2 = 2 * q2 + c2;
    r2 = 2 * r2 + uns - (c2 ? d : 0);
    delta = d - uns - r2;
  } while (q1 < delta || (q1 == delta && !r1));
  *_shift = s;
  return q2 + 1;
}

/* Can a multiplication do it? */
static Bool divides(I64 d, Bool uns) { return fits32(d) && (d > 1 || (d < -1 && !uns)); }

/* r = n/d or n%d with a multiplication, which is a lot faster than a DIV. */
static void divide_by(Prs *p, int r, Val *n, I64 d, Bool uns, Bool mod) {
  Code *c = p->code;
  int s;
  Bool add;
  const U64 ad = (U64)(d < 0 ? -d : d), m = magic(ad, uns, &s, &add);
  mov_rv(c, RCX, n);
  const int saved = rax_save(p, r);
  mov_ri(c, RAX, (I64)m);
  un_r(c, uns ? UN_MUL : UN_IMUL, RCX);
  if (add) {                                   /* (n-RDX)/2+RDX: the sum itself may have 65 bits */
    mov_rr(c, RAX, RCX);
    alu_rr(c, ALU_SUB, RAX, RDX);
    shift_ri(c, SH_R, RAX, 1);
    alu_rr(c, ALU_ADD, RDX, RAX);
    s--;
  } else if (!uns && (I64)m < 0)
    alu_rr(c, ALU_ADD, RDX, RCX);
  shift_ri(c, uns ? SH_R : SH_AR, RDX, s);
  if (!uns) {
    mov_rr(c, RAX, RCX);
    shift_ri(c, SH_R, RAX, 63);
    alu_rr(c, ALU_ADD, RDX, RAX);
  }
  if (mod) {
    mul_rv(c, RAX, &(Val){.kind = V_REG, .r = RDX}, (I64)ad);
    alu_rr(c, ALU_SUB, RCX, RAX);
    mov_rr(c, r, RCX);
  } else {
    if (d < 0) un_r(c, UN_NEG, RDX);
    mov_rr(c, r, RDX);
  }
  rax_back(p, saved);
}

/* r = r/v or r%v.  I64_MIN/-1, a fault for the CPU, is I64_MIN. */
static void divide(Prs *p, int r, Val *v, Bool uns, Bool mod) {
  Code *c = p->code;
  int d = RCX;
  if (v->kind == V_IMM && !v->of && divides(v->i, uns)) {
    divide_by(p, r, &(Val){.kind = V_REG, .r = (I8)r}, v->i, uns, mod);
    return;
  }
  if (v->kind == V_REG && v->r != RAX && v->r != r) d = v->r;
  else mov_rv(c, RCX, v);
  const int saved = rax_save(p, r);
  mov_rr(c, RAX, r);
  if (uns) {
    mov_ri(c, RDX, 0);
    un_r(c, UN_DIV, d);
  } else {
    I64 ok = 0, end = 0;
    if (v->kind != V_IMM || v->i == -1) {
      alu_ri(c, ALU_CMP, d, -1);
      ok = jcc_short(c, CC_NE);
      if (mod) mov_ri(c, RDX, 0);
      else un_r(c, UN_NEG, RAX);
      end = jmp_short(c);
      jump_here(c, ok);
    }
    BYTES(c, "\x48\x99");                     /* cqo */
    un_r(c, UN_IDIV, d);
    if (ok) jump_here(c, end);
  }
  mov_rr(c, r, mod ? RDX : RAX);
  rax_back(p, saved);
}

/* r = r op v, of integers, or the bits of F64s */
static void int_op(Prs *p, I64 op, int r, Val *v, Bool uns) {
  Code *c = p->code;
  switch (op) {
    case IC_ADD: case IC_SUB: {
      const int o = op == IC_ADD ? ALU_ADD : ALU_SUB;
      if (p->carry && v->kind == V_IMM && !v->of) alu_ri(c, o, r, v->i);      /* INC sets no carry, SUB -5 not that of ADD 5 */
      else alu_v(c, o, r, v);
      return;
    }
    case IC_AND: alu_v(c, ALU_AND, r, v); return;
    case IC_OR: alu_v(c, ALU_OR, r, v); return;
    case IC_XOR: alu_v(c, ALU_XOR, r, v); return;
    case IC_MUL:
      if (v->kind == V_REG) imul_rr(c, r, v->r);
      else if (v->kind == V_MEM) op_m(c, 0x0FAF | OP_W, r, v->m, 0, 0);
      else mul_rv(c, r, &(Val){.kind = V_REG, .r = (I8)r}, v->i);
      return;
    case IC_DIV: case IC_MOD: divide(p, r, v, uns, op == IC_MOD); return;
    case IC_SHL: case IC_SHR: {
      const int sh = op == IC_SHL ? SH_L : uns ? SH_R : SH_AR;
      if (v->kind == V_IMM) shift_ri(c, sh, r, v->i);
      else {
        mov_rv(c, RCX, v);
        shift_rcl(c, sh, r);
      }
      return;
    }
  }
  LexExcept(p->cc, (U8 *)"Internal: bad int op ");
}

/* r = a sum, if one LEA can do it better than MOVs and an ADD. */
static Bool sum(Prs *p, Node *n, int r, int want) {
  Addr a = {0};
  if (p->carry) return FALSE;                 /* LEA does not set the carry flag */
  split(n, &a);
  const Bool x = a.x && strip(a.x)->rvar, y = a.y && strip(a.y)->rvar;
  if (!(a.y ? a.scale > 1 || a.disp || a.fp || (x && y) : a.fp || !a.x || x)) return FALSE;
  Mem m = addr_mem(p, &a, want);
  lea(p->code, r, m);
  drop_m(p, &m);
  return TRUE;
}

/* TempleOS's MOD template for F64s: FPREM until it is done.  Both are on
 * the stack; the result takes the place of the first. */
static void x87_mod(Code *c) {
  mov_rr(c, RDX, RAX);
  BYTES(c, "\xDD\x44\x24\x08"                 /* fld qword [rsp+8] */
           "\xDD\x04\x24"                     /* fld qword [rsp] */
           "\xD9\xF8"                         /* 1: fprem */
           "\xDF\xE0"                         /* fnstsw ax */
           "\x66\xA9\x00\x04"                 /* test ax,0x400 */
           "\x75\xF6"                         /* jnz 1b */
           "\xDD\x1C\x24"                     /* fstp qword [rsp] */
           "\xDD\xC0\xD9\xF7");               /* ffree st0; fincstp */
  mov_rr(c, RAX, RDX);
}

/* r = a%b or a`b, of F64s */
static void flt_mod_pow(Prs *p, Node *n, int r) {
  Code *c = p->code;
  const U32 saved = n->op == IC_POWER ? push_busy(p) : 0;
  Val a, b;
  if (n->bf) {
    b = val(p, n->b, V_IMM, n->a, -1);
    a = val(p, n->a, V_IMM, NULL, -1);
  } else {
    a = val(p, n->a, V_IMM, n->b, -1);
    b = val(p, n->b, V_IMM, NULL, -1);
  }
  if (b.kind == V_IMM) push_i(c, b.i, 0);
  else push_r(c, b.r);
  if (a.kind == V_IMM) push_i(c, a.i, 0);
  else push_r(c, a.r);
  drop_v(p, &a);
  drop_v(p, &b);
  if (n->op == IC_POWER) {                    /* SYS_POW */
    call_out(p, helper(&rt_pow_t, (void *)rt_pow, 2, "ff", 'f'));
    mov_rr(c, r, RAX);
    if (saved) pop_busy(p, saved);
  } else {
    x87_mod(c);
    pop_r(c, r);
    pop_r(c, RCX);
  }
}

static void gen_bin(Prs *p, Node *n, int r) {
  Code *c = p->code;
  const I64 op = n->op;
  const Bool f = isf(n->cls), uns = !f && node_uns(n);
  const Bool sym = op == IC_ADD || op == IC_MUL || op == IC_AND || op == IC_OR || op == IC_XOR;
  Node *a = n->a, *b = n->b;
  Bool bf = n->bf;
  Val v;
  if (f && (op == IC_MOD || op == IC_POWER)) {
    flt_mod_pow(p, n, r);
    return;
  }
  if (!f && (op == IC_ADD || (op == IC_SUB && is_num(b))) && sum(p, n, r, r)) return;
  if (op == IC_MUL && is_num(b) && fits32(b->ival)) {
    v = val(p, a, V_MEM, NULL, -1);
    mul_rv(c, r, &v, b->ival);
    drop_v(p, &v);
    return;
  }
  if ((op == IC_DIV || op == IC_MOD) && is_num(b) && divides(b->ival, uns)) {
    v = val(p, a, V_MEM, NULL, -1);
    drop_v(p, &v);
    divide_by(p, r, &v, b->ival, uns, op == IC_MOD);
    return;
  }
  if (bf && sym) {
    a = n->b;
    b = n->a;
    bf = FALSE;
  }
  if (bf) {
    v = val(p, b, 0, a, r);
    g(p, a, r);
  } else {
    g(p, a, r);
    hold(p, r);
    v = val(p, b, V_IMM | V_MEM, NULL, -1);
    drop(p, r);
  }
  int_op(p, op, r, &v, uns);
  drop_v(p, &v);
}

/* ------------------------------------------------------------ conditions */

static int cmp_cc(I64 op, I64 mode) {
  Bool u = mode != 0;
  switch (op) {
    case IC_EQU_EQU: return CC_E;
    case IC_NOT_EQU: return CC_NE;
    case IC_LESS: return u ? CC_B : CC_L;
    case IC_GREATER: return u ? CC_A : CC_G;
    case IC_LESS_EQU: return u ? CC_BE : CC_LE;
    default: return u ? CC_AE : CC_GE;
  }
}

/* b op a for a op b */
static I64 mirror(I64 op) {
  switch (op) {
    case IC_LESS: return IC_GREATER;
    case IC_GREATER: return IC_LESS;
    case IC_LESS_EQU: return IC_GREATER_EQU;
    case IC_GREATER_EQU: return IC_LESS_EQU;
  }
  return op;
}

/* What the flags say when two F64s are compared that are not both numbers:
 * they are not equal, and none is less.  P_AND: the condition holds only
 * if PF is clear, too; P_OR: or if it is set. */
enum { P_NO, P_AND, P_OR };

/* The flags for F64s, a op b, which are in registers. */
static int cmp_xx(Code *c, I64 op, XVal *a, XVal *b, int *_par) {
  const Bool swap = op == IC_LESS || op == IC_LESS_EQU;
  if (swap) sse(c, OP_66 | 0x0F2E, b->x, a);
  else sse(c, OP_66 | 0x0F2E, a->x, b);                      /* ucomisd */
  *_par = op == IC_EQU_EQU ? P_AND : op == IC_NOT_EQU ? P_OR : P_NO;
  return op == IC_EQU_EQU ? CC_E : op == IC_NOT_EQU ? CC_NE : op == IC_LESS || op == IC_GREATER ? CC_A : CC_AE;
}

/* Compare for n->a op n->b, for a condition (br) or for a value; the
 * condition code.  A small number in memory and a constant: a condition
 * compares them in the number's size, so a U8 of 255 is -1 there
 * (DocRecalc() relies on it: an I16 set to I32_MIN is ==I32_MIN). */
static int compare(Prs *p, Node *n, Bool br, int *_par) {
  Code *c = p->code;
  Node *a = strip(n->a), *b = strip(n->b);
  const I64 mode = br ? n->brmode : n->cmpmode;
  I64 op = n->op;
  Bool bf = n->bf;
  Val va, vb;
  *_par = P_NO;
  if (mode == 2) {
    const Bool swap = op == IC_LESS || op == IC_LESS_EQU;     /* the one that has to be in a register is b */
    XVal xa, xb;
    if (bf) {
      xb = xval(p, b, FALSE, a, -1);
      xa = xval(p, a, swap, NULL, -1);
    } else {
      xa = xval(p, a, swap && is_const(b), b, -1);
      xb = xval(p, b, !swap, NULL, -1);
    }
    const int cc = cmp_xx(c, op, &xa, &xb, _par);
    drop_xv(p, &xa);
    drop_xv(p, &xb);
    return cc;
  }
  if (is_num(a) && !is_num(b)) {
    Node *t = a;
    a = b;
    b = t;
    op = mirror(op);
    bf = !bf;
  }
  if (is_num(b)) {
    I64 k = b->ival;
    if (br && fits32(k) && used_in_mem(a)) k = extended(k, a->cls);
    if (is_scalar(a) && !a->rvar && !isf(a->cls) && msize(a) < 8 && extended(k, a->cls) == k) {
      Mem m = mem_of(p, a, -1);
      alu_mi(c, ALU_CMP, m, k, msize(a));
      drop_m(p, &m);
      return cmp_cc(op, mode || isu(a->cls));
    }
    if (fits32(k)) {
      va = val(p, a, V_MEM, NULL, -1);
      if (va.kind == V_MEM) alu_mi(c, ALU_CMP, va.m, k, 8);
      else if (k) alu_ri(c, ALU_CMP, va.r, k);
      else test_rr(c, va.r, va.r);
      drop_v(p, &va);
      return cmp_cc(op, mode);
    }
  }
  if (bf) {
    vb = val(p, b, 0, a, -1);
    va = val(p, a, V_MEM, NULL, -1);
  } else {
    va = val(p, a, work(b) ? 0 : V_MEM, b, -1);
    vb = val(p, b, va.kind == V_REG ? V_IMM | V_MEM : V_IMM, NULL, -1);
  }
  if (va.kind == V_REG) alu_v(c, ALU_CMP, va.r, &vb);
  else if (vb.kind == V_REG) alu_mr(c, ALU_CMP, va.m, vb.r, 8);
  else if (vb.of) alu_ma(c, ALU_CMP, va.m, vb.i, vb.of);
  else alu_mi(c, ALU_CMP, va.m, vb.i, 8);
  drop_v(p, &va);
  drop_v(p, &vb);
  return cmp_cc(op, mode);
}

/* The raw type of a value in TempleOS's code (ic_class2).  Only what is read
 * from a variable, or comes from a function, has a small one, which x(I8) and
 * f(x)(I8) change.  All else has 64 bits: what is calculated or assigned,
 * ToI64(x), and what a typecast after a ) makes. */
static I64 code_raw(Node *n) {
  while (n->kind == N_CAST && n->op == IC_NOP1 && node_raw(n) < RT_I64) n = n->a;
  switch (n->recast ? N_BIN : n->kind) {
    case N_NEG: case N_COM: case N_BIN: case N_ASSIGN: case N_OPASSIGN: return MaxI64(node_raw(n), RT_I64);
    default: return node_raw(n);
  }
}

/* A constant for which the other side of an & in a condition isn't cut: one of
 * up to 32 bits, or a single bit, wherever it is.  For a single bit n
 * TempleOS uses BT, which looks at bit n%32 of a small variable: its fault. */
static Bool and_whole(Node *n) {
  if (!is_num(n)) return FALSE;
  const U64 k = (U64)n->ival;
  return !(k >> 32) || !(k & (k - 1));
}

/* ZF: a&b is 0.  In a condition (br), and if neither is such a constant, TOSRUN
 * as TempleOS tests as many bits as the smaller type has (ICAndBranch), so
 * those that only the sign of an I8, I16 or I32 sets are not seen. */
static void test_and(Prs *p, Node *n, Bool br) {
  Code *c = p->code;
  Node *a = strip(n->a), *b = strip(n->b);
  Bool bf = n->bf;
  I64 size = 8;
  Val va, vb;
  if (br && !and_whole(a) && !and_whole(b)) {
    const I64 raw = MinI64(code_raw(n->a), code_raw(n->b));
    if (raw >= RT_I8 && raw < RT_I64) size = 1LL << ((raw - RT_I8) >> 1);
  }
  if (is_num(a)) {
    Node *t = a;
    a = b;
    b = t;
    bf = !bf;
  }
  if (size == 8 && is_num(b)) {
    const I64 k = b->ival;
    if (is_scalar(a) && !a->rvar && !isf(a->cls)) {          /* as few bytes of it as the constant has */
      const I64 s = msize(a), t = k > 0 && k <= 0xFF ? 1 : k > 0 && k <= I32_MAX && s >= 4 ? 4 : s;
      if (t < 8 ? extended(k, s < 8 ? a->cls : ht_i64) == k && k >= 0 : fits32(k)) {
        Mem m = mem_of(p, a, -1);
        test_mi(c, m, k, t);
        drop_m(p, &m);
        return;
      }
    }
    if (fits32(k)) {
      va = val(p, a, 0, NULL, -1);
      test_ri(c, va.r, k);
      drop_v(p, &va);
      return;
    }
  }
  if (bf) {
    vb = val(p, b, 0, a, -1);
    va = val(p, a, 0, NULL, -1);
  } else {
    va = val(p, a, 0, b, -1);
    vb = val(p, b, size == 8 ? V_MEM : 0, NULL, -1);
  }
  if (vb.kind == V_MEM) op_m(c, 0x85 | OP_W, va.r, vb.m, 0, 0);
  else op_r(c, op_size(0x85, size), vb.r, va.r, 0, 0);
  drop_v(p, &va);
  drop_v(p, &vb);
}

/* ZF: n is false.  TempleOS tests the bits (ICNot, ICTestAndBranch), so
 * -0.0 is true; the patch leaves out the sign. */
static void truth(Prs *p, Node *n, Bool br) {
  Code *c = p->code;
  const Bool f = isf(n->cls);
  n = strip(n);
  if (f && fix_on(p->cc, FIX_FLOAT_COMPARE)) {
    const int r = free_reg(p, -1);
    g(p, n, r);
    alu_rr(c, ALU_ADD, r, r);
  } else if (n->kind == N_BIN && n->op == IC_AND && !isf(n->cls))
    test_and(p, n, br);
  else if (is_scalar(n) && !n->rvar && !n->xvar) {
    Mem m = mem_of(p, n, -1);
    alu_mi(c, ALU_CMP, m, 0, msize(n));
    drop_m(p, &m);
  } else {
    Val v = val(p, n, 0, NULL, -1);
    test_rr(c, v.r, v.r);
    drop_v(p, &v);
  }
}

/* CF: the bit that Bt() and the like are about, as it was. */
static void bit_op(Prs *p, Node *n) {
  Code *c = p->code;
  const I64 ic = n->op;
  const int op = ic == IC_BT ? BIT_T : ic == IC_BTS || ic == IC_LBTS ? BIT_S : ic == IC_BTR || ic == IC_LBTR ? BIT_R : BIT_C;
  const Bool lock = ic == IC_LBTS || ic == IC_LBTR || ic == IC_LBTC;
  Node *k = strip(n->args[1]);
  Mem m;
  if (is_num(k)) {                            /* 4 bytes are enough */
    m = mem_at(p, n->args[0], 4 * (k->ival >> 5));
    if (lock) BYTES(c, "\xF0");
    op_m(c, 0x0FBA, op, m, 1, k->ival & 31);
    drop_m(p, &m);
    return;
  }
  Val v;
  if (n->bf) {
    m = mem_keep(p, mem_at(p, n->args[0], 0), k);
    v = val(p, k, 0, NULL, -1);
  } else {
    v = val(p, k, 0, n->args[0], -1);
    m = mem_keep(p, mem_at(p, n->args[0], 0), k);
  }
  if (op == BIT_T) {                          /* BT with memory and a register takes 10 steps */
    mov_rr(c, RCX, v.r);
    shift_ri(c, SH_AR, RCX, 6);
    m.index = RCX;
    m.scale = 8;
    mov_rm(c, RCX, m, 8, FALSE);
    m.index = -1;
    op_r(c, 0x0FA3 | OP_W, v.r, RCX, 0, 0);
  } else {
    if (lock) BYTES(c, "\xF0");
    op_m(c, (0x0F83 | (U32)op << 3) | OP_W, v.r, m, 0, 0);
  }
  drop_m(p, &m);
  drop_v(p, &v);
}

static Bool is_bit_op(Node *n) {
  if (n->kind != N_INTRIN) return FALSE;
  switch (n->op) {
    case IC_BT: case IC_BTS: case IC_BTR: case IC_BTC: case IC_LBTS: case IC_LBTR: case IC_LBTC: return TRUE;
  }
  return FALSE;
}

/* To l if the condition does not hold. */
static void jump_not(Prs *p, int cc, int par, Label *l) {
  Code *c = p->code;
  if (par == P_OR) {
    Label *ok = label_new(p);
    jcc_label(c, CC_P, ok);
    jcc_label(c, cc ^ 1, l);
    put_label(p, ok);
  } else {
    if (par == P_AND) jcc_label(c, CC_P, l);
    jcc_label(c, cc ^ 1, l);
  }
}

/* a<b<c...: to l if it is false, else it goes on.  The operands in the
 * middle are calculated once, and the same value is compared twice. */
static void chain(Prs *p, Node *n, Label *l, Bool br) {
  Code *c = p->code;
  typedef struct { Bool f; Val v; XVal x; } Cv;
  Cv cur = {0}, nxt = {0};
  Bool f = FALSE;                             /* one of them is an F64 */
  for (I64 i = 0; i < n->nargs; i++) f |= isf(n->args[i]->cls);
  if (n->bf) {
    Node *b = n->args[1];
    if ((nxt.f = isf(b->cls))) nxt.x = xval(p, b, FALSE, n->args[0], -1);
    else nxt.v = val(p, b, 0, n->args[0], -1);
  }
  for (I64 i = 0; i < n->nargs - 1; i++) {
    Node *a = n->args[i], *b = n->args[i + 1];
    const Bool more = i < n->nargs - 2;
    if (!i) {
      Node *t = n->bf ? NULL : b;
      if ((cur.f = isf(a->cls))) cur.x = xval(p, a, FALSE, t, -1);
      else cur.v = val(p, a, 0, t, -1);
    }
    if (i || !n->bf) {
      if ((nxt.f = isf(b->cls))) nxt.x = xval(p, b, FALSE, more ? n->args[i + 2] : NULL, -1);
      else nxt.v = val(p, b, f || more ? 0 : V_IMM | V_MEM, more ? n->args[i + 2] : NULL, -1);
    }
    const I64 op = n->ops[i], mode = br ? n->brmodes[i] : n->modes[i];
    int cc, par = P_NO;
    if (mode == 2) {
      XVal xa = cur.x, xb = nxt.x;
      if (!cur.f) {
        xa = (XVal){.x = free_x(p, -1)};
        hold_x(p, xa.x);
        zero_x(c, xa.x);
        op_r(c, OP_F2 | 0x0F2A | OP_W, xa.x, cur.v.r, 0, 0);      /* cvtsi2sd */
      }
      if (!nxt.f) {
        xb = (XVal){.x = free_x(p, -1)};
        hold_x(p, xb.x);
        zero_x(c, xb.x);
        op_r(c, OP_F2 | 0x0F2A | OP_W, xb.x, nxt.v.r, 0, 0);
      }
      if (!fix_on(p->cc, FIX_FLOAT_COMPARE) && (op == IC_EQU_EQU || op == IC_NOT_EQU)) {   /* the bits, as mk_cmp() */
        movq_rx(c, RCX, xa.x);
        movq_rx(c, RDX, xb.x);
        alu_rr(c, ALU_CMP, RCX, RDX);
        cc = cmp_cc(op, 0);
      } else
        cc = cmp_xx(c, op, &xa, &xb, &par);
      if (!cur.f) drop_x(p, xa.x);
      if (!nxt.f) drop_x(p, xb.x);
    } else {
      if (cur.f) movq_rx(c, RCX, cur.x.x);
      if (nxt.f) movq_rx(c, RDX, nxt.x.x);
      Val t = nxt.f ? (Val){.kind = V_REG, .r = RDX} : nxt.v;
      alu_v(c, ALU_CMP, cur.f ? RCX : cur.v.r, &t);
      cc = cmp_cc(op, mode);
    }
    if (cur.f) drop_xv(p, &cur.x);
    else drop_v(p, &cur.v);
    if (!more) {
      if (nxt.f) drop_xv(p, &nxt.x);
      else drop_v(p, &nxt.v);
    }
    jump_not(p, cc, par, l);
    if (more && !nxt.f && !in_pool(nxt.v.r) && n->args[i + 2]->wr & BIT(nxt.v.r)) {      /* its value as it is now */
      const int r = free_reg(p, -1);
      mov_rr(c, r, nxt.v.r);
      hold(p, r);
      nxt.v.r = (I8)r;
    } else if (more && nxt.f && nxt.x.x >= 8 && n->args[i + 2]->wr & BIT(16 + nxt.x.x)) {
      const int x = free_x(p, -1);
      mov_xx(c, x, nxt.x.x);
      hold_x(p, x);
      nxt.x.x = x;
    }
    cur = nxt;
  }
}

/* To l if n is true (sense), or if it is false.  br: it is a statement's
 * condition, not the operand of an && or || whose value is wanted. */
static void gen_cond(Prs *p, Node *n, Label *l, Bool sense, Bool br) {
  if (DEEP(p)) {
    deeper(p, gen_cond, (I64)n, (I64)l, sense, br);
    return;
  }
  Code *c = p->code;
  n = skip_nops(n);
  switch (n->kind) {
    case N_NUM:
      if ((n->ival != 0) == sense) jmp_label(c, l);
      return;
    case N_NOT:
      gen_cond(p, n->a, l, !sense, br);
      return;
    case N_LAND: case N_LOR:
      if (sense == (n->kind == N_LOR)) {
        gen_cond(p, n->a, l, sense, br);
        gen_cond(p, n->b, l, sense, br);
      } else {
        Label *skip = label_new(p);
        gen_cond(p, n->a, skip, !sense, br);
        gen_cond(p, n->b, l, sense, br);
        put_label(p, skip);
      }
      return;
    case N_CMP: {
      int par, cc = compare(p, n, br, &par);
      if (!sense) jump_not(p, cc, par, l);
      else if (par == P_AND) {
        Label *no = label_new(p);
        jcc_label(c, CC_P, no);
        jcc_label(c, cc, l);
        put_label(p, no);
      } else {
        if (par == P_OR) jcc_label(c, CC_P, l);
        jcc_label(c, cc, l);
      }
      return;
    }
    case N_CMPCHAIN: {
      Label *no = sense ? label_new(p) : l;
      chain(p, n, no, br);
      if (sense) {
        jmp_label(c, l);
        put_label(p, no);
      }
      return;
    }
    case N_INTRIN:
      if (!is_bit_op(n)) break;
      bit_op(p, n);
      jcc_label(c, sense ? CC_B : CC_AE, l);
      return;
  }
  truth(p, n, br);
  jcc_label(c, sense ? CC_NE : CC_E, l);
}

/* r = the condition code, 0 or 1 */
static void set_cc(Code *c, int cc, int par, int r) {
  setcc(c, cc, r);
  if (par) {
    setcc(c, par == P_AND ? CC_NP : CC_P, RCX);
    op_r(c, (par == P_AND ? 0x20 : 0x08) | OP_B, RCX, r, 0, 0);     /* and r8,cl, or r8,cl */
  }
  extend(c, r, r, 1, FALSE);
}

/* r = whether n is true */
static void gen_bool(Prs *p, Node *n, int r) {
  if (is_bool(strip(n))) g(p, n, r);
  else {
    truth(p, n, FALSE);
    set_cc(p->code, CC_NE, P_NO, r);
  }
}

/* ------------------------------------------------------------ assignments */

/* x = a op b, as TempleOS calculates it: with the FPU, in 80 bits; a and b
 * are F64s in memory, or I64s, of which it takes all 64 bits.  Its own
 * compiler (module.c) does that with the constants of a program. */
static void x87_op(Code *c, I64 op, int x, Mem a, Bool ai, Mem b, Bool bi) {
  op_m(c, ai ? 0xDF : 0xDD, ai ? 5 : 0, a, 0, 0);           /* fild, fld */
  op_m(c, bi ? 0xDF : 0xDD, bi ? 5 : 0, b, 0, 0);
  U8 *o = ins(c);
  *o++ = 0xDE;                                              /* faddp, fmulp, fsubp, fdivp st1 */
  *o++ = op == IC_ADD ? 0xC1 : op == IC_MUL ? 0xC9 : op == IC_SUB ? 0xE9 : 0xF9;
  done(c, o);
  op_m(c, 0xDD, 3, mem_reg(RSP, 0), 0, 0);                  /* fstp */
  movsd_xm(c, x, mem_reg(RSP, 0));
}

static void f64_op(Prs *p, I64 op, int x, XVal *v) {
  U32 o = 0;
  switch (op) {
    case IC_ADD: o = SSE_ADD; break;
    case IC_SUB: o = SSE_SUB; break;
    case IC_MUL: o = SSE_MUL; break;
    case IC_DIV: o = SSE_DIV; break;
    default: LexExcept(p->cc, (U8 *)"Internal: bad F64 op ");
  }
  if (MODULE(p->cc)) {
    Code *c = p->code;
    lea(c, RSP, mem_reg(RSP, -16));
    movsd_mx(c, mem_reg(RSP, 0), x);
    if (v->x >= 0) movsd_mx(c, mem_reg(RSP, 8), v->x);
    x87_op(c, op, x, mem_reg(RSP, 0), FALSE, v->x >= 0 ? mem_reg(RSP, 8) : v->m, FALSE);
    lea(c, RSP, mem_reg(RSP, 16));
    return;
  }
  sse(p->code, OP_F2 | 0x0F00 | o, x, v);
}

/* The same for n, a op b, in TempleOS's own compiler. */
static void x87_bin(Prs *p, Node *n, int x) {
  Code *c = p->code;
  Bool is_int[2];
  lea(c, RSP, mem_reg(RSP, -16));
  for (int k = 0; k < 2; k++) {
    const int i = n->bf ? 1 - k : k;
    Node *s = strip(i ? n->b : n->a);
    if ((is_int[i] = s->kind == N_I2F)) {
      Val v = val(p, s->a, 0, NULL, -1);
      mov_mr(c, mem_reg(RSP, 8 * i), v.r, 8);
      drop_v(p, &v);
    } else {
      XVal v = xval(p, s, FALSE, NULL, -1);
      movsd_mx(c, mem_reg(RSP, 8 * i), v.x);
      drop_xv(p, &v);
    }
  }
  x87_op(c, n->op, x, mem_reg(RSP, 0), is_int[0], mem_reg(RSP, 8), is_int[1]);
  lea(c, RSP, mem_reg(RSP, 16));
}
static void i2f_xr(Code *c, int x, int r) {
  zero_x(c, x);                                /* CVTSI2SD waits for what is in it */
  op_r(c, OP_F2 | 0x0F2A | OP_W, x, r, 0, 0);
}
static void f2i_rx(Code *c, int r, int x) { op_r(c, OP_F2 | 0x0F2C | OP_W, r, x, 0, 0); }

/* Has TempleOS's value of lv=x, and of lv+=x and the like with a constant
 * x, been cut to what lv holds?  Else it is all of what was calculated, so
 * (u8-=10)<0 can be true. */
static Bool by_val(Node *lv) { return !lv->tvar && msize(lv) < 8 && !isf(lv->cls) && direct(lv, TRUE); }

/* R = R op b, if w is that, R being a variable's register. */
static Bool in_place(Prs *p, int R, Node *w) {
  if (w->kind != N_BIN || isf(w->cls)) return FALSE;
  const I64 op = w->op;
  Node *a = strip(w->a), *b = strip(w->b);
  if (b->rvar == R && (op == IC_ADD || op == IC_MUL || op == IC_AND || op == IC_OR || op == IC_XOR)) {
    Node *t = a;
    a = b;
    b = t;
  }
  if (a->rvar != R || (b->rd | b->wr) & BIT(R)) return FALSE;
  if (op == IC_ADD && !is_imm(b) && sum(p, w, R, -1)) return TRUE;
  Val v = val(p, b, V_IMM | V_MEM, NULL, -1);
  int_op(p, op, R, &v, node_uns(w));
  drop_v(p, &v);
  return TRUE;
}

/* The same for an F64's register. */
static Bool in_place_x(Prs *p, int X, Node *w) {
  if (w->kind != N_BIN || !isf(w->cls) || (w->op != IC_ADD && w->op != IC_SUB && w->op != IC_MUL && w->op != IC_DIV)) return FALSE;
  Node *a = strip(w->a), *b = strip(w->b);
  if (b->xvar == X && (w->op == IC_ADD || w->op == IC_MUL)) {
    Node *t = a;
    a = b;
    b = t;
  }
  if (a->xvar != X || b->wr & BIT(16 + X)) return FALSE;
  XVal v = xval(p, b, TRUE, NULL, -1);
  f64_op(p, w->op, X, &v);
  drop_xv(p, &v);
  return TRUE;
}

static void incdec(Prs *p, Node *n, int r);

/* lv=v; vf: the value goes first, and then the address.  Its own value is
 * wanted in r, or in XMM register x, or, both being -1, not at all. */
static void assign(Prs *p, Node *lv, Node *v, Bool vf, int r, int x) {
  if (DEEP(p)) {
    deeper(p, assign, (I64)lv, (I64)v, vf, r, x);
    return;
  }
  Code *c = p->code;
  Node *w = strip(v);
  const I64 size = store_size(lv);
  Mem m;
  Node small;
  if (r < 0 && x < 0 && skip_nops(v) == w && cuts(lv, w)) {
    small = *w;
    small.cls = ht_types[cls_raw(lv->cls)];
    v = w = &small;
  }
  if (r < 0 && x < 0 && skip_nops(v) == w && (lv->rvar || direct(lv, TRUE))) {
    /* lv=i++ and lv=*p++: TempleOS sets lv first, and then i or p.  It is
     * not the same if that is in lv. */
    Node *i = w->kind == N_DEREF ? w->a : w;
    if ((i->kind == N_POSTINC || i->kind == N_POSTDEC) && !isf(i->a->cls) && !i->a->eff) {
      Node t = w == i ? *i->a : *w;
      if (w != i) t.a = i->a;
      t.eff = FALSE;
      t.wr = 0;
      assign(p, lv, &t, TRUE, -1, -1);
      incdec(p, i, -1);
      return;
    }
  }
  if (lv->rvar) {
    const int R = lv->rvar;
    if (!((w->rd | w->wr) & BIT(R))) g(p, w, R);
    else if (is_scalar(w) && !w->rvar) {       /* p=p->next */
      m = mem_of(p, w, -1);
      mov_rm(c, R, m, msize(w), sgn(w->cls));
      drop_m(p, &m);
    } else if (!in_place(p, R, w)) {
      Val a = val(p, w, 0, NULL, -1);
      mov_rr(c, R, a.r);
      drop_v(p, &a);
    }
    if (r >= 0) mov_rr(c, r, R);
    if (x >= 0) movq_xr(c, x, R);
    return;
  }
  if (lv->xvar) {
    const int X = lv->xvar;
    if (!((w->rd | w->wr) & var_bit(lv))) gx(p, w, X);
    else if (!in_place_x(p, X, w)) {
      XVal a = xval(p, w, FALSE, NULL, -1);
      mov_xx(c, X, a.x);
      drop_xv(p, &a);
    }
    if (r >= 0) movq_rx(c, r, X);
    if (x >= 0) mov_xx(c, x, X);
    return;
  }
  if (isf(lv->cls) && in_xmm(w)) {
    const int y = x >= 0 ? x : free_x(p, -1);
    if (vf) {
      gx(p, w, y);
      hold_x(p, y);
      m = mem_of(p, lv, -1);
      drop_x(p, y);
    } else {
      m = mem_keep(p, mem_of(p, lv, -1), v);
      gx(p, w, y);
    }
    movsd_mx(c, m, y);
    drop_m(p, &m);
    if (r >= 0) movq_rx(c, r, y);
    return;
  }
  Val a;
  const Bool cut = by_val(lv), imm = is_num(w) && size < 8;
  if (!vf) m = mem_keep(p, mem_of(p, lv, -1), v);
  if (imm) a = (Val){.kind = V_IMM, .i = w->ival};
  else a = val(p, w, size < 4 ? 0 : V_IMM, vf ? lv : NULL, -1);
  if (vf) m = mem_of(p, lv, -1);
  if (a.kind == V_REG) mov_mr(c, m, a.r, size);
  else if (a.of) mov_ma(c, m, a.i, a.of, size);
  else mov_mi(c, m, a.i, size);
  drop_m(p, &m);
  drop_v(p, &a);
  if (r < 0 && x >= 0) r = RCX;
  else x = -1;
  if (r < 0) return;
  if (a.kind == V_IMM) mov_ra(c, r, cut ? extended(a.i, lv->cls) : a.i, a.of);
  else if (cut) extend(c, r, a.r, size, sgn(lv->cls));
  else mov_rr(c, r, a.r);
  if (x >= 0) movq_xr(c, x, r);
}

/* An integer in memory that lock {} makes ++, -- and op= atomic on. */
static Bool lockable(Prs *p, Node *lv) {
  return p->lock_cnt && lv->kind != N_LOCAL && !isf(lv->cls);
}

/* LOCK op m,r for op 0F C0 (XADD) or 0F B0 (CMPXCHG), sized. */
static void lock_mr(Code *c, U32 op8, I64 size, int r, Mem m) {
  BYTES(c, "\xF0");
  op_m(c, op_size(op8 + 1, size), r, m, 0, 0);
}

/* lv op= v, an F64 being involved; the value goes to r or x. */
static void opassign_f(Prs *p, Node *n, int r, int x) {
  Code *c = p->code;
  Node *lv = n->a, *v = n->b;
  const Bool lf = isf(lv->cls), mod = n->op == IC_MOD;
  const int R = lv->rvar, X = lv->xvar, y = X && !mod ? X : x >= 0 ? x : free_x(p, -1);
  Mem m = {.base = -1, .index = -1};
  XVal b;
  if (n->bf || R || X) {
    b = xval(p, v, !mod, R || X ? NULL : lv, y);
    if (!R && !X) m = mem_of(p, lv, -1);
  } else {
    m = mem_keep(p, mem_of(p, lv, -1), v);
    b = xval(p, v, !mod, NULL, y);
  }
  if (R) {
    if (lf) movq_xr(c, y, R);
    else i2f_xr(c, y, R);
  } else if (X)
    mov_xx(c, y, X);
  else if (lf)
    movsd_xm(c, y, m);
  else {
    mov_rm(c, RCX, m, msize(lv), sgn(lv->cls));
    i2f_xr(c, y, RCX);
  }
  if (mod) {
    lea(c, RSP, mem_reg(RSP, -16));
    movsd_mx(c, mem_reg(RSP, 8), b.x);
    movsd_mx(c, mem_reg(RSP, 0), y);
    x87_mod(c);
    movsd_xm(c, y, mem_reg(RSP, 0));
    lea(c, RSP, mem_reg(RSP, 16));
  } else
    f64_op(p, n->op, y, &b);
  if (lf) {
    if (R) movq_rx(c, R, y);
    else if (X) mov_xx(c, X, y);
    else movsd_mx(c, m, y);
    if (r >= 0) movq_rx(c, r, y);
    if (x >= 0) mov_xx(c, x, y);
  } else {
    const int t = R ? R : RCX;
    f2i_rx(c, t, y);
    if (!R) mov_mr(c, m, t, store_size(lv));
    if (r >= 0) mov_rr(c, r, t);
    if (x >= 0) movq_xr(c, x, t);
  }
  drop_m(p, &m);
  drop_xv(p, &b);
}

/* lv op= v; its value goes to r, if that is not -1. */
static void opassign(Prs *p, Node *n, int r) {
  Code *c = p->code;
  Node *lv = n->a, *v = strip(n->b);
  const I64 op = n->op, size = store_size(lv);
  const Bool s = sgn(lv->cls), uns = isu(lv->cls);        /* x/=y: whatever y is */
  const Bool alu = op == IC_ADD || op == IC_SUB || op == IC_AND || op == IC_OR || op == IC_XOR;
  const Bool shift = op == IC_SHL || op == IC_SHR, lock = lockable(p, lv);
  Val a;
  Mem m;
  if (isf(n->b->cls) || (isf(lv->cls) && !alu && !shift) || (isf(lv->cls) && (op == IC_ADD || op == IC_SUB))) {
    opassign_f(p, n, r, -1);
    return;
  }
  /* With Carry: v+=1 of a variable is an INC, and leaves the flag as it was. */
  const Bool one = p->carry && (op == IC_ADD || op == IC_SUB) && is_num(v) && (v->ival == 1 || v->ival == -1) && direct(lv, TRUE);
  if (lv->rvar) {
    a = val(p, v, V_IMM | V_MEM, NULL, -1);
    if (one) add_ri(c, lv->rvar, op == IC_ADD ? a.i : -a.i);
    else int_op(p, op, lv->rvar, &a, uns);
    drop_v(p, &a);
    if (r >= 0) mov_rr(c, r, lv->rvar);
    return;
  }
  hold(p, r);
  if (n->bf) {
    a = val(p, v, V_IMM, lv, -1);
    m = mem_of(p, lv, -1);
  } else {
    m = mem_keep(p, mem_of(p, lv, -1), v);
    a = val(p, v, V_IMM, NULL, -1);
  }
  if (r < 0 && alu) {
    const int o = op == IC_ADD ? ALU_ADD : op == IC_SUB ? ALU_SUB : op == IC_AND ? ALU_AND : op == IC_OR ? ALU_OR : ALU_XOR;
    if (a.of && size < 8) {
      mov_ra(c, RCX, a.i, a.of);
      a = (Val){.kind = V_REG, .r = RCX};
    }
    if (lock) BYTES(c, "\xF0");
    if (a.kind == V_REG) alu_mr(c, o, m, a.r, size);
    else if (a.of) alu_ma(c, o, m, a.i, a.of);
    else if ((o == ALU_ADD || (o == ALU_SUB && a.i != I32_MIN)) && a.i && (one || !p->carry))
      add_mi(c, m, o == ALU_ADD ? a.i : -a.i, size);
    else
      alu_mi(c, o, m, a.i, size);
  } else if (lock) {                           /* a LOCK CMPXCHG loop: any op is atomic */
    const Bool keep = p->busy & BIT(RAX);      /* CMPXCHG compares with RAX */
    mov_rv(c, RCX, &a);
    lea(c, RDX, m);
    push_r(c, R10);
    push_r(c, R11);
    if (keep) push_r(c, RAX);
    mov_rr(c, R10, RCX);
    mov_rr(c, R11, RDX);
    const I64 again = c->len;
    mov_rm(c, RAX, mem_reg(R11, 0), size, s);  /* the old value */
    push_r(c, RAX);
    int_op(p, op, RAX, &(Val){.kind = V_REG, .r = R10}, uns);
    mov_rr(c, RDX, RAX);                       /* the new one */
    pop_r(c, RAX);
    lock_mr(c, 0x0FB0, size, RDX, mem_reg(R11, 0));       /* stored if no one changed it */
    U8 *q = ins(c);
    *q++ = 0x75;                               /* jne again */
    *q++ = (U8)(again - (c->len + 2));
    done(c, q);
    if (keep) pop_r(c, RAX);
    pop_r(c, R11);
    pop_r(c, R10);
    if (r >= 0) mov_rr(c, r, RDX);
  } else if (r < 0 && shift && a.kind == V_IMM && (size == 8 || (a.i & 63) < 32)) {
    const I64 k = a.i & 63;
    const int o = op == IC_SHL ? SH_L : uns ? SH_R : SH_AR;
    if (k == 1) op_m(c, op_size(0xD1, size) & ~OP_B, o, m, 0, 0);
    else if (k) op_m(c, op_size(0xC1, size) & ~OP_B, o, m, 1, k);
  } else {
    const int t = r >= 0 ? r : op == IC_MUL || shift ? RDX : free_reg(p, -1);
    hold(p, t);
    mov_rm(c, t, m, msize(lv), s);
    int_op(p, op, t, &a, uns);
    mov_mr(c, m, t, size);
    drop(p, t);
    if (r >= 0 && alu && is_num(v) && by_val(lv)) extend(c, r, r, size, s);
  }
  drop_m(p, &m);
  drop_v(p, &a);
  drop(p, r);
}

/* ++ and --, the value goes to r or x, or nowhere. */
static void incdec_x(Prs *p, Node *n, int r, int x) {
  Code *c = p->code;
  Node *lv = n->a;
  const Bool post = n->kind == N_POSTINC || n->kind == N_POSTDEC, inc = n->kind == N_PREINC || n->kind == N_POSTINC;
  const int R = lv->rvar, X = lv->xvar, y = X ? X : x >= 0 ? x : free_x(p, -1);
  Mem m = {.base = -1, .index = -1};
  XVal one = {.x = -1, .m = {.base = -1, .index = -1, .data = TRUE, .disp = (I32)code_const(c, f2i(1.0))}};
  if (X) {
    if (post && r >= 0) movq_rx(c, r, X);
    if (post && x >= 0) mov_xx(c, x, X);
    f64_op(p, inc ? IC_ADD : IC_SUB, X, &one);
    if (!post && r >= 0) movq_rx(c, r, X);
    if (!post && x >= 0) mov_xx(c, x, X);
    return;
  }
  hold(p, r);
  if (!R) m = mem_of(p, lv, -1);
  if (R) movq_xr(c, y, R);
  else movsd_xm(c, y, m);
  if (post && r >= 0) movq_rx(c, r, y);
  int z = y;
  if (post && x >= 0) {
    z = free_x(p, y);
    mov_xx(c, z, y);
  }
  f64_op(p, inc ? IC_ADD : IC_SUB, z, &one);
  if (R) movq_rx(c, R, z);
  else movsd_mx(c, m, z);
  if (!post && r >= 0) movq_rx(c, r, z);
  drop_m(p, &m);
  drop(p, r);
}

static void incdec(Prs *p, Node *n, int r) {
  Code *c = p->code;
  Node *lv = n->a;
  const Bool post = n->kind == N_POSTINC || n->kind == N_POSTDEC, inc = n->kind == N_PREINC || n->kind == N_POSTINC;
  const I64 k = inc ? n->ival : -n->ival, size = store_size(lv);
  if (isf(lv->cls)) {
    incdec_x(p, n, r, -1);
    return;
  }
  if (lv->rvar) {
    if (post && r >= 0) mov_rr(c, r, lv->rvar);
    if (fits32(k)) add_ri(c, lv->rvar, k);
    else {
      mov_ri(c, RCX, k);
      alu_rr(c, ALU_ADD, lv->rvar, RCX);
    }
    if (!post && r >= 0) mov_rr(c, r, lv->rvar);
    return;
  }
  hold(p, r);
  Mem m = mem_of(p, lv, -1);
  if (lockable(p, lv)) {                       /* LOCK XADD */
    mov_ri(c, RCX, k);
    lock_mr(c, 0x0FC0, size, RCX, m);
    if (r >= 0) {
      if (!post) {
        mov_ri(c, RDX, k);
        alu_rr(c, ALU_ADD, RCX, RDX);
      }
      extend(c, r, RCX, size, sgn(lv->cls));
    }
  } else if (r < 0 && fits32(k)) add_mi(c, m, k, size);
  else {
    const int t = r >= 0 ? r : RDX;
    mov_rm(c, t, m, msize(lv), sgn(lv->cls));
    if (fits32(k)) lea(c, RCX, mem_reg(t, k));
    else {
      mov_ri(c, RCX, k);
      alu_rr(c, ALU_ADD, RCX, t);
    }
    mov_mr(c, m, RCX, size);
    if (!post && r >= 0) extend(c, r, RCX, msize(lv), sgn(lv->cls));      /* the value is what is stored now */
  }
  drop_m(p, &m);
  drop(p, r);
}

/* ------------------------------------------------------------ calls */

static Mem fun_slot(CHashFun *f) {
  if (obj_on) obj_slot(OB_FUN_SLOT, &f->exe_addr, f, f->str);
  return mem_abs((I64)&f->exe_addr, (I64)&f->exe_addr);
}

static void push_arg(Prs *p, Node *a) {
  Code *c = p->code;
  Val v = val(p, a, V_IMM | V_MEM, NULL, -1);
  if (v.kind == V_IMM) push_i(c, v.i, v.of);
  else if (v.kind == V_MEM) push_m(c, v.m);
  else push_r(c, v.r);
  drop_v(p, &v);
}

/* A call; the value is in RAX.  Nothing is busy. */
static void call(Prs *p, Node *n) {
  Code *c = p->code;
  CHashFun *f = n->fun ? n->fun : n->fsig;
  const Bool varargs = Bt(&f->flags, Ff_DOT_DOT_DOT);
  const I64 total = n->nargs + (varargs ? 1 : 0);
  Bool eff = FALSE;
  if (!n->fun) {                      /* through a pointer: it is read before the arguments, if they may change it */
    for (I64 i = 0; i < n->nargs; i++) eff |= n->args[i]->eff;
    if (eff) push_arg(p, n->a);
  }
  for (I64 i = n->nargs - 1; i >= n->nfixed; i--) push_arg(p, n->args[i]);
  if (varargs) push_i(c, n->nargs - n->nfixed, 0);
  for (I64 i = n->nfixed - 1; i >= 0; i--) push_arg(p, n->args[i]);
  if (!n->fun) {
    if (eff) mov_rm(c, RAX, mem_reg(RSP, total * 8), 8, FALSE);
    else g(p, n->a, RAX);
  }
  xvars_out(p);
  if (!n->fun) BYTES(c, "\xFF\xD0");  /* call rax: irq.c knows this form */
  else if (f == p->fun) {           /* itself: its address is not known yet, but where it is from here */
    U8 *b = ins(c);
    *b++ = 0xE8;
    code_fix(c, b - c->buf, FIX_CALL, p->lb_start);
    done(c, put32(b, 0));
  } else if (!Bt(&f->flags, Cf_EXTERN) && fits32((I64)f->exe_addr) && f->exe_addr)
    call_abs(c, f->exe_addr);
  else
    op_m(c, 0xFF, 2, fun_slot(f), 0, 0);
  const Bool callee_pops = (Bt(&f->flags, Ff_RET1) || Bt(&f->flags, Ff_ARGPOP)) && !Bt(&f->flags, Ff_NOARGPOP);
  const I64 pop = (callee_pops ? 0 : total * 8) + (eff ? 8 : 0);
  if (pop) add_ri(c, RSP, pop);
  xvars_in(p);
  /* The value is all of RAX, whatever the return class: `Bool F() {return
   * x&0x100;}` is true if the bit is set.  (Thunks widen what C returns.) */
}

/* ------------------------------------------------------------ inline functions */

/* How many arguments it takes. */
I64 intrin_args(I64 ic) {
  switch (ic) {
    case IC_BT: case IC_BTS: case IC_BTR: case IC_BTC: case IC_LBTS: case IC_LBTR: case IC_LBTC:
    case IC_MIN_I64: case IC_MAX_I64: case IC_MIN_U64: case IC_MAX_U64: case IC_MOD_U64:
    case IC_SWAP_U8: case IC_SWAP_U16: case IC_SWAP_U32: case IC_SWAP_I64:
    case IC_QUE_INS: case IC_QUE_INS_REV: case IC_OUT_U8: case IC_OUT_U16: case IC_OUT_U32:
      return 2;
    case IC_RDTSC: case IC_GET_RFLAGS: case IC_CARRY: case IC_GET_RAX: case IC_GET_RBP: case IC_GET_RSP:
    case IC_POP: case IC_FS: case IC_GS: case IC_CLFLUSH: case IC_INVLPG:
      return 0;
  }
  return 1;
}

/* Those with code of their own here; for the others there are functions
 * (intrin_helper()). */
Bool intrin_known(I64 ic) {
  switch (ic) {
    case IC_BT: case IC_BTS: case IC_BTR: case IC_BTC: case IC_LBTS: case IC_LBTR: case IC_LBTC: case IC_BSF: case IC_BSR:
    case IC_TOUPPER: case IC_ABS_I64: case IC_SIGN_I64: case IC_MIN_I64: case IC_MAX_I64: case IC_MIN_U64: case IC_MAX_U64:
    case IC_SQR_I64: case IC_SQR_U64: case IC_MOD_U64: case IC_SWAP_U8: case IC_SWAP_U16: case IC_SWAP_U32: case IC_SWAP_I64:
    case IC_SQR: case IC_SQRT: case IC_SIN: case IC_COS: case IC_TAN: case IC_ATAN: case IC_ABS: case IC_TO_I64: case IC_TO_F64:
    case IC_TO_BOOL: case IC_RDTSC: case IC_GET_RFLAGS: case IC_SET_RFLAGS: case IC_CARRY: case IC_GET_RAX: case IC_SET_RAX:
    case IC_GET_RBP: case IC_SET_RBP: case IC_GET_RSP: case IC_SET_RSP: case IC_PUSH: case IC_POP: case IC_FS: case IC_GS:
    case IC_QUE_INIT: case IC_QUE_INS: case IC_QUE_INS_REV: case IC_QUE_REM: case IC_CLFLUSH: case IC_INVLPG: return TRUE;
  }
  return FALSE;
}

/* Both arguments in registers.  The second one goes first, but as with
 * operators, one that is late is read when both are used. */
static void two_args(Prs *p, Node *n, Val *a, Val *b) {
  if (n->bf) {
    *a = val(p, n->args[0], 0, n->args[1], -1);
    *b = val(p, n->args[1], 0, NULL, -1);
  } else {
    *b = val(p, n->args[1], 0, n->args[0], -1);
    *a = val(p, n->args[0], 0, NULL, -1);
  }
}

/* TempleOS's templates (Compiler/Templates.HC): the x87 at 64-bit
 * precision, rounded to F64 by the FSTP.  The number is on the stack, and
 * what comes out takes its place; or it is in RAX, and TRUE. */
static Bool x87_fun(Prs *p, I64 ic) {
  Code *c = p->code;
#define FNSTSW_TEST "\xDF\xE0\x66\xA9\x00\x04"              /* fnstsw ax; test ax,0x400 */
#define ST_POP "\xDD\xC0\xD9\xF7"                           /* ffree st0; fincstp */
  BYTES(c, "\xDD\x04\x24");                                 /* fld qword [rsp] */
  switch (ic) {
    case IC_SQR: BYTES(c, "\xD8\xC8"); break;               /* fmul st0,st0 */
    case IC_SQRT: BYTES(c, "\xD9\xFA"); break;              /* fsqrt */
    case IC_ATAN: BYTES(c, "\xD9\xE8\xD9\xF3" FNSTSW_TEST "\x75\xF6"); break;       /* fld1; 1: fpatan .. jnz 1b */
    default:
      if (!tosrun_fix[FIX_LARGE_ANGLES]) {
        if (ic == IC_TAN) BYTES(c, "\xD9\xF2" FNSTSW_TEST "\x75\xF6" ST_POP);       /* 1: fptan .. jnz 1b */
        else if (ic == IC_SIN) BYTES(c, "\xD9\xFE");
        else BYTES(c, "\xD9\xFF");
        break;
      }
      /* For |d|>=2^63 FSIN and FCOS give d back and FPTAN never ends; with
       * the patch "large-angles", C's sin() ... take over there. */
      if (ic == IC_TAN) BYTES(c, "\xD9\xF2" FNSTSW_TEST);
      else if (ic == IC_SIN) BYTES(c, "\xD9\xFE" FNSTSW_TEST);
      else BYTES(c, "\xD9\xFF" FNSTSW_TEST);
      Label *ok = label_new(p), *end = label_new(p);
      jcc_label(c, CC_E, ok);
      BYTES(c, ST_POP);
      call_out(p, ic == IC_SIN   ? helper(&big_sin_t, (void *)big_sin, 1, "f", 'f')
                  : ic == IC_COS ? helper(&big_cos_t, (void *)big_cos, 1, "f", 'f')
                                 : helper(&big_tan_t, (void *)big_tan, 1, "f", 'f'));
      jmp_label(c, end);
      put_label(p, ok);
      if (ic == IC_TAN) BYTES(c, ST_POP);                   /* FPTAN pushes 1.0 too */
      BYTES(c, "\xDD\x1C\x24");
      pop_r(c, RAX);
      put_label(p, end);
      return TRUE;
  }
  BYTES(c, "\xDD\x1C\x24");                                 /* fstp qword [rsp] */
  return FALSE;
}

static void fs_reg(Code *c, int r, I64 kind, I64 off) {     /* mov r,fs:[off] */
  U8 *b = ins(c);
  *b++ = 0x64;
  *b++ = (U8)(0x48 | (r & 8) >> 1);
  *b++ = 0x8B;
  *b++ = (U8)((r & 7) << 3 | 4);
  *b++ = 0x25;
  code_note(c, b - c->buf, kind, TRUE, 0, 0);
  done(c, put32(b, off));
}

/* An inline function; its value goes to r, if that is not -1. */
static void intrin(Prs *p, Node *n, int r) {
  Code *c = p->code;
  const I64 ic = n->op;
  Node **arg = n->args;
  Val a, b;
  U32 saved;
  switch (ic) {
    case IC_BT: case IC_BTS: case IC_BTR: case IC_BTC: case IC_LBTS: case IC_LBTR: case IC_LBTC:
      bit_op(p, n);
      if (r >= 0) set_cc(c, CC_B, P_NO, r);
      return;
    case IC_MIN_I64: case IC_MAX_I64: case IC_MIN_U64: case IC_MAX_U64:
      if (r < 0) r = free_reg(p, -1);
      if (n->bf) {
        g(p, arg[0], r);
        hold(p, r);
        b = val(p, arg[1], 0, NULL, -1);
        drop(p, r);
      } else {
        b = val(p, arg[1], 0, arg[0], r);
        g(p, arg[0], r);
      }
      alu_rr(c, ALU_CMP, r, b.r);
      cmov_rr(c, ic == IC_MIN_I64 ? CC_G : ic == IC_MAX_I64 ? CC_L : ic == IC_MIN_U64 ? CC_A : CC_B, r, b.r);
      drop_v(p, &b);
      return;
    case IC_MOD_U64:                                        /* q, d */
      saved = push_busy(p);
      two_args(p, n, &a, &b);
      mov_rr(c, RCX, b.r);
      if (a.r == RAX) mov_rr(c, RBX, RAX), a.r = RBX;
      mov_rm(c, RAX, mem_reg(a.r, 0), 8, FALSE);
      mov_ri(c, RDX, 0);
      un_r(c, UN_DIV, RCX);
      mov_mr(c, mem_reg(a.r, 0), RAX, 8);
      if (r >= 0) mov_rr(c, r, RDX);
      p->busy = 0;
      if (saved) pop_busy(p, saved);
      return;
    case IC_SWAP_U8: case IC_SWAP_U16: case IC_SWAP_U32: case IC_SWAP_I64: {
      const I64 size = ic == IC_SWAP_U8 ? 1 : ic == IC_SWAP_U16 ? 2 : ic == IC_SWAP_U32 ? 4 : 8;
      two_args(p, n, &a, &b);
      mov_rm(c, RCX, mem_reg(a.r, 0), size, FALSE);
      mov_rm(c, RDX, mem_reg(b.r, 0), size, FALSE);
      mov_mr(c, mem_reg(a.r, 0), RDX, size);
      mov_mr(c, mem_reg(b.r, 0), RCX, size);
      break;
    }
    case IC_QUE_INIT:
      a = val(p, arg[0], 0, NULL, -1);
      mov_mr(c, mem_reg(a.r, 0), a.r, 8);
      mov_mr(c, mem_reg(a.r, 8), a.r, 8);
      if (r >= 0) mov_rr(c, r, a.r);
      drop_v(p, &a);
      return;
    case IC_QUE_INS:                                        /* entry, pred */
      two_args(p, n, &a, &b);
      mov_rm(c, RDX, mem_reg(b.r, 0), 8, FALSE);
      mov_mr(c, mem_reg(a.r, 0), RDX, 8);
      mov_mr(c, mem_reg(a.r, 8), b.r, 8);
      mov_mr(c, mem_reg(b.r, 0), a.r, 8);
      mov_mr(c, mem_reg(RDX, 8), a.r, 8);
      break;
    case IC_QUE_INS_REV:                                    /* entry, succ */
      two_args(p, n, &a, &b);
      mov_rm(c, RDX, mem_reg(b.r, 8), 8, FALSE);
      mov_mr(c, mem_reg(a.r, 0), b.r, 8);
      mov_mr(c, mem_reg(a.r, 8), RDX, 8);
      mov_mr(c, mem_reg(RDX, 0), a.r, 8);
      mov_mr(c, mem_reg(b.r, 8), a.r, 8);
      break;
    case IC_QUE_REM:
      a = val(p, arg[0], 0, NULL, -1);
      mov_rm(c, RCX, mem_reg(a.r, 0), 8, FALSE);
      mov_rm(c, RDX, mem_reg(a.r, 8), 8, FALSE);
      mov_mr(c, mem_reg(RDX, 0), RCX, 8);
      mov_mr(c, mem_reg(RCX, 8), RDX, 8);
      if (r >= 0) mov_rr(c, r, a.r);
      drop_v(p, &a);
      return;
    case IC_SET_RFLAGS:
      push_arg(p, arg[0]);
      BYTES(c, "\x9D");
      return;
    case IC_SET_RAX: g(p, arg[0], RAX); return;
    case IC_SET_RBP:
    case IC_SET_RSP:
      a = val(p, arg[0], 0, NULL, -1);
      mov_rr(c, ic == IC_SET_RBP ? RBP : RSP, a.r);
      drop_v(p, &a);
      return;
    case IC_PUSH: push_arg(p, arg[0]); return;
    case IC_CLFLUSH: case IC_INVLPG:
      if (n->nargs) g(p, arg[0], r >= 0 ? r : RAX);
      return;
  }
  if (r < 0) r = RAX;                                       /* only so that all of it is calculated */
  switch (ic) {
    case IC_SWAP_U8: case IC_SWAP_U16: case IC_SWAP_U32: case IC_SWAP_I64: case IC_QUE_INS: case IC_QUE_INS_REV:
      mov_rr(c, r, a.r);
      drop_v(p, &a);
      drop_v(p, &b);
      return;
    case IC_BSF: case IC_BSR:
      a = val(p, arg[0], V_MEM, NULL, -1);
      mov_ri(c, RCX, -1);
      if (a.kind == V_MEM) op_m(c, (ic == IC_BSF ? 0x0FBC : 0x0FBD) | OP_W, RDX, a.m, 0, 0);
      else op_r(c, (ic == IC_BSF ? 0x0FBC : 0x0FBD) | OP_W, RDX, a.r, 0, 0);
      cmov_rr(c, CC_E, RDX, RCX);
      mov_rr(c, r, RDX);
      drop_v(p, &a);
      return;
    case IC_TOUPPER:
      g(p, arg[0], r);
      lea(c, RCX, mem_reg(r, -'a'));
      lea(c, RDX, mem_reg(r, -0x20));
      alu_ri(c, ALU_CMP, RCX, 25);
      cmov_rr(c, CC_BE, r, RDX);
      return;
    case IC_ABS_I64:
      g(p, arg[0], r);
      mov_rr(c, RCX, r);
      un_r(c, UN_NEG, RCX);
      cmov_rr(c, CC_G, r, RCX);                             /* -x>0 */
      return;
    case IC_SIGN_I64:
      a = val(p, arg[0], 0, NULL, -1);
      test_rr(c, a.r, a.r);
      setcc(c, CC_G, RCX);
      setcc(c, CC_L, RDX);
      extend(c, RCX, RCX, 1, FALSE);
      extend(c, RDX, RDX, 1, FALSE);
      alu_rr(c, ALU_SUB, RCX, RDX);
      mov_rr(c, r, RCX);
      drop_v(p, &a);
      return;
    case IC_SQR_I64: case IC_SQR_U64:
      g(p, arg[0], r);
      imul_rr(c, r, r);
      return;
    case IC_SQR: case IC_SQRT: case IC_SIN: case IC_COS: case IC_TAN: case IC_ATAN:
      saved = push_busy(p);                                 /* FNSTSW changes RAX, C's functions all of them */
      push_arg(p, arg[0]);
      if (x87_fun(p, ic)) mov_rr(c, r, RAX);
      else pop_r(c, r);
      if (saved) pop_busy(p, saved);
      return;
    case IC_ABS:
      g(p, arg[0], r);
      bit_ri(c, BIT_R, r, 63);
      return;
    case IC_TO_I64:
      if (isf(arg[0]->cls)) {
        XVal x = xval(p, arg[0], TRUE, NULL, -1);
        sse(c, OP_F2 | 0x0F2C | OP_W, r, &x);
        drop_xv(p, &x);
      } else
        g(p, arg[0], r);
      return;
    case IC_TO_F64: g(p, arg[0], r); return;                /* of an F64, else it is made in an XMM register */
    case IC_TO_BOOL: gen_bool(p, arg[0], r); return;
    case IC_RDTSC:
      if (r != RAX) mov_rr(c, RCX, RAX);
      BYTES(c, "\x0F\x31\x48\xC1\xE2\x20\x48\x09\xD0");     /* rdtsc; shl rdx,32; or rax,rdx */
      if (r != RAX) {
        mov_rr(c, r, RAX);
        mov_rr(c, RAX, RCX);
      }
      return;
    case IC_GET_RFLAGS:
      BYTES(c, "\x9C");
      pop_r(c, r);
      return;
    case IC_CARRY: set_cc(c, CC_B, P_NO, r); return;
    case IC_GET_RAX: mov_rr(c, r, RAX); return;
    case IC_GET_RBP: mov_rr(c, r, RBP); return;
    case IC_GET_RSP: mov_rr(c, r, RSP); return;
    case IC_POP: pop_r(c, r); return;
    case IC_FS: fs_reg(c, r, RF_TASK, tls_off_task); return;
    case IC_GS: fs_reg(c, r, RF_CPU, tls_off_cpu); return;
  }
  saved = push_busy(p);
  for (I64 i = intrin_args(ic) - 1; i >= 0; i--) push_arg(p, arg[i]);
  call_out(p, intrin_helper(ic));
  mov_rr(c, r, RAX);
  if (saved) pop_busy(p, saved);
}

/* ------------------------------------------------------------ expressions */

/* r = n, which is in memory, or its address. */
static void load(Prs *p, Node *n, int r) {
  Code *c = p->code;
  Mem m = mem_of(p, n, r);
  if (by_address(n)) lea(c, r, m);
  else mov_rm(c, r, m, msize(n), sgn(n->cls));
  drop_m(p, &m);
}

static void gen_op(Prs *p, Node *n, int r) {
  Code *c = p->code;
  U32 saved;
  Val v;
  switch (n->kind) {
    case N_ADDR: {
      Mem m = mem_of(p, n->a, r);
      lea(c, r, m);
      drop_m(p, &m);
      return;
    }
    case N_NEG:
      g(p, n->a, r);
      if (isf(n->cls)) bit_ri(c, BIT_C, r, 63);
      else un_r(c, UN_NEG, r);
      return;
    case N_COM:
      g(p, n->a, r);
      un_r(c, UN_NOT, r);
      return;
    case N_NOT:
      if (is_bool(strip(n->a))) {
        g(p, n->a, r);
        op_r(c, 0x83, ALU_XOR, r, 1, 1);
      } else {
        truth(p, n->a, FALSE);
        set_cc(c, CC_E, P_NO, r);
      }
      return;
    case N_TOBOOL: gen_bool(p, n->a, r); return;
    case N_CMP: {
      int par, cc = compare(p, n, FALSE, &par);
      set_cc(c, cc, par, r);
      return;
    }
    case N_LAND: case N_LOR: case N_CMPCHAIN: {             /* TempleOS calculates both sides if the value is wanted;
                                                             * here b waits for a, as in an if */
      Label *end = label_new(p), *no = label_new(p);
      if (n->kind == N_CMPCHAIN) chain(p, n, no, FALSE);
      else gen_cond(p, n, no, FALSE, FALSE);
      mov_ri(c, r, 1);
      jmp_label(c, end);
      put_label(p, no);
      mov_ri(c, r, 0);
      put_label(p, end);
      return;
    }
    case N_LXOR: {
      gen_bool(p, n->bf ? n->b : n->a, r);
      hold(p, r);
      const int t = free_reg(p, -1);
      gen_bool(p, n->bf ? n->a : n->b, t);
      drop(p, r);
      alu_rr(c, ALU_XOR, r, t);
      return;
    }
    case N_F2I: {
      XVal x = xval(p, n->a, TRUE, NULL, -1);
      sse(c, OP_F2 | 0x0F2C | OP_W, r, &x);                 /* cvttsd2si */
      drop_xv(p, &x);
      return;
    }
    case N_BIN: gen_bin(p, n, r); return;
    case N_ASSIGN: assign(p, n->a, n->b, n->bf, r, -1); return;
    case N_OPASSIGN: opassign(p, n, r); return;
    case N_PREINC: case N_PREDEC: case N_POSTINC: case N_POSTDEC: incdec(p, n, r); return;
    case N_CALL:
      saved = push_busy(p);
      call(p, n);
      mov_rr(c, r, RAX);
      if (saved) pop_busy(p, saved);
      return;
    case N_INTRIN: intrin(p, n, r); return;
    case N_COMMA:
      v = val(p, n->a, 0, NULL, -1);
      drop_v(p, &v);
      g(p, n->b, r);
      return;
  }
  LexExcept(p->cc, (U8 *)"Internal: bad node ");
}

/* r = n.  r is not busy; it may be a variable's register if nothing in n
 * is about that variable. */
static void g(Prs *p, Node *n, int r) {
  if (DEEP(p)) {
    deeper(p, g, (I64)n, r);
    return;
  }
  Code *c = p->code;
  n = strip(n);
  switch (n->kind) {
    case N_NUM: case N_STR: case N_FNUM: mov_ra(c, r, const_bits(n), const_base(n)); return;
    case N_FUNADDR: mov_rm(c, r, fun_slot(n->fun), 8, FALSE); return;
    case N_RIP: {                                           /* lea r,[rip-7] */
      U8 *b = ins(c);
      *b++ = (U8)(0x48 | (r & 8) >> 1);
      *b++ = 0x8D;
      *b++ = (U8)(5 | (r & 7) << 3);
      done(c, put32(b, -7));
      return;
    }
    case N_LOCAL:
      if (n->rvar) {
        mov_rr(c, r, n->rvar);
        return;
      }
      if (n->xvar) {
        movq_rx(c, r, n->xvar);
        return;
      }
  }
  const U32 saved = room(p, n->need, r);
  if (node_is_lval(n)) load(p, n, r);
  else if (in_xmm(n)) {
    const int x = free_x(p, -1);
    gx(p, n, x);
    movq_rx(c, r, x);
  } else
    gen_op(p, n, r);
  if (saved) pop_busy(p, saved);
}

/* XMM register x = n, an F64, or the bits of one.  x is not busy. */
static void gx(Prs *p, Node *n, int x) {
  if (DEEP(p)) {
    deeper(p, gx, (I64)n, x);
    return;
  }
  Code *c = p->code;
  n = strip(n);
  if (is_const(n)) {
    if (!const_bits(n)) zero_x(c, x);
    else movsd_xm(c, x, (Mem){.base = -1, .index = -1, .data = TRUE, .disp = (I32)code_const(c, const_bits(n))});
    return;
  }
  if (n->rvar) {
    movq_xr(c, x, n->rvar);
    return;
  }
  if (n->xvar) {
    mov_xx(c, x, n->xvar);
    return;
  }
  const U32 saved = room(p, n->need, -1);
  if (is_mem64(n)) {
    Mem m = mem_of(p, n, -1);
    movsd_xm(c, x, m);
    drop_m(p, &m);
  } else if (!in_xmm(n)) {
    const int r = free_reg(p, -1);
    g(p, n, r);
    movq_xr(c, x, r);
  } else switch (n->kind) {
    case N_I2F: case_i2f: {
      Val v = val(p, n->kind == N_INTRIN ? n->args[0] : n->a, V_MEM, NULL, -1);
      zero_x(c, x);
      if (v.kind == V_MEM) op_m(c, OP_F2 | 0x0F2A | OP_W, x, v.m, 0, 0);       /* cvtsi2sd */
      else op_r(c, OP_F2 | 0x0F2A | OP_W, x, v.r, 0, 0);
      drop_v(p, &v);
      break;
    }
    case N_BIN: {
      if (MODULE(p->cc)) {
        x87_bin(p, n, x);
        break;
      }
      Node *a = n->a, *b = n->b;
      Bool bf = n->bf;
      if (bf && (n->op == IC_ADD || n->op == IC_MUL)) {
        a = n->b;
        b = n->a;
        bf = FALSE;
      }
      XVal v;
      if (bf) {
        v = xval(p, b, FALSE, a, x);
        gx(p, a, x);
      } else {
        gx(p, a, x);
        hold_x(p, x);
        v = xval(p, b, TRUE, NULL, -1);
        drop_x(p, x);
      }
      f64_op(p, n->op, x, &v);
      drop_xv(p, &v);
      break;
    }
    case N_NEG: {
      gx(p, n->a, x);
      const int t = free_x(p, x);
      movsd_xm(c, t, (Mem){.base = -1, .index = -1, .data = TRUE, .disp = (I32)code_const(c, I64_MIN)});
      op_r(c, 0x0F57, x, t, 0, 0);                          /* xorps */
      break;
    }
    case N_ASSIGN: assign(p, n->a, n->b, n->bf, -1, x); break;
    case N_OPASSIGN: opassign_f(p, n, -1, x); break;
    case N_PREINC: case N_PREDEC: case N_POSTINC: case N_POSTDEC: incdec_x(p, n, -1, x); break;
    case N_INTRIN:
      if (n->op == IC_ABS) {
        const int t = free_x(p, x);
        gx(p, n->args[0], x);
        movsd_xm(c, t, (Mem){.base = -1, .index = -1, .data = TRUE, .disp = (I32)code_const(c, 0x7FFFFFFFFFFFFFFFLL)});
        op_r(c, 0x0F54, x, t, 0, 0);                        /* andps */
      } else if (isf(n->args[0]->cls))
        gx(p, n->args[0], x);
      else
        goto case_i2f;
      break;
  }
  if (saved) pop_busy(p, saved);
}

/* n as a statement: its value is not wanted. */
static void gen_void(Prs *p, Node *n) {
  if (DEEP(p)) {
    deeper(p, gen_void, (I64)n);
    return;
  }
  n = strip(n);
  switch (n->kind) {
    case N_ASSIGN: assign(p, n->a, n->b, n->bf, -1, -1); return;
    case N_OPASSIGN: opassign(p, n, -1); return;
    case N_PREINC: case N_PREDEC: case N_POSTINC: case N_POSTDEC: incdec(p, n, -1); return;
    case N_CALL: call(p, n); return;
    case N_INTRIN: intrin(p, n, -1); return;
  }
  g(p, n, RAX);
}

/* ------------------------------------------------------------ functions
 *
 * The frame: the saved RBP; below it the local variables; below them the
 * registers that the function changes and its caller expects kept.
 *
 * asm in a function may use any register, and change RSI, RDI and R10-R15,
 * so a function with asm saves all of these.  Variables in registers are
 * in their places in the frame, too, while asm runs, where &x[RBP] finds
 * them.  One that can't be in the register that was asked for (reg RAX x)
 * is in the frame, and gets there only for the asm. */

static const U8 kept_regs[] = {RSI, RDI, R10, R11, R12, R13, R14, R15};

/* An interrupt function (TempleOS: Ff_INTERRUPT) keeps every register the
 * code it interrupted had: the ones generated code changes, pushed after
 * the frame is made and popped before LEAVE; it returns by IRETQ, past the
 * error code if it has one (Ff_HASERRCODE). */
static const U8 int_saved_regs[] = {RAX, RCX, RDX, RBX, R8, R9, R10, R11};

static Bool is_interrupt(Prs *p) { return p->fun && Bt(&p->fun->flags, Ff_INTERRUPT); }

/* Move a variable from the frame to register r, or back. */
static void var_move(Prs *p, Var *v, int r, Bool load) {
  CHashClass *cls = v->m->member_class;
  const I64 size = cls_val_size(cls);
  if (load) mov_rm(p->code, r, mem_reg(RBP, v->off), size, sgn(cls));
  else mov_mr(p->code, mem_reg(RBP, v->off), r, size);
}

/* These are MOVs only: asm may look at the flags, or leave something in
 * them. */
static void asm_vars(Prs *p, Bool before) {
  for (I64 i = 0; i < p->nvars; i++) {
    Var *v = &p->vars[i];
    if (v->areg >= 0) var_move(p, v, v->areg, before);
    else if (v->reg && !v->asked) var_move(p, v, v->reg, !before);
  }
}

static void do_asm(Prs *p, AsmBlk *b) {
  Code *c = p->code;
  const I64 n = b->aot->buf ? b->aot->aot_U8s : 0;
  asm_vars(p, TRUE);
  if (c->line_pending) code_line(c);
  if (c->cap - c->len < n + 64) code_grow(c, n + 64);
  put_label(p, b->at);
  for (AsmLbl *l = b->lbls; l; l = l->next) l->l->pos = c->len + l->rip;
  if (n) memcpy(c->buf + c->len, b->aot->buf, n);
  c->len += n;
  Free(b->aot->buf);
  b->aot->buf = NULL;
  asm_vars(p, FALSE);
}

/* The registers to save, in the order of their places. */
static I64 saved_regs(Prs *p, U8 *regs) {
  U32 used = 0;
  I64 n = 0;
  for (I64 i = 0; i < p->nvars; i++)
    if (p->vars[i].reg) used |= BIT(p->vars[i].reg);
  for (size_t i = 0; i < ARRAY_LEN(kept_regs); i++)
    if (p->has_asm || used & BIT(kept_regs[i])) regs[n++] = kept_regs[i];
  return n;
}

/* Which variables get a value before anything reads them?  Those that the
 * first statements set. */
static U32 vars_set_first(Prs *p) {
  U32 set = 0, read = 0;
  for (Step *s = p->steps; s && s->kind == S_EXPR; s = s->next) {
    Node *n = strip(s->n);
    if (n->kind != N_ASSIGN || !var_bit(n->a)) {
      read |= n->rd;
      continue;
    }
    read |= n->b->rd;
    set |= var_bit(n->a) & ~read;
  }
  return set;
}

/* PrsArrayDims(), in TempleOS's own compiler, multiplies what is one place
 * above its arguments (tmpad1=&dim;).  There that is a register its caller
 * saved, with nothing in it that is still wanted.  So each function of the
 * compiler leaves two places free for the ones it calls. */
#define SPARE(p) (MODULE((p)->cc) ? 16 : 0)

static void fun_begin(Prs *p) {
  Code *c = p->code;
  const I64 frame = (-p->fun->size + 7) & ~7;
  U8 regs[ARRAY_LEN(kept_regs)];
  const I64 nregs = saved_regs(p, regs);
  if (frame > I32_MAX - 4096) LexExcept(p->cc, (U8 *)"Local vars limited to 2 GB at ");
  put_label(p, p->lb_start);
  push_r(c, RBP);
  mov_rr(c, RBP, RSP);
  if (frame) add_ri(c, RSP, -frame);
  /* A frame of about a page or more touches each of its pages from the
   * top (OR 0 changes nothing), so a stack overflow meets the stack's
   * guard page (sched.c) and does not step over it. */
  if (frame > 4000) {
    if (frame > 16 * 4096 && !is_interrupt(p)) {
      lea(c, RAX, mem_reg(RBP, -4096));
      const I64 loop = c->len;
      alu_mi(c, ALU_OR, mem_reg(RAX, 0), 0, 8);
      alu_ri(c, ALU_SUB, RAX, 4096);
      alu_rr(c, ALU_CMP, RAX, RSP);
      U8 *b = ins(c);
      *b++ = 0x77;                             /* ja loop */
      *b++ = (U8)(loop - (c->len + 2));
      done(c, b);
    } else
      for (I64 off = frame - 4096; off > 0; off -= 4096) alu_mi(c, ALU_OR, mem_reg(RSP, off), 0, 8);
    alu_mi(c, ALU_OR, mem_reg(RSP, 0), 0, 8);
  }
  /* ICLocalVarInit: with sys_var_init_flag, a function fills its frame
   * with sys_var_init_val on entry (not an interrupt's). */
  const Bool fill = sys_var_init_flag && frame && !is_interrupt(p);
  if (fill) {
    mov_rr(c, RDX, RDI);
    mov_rr(c, RDI, RSP);
    mov_ri(c, RCX, frame);
    mov_ri(c, RAX, sys_var_init_val);
    BYTES(c, "\xF3\xAA");                      /* rep stosb */
    mov_rr(c, RDI, RDX);
  }
  for (I64 i = 0; i < nregs; i++) push_r(c, regs[i]);
  if (is_interrupt(p))
    for (size_t i = 0; i < ARRAY_LEN(int_saved_regs); i++) push_r(c, int_saved_regs[i]);
  else if (SPARE(p)) add_ri(c, RSP, -SPARE(p));
  const U32 set = vars_set_first(p);
  for (I64 i = 0; i < p->nvars; i++) {
    Var *v = &p->vars[i];
    if (v->xreg) {
      if (v->off > 0 || fill || !v->set) movsd_xm(c, v->xreg, mem_reg(RBP, v->off));
      else if (!(set & BIT(16 + v->xreg))) zero_x(c, v->xreg);
    }
    if (!v->reg) continue;
    if (v->off > 0 || fill) var_move(p, v, v->reg, TRUE);
    else if (!(set & BIT(v->reg))) mov_ri(c, v->reg, 0);
  }
}

static void fun_end(Prs *p) {
  Code *c = p->code;
  const I64 locals = (-p->fun->size + 7) & ~7;
  U8 regs[ARRAY_LEN(kept_regs)];
  const I64 nregs = saved_regs(p, regs);
  if (p->rsp_kept && !is_interrupt(p)) {       /* POPs: the CPU knows RSP without waiting for RBP */
    if (SPARE(p)) add_ri(c, RSP, SPARE(p));
    for (I64 i = nregs; i-- > 0;) pop_r(c, regs[i]);
    if (locals) add_ri(c, RSP, locals);
    pop_r(c, RBP);
  } else {
    for (I64 i = 0; i < nregs; i++) mov_rm(c, regs[i], mem_reg(RBP, -locals - 8 * (i + 1)), 8, FALSE);
    if (!is_interrupt(p)) BYTES(c, "\xC9");    /* leave */
  }
  if (is_interrupt(p)) {
    for (size_t i = ARRAY_LEN(int_saved_regs); i-- > 0;) pop_r(c, int_saved_regs[i]);
    BYTES(c, "\xC9");                          /* leave */
    if (Bt(&p->fun->flags, Ff_HASERRCODE)) alu_ri(c, ALU_ADD, RSP, 8);
    BYTES(c, "\x48\xCF");                      /* iretq */
    return;
  }
  if (p->ret_pop) {
    U8 *b = ins(c);
    *b++ = 0xC2;                               /* ret n */
    *b++ = (U8)p->ret_pop;
    *b++ = (U8)(p->ret_pop >> 8);
    done(c, b);
  } else
    BYTES(c, "\xC3");
}

/* ------------------------------------------------------------ steps */

/* A jump table, which comes behind the code. */
static void do_switch(Prs *p, Switch *s) {
  Code *c = p->code;
  g(p, s->sel, RAX);
  if (s->lo && fits32(s->lo)) add_ri(c, RAX, -s->lo);
  else if (s->lo) {
    mov_ri(c, RCX, s->lo);
    alu_rr(c, ALU_SUB, RAX, RCX);
  }
  if (!s->nobound) {
    alu_ri(c, ALU_CMP, RAX, s->range);
    jcc_label(c, CC_AE, s->dft);
  }
  U8 *b = ins(c);                              /* lea rcx,[rip+table] */
  *b++ = 0x48;
  *b++ = 0x8D;
  *b++ = 0x0D;
  code_data(c, b - c->buf, TRUE, 4 * c->ntab);
  done(c, put32(b, 0));
  BYTES(c, "\x8B\x04\x81\xFF\xE0");            /* mov eax,[rcx+rax*4]; jmp rax */
  for (I64 i = 0; i < s->range; i++) {
    c->tab = grown(c->tab, c->ntab, &c->tabcap, 32, sizeof(Label *));
    c->tab[c->ntab++] = s->table[i] ? s->table[i] : s->dft;
  }
}

static Step *step_new(Prs *p, I64 kind) {
  Step *s = palloc(p, sizeof *s);
  s->kind = (U8)kind;
  s->line = p->line;
  s->lock = p->lock_cnt != 0;
  if (p->last_step) p->last_step->next = s;
  else p->steps = s;
  p->last_step = s;
  if (kind != S_LABEL) p->step_cnt++;
  s->no = p->step_cnt;
  return s;
}

static void step_label(Prs *p, I64 kind, Label *l) { step_new(p, kind)->l = l; }

void gen_line(Prs *p, I64 line) { p->line = line; }
void gen_expr(Prs *p, Node *n) { step_new(p, S_EXPR)->n = n; }
void gen_value(Prs *p, Node *n) { step_new(p, S_VALUE)->n = n; }
void gen_leave(Prs *p, Node *n) { step_new(p, S_LEAVE)->n = n; }
void label_here(Prs *p, Label *l) {
  step_label(p, S_LABEL, l);
  l->at = p->last_step;
}
void gen_jmp(Prs *p, Label *l) { step_label(p, S_JMP, l); }
void gen_call_label(Prs *p, Label *l) { step_label(p, S_CALL_LABEL, l); }
void gen_push_label_addr(Prs *p, Label *l) { step_label(p, S_PUSH_LABEL, l); }
void gen_call_abs(Prs *p, void *addr) { step_new(p, S_CALL)->addr = addr; }

/* Their numbers are wrong then, until flow() has counted again. */
Step *gen_cut(Prs *p, Step *s) {
  Step *cut = s->next;
  s->next = NULL;
  p->last_step = s;
  return cut;
}
void gen_paste(Prs *p, Step *s) {
  p->last_step->next = s;
  while (s) {
    p->last_step = s;
    s = s->next;
  }
}

void gen_ret(Prs *p) { step_new(p, S_RET); }

static void gen_if(Prs *p, Node *cond, Label *l, Bool sense) {
  Step *s = step_new(p, S_COND);
  s->n = cond;
  s->l = l;
  s->sense = sense;
}
void gen_jz(Prs *p, Node *cond, Label *l) { gen_if(p, cond, l, FALSE); }
void gen_jnz(Prs *p, Node *cond, Label *l) { gen_if(p, cond, l, TRUE); }

Switch *gen_switch(Prs *p, Node *sel) {
  Switch *sw = step_new(p, S_SWITCH)->sw = palloc(p, sizeof *sw);
  sw->sel = sel;
  return sw;
}

void gen_asm(Prs *p, AsmBlk *b) {
  b->at = label_new(p);
  step_new(p, S_ASM)->b = b;
  p->has_asm = TRUE;
}

/* Is l right after step s? */
static Bool is_next(Prs *p, Step *s, Label *l) { return (l == p->lb_return ? p->step_cnt : l->at ? l->at->no : -1) == s->no; }

/* What comes after s, a label or a jump forward; or s, if it is neither. */
static Step *passed(Step *s) {
  if (s->kind == S_LABEL) return s->next;
  return s->kind == S_JMP && s->l->at && s->l->at->no >= s->no ? s->l->at : s;
}

/* A top-level statement: is s, an expression, the last thing that
 * happens?  Then its value is that of the statement. */
static Bool is_last(Step *s) {
  Step *e = s->next, *t;
  while (e && !e->seen && (t = passed(e)) != e) e = t;
  if (e && e->seen) e = e->then;
  for (s = s->next; s && s != e && !s->seen; s = t) {     /* all these lead to e: a long way is gone once */
    t = passed(s);
    s->seen = TRUE;
    s->then = e;
  }
  return !e;
}

static void do_step(Prs *p, Step *s) {
  Code *c = p->code;
  if (s->kind != S_LABEL) c->line_pending = s->line;
  p->lock_cnt = s->lock;
  switch (s->kind) {
    case S_EXPR:
      if (p->fun || !is_last(s)) {
        gen_void(p, s->n);
        return;
      }
      /* fall through */
    case S_VALUE: g(p, s->n, RAX); return;
    case S_LEAVE:
      if (s->n) g(p, s->n, RAX);
      if (!is_next(p, s, p->lb_return)) jmp_label(c, p->lb_return);
      return;
    case S_LABEL: put_label(p, s->l); return;
    case S_JMP:
      if (!is_next(p, s, s->l)) jmp_label(c, s->l);
      return;
    case S_COND: gen_cond(p, s->n, s->l, s->sense, TRUE); return;
    case S_SWITCH: do_switch(p, s->sw); return;
    case S_CALL: call_abs(c, s->addr); return;
    case S_CALL_LABEL: case S_PUSH_LABEL: {
      U8 *b = ins(c);
      *b++ = s->kind == S_CALL_LABEL ? 0xE8 : 0x68;
      code_fix(c, b - c->buf, s->kind == S_CALL_LABEL ? FIX_CALL : FIX_ABS, s->l);
      done(c, put32(b, 0));
      return;
    }
    case S_RET: BYTES(c, "\xC3"); return;
    case S_ASM: do_asm(p, s->b); return;
  }
}

/* All is known: make the code. */
void gen_end(Prs *p) {
  Code *c = p->code;
  p->lb_start = label_new(p);
  p->lb_return = label_new(p);
  flow(p);
  p->rsp_kept = TRUE;
  for (Step *s = p->steps; s; s = s->next)
    if (s->kind == S_SWITCH) look(p, s->sw->sel);
    else if (s->n) look(p, s->n);
    else if (s->kind == S_ASM || s->kind == S_CALL || s->kind == S_CALL_LABEL || s->kind == S_PUSH_LABEL) p->rsp_kept = FALSE;
  if (p->fun) fun_begin(p);
  else {
    push_r(c, RBP);
    mov_rr(c, RBP, RSP);
  }
  for (Step *s = p->steps; s; s = s->next) {
    Step *t = s->next;
    if (s->kind == S_COND && t && (t->kind == S_JMP || (t->kind == S_LEAVE && !t->n)) && is_next(p, t, s->l)) {
      /* if (x) goto l; is one jump */
      s->sense = !s->sense;
      s->l = t->kind == S_JMP ? t->l : p->lb_return;
      s->next = t->next;
    }
    do_step(p, s);
  }
  put_label(p, p->lb_return);
  if (p->fun) fun_end(p);
  else BYTES(c, "\xC9\xC3");
}
