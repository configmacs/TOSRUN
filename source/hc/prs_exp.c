/* prs_exp.c --- HolyC expressions (Compiler/PrsExp.HC and the typing
 * rules of OptPass012.HC), building Node trees for gen.c.
 *
 * TempleOS typing rules kept here:
 *  - a binary op takes the class of the operand with the higher raw
 *    type, the right one on ties (more under "raw types" below);
 *  - pointer +/- integer scales by the pointed-to size (0 for U0 *);
 *  - comparisons are unsigned if either side is unsigned, F64 if
 *    either side is F64; a comparison chain a<b<c tests a<b && b<c;
 *  - x/8 of an integer is a shift, x>>3: it rounds down, -1/8 is -1;
 *    so are x*8, x/=8 and x*=8, and x%=8 is x&=7;
 *  - typecasts are postfix and reinterpret: x(U8) reads x's first byte;
 *  - unary minus binds looser than power: -2`2 is -4.
 */
#include "prs_int.h"
#include <math.h>

/* ------------------------------------------------------------ nodes */

/* What a function or a statement needs while it is compiled comes from
 * blocks that go in one piece: with it, or with its task, if that is
 * killed.  They are the host's, out of the reach of programs. */
typedef struct PrsBlk {
  struct PrsBlk *next;
  struct PrsBlk *all_next, *all_last;
  CTask *task;
  I64 size;
} PrsBlk;
#define BLK_MIN 0x4000
#define BLK_MAX 0x100000

static PrsBlk all_blks = {.all_next = &all_blks, .all_last = &all_blks};
static I64 all_blks_size;
static U8 all_blks_lock;
static __thread PrsBlk *spare_blk;           /* one of BLK_MIN, for the next */

static void blk_out(PrsBlk *b) {
  b->all_next->all_last = b->all_last;
  b->all_last->all_next = b->all_next;
  all_blks_size -= b->size;
}

static void blk_new(Prs *p, I64 size) {
  const I64 need = size + (I64)sizeof(PrsBlk), n = MaxI64(p->blks ? MinI64(p->blks->size * 2, BLK_MAX) : BLK_MIN, need);
  PrsBlk *b = n == BLK_MIN ? spare_blk : NULL;
  if (b) spare_blk = NULL;
  /* A macro of macros can be longer than any memory. */
  else if ((all_blks_size > 32 << 20 && !host_mem_left(n)) || !(b = malloc(n))) throw_(CH8("OutMem"));
  b->size = n;
  b->task = Fs;
  spin_lock_bit(&all_blks_lock, 0);
  b->next = p->blks;
  p->blks = b;
  b->all_next = all_blks.all_next;
  b->all_last = &all_blks;
  b->all_next->all_last = all_blks.all_next = b;
  all_blks_size += n;
  spin_unlock_bit(&all_blks_lock, 0);
  p->mem = (U8 *)(b + 1);
  p->mem_end = (U8 *)b + n;
}

void *palloc(Prs *p, I64 size) {
  size = (size + 7) & ~7;
  if (p->mem_end - p->mem < size) blk_new(p, size);
  U8 *r = p->mem;
  p->mem += size;
  return memset(r, 0, size);
}

void prs_mem_free(Prs *p) {
  PrsBlk *b = p->blks;
  p->blks = NULL;
  p->mem = p->mem_end = NULL;
  if (!b) return;
  spin_lock_bit(&all_blks_lock, 0);
  for (PrsBlk *i = b; i; i = i->next) blk_out(i);
  spin_unlock_bit(&all_blks_lock, 0);
  for (PrsBlk *next; b; b = next) {
    next = b->next;
    if (b->size == BLK_MIN && !spare_blk) spare_blk = b;
    else free(b);
  }
}

/* The task ends; it may have been killed while it compiled something. */
void prs_task_gone(CTask *task) {
#ifndef TOS_RT
  module_task_gone(task);
#endif
  spin_lock_bit(&all_blks_lock, 0);
  for (PrsBlk *b = all_blks.all_next, *next; b != &all_blks; b = next) {
    next = b->all_next;
    if (b->task != task) continue;
    blk_out(b);
    free(b);
  }
  spin_unlock_bit(&all_blks_lock, 0);
}

Node *node_new(Prs *p, I64 kind) {
  Node *n = palloc(p, sizeof(Node));
  n->kind = (U8)kind;
  n->cls = ht_i64;
  return n;
}

Node *num_node(Prs *p, I64 v, CHashClass *c) {
  Node *n = node_new(p, N_NUM);
  n->ival = v;
  n->cls = c ? c : ht_i64;
  if (isF(n->cls) && !n->cls->ptr_stars_cnt) {
    n->kind = N_FNUM;
    n->fval = i2f(v);
  }
  return n;
}

/* A constant that is the address of something. */
static Node *addr_node(Prs *p, I64 v, CHashClass *c) {
  Node *n = num_node(p, v, c);
  n->is_addr = 1;
  n->base = v;
  return n;
}

Node *fnum_node(Prs *p, F64 v) {
  Node *n = node_new(p, N_FNUM);
  n->fval = v;
  n->cls = ht_f64;
  return n;
}

Bool node_is_lval(Node *n) { return n->kind == N_LOCAL || n->kind == N_GLOBAL || n->kind == N_DEREF; }

static Node *copy_node(Prs *p, Node *n) {
  Node *r = node_new(p, n->kind);
  *r = *n;
  return r;
}

/* The same lvalue moved by off bytes, with a new class. */
static Node *lv_offset(Prs *p, Node *base, I64 off, CHashClass *cls, CArrayDim *dim) {
  Node *r = copy_node(p, base);
  if (r->kind == N_GLOBAL)
    r->gaddr += off;
  else
    r->ival += off;
  if (off && r->by_ref) r->by_ref = 2;
  r->recast = 0;
  r->cls = cls;
  r->dim = dim;
  r->fsig = NULL;
  r->paren = r->part = 0;
  return r;
}

/* Arrays used as values become their address. */
Node *node_rvalue(Prs *p, Node *n) {
  if (n->dim) {
    Node *r = node_new(p, N_ADDR);
    r->a = n;
    r->cls = cls_ptr(n->cls);
    r->paren = n->paren;
    return r;
  }
  return n;
}

Node *conv_to(Prs *p, Node *n, CHashClass *to) {
  n = node_rvalue(p, n);
  Bool tf = isF(to) && !to->ptr_stars_cnt, nf = isF(n->cls) && !n->cls->ptr_stars_cnt;
  if (tf && !nf) {
    if (n->kind == N_NUM && !n->is_addr) return fnum_node(p, (F64)n->ival);
    Node *r = node_new(p, N_I2F);
    r->a = n;
    r->cls = ht_f64;
    return r;
  }
  if (!tf && nf) {
    if (n->kind == N_FNUM) return num_node(p, trunc_i64(n->fval), ht_i64);   /* FISTTP */
    Node *r = node_new(p, N_F2I);
    r->a = n;
    r->cls = ht_i64;
    return r;
  }
  return n;
}

static Bool is_cnum(Node *n) { return n->kind == N_NUM && !isF(n->cls) && !n->is_addr; }
static Bool is_caddr(Node *n) { return n->kind == N_NUM && n->is_addr; }

/* ------------------------------------------------------------ classes, as TempleOS finds them
 *
 * Whether a division, a shift or a comparison is unsigned goes by the raw
 * types of its operands, and what a pointer's + and - multiply by goes by
 * their classes.  TempleOS works these out again and again, and not always
 * with the same result, so a node keeps those that are not simply cls:
 *
 *  c0, as the expression is read (PrsExpression2): an operator has the
 *      class of its left side.  !x and ~x never get another one.
 *  c1, in OptPass012's first pass: that of the side with the higher raw
 *      type, of the right one if they are the same.  But an integer right
 *      before a + or a - (szof) stands there multiplied by a size yet
 *      unknown (IC_SIZEOF: that of what the other side points to, if it
 *      does), and the operator this goes into takes the class of the other
 *      side.  Nor is such an integer a constant yet, and what is calculated
 *      from it is only one later (late).
 *  r2, the raw type in the last pass: the higher one of both sides.  But
 *      x+0, x*1 and x/1 are x by now, and a shift by a constant, once the
 *      pass before has made it one of a product, a quotient or a shift, has
 *      the type of what it shifts.
 *
 * A minus makes an unsigned type signed, but only a type that is built in.
 * U64, as a function returns it or a typecast names it, is a union, and the
 * type is the U64i in it.  A variable has the type within, and an operator
 * that of its operand, too; but the class of the other side is taken as it
 * is.  For the last pass, RT_AS_IS in r2 says that it is a union.
 *
 * A comparison is unsigned if one of its sides was so in any pass (the
 * flag ICF_USE_UNSIGNED stays), and from then on so are those that follow
 * in a<b<c.  cls is the class of the last pass, except that a pointer and
 * an integer remain a pointer. */

static CHashClass *cls0(Node *n) { return n->c0 ? n->c0 : n->cls; }
/* That of a comparison, or a ^^, whose left side is a.  With the patch
 * "float-compare" it is an integer if a is an F64: ~(f<g) is -1 or -2, and
 * not the I64 value of an F64 that is no number. */
static CHashClass *truth_c0(Prs *p, Node *a) {
  CHashClass *c = cls0(a);
  return isF(c) && fix_on(p->cc, FIX_FLOAT_COMPARE) ? ht_i64 : c;
}
/* A variable, or what is assigned to one: its class is the type within. */
static Bool is_var(Node *n) { return node_is_lval(n) || (N_ASSIGN <= n->kind && n->kind <= N_POSTDEC); }
static CHashClass *cls1(Node *n) { return n->c1 ? n->c1 : is_var(n) ? fwdc(n->cls) : n->cls; }
#define raw1(n) rawt(cls1(n))
#define raw2(n) node_raw(n)
/* r2 of a node that is just n in the last pass. */
static U8 all2(Node *n) {
  if (n->r2) return n->r2;
  return (U8)(raw2(n) | (is_var(n) || n->cls->type & HTT_INTERNAL_TYPE ? 0 : RT_AS_IS));
}
static Bool uns(I64 raw) { return raw != RT_F64 && raw & RTF_UNSIGNED; }

/* The class of the higher raw type, or b. */
static CHashClass *higher(CHashClass *a, CHashClass *b) {
  a = fwdc(a);
  b = fwdc(b);
  return a->raw_type > b->raw_type ? a : b;
}

/* r = a op b. */
static Node *bin_classes(Node *r, Node *a, Node *b) {
  CHashClass *a1 = a->szof ? higher(cls1(a), ht_i64) : cls1(a), *b1 = b->szof ? higher(cls1(b), ht_i64) : cls1(b);
  r->c0 = a->szof ? ht_i64 : cls0(a);
  r->c1 = b->szof ? a1 : a->szof ? b1 : higher(a1, b1);
  r->r2 = (U8)MaxI64(raw2(a), raw2(b));
  r->late = a->late || b->late || a->szof || b->szof;
  return r;
}

/* The value of x, which is what a op b comes to.  IC_NOP1: in TempleOS's
 * code nothing is left of the operator (gen.c's skip_nops()). */
static Node *same_value(Prs *p, Node *x, Node *a, Node *b) {
  Node *r = node_new(p, N_CAST);
  r->op = IC_NOP1;
  r->a = x;
  r->cls = fwdc(x->cls);
  bin_classes(r, a, b);
  r->r2 = all2(x);
  return r;
}

/* n, if v is 1<<n; or -1. */
static I64 log2_of(I64 v) { return v && !((U64)v & ((U64)v - 1)) ? __builtin_ctzll(v) : -1; }

/* ------------------------------------------------------------ operators */

typedef struct BinOp { I32 prec, ic; } BinOp;
static BinOp binops[TK_TKS_NUM];

static void binops_init(void) {
  static Bool done;
  if (done) return;
  done = TRUE;
#define B(t, pr, ic) binops[t] = (BinOp){pr, ic}
  B('`', PREC_EXP + ASSOCF_RIGHT, IC_POWER);
  B(TK_SHL, PREC_EXP + ASSOCF_LEFT, IC_SHL);
  B(TK_SHR, PREC_EXP + ASSOCF_LEFT, IC_SHR);
  B('*', PREC_MUL, IC_MUL);
  B('/', PREC_MUL + ASSOCF_LEFT, IC_DIV);
  B('%', PREC_MUL + ASSOCF_LEFT, IC_MOD);
  B('&', PREC_AND, IC_AND);
  B('^', PREC_XOR, IC_XOR);
  B('|', PREC_OR, IC_OR);
  B('+', PREC_ADD, IC_ADD);
  B('-', PREC_ADD + ASSOCF_LEFT, IC_SUB);
  B('<', PREC_CMP, IC_LESS);
  B('>', PREC_CMP, IC_GREATER);
  B(TK_LESS_EQU, PREC_CMP, IC_LESS_EQU);
  B(TK_GREATER_EQU, PREC_CMP, IC_GREATER_EQU);
  B(TK_EQU_EQU, PREC_CMP2, IC_EQU_EQU);
  B(TK_NOT_EQU, PREC_CMP2, IC_NOT_EQU);
  B(TK_AND_AND, PREC_AND_AND, IC_AND_AND);
  B(TK_XOR_XOR, PREC_XOR_XOR, IC_XOR_XOR);
  B(TK_OR_OR, PREC_OR_OR, IC_OR_OR);
  B('=', PREC_ASSIGN + ASSOCF_RIGHT, IC_ASSIGN);
  B(TK_SHL_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_SHL_EQU);
  B(TK_SHR_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_SHR_EQU);
  B(TK_MUL_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_MUL_EQU);
  B(TK_DIV_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_DIV_EQU);
  B(TK_MOD_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_MOD_EQU);
  B(TK_AND_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_AND_EQU);
  B(TK_OR_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_OR_EQU);
  B(TK_XOR_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_XOR_EQU);
  B(TK_ADD_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_ADD_EQU);
  B(TK_SUB_EQU, PREC_ASSIGN + ASSOCF_RIGHT, IC_SUB_EQU);
#undef B
}

/* Inline functions that only calculate.  The others look at memory, at the
 * clock or at registers. */
static Bool is_pure_ic(I64 ic) {
  switch (ic) {
    case IC_ABS: case IC_ABS_I64: case IC_SIGN_I64: case IC_MAX_I64: case IC_MAX_U64: case IC_MIN_I64: case IC_MIN_U64:
    case IC_SQR: case IC_SQR_I64: case IC_SQR_U64: case IC_SQRT: case IC_SIN: case IC_COS: case IC_TAN: case IC_ATAN:
    case IC_TO_BOOL: case IC_TO_F64: case IC_TO_I64: case IC_TOUPPER: case IC_BSF: case IC_BSR: return TRUE;
  }
  return FALSE;
}

static Bool is_cmp_ic(I64 ic) { return ic >= IC_EQU_EQU && ic <= IC_LESS_EQU; }

/* A comparison that is the condition of an if or a loop, or part of one,
 * becomes a branch in TempleOS's first pass and keeps that pass's class. */
static I64 br_mode(Node *a, Node *b) {
  if (isF(a->cls) || isF(b->cls)) return 2;
  return uns(raw1(a)) || uns(raw1(b));
}

static I64 cmp_mode(Node *a, Node *b) {
  I64 mode = br_mode(a, b);
  return mode ? mode : uns(raw2(a)) || uns(raw2(b));
}

static Bool cmp_fold(Prs *p, I64 ic, I64 mode, Node *a, Node *b, I64 *res) {
  if (mode == 2) {
    if ((a->kind != N_FNUM && !is_cnum(a)) || (b->kind != N_FNUM && !is_cnum(b))) return FALSE;
    F64 x = a->kind == N_FNUM ? a->fval : (F64)a->ival, y = b->kind == N_FNUM ? b->fval : (F64)b->ival;
    Bool fix = fix_on(p->cc, FIX_FLOAT_COMPARE);  /* TempleOS's == and != compare the bits */
    switch (ic) {
      case IC_EQU_EQU: *res = fix ? x == y : f2i(x) == f2i(y); break;
      case IC_NOT_EQU: *res = fix ? x != y : f2i(x) != f2i(y); break;
      case IC_LESS: *res = x < y; break;
      case IC_GREATER: *res = x > y; break;
      case IC_LESS_EQU: *res = x <= y; break;
      default: *res = x >= y; break;
    }
    return TRUE;
  }
  if (!is_cnum(a) || !is_cnum(b)) return FALSE;
  I64 x = a->ival, y = b->ival;
  U64 ux = (U64)x, uy = (U64)y;
  switch (ic) {
    case IC_EQU_EQU: *res = x == y; break;
    case IC_NOT_EQU: *res = x != y; break;
    case IC_LESS: *res = mode ? ux < uy : x < y; break;
    case IC_GREATER: *res = mode ? ux > uy : x > y; break;
    case IC_LESS_EQU: *res = mode ? ux <= uy : x <= y; break;
    default: *res = mode ? ux >= uy : x >= y; break;
  }
  return TRUE;
}

static Bool is_f0(Node *n) { return n->kind == N_FNUM && !f2i(n->fval); }
static Bool is_f64_var(Node *n) { return node_is_lval(n) && fwdc(n->cls) == ht_f64; }

/* Room for a chain of up to max operands, max being a power of 2. */
static void chain_room(Prs *p, Node *r, I64 max) {
  const I64 n = r->nargs;
  const Node old = *r;
  r->args = palloc(p, max * sizeof(Node *));
  r->ops = palloc(p, max * sizeof(I32));
  r->modes = palloc(p, 2 * max);
  r->brmodes = r->modes + max;
  if (!n) return;
  memcpy(r->args, old.args, n * sizeof(Node *));
  memcpy(r->ops, old.ops, (n - 1) * sizeof(I32));
  memcpy(r->modes, old.modes, n - 1);
  memcpy(r->brmodes, old.brmodes, n - 1);
}

static Node *mk_cmp(Prs *p, I64 ic, Node *a, Node *b) {
  b = node_rvalue(p, b);
  if (!a->paren && (a->kind == N_CMP || a->kind == N_CMPCHAIN)) {
    /* a<b<c: compare the middle operand twice, evaluating it once */
    Node *r = a;
    const I64 n = a->kind == N_CMP ? 2 : a->nargs;
    if (a->kind == N_CMP) {
      r = node_new(p, N_CMPCHAIN);
      chain_room(p, r, 4);
      r->args[0] = a->a;
      r->args[1] = a->b;
      r->ops[0] = a->op;
      r->modes[0] = (U8)cmp_mode(a->a, a->b);
      r->brmodes[0] = (U8)br_mode(a->a, a->b);
    } else if (n >= 4 && !(n & (n - 1)))       /* they are full */
      chain_room(p, r, 2 * n);
    r->args[n] = b;
    r->ops[n - 1] = (I32)ic;
    r->modes[n - 1] = (U8)MaxI64(r->modes[n - 2], cmp_mode(r->args[n - 1], b));   /* IC_PUSH_CMP passes it on */
    r->brmodes[n - 1] = (U8)MaxI64(r->brmodes[n - 2], br_mode(r->args[n - 1], b));
    r->nargs = (I32)(n + 1);
    r->cls = ht_i64;
    return r;
  }
  a = node_rvalue(p, a);
  I64 mode = cmp_mode(a, b), brmode = br_mode(a, b), v, v1, t = p->cc->token;
  Bool chained = t == '<' || t == '>' || t == TK_LESS_EQU || t == TK_GREATER_EQU || t == TK_EQU_EQU || t == TK_NOT_EQU;
  Node *r;
  if (!chained) {                  /* 8==8==8 chains */
    I64 fmode = mode == 1 ? uns(raw2(a)) || uns(raw2(b)) : mode;
    if (cmp_fold(p, ic, fmode, a, b, &v)) {
      r = num_node(p, v, ht_i64);
      r->late = a->late || b->late;
      r->c0 = truth_c0(p, a);
      if (!r->late || (cmp_fold(p, ic, brmode, a, b, &v1) && v == v1)) return r;
      mode = fmode;
    }
  }
  r = node_new(p, N_CMP);
  r->c0 = truth_c0(p, a);
  r->op = (I32)ic;
  r->cmpmode = (U8)mode;
  r->brmode = (U8)brmode;
  if (mode == 2) {
    a = conv_to(p, a, ht_f64);
    b = conv_to(p, b, ht_f64);
    /* TempleOS compares F64s with == and != as integers (ICCmp): the
     * bits, so -0.0!=0.0 and a NaN equals itself.  And so it looks at the
     * sign of a variable for d<0 and d>=0 (OptFixupBinaryOp1): -0.0<0. */
    if (!fix_on(p->cc, FIX_FLOAT_COMPARE) &&
        (ic == IC_EQU_EQU || ic == IC_NOT_EQU ||
         ((ic == IC_LESS || ic == IC_GREATER_EQU) && ((is_f0(a) && is_f64_var(b)) || (is_f0(b) && is_f64_var(a))))))
      r->cmpmode = r->brmode = 0;
  }
  r->a = a;
  r->b = b;
  r->cls = ht_i64;
  return r;
}

static Node *raw_bin(Prs *p, I64 ic, Node *a, Node *b, CHashClass *cls) {
  if (is_cnum(a) && is_cnum(b) && !isF(cls)) {
    I64 x = a->ival, y = b->ival;
    switch (ic) {
      case IC_ADD: return num_node(p, x + y, cls);
      case IC_SUB: return num_node(p, x - y, cls);
      case IC_MUL: return num_node(p, (I64)((U64)x * (U64)y), cls);
    }
  }
  if ((is_caddr(a) && is_cnum(b) && (ic == IC_ADD || ic == IC_SUB)) || (is_cnum(a) && is_caddr(b) && ic == IC_ADD)) {
    Node *r = addr_node(p, ic == IC_ADD ? a->ival + b->ival : a->ival - b->ival, cls);
    r->base = a->is_addr ? a->base : b->base;
    return r;
  }
  /* x*1 is x.  Keep x's own class: for a narrow lvalue (an I32 member)
   * the class sets the width of the load, which already extends to 64
   * bits; relabeling it I64 would read the bytes after it too. */
  if (ic == IC_MUL && is_cnum(b) && b->ival == 1) return a;
  Node *r = node_new(p, N_BIN);
  r->op = (I32)ic;
  r->a = a;
  r->b = b;
  r->cls = cls;
  return r;
}

static Bool fold_int(I64 ic, Bool uns, I64 x, I64 y, I64 *res) {
  U64 ux = (U64)x, uy = (U64)y;
  switch (ic) {
    case IC_ADD: *res = (I64)(ux + uy); return TRUE;
    case IC_SUB: *res = (I64)(ux - uy); return TRUE;
    case IC_MUL: *res = (I64)(ux * uy); return TRUE;
    case IC_DIV:
      if (!y) return FALSE;
      if (uns) *res = (I64)(ux / uy);
      else if (y == -1) *res = (I64)(0 - ux);
      else *res = x / y;
      return TRUE;
    case IC_MOD:
      if (!y) return FALSE;
      if (uns) *res = (I64)(ux % uy);
      else if (y == -1) *res = 0;
      else *res = x % y;
      return TRUE;
    case IC_AND: *res = x & y; return TRUE;
    case IC_OR: *res = x | y; return TRUE;
    case IC_XOR: *res = x ^ y; return TRUE;
    case IC_SHL: *res = (I64)(ux << (y & 63)); return TRUE;
    case IC_SHR: *res = uns ? (I64)(ux >> (y & 63)) : x >> (y & 63); return TRUE;
  }
  return FALSE;
}

/* x op k, of integers; early: k was a constant in OptPass012's first pass. */
static Node *bin_const(Prs *p, I64 ic, Node *x, I64 k) {
  Node *r = node_new(p, N_BIN);
  r->op = (I32)ic;
  r->a = x;
  r->b = num_node(p, k, ht_i64);
  return r;
}

/* What OptPass012 makes of a op b, two integers of which one is a
 * constant, or NULL: another node with the same value.  All but the last
 * pass's work is done again for each argument of a function (in_arg), so
 * there it does not matter that a constant came late. */
static Node *opt_const(Prs *p, I64 ic, Node *a, Node *b) {
  Node *r;
  if (is_cnum(a) && ic != IC_DIV && ic != IC_MOD && ic != IC_SHL && ic != IC_SHR) {   /* k op b */
    const I64 k = a->ival, n = ic == IC_MUL ? log2_of(k) : -1;
    if (ic == IC_ADD ? !k : n == 0) return same_value(p, b, a, b);
    if (n > 0) r = bin_const(p, IC_SHL, b, n);
    else if (ic != IC_SUB) r = bin_const(p, ic, b, k);      /* the constant on the right */
    else return NULL;
    r->cls = raw2(a) > raw2(b) ? fwdc(a->cls) : fwdc(b->cls);
    return bin_classes(r, a, b);
  }
  if (!is_cnum(b)) return NULL;
  const I64 k = b->ival, n = ic == IC_MUL || ic == IC_DIV || ic == IC_MOD ? log2_of(k) : -1;
  const Bool early = !b->late && !b->szof;
  if (ic == IC_ADD || ic == IC_SUB ? !k : ic != IC_MOD && !n) {      /* x+0, x*1, x/1 */
    r = same_value(p, a, a, b);
    if (n == 0 && early) r->c1 = cls1(a);
    return r;
  }
  if (n > 0 && ic != IC_MOD) ic = ic == IC_MUL ? IC_SHL : IC_SHR;
  if (ic == IC_SHL || ic == IC_SHR) {
    const I64 cnt = n > 0 ? n : k;
    if (early || p->in_arg) {        /* two shifts in a row are one of so many bits (modulo 64) */
      r = a->kind == N_BIN && a->op == ic && is_cnum(a->b) ? bin_const(p, ic, a->a, a->b->ival + cnt)
                                                           : bin_const(p, ic, a, cnt);
      r->cls = isP(a->cls) ? ht_i64 : fwdc(a->cls);
      bin_classes(r, a, b);
      r->r2 = raw2(a);
      return r;
    }
    r = bin_const(p, ic, a, cnt);
  } else if (ic == IC_MOD) {
    if (n < 0 || !uns(MaxI64(raw2(a), raw2(b)))) return NULL;
    r = bin_const(p, IC_AND, a, k - 1);
  } else
    return NULL;
  r->cls = raw2(a) > raw2(b) ? fwdc(a->cls) : fwdc(b->cls);
  return bin_classes(r, a, b);
}

/* An integer that is multiplied by the size of what the other side, of
 * class c, points to, if it does. */
static Node *scaled(Prs *p, Node *n, CHashClass *c) {
  const I64 sz = isP(c) ? cls_size(cls_deref(fwdc(c))) : 1;
  Node *r = raw_bin(p, IC_MUL, n, num_node(p, sz, ht_i64), ht_i64);
  if (r == n) r = copy_node(p, n);
  r->c1 = cls1(n);
  r->r2 = sz == 1 ? all2(n) : (U8)raw2(n);
  r->szof = 1;
  return r;
}

/* (x+5)+7 is x+12, (5-x)+7 is 12-x and (x*3)*5 is x*15 in the last pass:
 * the constant goes to the other one, and that is what is left.  Or NULL. */
static Node *merged(Prs *p, I64 ic, Node *a, Node *b) {
  const Bool left = is_cnum(a);
  Node *n = left ? b : a;
  const I64 k = left ? a->ival : b->ival;
  while (n->kind == N_CAST && n->op == IC_NOP1) n = n->a;
  if ((!left && !is_cnum(b)) || n->kind != N_BIN || isF(n->cls) || (left && ic != IC_ADD)) return NULL;
  if (ic == IC_MUL ? n->op != IC_MUL : (ic != IC_ADD && ic != IC_SUB) || (n->op != IC_ADD && n->op != IC_SUB)) return NULL;
  const Bool first = is_cnum(n->a);
  Node *c = first ? n->a : n->b, *r;
  if (!is_cnum(c)) return NULL;
  I64 v;
  fold_int(ic == IC_MUL ? IC_MUL : (ic == IC_ADD) == (first || n->op == IC_ADD) ? IC_ADD : IC_SUB, FALSE, c->ival, k, &v);
  r = copy_node(p, n);
  *(first ? &r->a : &r->b) = num_node(p, v, ht_i64);
  bin_classes(r, a, b);
  r->r2 = all2(n);
  r->szof = r->paren = 0;
  return r;
}

/* The same for F64s: (x+0.5)+0.25 is x+0.75, and (x*2.0)*3.0 is x*6.0.  And
 * nothing is left of x+0.0, 0.0+x, x-0.0 and x*1.0.  So (x+1.0e30)-1.0e30 is
 * x.  But (x*1.0e200)*1.0e200 is not x*(1.0/0.0) here. */
static Node *merged_f64(Prs *p, I64 ic, Node *a, Node *b) {
  const Bool left = a->kind == N_FNUM;
  Node *n = left ? b : a, *r;
  if ((left ? ic != IC_ADD : b->kind != N_FNUM) || (ic != IC_ADD && ic != IC_SUB && ic != IC_MUL)) return NULL;
  const F64 k = left ? a->fval : b->fval;
  if (f2i(k) == (ic == IC_MUL ? f2i(1.0) : 0)) {
    r = node_new(p, N_CAST);
    r->op = IC_NOP1;
    r->a = n;
    r->cls = ht_f64;
    return r;
  }
  while (n->kind == N_CAST && n->op == IC_NOP1) n = n->a;
  if (n->kind != N_BIN || !isF(n->cls) || (ic == IC_MUL ? n->op != IC_MUL : n->op != IC_ADD && n->op != IC_SUB)) return NULL;
  const Bool first = n->a->kind == N_FNUM;
  Node *c = first ? n->a : n->b;
  if (c->kind != N_FNUM) return NULL;
  const F64 v = ic == IC_MUL ? x87_mul(c->fval, k) : (ic == IC_ADD) == (first || n->op == IC_ADD) ? x87_add(c->fval, k) : x87_sub(c->fval, k);
  if (!__builtin_isfinite(v) || (ic == IC_MUL && !v && c->fval && k)) return NULL;
  r = copy_node(p, n);
  *(first ? &r->a : &r->b) = fnum_node(p, v);
  r->paren = 0;
  return r;
}

static Node *mk_arith(Prs *p, I64 ic, Node *a, Node *b) {
  a = node_rvalue(p, a);
  b = node_rvalue(p, b);
  CHashClass *ca = a->cls, *cb = b->cls, *cls;
  const Bool add = ic == IC_ADD || ic == IC_SUB;
  Node *r;
  if (ic == IC_POWER || isF(ca) || isF(cb)) {
    cls = a->szof ? ht_i64 : cls0(a);
    a = conv_to(p, a, ht_f64);
    b = conv_to(p, b, ht_f64);
    if (a->kind == N_FNUM && b->kind == N_FNUM) {
      F64 x = a->fval, y = b->fval;
      switch (ic) {
        case IC_POWER: return fnum_node(p, rt_pow(x, y));
        /* TempleOS folds with one x87 op each (OptPass012.HC) */
        case IC_ADD: return fnum_node(p, x87_add(x, y));
        case IC_SUB: return fnum_node(p, x87_sub(x, y));
        case IC_MUL: return fnum_node(p, x87_mul(x, y));
        case IC_DIV: return fnum_node(p, x87_div(x, y));
        case IC_MOD: return fnum_node(p, x87_fprem(x, y));
      }
    }
    if ((r = merged_f64(p, ic, a, b))) {
      r->c0 = cls;
      return r;
    }
    r = node_new(p, N_BIN);
    r->op = (I32)ic;
    r->a = a;
    r->b = b;
    r->cls = ht_f64;
    r->c0 = cls;
    return r;
  }
  const Bool pa = isP(ca), pb = isP(cb), pa0 = isP(cls0(a)), pb0 = isP(cls0(b));
  if (ic == IC_SUB && pa0 && pb0) {       /* the difference of pointers, in units of the left one's */
    I64 sz = cls_size(cls_deref(fwdc(cls0(a))));
    Node *size = num_node(p, sz, ht_i64), *d = node_new(p, N_BIN);
    d->op = IC_SUB;
    d->a = a;
    d->b = b;
    bin_classes(d, a, b);
    if (sz == 1) return d;
    d->c0 = ht_i64;
    if ((r = opt_const(p, IC_DIV, d, size))) return r;
    r = node_new(p, N_BIN);
    r->op = IC_DIV;
    r->a = d;
    r->b = size;
    return bin_classes(r, d, size);
  }
  CHashClass *ptr = NULL;                 /* what the size is taken from */
  if (a->szof) {
    if (!b->szof) a = scaled(p, a, ptr = cls1(b));
  } else if (b->szof || (add && pa0 && !pb0))
    b = scaled(p, b, ptr = cls1(a));
  if (ptr && isP(ptr)) cls = ptr;
  else if (add && pa != pb) cls = pa ? ca : cb;
  else cls = raw2(a) > raw2(b) ? fwdc(ca) : fwdc(cb);
  if (is_cnum(a) && is_cnum(b)) {
    I64 v, n = ic == IC_MUL || ic == IC_DIV ? log2_of(b->ival) : -1;
    if ((a->late || a->szof) && !b->late && !b->szof && (n >= 0 || ic == IC_SHL || ic == IC_SHR)) {
      /* It was a shift before a was a constant: (-9+2)/2 is -4, but -7/2 is -3. */
      fold_int(ic == IC_MUL ? IC_SHL : ic == IC_DIV ? IC_SHR : ic, uns(raw2(a)), a->ival, n >= 0 ? n : b->ival, &v);
      r = bin_classes(num_node(p, v, fwdc(ca)), a, b);
      r->r2 = raw2(a);
      return r;
    }
    if (fold_int(ic, uns(raw2(a)) || uns(raw2(b)), a->ival, b->ival, &v)) return bin_classes(num_node(p, v, cls), a, b);
  }
  if (add && (is_caddr(a) || is_caddr(b))) return bin_classes(raw_bin(p, ic, a, b, cls), a, b);
  if ((r = opt_const(p, ic, a, b)) && r->kind != N_BIN) {
    if (add || isP(cls)) r->cls = cls;
    return r;
  }
  if (!r || r->op == ic) {
    Node *m = merged(p, ic, a, b);
    if (m) {
      if (isP(cls)) m->cls = cls;
      return m;
    }
  }
  if (r) {
    if (add || isP(cls)) r->cls = cls;
    return r;
  }
  r = node_new(p, N_BIN);
  r->op = (I32)ic;
  r->a = a;
  r->b = b;
  r->cls = cls;
  return bin_classes(r, a, b);
}

static Node *mk_logic(Prs *p, I64 ic, Node *a, Node *b) {
  a = node_rvalue(p, a);
  b = node_rvalue(p, b);
  CHashClass *c0 = ic == IC_XOR_XOR ? truth_c0(p, a) : NULL;    /* ~(u^^x)>>1 is unsigned */
  if ((is_cnum(a) || a->kind == N_FNUM) && (is_cnum(b) || b->kind == N_FNUM)) {
    Bool x = a->kind == N_FNUM ? a->fval != 0 : a->ival != 0;
    Bool y = b->kind == N_FNUM ? b->fval != 0 : b->ival != 0;
    I64 v = ic == IC_AND_AND ? (x && y) : ic == IC_OR_OR ? (x || y) : (x != y);
    Node *r = num_node(p, v, ht_i64);
    r->late = a->late || b->late;
    r->c0 = c0;
    return r;
  }
  if (ic == IC_AND_AND && b->kind == N_CMP && !b->brmode && isF(b->a->cls) && (b->op == IC_LESS || b->op == IC_GREATER_EQU))
    b->cmpmode = b->brmode = 2;    /* x&&d<0: not here */
  Node *r = node_new(p, ic == IC_AND_AND ? N_LAND : ic == IC_OR_OR ? N_LOR : N_LXOR);
  r->a = a;
  r->b = b;
  r->cls = ht_i64;
  r->c0 = c0;
  return r;
}

typedef struct PendWarn { struct PendWarn *next; const char *msg; I64 step; } PendWarn;

void pend_warn(Prs *p, const char *msg, I64 step) {
  PendWarn *w = palloc(p, sizeof(PendWarn)), **pp = &p->pend_warns;
  while (*pp && (*pp)->step <= step) pp = &(*pp)->next;
  *w = (PendWarn){*pp, msg, step};
  *pp = w;
}

void pend_warns_flush(Prs *p) {
  PendWarn *w = p->pend_warns;
  p->pend_warns = NULL;
  for (; w; w = w->next) LexWarn(p->cc, (const U8 *)w->msg);
}

void assign_u0_check(Prs *p, CHashClass *dst, Node *rv) {
  if (lint_on) {
    if (!cls_size(fwdc(rv->cls))) lint_no_value(rv, 508, lint_op);
    else if (!cls_size(fwdc(dst))) lint_at(lint_op, 508, "What is set here has no size: a U0");
    return;
  }
  if (!cls_size(fwdc(dst)) || !cls_size(fwdc(rv->cls))) pend_warn(p, "Assign U0 ", p->step_cnt);
}

static Node *mk_assign(Prs *p, I64 ic, Node *lv, Node *rv) {
  CCmpCtrl *cc = p->cc;
  if (!node_is_lval(lv) || lv->dim || !can_set(lv->cls)) {
    if (!lint_on) LexExcept(cc, (U8 *)"Invalid lval at ");
    lint_at(lint_op, 502, lv->dim ? "A whole array can't be set" : node_is_lval(lv) ? "A whole class or union can't be set" :
                                                                                       "This is a value, and nothing that can be set");
    return lint_unknown_node(p);
  }
  rv = node_rvalue(p, rv);
  assign_u0_check(p, lv->cls, rv);
  Node *r;
  if (ic == IC_ASSIGN) {
    r = node_new(p, N_ASSIGN);
    r->a = lv;
    r->b = conv_to(p, rv, lv->cls);
    r->cls = lv->cls;
    return r;
  }
  I64 op;
  switch (ic) {
    case IC_SHL_EQU: op = IC_SHL; break;
    case IC_SHR_EQU: op = IC_SHR; break;
    case IC_MUL_EQU: op = IC_MUL; break;
    case IC_DIV_EQU: op = IC_DIV; break;
    case IC_MOD_EQU: op = IC_MOD; break;
    case IC_AND_EQU: op = IC_AND; break;
    case IC_OR_EQU: op = IC_OR; break;
    case IC_XOR_EQU: op = IC_XOR; break;
    case IC_ADD_EQU: op = IC_ADD; break;
    default: op = IC_SUB; break;
  }
  Bool lf = isF(lv->cls) && !lv->cls->ptr_stars_cnt;
  if ((op == IC_ADD || op == IC_SUB) && isP(lv->cls) && !isF(rv->cls)) {
    I64 sz = cls_size(cls_deref(fwdc(lv->cls)));
    rv = raw_bin(p, IC_MUL, rv, num_node(p, sz, ht_i64), ht_i64);
  } else if (op == IC_SHL || op == IC_SHR || op == IC_AND || op == IC_OR || op == IC_XOR) {
    rv = conv_to(p, rv, ht_i64);
  } else if (lf)
    rv = conv_to(p, rv, ht_f64);
  else if ((op == IC_MUL || op == IC_DIV || op == IC_MOD) && is_cnum(rv)) {
    const I64 n = log2_of(rv->ival);
    if (n >= 0) {
      rv = num_node(p, op == IC_MOD ? rv->ival - 1 : n, ht_i64);
      op = op == IC_MUL ? IC_SHL : op == IC_DIV ? IC_SHR : IC_AND;
    }
  }
  r = node_new(p, N_OPASSIGN);
  r->op = (I32)op;
  r->a = lv;
  r->b = rv;
  r->cls = lv->cls;
  return r;
}

static Node *mk_binop(Prs *p, I64 ic, Node *a, Node *b) {
  if (ic >= IC_ASSIGN && ic <= IC_SUB_EQU) return mk_assign(p, ic, a, b);
  if (is_any(a->cls) || is_any(b->cls)) return lint_unknown_node(p);
  if (is_cmp_ic(ic)) return mk_cmp(p, ic, a, b);
  if (ic == IC_AND_AND || ic == IC_OR_OR || ic == IC_XOR_XOR) return mk_logic(p, ic, a, b);
  return mk_arith(p, ic, a, b);
}

static Node *mk_neg(Prs *p, Node *n) {
  n = node_rvalue(p, n);
  if (n->kind == N_FNUM) return fnum_node(p, -n->fval);
  /* An unsigned type becomes the signed one, if it is one and no union. */
  CHashClass *c1 = cls1(n);
  const U8 r2 = all2(n);
  Node *r = is_cnum(n) ? num_node(p, (I64)(0 - (U64)n->ival), NULL) : node_new(p, N_NEG);
  r->a = n;
  r->late = n->late;
  r->c0 = fwdc(cls0(n));
  r->c1 = c1->type & HTT_INTERNAL_TYPE && uns(c1->raw_type) ? ht_types[c1->raw_type - 1] : fwdc(c1);
  if (is_cnum(n) && !n->late) r->r2 = (U8)r->c1->raw_type;      /* a constant since the first pass */
  else r->r2 = r2 & RT_AS_IS ? r2 & ~RT_AS_IS : (U8)(r2 - uns(r2));
  r->cls = isP(n->cls) ? fwdc(n->cls) : ht_types[r->r2];
  return r;
}

/* !x.  TempleOS gives a unary op its operand's class, and ICNot is
 * TEST/SETZ: so !d of an F64 is an F64 holding the bits 0 or 1 (F64 x=!d
 * is 0.0 or 4.9e-324, I64 i=!d is 0), and !-0.0 is 0.  OptPass012
 * folds !0.0 the same way.  With the patch "float-compare" it is the
 * I64 0 or 1, by the value of d. */
static Node *mk_not(Prs *p, Node *n) {
  n = node_rvalue(p, n);
  Bool fix = fix_on(p->cc, FIX_FLOAT_COMPARE);
  if (n->kind == N_FNUM) return fix ? num_node(p, n->fval == 0, ht_i64) : fnum_node(p, i2f(f2i(n->fval) == 0));
  Node *r = is_cnum(n) ? num_node(p, !n->ival, ht_i64) : node_new(p, N_NOT);
  r->a = n;
  r->late = n->late;
  CHashClass *c = fwdc(cls0(n));
  if (isF(c) && !fix) r->cls = ht_f64;
  else if (isP(c)) r->cls = c;
  else if (!isF(c)) {
    r->c0 = r->c1 = c;
    r->r2 = c->raw_type;
  }
  return r;
}

static Node *mk_com(Prs *p, Node *n) {
  n = node_rvalue(p, n);
  Node *r = is_cnum(n) ? num_node(p, ~n->ival, NULL) : node_new(p, N_COM);
  r->a = n;
  r->cls = fwdc(cls0(n));
  r->late = n->late;
  return r;
}

static Node *mk_deref(Prs *p, Node *n) {
  Node *v = node_rvalue(p, n);
  CHashClass *c = v->cls;
  if (is_any(c)) return lint_unknown_node(p);
  if (lint_on && c->ptr_stars_cnt && !cls_size(fwdc(cls_deref(c)))) {
    lint_at(lint_op, 509, "A U0 has no value");
    return lint_unknown_node(p);
  }
  if (v->kind == N_ADDR && !v->a->dim && c->ptr_stars_cnt) {   /* *&x */
    Node *r = copy_node(p, v->a);
    r->paren = 0;
    r->by_ref = 1;
    return r;
  }
  Node *r = node_new(p, N_DEREF);
  r->a = v;
  r->by_ref = v->amp;
  r->ival = 0;
  r->cls = fwdc(c->ptr_stars_cnt ? cls_deref(c) : c);
  return r;
}

static Node *mk_addr(Prs *p, Node *n) {
  Node *r;
  if (is_any(n->cls)) return lint_unknown_node(p);
  if (N_PREINC <= n->kind && n->kind <= N_POSTDEC) n = n->a;     /* &i++ is &i, in TempleOS, too */
  if (node_is_lval(n)) {
    if (n->kind == N_DEREF && !n->dim) {          /* &*p */
      r = n->ival ? raw_bin(p, IC_ADD, n->a, num_node(p, n->ival, ht_i64), cls_ptr(n->cls))
                  : copy_node(p, n->a);
      r->cls = cls_ptr(n->cls);
      r->paren = 0;
      r->fsig = NULL;
      r->amp = 1;
      return r;
    }
    r = node_new(p, N_ADDR);
    r->a = n;
    r->cls = cls_ptr(n->dim ? cls_ptr(n->cls) : n->cls);
    r->amp = 1;
    return r;
  }
  r = node_new(p, N_CAST);
  r->a = node_rvalue(p, n);
  r->cls = cls_ptr(r->a->cls);
  return r;
}

static Node *mk_incdec(Prs *p, Node *n, I64 kind) {
  if (!node_is_lval(n) || n->dim) {            /* TempleOS ignores ++ on values */
    if (lint_on) lint_at(lint_op, 510, "%s has no effect here: this is no variable", kind == N_PREINC || kind == N_POSTINC ? "++" : "--");
    return n;
  }
  Node *r = node_new(p, kind);
  r->a = n;
  r->cls = n->cls;
  CHashClass *c = fwdc(n->cls);
  r->ival = c->ptr_stars_cnt ? cls_size(cls_deref(c)) : 1;
  return r;
}

/* ------------------------------------------------------------ postfix */

/* tos lint: the member, whose name is next, of something unknown. */
static Node *any_member(Prs *p) {
  CCmpCtrl *cc = p->cc;
  if (Lex(cc) != TK_IDENT) lint_throw(cc, 503, "The name of a member is missing");
  if (cc->local_var_entry) cc->local_var_entry->use_cnt--;
  Lex(cc);
  return lint_unknown_node(p);
}

/* The member of c whose name is next.  NULL: tos lint has said that there is
 * none. */
static CMemberLst *member_of(CCmpCtrl *cc, CHashClass *c) {
  CMemberLst *m = NULL;
  if (Lex(cc) != TK_IDENT || !(m = MemberFind(cc->cur_str, c))) {
    if (!lint_on) LexExcept(cc, (U8 *)"Invalid member at ");
    lint_no_member(cc, c);
  }
  if (cc->local_var_entry) cc->local_var_entry->use_cnt--;
  return m;
}

static Node *mk_member(Prs *p, Node *n, Bool arrow) {
  CCmpCtrl *cc = p->cc;
  CHashClass *c;
  Node *base;
  Bool by_ref = FALSE;
  if (is_any(n->cls)) return any_member(p);
  if (lint_on) {
    if (arrow && !node_rvalue(p, n)->cls->ptr_stars_cnt) {
      lint(506, "-> behind something that is no pointer%s", node_is_lval(n) ? ": use ." : "");
      if (!node_is_lval(n)) return any_member(p);
      arrow = FALSE;
    } else if (!arrow && (n->dim || n->cls->ptr_stars_cnt)) {
      if (n->dim) lint(504, "A . behind an array");
      else lint(503, "A . behind a pointer: use ->");
      if ((n->dim ? n->cls : cls_deref(n->cls))->ptr_stars_cnt) return any_member(p);
      arrow = TRUE;
    } else if (!arrow && !node_is_lval(n)) {
      lint(504, "A . behind a value that is nowhere in memory");
      return any_member(p);
    }
  }
  if (arrow) {
    Node *v = node_rvalue(p, n);
    c = v->cls;
    if (!c->ptr_stars_cnt) LexExcept(cc, (U8 *)"Invalid class at ");
    c = cls_deref(c);
    if (v->kind == N_ADDR && !v->a->dim) {
      base = v->a;
      by_ref = TRUE;
    } else {
      base = node_new(p, N_DEREF);
      base->a = v;
      base->ival = 0;
      by_ref = v->amp;
    }
  } else {
    if (!node_is_lval(n) || n->dim) LexExcept(cc, (U8 *)"Must be address, not value ");
    c = n->cls;
    base = n;
  }
  if (!(c->type & HTT_CLASS) && !lint_on) LexExcept(cc, (U8 *)"Invalid class at ");
  CMemberLst *m = member_of(cc, c);
  Lex(cc);
  if (lint_on && !m) return lint_unknown_node(p);
  Node *r = lv_offset(p, base, m->offset, m->member_class, m->dim.next);
  if (by_ref && !r->by_ref) r->by_ref = m->offset ? 2 : 1;
  if (m->flags & MLF_FUN) r->fsig = (CHashFun *)cls_base((CHashClass *)m->fun_ptr);
  return r;
}

static Node *index_of(Prs *p, Node *n) {
  CCmpCtrl *cc = p->cc;
  if (lint_on && !n->dim && !is_any(n->cls) && !fwdc(node_rvalue(p, n)->cls)->ptr_stars_cnt) {
    lint(505, "[ ] behind something that is neither an array nor a pointer");
    n = lint_unknown_node(p);
  }
  Lex(cc);   /* skip [ */
  Node *idx = conv_to(p, prs_expr(p), ht_i64);
  if (cc->token != ']') LexExcept(cc, (U8 *)"Missing ']' at ");
  Lex(cc);
  if (is_any(n->cls)) return lint_unknown_node(p);
  if (n->dim) {
    CHashClass *elem = n->cls;
    I64 stride = n->dim->total_cnt * cls_size(elem);
    CArrayDim *nd = n->dim->next;
    if (is_cnum(idx)) {
      Node *r = lv_offset(p, n, idx->ival * stride, elem, nd);
      r->part = 1;
      return r;
    }
    Node *base = node_new(p, N_ADDR);
    base->a = n;
    base->cls = cls_ptr(elem);
    Node *r = node_new(p, N_DEREF);
    r->a = raw_bin(p, IC_ADD, base, raw_bin(p, IC_MUL, idx, num_node(p, stride, ht_i64), ht_i64), cls_ptr(elem));
    r->ival = 0;
    r->cls = elem;
    r->dim = nd;
    r->part = 1;
    return r;
  }
  Node *v = node_rvalue(p, n);
  CHashClass *c = fwdc(v->cls);
  if (!c->ptr_stars_cnt) LexExcept(cc, (U8 *)"Not array or ptr ");
  CHashClass *elem = cls_deref(c);
  I64 stride = cls_size(elem);
  Node *r = node_new(p, N_DEREF);
  r->cls = elem;
  if (is_cnum(idx)) {
    if (v->kind == N_ADDR && !v->a->dim && node_is_lval(v->a)) {
      r = lv_offset(p, v->a, idx->ival * stride, elem, NULL);
      if (!r->by_ref) r->by_ref = r->ival != v->a->ival || r->gaddr != v->a->gaddr ? 2 : 1;
      return r;
    }
    r->a = v;
    r->ival = idx->ival * stride;
    if (v->amp) r->by_ref = r->ival ? 2 : 1;
  } else {
    r->a = raw_bin(p, IC_ADD, v, raw_bin(p, IC_MUL, idx, num_node(p, stride, ht_i64), ht_i64), c);
    r->ival = 0;
  }
  return r;
}

static Node *mk_index(Prs *p, Node *n) {
  Node *r = index_of(p, n);
  r->fsig = n->fsig;             /* one of several pointers to functions */
  return r;
}

/* tos lint: so many expressions, up to the ) that ends them: the arguments
 * of what is unknown. */
static I64 any_args(Prs *p) {
  CCmpCtrl *cc = p->cc;
  I64 n = 0;
  while (cc->token && cc->token != ')') {
    if (cc->token != ',') {
      n++;
      prs_expr(p);
    }
    if (cc->token == ',') Lex(cc);
    else if (cc->token != ')') lint_throw(cc, 402, "',' or ')' is missing");
  }
  Lex(cc);
  return n;
}

static Node *prs_typecast(Prs *p, Node *n) {
  CCmpCtrl *cc = p->cc;
  if (Lex(cc) != TK_IDENT && !lint_on) LexExcept(cc, (U8 *)"Invalid class at ");
  CHashClass *tmpc = cc->token == TK_IDENT ? (CHashClass *)cc->hash_entry : NULL;
  if (lint_on && (!tmpc || !(tmpc->type & (HTT_CLASS | HTT_INTERNAL_TYPE)))) {
    if (is_any(n->cls) && !lint_is_cast(cc)) {
      any_args(p);
      return lint_unknown_node(p);
    }
    const I64 next = lint_peek(cc);
    if (cc->token != TK_IDENT || tmpc || cc->local_var_entry || (next != ')' && next != '*')) {
      lint(421, "This isn't a function, so there has to be a type in the ( ): a typecast");
      any_args(p);
      return lint_unknown_node(p);
    }
    tmpc = lint_type(cc);
  }
  Lex(cc);
  I64 mode = PRS0_TYPECAST | PRS1_NULL;
  CHashFun *fun_ptr = NULL;
  CArrayDim dim;
  tmpc = prs_type(p, &tmpc, &mode, NULL, NULL, &fun_ptr, NULL, &dim, 0);
  if (cc->token != ')') LexExcept(cc, (U8 *)"Missing ')' at ");
  Lex(cc);
  Node *r;
  /* It is the memory with another class.  That is so for a whole array,
   * too: buf(U32) is its first 4 bytes.  Parts of arrays, and (buf), are
   * addresses.  But (x)(U8) is a value there: in (x)(U8)(I16) the second
   * typecast changes nothing. */
  if (node_is_lval(n) && !n->recast && (!n->dim || !(n->paren || n->part))) {
    r = copy_node(p, n);
    r->cls = tmpc;
    r->recast |= n->paren;
    r->paren = 0;
    r->dim = dim.next;
  } else {
    Node *v = node_rvalue(p, n);
    if (v->kind == N_NUM || v->kind == N_FNUM) {
      I64 bits = v->kind == N_FNUM ? f2i(v->fval) : v->ival;
      r = num_node(p, bits, tmpc);
      if (r->kind == N_FNUM) r->fval = i2f(bits);
      r->cls = tmpc;
      r->late = v->late;
      r->is_addr = v->is_addr;
      r->base = v->base;
    } else {
      r = node_new(p, N_CAST);
      r->a = v;
      r->cls = tmpc;
      r->recast = n->paren || n->recast;
    }
  }
  r->fsig = fun_ptr ? (CHashFun *)cls_base((CHashClass *)fun_ptr) : NULL;
  return r;
}

static Node *prs_unary(Prs *p);

/* ------------------------------------------------------------ parenthesis warning
 *
 * TempleOS's PrsExpression2() reads an expression as a run of terms and
 * binary operators, and warns of parentheses that change nothing
 * (OPTf_WARN_PAREN) from these numbers, its locals: the highest
 * precedence in the expression (max_prec), the operator before the
 * current term (left_prec), the highest one inside the term's
 * parentheses (paren_prec), and the term's prefix and postfix operators.
 * They are kept here for each expression prs_expr() reads, and checked
 * where TempleOS checks them; prs_bin()'s recursion reads the same run. */
typedef struct ExpCtx {
  I64 max_prec, left_prec, paren_prec, unary_pre_prec, unary_post_prec;
  Bool term_done;       /* the current term has been checked */
  LintPos paren_at;     /* tos lint: where those parentheses begin */
} ExpCtx;

static void paren_warn(Prs *p) {
  if (!lint_on) ParenWarning(p->cc);
  else if (Bt(&p->cc->opts, OPTf_WARN_PAREN)) lint_at(p->ec->paren_at, 427, "These parentheses change nothing");
}

static void ec_term_start(Prs *p) {     /* PE_UNARY_TERM1 */
  ExpCtx *ec = p->ec;
  if (!ec) return;
  ec->unary_pre_prec = ec->unary_post_prec = ec->paren_prec = PREC_NULL;
  ec->term_done = FALSE;
}

static void ec_prefix(Prs *p) {         /* ~ ! - * & + ++ -- */
  ExpCtx *ec = p->ec;
  if (!ec) return;
  if (PREC_UNARY_PRE > ec->max_prec) ec->max_prec = PREC_UNARY_PRE;
  ec->unary_pre_prec = PREC_UNARY_PRE;
}

static void ec_postfix(Prs *p, I64 prec) {   /* . -> [ ( give PREC_TERM; ++ -- PREC_UNARY_POST */
  ExpCtx *ec = p->ec;
  if (ec && !ec->unary_post_prec) ec->unary_post_prec = prec;
}

static void ec_term_end(Prs *p) {       /* PE_CHECK_BINARY_OPS1 */
  ExpCtx *ec = p->ec;
  if (!ec || ec->term_done) return;
  ec->term_done = TRUE;
  if (ec->paren_prec) {
    if (ec->unary_pre_prec || ec->unary_post_prec) {
      if (ec->paren_prec <= ec->unary_pre_prec && !ec->unary_post_prec) paren_warn(p);
      ec->paren_prec = PREC_NULL;
    } else if (ec->paren_prec <= PREC_UNARY_PRE + ASSOC_MASK)
      paren_warn(p);
  }
}

static void ec_binop(Prs *p, I64 op) {  /* PE_DO_BINARY_OP, the operator skipped */
  ExpCtx *ec = p->ec;
  if (!ec) return;
  I64 pp = ec->paren_prec;
  if (pp > PREC_UNARY_PRE + ASSOC_MASK &&
      (pp & ~ASSOC_MASK) < (ec->left_prec & ~ASSOC_MASK) + (pp & ASSOCF_RIGHT) &&
      (pp & ~ASSOC_MASK) < (op & ~ASSOC_MASK) + !(pp & ASSOCF_RIGHT))
    paren_warn(p);
  if (op > ec->max_prec) ec->max_prec = op;
  ec->left_prec = op;
}

static void ec_end(Prs *p) {            /* PE_POP_ALL1 */
  ExpCtx *ec = p->ec;
  if (!ec) return;
  I64 pp = ec->paren_prec;
  if (pp > PREC_UNARY_PRE + ASSOC_MASK &&
      (pp & ~ASSOC_MASK) <= (ec->left_prec & ~ASSOC_MASK) - (pp & ASSOCF_LEFT) - (ec->left_prec & ASSOCF_LEFT))
    paren_warn(p);
}

/* Postfix modifiers: member, index, call through a pointer, typecast,
 * post ++/--.  A pending prefix ++/-- applies to the finished term. */
static Node *prs_postfix(Prs *p, Node *n) {
  CCmpCtrl *cc = p->cc;
  if (cc->token == '.' && n->kind == N_LOCAL && !n->paren) n->var->reg = REG_NONE;       /* s.a */
  while (TRUE) {
    if (cc->token == '[' && cc->flags & CCF_ASM_EXPRESSIONS) return n;   /* disp[REG] */
    switch (cc->token) {
      case '.':
        ec_postfix(p, PREC_TERM);
        n = mk_member(p, n, FALSE);
        continue;
      case TK_DEREFERENCE:
        ec_postfix(p, PREC_TERM);
        n = mk_member(p, n, TRUE);
        continue;
      case '[':
        ec_postfix(p, PREC_TERM);
        n = mk_index(p, n);
        continue;
      case '(':
        ec_postfix(p, PREC_TERM);
        if (n->fsig) {
          n = prs_call(p, NULL, n);
          continue;
        }
        n = prs_typecast(p, n);
        continue;
      case TK_PLUS_PLUS:
        ec_postfix(p, PREC_UNARY_POST);
        if (lint_on) lint_op = lint_pos;
        Lex(cc);
        n = mk_incdec(p, n, N_POSTINC);
        goto done;
      case TK_MINUS_MINUS:
        ec_postfix(p, PREC_UNARY_POST);
        if (lint_on) lint_op = lint_pos;
        Lex(cc);
        n = mk_incdec(p, n, N_POSTDEC);
        goto done;
    }
    break;
  }
done:
  if (p->pend_pre) {
    I64 d = p->pend_pre;
    p->pend_pre = 0;
    if (lint_on) lint_op = lint_pre;
    n = mk_incdec(p, n, d > 0 ? N_PREINC : N_PREDEC);
  }
  return n;
}

/* A label or other system symbol.  In an asm operand (CCF_ASM_EXPRESSIONS)
 * one not yet defined is read through its hash entry at run time, and
 * the operand's code is kept, to run again once it is defined; abs_cnts
 * counts the addresses that move with the asm block. */
static Node *export_node(Prs *p, CHashExport *ex) {
  CCmpCtrl *cc = p->cc;
  if (!(ex->type & (HTF_IMM | HTF_IMPORT))) cc->abs_cnts.abs_addres++;
  if (ex->type & HTF_UNRESOLVED) {
    if (!(cc->flags & CCF_ASM_EXPRESSIONS)) LexExcept(cc, (U8 *)"Illegal fwd ref at ");
    CAsmUndefHash *u = MAlloc(sizeof(CAsmUndefHash), NULL);
    u->hash = ex;
    u->next = cc->asm_undef_hash;
    cc->asm_undef_hash = u;
    if (lint_on) lint_asm_name(ex->str);
    cc->flags |= ex->type & HTF_LOCAL ? CCF_UNRESOLVED | CCF_LOCAL : CCF_UNRESOLVED;
    if (lint_on) return num_node(p, 0, ht_types[RT_PTR]);         /* asm.c, LintOp */
    Node *n = node_new(p, N_DEREF);
    n->a = num_node(p, (I64)&ex->val, ht_types[RT_PTR]);
    n->cls = ht_types[RT_PTR];
    return n;
  }
  if (ex->type & HTF_IMM) cc->abs_cnts.c_addres++;
  if (lint_on && cc->flags & CCF_ASM_EXPRESSIONS) return num_node(p, ex->val, ht_types[RT_PTR]);
  if (lint_on && !(ex->type & HTF_IMM)) return addr_node(p, ex->val, ht_types[RT_PTR]);
  return obj_is_address(ex->val) ? addr_node(p, ex->val, ht_types[RT_PTR]) : num_node(p, ex->val, ht_types[RT_PTR]);
}

/* A name never seen, in an asm operand: a label defined later. */
static CHashExport *new_sys_sym(Prs *p) {
  CCmpCtrl *cc = p->cc;
  CHashExport *ex = CAlloc(sizeof(CHashExport), CODE_TASK);
  ex->str = cc->cur_str;
  cc->cur_str = NULL;
  if (!cc->htc.local_var_lst && ex->str[0] == '@' && ex->str[1] == '@') {
    ex->type = HTT_EXPORT_SYS_SYM | HTF_UNRESOLVED | HTF_LOCAL;
    HashAdd((CHash *)ex, cc->htc.local_hash_table);
  } else {
    ex->type = HTT_EXPORT_SYS_SYM | HTF_UNRESOLVED;
    HashAdd((CHash *)ex, cc->htc.glbl_hash_table);
  }
  return ex;
}

static Node *glbl_node(Prs *p, CHashGlblVar *g) {
  Node *n;
  if (g->flags & GVF_EXTERN) {
    p->cc->abs_cnts.externs++;
    if (obj_on) obj_slot(OB_VAR_SLOT, &g->data_addr, g, g->str);
    Node *pa = addr_node(p, (I64)&g->data_addr, ht_u8 + 2);
    Node *ld = node_new(p, N_DEREF);
    ld->a = pa;
    ld->cls = ht_ptr_u8;
    n = node_new(p, N_DEREF);
    n->a = ld;
  } else {
    n = node_new(p, N_GLOBAL);
    n->gaddr = g->data_addr;
    n->base = (I64)g->data_addr;
  }
  n->cls = g->var_class;
  if (g->flags & GVF_ARRAY) n->dim = g->dim.next;
  if (g->flags & GVF_FUN) n->fsig = (CHashFun *)cls_base((CHashClass *)g->fun_ptr);
  return n;
}

static Node *prs_sizeof(Prs *p) {
  CCmpCtrl *cc = p->cc;
  CHashClass *c;
  CMemberLst *m;
  I64 i;
  if (cc->token != TK_IDENT) ERR(cc, 512, "sizeof() needs the name of a type or of a variable");
  if ((m = cc->local_var_entry)) {
    c = m->member_class;
    i = c->size * m->dim.total_cnt;
    if (Lex(cc) == '.') goto member;
  } else {
    c = (CHashClass *)cc->hash_entry;
    if (!c || !(c->type & (HTT_CLASS | HTT_INTERNAL_TYPE | HTT_GLBL_VAR | HTT_FUN | HTT_EXPORT_SYS_SYM))) {
      if (!lint_on) LexExcept(cc, (U8 *)"Invalid class at ");
      if (c) lint(512, "sizeof() needs the name of a type or of a variable");
      else lint_name_unknown(cc);
      goto unknown;
    }
    if (lint_on && c->type & (HTT_FUN | HTT_EXPORT_SYS_SYM)) {
    unknown:
      do Lex(cc);
      while (cc->token == '.' || cc->token == TK_IDENT || cc->token == '*');
      return lint_unknown_node(p);
    } else if (c->type & (HTT_FUN | HTT_EXPORT_SYS_SYM)) {
      CDbgInfo *d = ((CHashFun *)c)->dbg_info;
      if (!d) LexExcept(cc, (U8 *)"Size not defined at ");
      i = (I64)d->body[d->max_line + 1 - d->min_line] - (I64)d->body[0];
      Lex(cc);
    } else {
      i = c->size;
      while (Lex(cc) == '.') {
      member:
        if (!(c->type & (HTT_CLASS | HTT_GLBL_VAR)) && !lint_on) LexExcept(cc, (U8 *)"Invalid class at ");
        else if (c->type & HTT_GLBL_VAR)
          c = ((CHashGlblVar *)c)->var_class;
        if (!(m = member_of(cc, c))) goto unknown;
        c = m->member_class;
        i = c->size * m->dim.total_cnt;
      }
    }
  }
  if (cc->token == '*') {
    while (Lex(cc) == '*')
      ;
    i = 8;
  }
  return num_node(p, i, ht_i64);
}

static Node *prs_offset_of(Prs *p) {
  CCmpCtrl *cc = p->cc;
  CHashClass *c;
  CMemberLst *m;
  if (cc->token != TK_IDENT) ERR(cc, 511, "offset() needs a class and a member of it");
  if ((m = cc->local_var_entry))
    c = m->member_class;
  else {
    c = (CHashClass *)cc->hash_entry;
    if (!c || !(c->type & (HTT_CLASS | HTT_GLBL_VAR))) {
      if (!lint_on) LexExcept(cc, (U8 *)"Invalid class at ");
      if (c) lint(511, "offset() needs a class and a member of it");
      else lint_name_unknown(cc);
      goto unknown;
    }
    if (c->type & HTT_GLBL_VAR) c = ((CHashGlblVar *)c)->var_class;
  }
  if (Lex(cc) != '.') ERR(cc, 511, "Expecting '.' at ");
  I64 i = 0;
  do {
    if (!(m = member_of(cc, c))) {
    unknown:
      do Lex(cc);
      while (cc->token == '.' || cc->token == TK_IDENT);
      return lint_unknown_node(p);
    }
    i += m->offset;
    c = m->member_class;
  } while (Lex(cc) == '.');
  return num_node(p, i, ht_i64);
}

static void close_parens(CCmpCtrl *cc, I64 j) {
  while (j--) {
    if (cc->token != ')') LexExcept(cc, (U8 *)"Missing ')' at ");
    Lex(cc);
  }
}

/* A term.  *_plain: it is a constant, a string, $, or a label. */
static Node *prs_primary(Prs *p, Bool *_plain) {
  CCmpCtrl *cc = p->cc;
  Node *n;
  I64 j;
  if (p->ec && PREC_TERM > p->ec->max_prec) p->ec->max_prec = PREC_TERM;
  *_plain = cc->token != TK_IDENT && cc->token != '(';
  switch (cc->token) {
    case TK_I64:
    case TK_CHAR_CONST:
    case TK_INS_BIN_SIZE:
      n = num_node(p, cc->cur_i64, cc->cur_i64 < 0 ? ht_u64 : ht_i64);
      Lex(cc);
      return n;
    case TK_F64:
      n = fnum_node(p, cc->cur_f64);
      Lex(cc);
      return n;
    case TK_STR: {
      I64 len;
      U8 *s = LexExtStr(cc, &len, TRUE);
      n = node_new(p, N_STR);
      n->str = prs_str_const(s, len);
      n->cls = ht_ptr_u8;
      Free(s);
      cc->flags |= CCF_HAS_MISC_DATA;
      while (lint_on && cc->token == TK_IDENT && !cc->hash_entry && !cc->local_var_entry) {    /* "a" NAME "b" */
        lint_name_unknown(cc);
        if (Lex(cc) == TK_STR) Free(LexExtStr(cc, NULL, TRUE));
        n = lint_unknown_node(p);
        n->cls = ht_ptr_u8;
      }
      return n;
    }
    case TK_INS_BIN:
      n = node_new(p, N_STR);
      n->str = prs_str_const(cc->cur_str, cc->cur_str_len);
      n->cls = ht_ptr_u8;
      cc->flags |= CCF_HAS_MISC_DATA;
      Lex(cc);
      return n;
    case '$':
      if (cc->flags & CCF_ASM_EXPRESSIONS) {
        cc->abs_cnts.abs_addres++;
        n = num_node(p, cc->aotc->rip, ht_types[RT_PTR]);
      } else if (cc->flags & CCF_CLASS_DOL_OFFSET)
        n = num_node(p, cc->class_dol_offset, ht_i64);
      else {
        n = node_new(p, N_RIP);
        n->cls = ht_types[RT_PTR];
      }
      Lex(cc);
      return n;
    case '(': {
      LintPos at;
      if (lint_on) at = lint_pos;
      Lex(cc);
      if (lint_on && lint_is_cast(cc)) {             /* (U8 *)x: read as x(U8 *) */
        CHashClass *c = (CHashClass *)cc->hash_entry;
        lint(420, "A typecast comes behind what it is for: x(%s), not (%s)x", cc->cur_str, cc->cur_str);
        if (!c) c = lint_type(cc);
        Lex(cc);
        I64 mode = PRS0_TYPECAST | PRS1_NULL;
        CHashFun *fun_ptr = NULL;
        CArrayDim dim;
        c = prs_type(p, &c, &mode, NULL, NULL, &fun_ptr, NULL, &dim, 0);
        if (cc->token != ')') LexExcept(cc, (U8 *)"Missing ')' at ");
        if (Lex(cc) != ';' && cc->token != ')') prs_unary(p);
        n = lint_unknown_node(p);
        n->cls = c;
        return n;
      }
      if (cc->token == TK_IDENT && cc->hash_entry && cc->hash_entry->type & (HTT_CLASS | HTT_INTERNAL_TYPE) && !lint_on)
        LexExcept(cc, (U8 *)"Use TempleOS postfix typecasting at ");
      Bool has_warn = !(cc->lex_include_stk->flags & LFSF_DEFINE);     /* not a #define's */
      I64 paren_prec = PREC_NULL;
      n = prs_expr2(p, &paren_prec, FALSE);
      if (p->ec) p->ec->paren_prec = has_warn ? paren_prec : PREC_NULL;
      if (lint_on) {
        if (p->ec) p->ec->paren_at = at;
        if (cc->token == ',') {
          lint(422, "HolyC has no comma operator");
          any_args(p);
          return lint_unknown_node(p);
        }
      }
      if (cc->token != ')') LexExcept(cc, (U8 *)"Missing ')' at ");
      Lex(cc);
      n = copy_node(p, n);
      n->paren = 1;
      n->szof = 0;
      return n;
    }
    case TK_IDENT: {
      CMemberLst *m = cc->local_var_entry;
      if (m) {
        if (cc->flags & CCF_ASM_EXPRESSIONS && !(m->flags & MLF_STATIC))
          LexExcept(cc, (U8 *)"Expecting '&' at ");
        if (m->flags & MLF_STATIC) {
          n = node_new(p, N_GLOBAL);
          n->gaddr = m->static_data;
          n->base = (I64)m->static_data;
        } else {
          n = node_new(p, N_LOCAL);
          n->ival = m->offset;
          n->var = m;
        }
        n->cls = m->member_class;
        if (m->dim.next) n->dim = m->dim.next;
        if (m->flags & MLF_FUN) n->fsig = (CHashFun *)cls_base((CHashClass *)m->fun_ptr);
        Lex(cc);
        return n;
      }
      CHash *h = (CHash *)cc->hash_entry;
      if (!h) {
        if (lint_on && !(cc->flags & CCF_ASM_EXPRESSIONS)) {
          do {
            lint_name_unknown(cc);
            Lex(cc);
          } while (lint_is_text(cc));
          if (cc->token == TK_STR) return prs_primary(p, _plain);       /* NAME "abc" */
          return lint_unknown_node(p);
        }
        if (!(cc->flags & CCF_ASM_EXPRESSIONS)) LexExcept(cc, (U8 *)"Invalid lval at ");
        h = (CHash *)new_sys_sym(p);
      }
      switch (__builtin_ctzll((U64)h->type | (1ULL << 40))) {
        case HTt_EXPORT_SYS_SYM:
          *_plain = TRUE;
          n = export_node(p, (CHashExport *)h);
          Lex(cc);
          return n;
        case HTt_FUN:
          if (lint_on) lint_fun_at = lint_pos;
          Lex(cc);
          return prs_call(p, (CHashFun *)h, NULL);
        case HTt_GLBL_VAR:
          n = glbl_node(p, (CHashGlblVar *)h);
          Lex(cc);
          return n;
        case HTt_CLASS:
          *_plain = TRUE;
          return prs_offset_of(p);
        case HTt_KEYWORD:
          *_plain = TRUE;
          switch (((CHashGeneric *)h)->user_data0) {
            case KW_SIZEOF:
              j = 0;
              while (Lex(cc) == '(') j++;
              n = prs_sizeof(p);
              close_parens(cc, j);
              return n;
            case KW_OFFSET:
              j = 0;
              while (Lex(cc) == '(') j++;
              n = prs_offset_of(p);
              close_parens(cc, j);
              return n;
            case KW_DEFINED:
              j = 0;
              while (Lex(cc) == '(') j++;
              n = num_node(p, cc->token == TK_IDENT && (cc->hash_entry || cc->local_var_entry), ht_i64);
              Lex(cc);
              close_parens(cc, j);
              return n;
          }
          break;
      }
      break;
    }
  }
  LexExcept(cc, (U8 *)"Missing expression at ");
}

static Node *prs_bin(Prs *p, I64 limit);

/* After a constant or the address of a function there can be a typecast, and
 * nothing else (PE_MAYBE_MODIFIERS): 3++ and "abc"[1] are errors. */
static Node *prs_plain(Prs *p, Node *n) {
  if (p->cc->token == '(') return prs_postfix(p, n);
  if (lint_on && p->pend_pre) lint_at(lint_pre, 510, "%s has no effect here: this is no variable", p->pend_pre > 0 ? "++" : "--");
  p->pend_pre = 0;
  return n;
}

static Node *prs_unary(Prs *p) {
  if (DEEP(p)) return (Node *)deeper(p, prs_unary, 0);
  CCmpCtrl *cc = p->cc;
  Node *n;
  switch (cc->token) {
    case '~':
      ec_prefix(p);
      Lex(cc);
      return mk_com(p, prs_unary(p));
    case '!':
      ec_prefix(p);
      Lex(cc);
      return mk_not(p, prs_unary(p));
    case '-':
      ec_prefix(p);
      Lex(cc);
      n = prs_unary(p);
      if (cc->token == '`') {        /* -2`2 is -(2`2) */
        ec_term_end(p);              /* as TempleOS: no check of the ` as an operator */
        Lex(cc);
        if (p->ec) p->ec->left_prec = binops['`'].prec;
        n = mk_arith(p, IC_POWER, n, prs_bin(p, PREC_EXP));
      }
      return mk_neg(p, n);
    case '*': {
      LintPos at;
      if (lint_on) at = lint_pos;
      ec_prefix(p);
      Lex(cc);
      n = prs_unary(p);
      if (n->fsig && !n->dim && n->cls->ptr_stars_cnt < 2) return n;     /* (*fun_ptr)(...) calls it */
      if (lint_on) lint_op = at;
      Node *r = mk_deref(p, n);
      r->fsig = n->fsig;
      return r;
    }
    case '&':
      ec_prefix(p);
      if (Lex(cc) == TK_IDENT) {
        CMemberLst *m = cc->local_var_entry;
        if (m && cc->flags & CCF_ASM_EXPRESSIONS && !(m->flags & MLF_STATIC)) {
          n = num_node(p, m->offset, ht_types[RT_PTR]);    /* &local in asm: its RBP offset */
          Lex(cc);
          return prs_plain(p, n);
        }
        CHash *h = (CHash *)cc->hash_entry;
        if (!m && !h && cc->flags & CCF_ASM_EXPRESSIONS) h = (CHash *)new_sys_sym(p);
        if (h && !m) {
          if (h->type & HTT_FUN && !Bt(&((CHashFun *)h)->flags, Ff_INTERNAL)) {
            CHashFun *f = (CHashFun *)h;
            if (lint_on && MODULE(cc) && cc->flags & CCF_ASM_EXPRESSIONS) n = num_node(p, 0, ht_types[RT_PTR]);   /* it may be extern there */
            else if (Bt(&f->flags, Cf_EXTERN)) {
              cc->abs_cnts.externs++;
              n = node_new(p, N_FUNADDR);
              n->fun = f;
            } else
              n = addr_node(p, (I64)f->exe_addr, ht_types[RT_PTR]);
            cc->abs_cnts.c_addres++;
            n->cls = ht_types[RT_PTR];
            Lex(cc);
            return prs_plain(p, n);
          }
          if (h->type & HTT_EXPORT_SYS_SYM) {
            CHashExport *ex = (CHashExport *)h;
            if (cc->flags & CCF_ASM_EXPRESSIONS && ex->type & HTF_IMM) {
              cc->abs_cnts.c_addres++;
              n = obj_is_address(ex->val) ? addr_node(p, ex->val, ht_types[RT_PTR])
                                          : num_node(p, ex->val, ht_types[RT_PTR]);
            } else
              n = export_node(p, ex);
            Lex(cc);
            return prs_plain(p, n);
          }
        }
      }
      n = mk_addr(p, prs_unary(p));
      cc->abs_cnts.c_addres++;
      return n;
    case '+':
      ec_prefix(p);
      Lex(cc);
      return prs_unary(p);
    case TK_PLUS_PLUS:
    case TK_MINUS_MINUS:
      ec_prefix(p);
      p->pend_pre = cc->token == TK_PLUS_PLUS ? 1 : -1;
      if (lint_on) lint_pre = lint_pos;
      Lex(cc);
      return prs_unary(p);
  }
  Bool plain;
  n = prs_primary(p, &plain);
  return plain ? prs_plain(p, n) : prs_postfix(p, n);
}

static Node *prs_bin(Prs *p, I64 limit) {
  if (DEEP(p)) return (Node *)deeper(p, prs_bin, limit);
  CCmpCtrl *cc = p->cc;
  ec_term_start(p);
  Node *lhs = prs_unary(p);
  ec_term_end(p);
  if ((cc->token == '+' || cc->token == '-') && !lhs->dim && !isP(cls0(lhs)) && !isF(cls0(lhs))) lhs->szof = 1;
  while (TRUE) {
    I64 t = cc->token;
    if (t < 0 || t >= TK_TKS_NUM) break;
    BinOp bo = binops[t];
    if (!bo.prec) break;
    I64 pr = bo.prec & ~ASSOC_MASK;
    if (pr > limit || (pr == limit && !(bo.prec & ASSOCF_RIGHT))) break;
    LintPos at;
    if (lint_on) at = lint_pos;
    Lex(cc);
    ec_binop(p, bo.prec);
    Node *rhs = prs_bin(p, pr);
    if (lint_on) lint_op = at;
    lhs = mk_binop(p, bo.ic, lhs, rhs);
  }
  return lhs;
}

Node *prs_expr2(Prs *p, I64 *_max_prec, Bool end_exp) {
  binops_init();
  I64 saved = p->pend_pre;
  ExpCtx ec = {.left_prec = PREC_MAX}, *saved_ec = p->ec;
  LintPos at;
  if (lint_on) at = lint_pos;
  p->pend_pre = 0;
  p->ec = &ec;
  Node *n = prs_bin(p, PREC_MAX);
  ec_end(p);
  p->ec = saved_ec;
  p->pend_pre = saved;
  if (_max_prec) *_max_prec = ec.max_prec;
  if (!end_exp && n->cls == ht_u0) {
    if (lint_on) lint_no_value(n, 507, at);
    else LexWarn(p->cc, (U8 *)"U0 Expression ");
  }
  if (lint_on && p->cc->token == '?') {        /* a ? b : c */
    lint(415, "HolyC has no ?: operator: use if and else");
    Lex(p->cc);
    prs_expr(p);
    if (p->cc->token != ':') lint_throw(p->cc, 499, "The ':' of a ?: is missing");
    Lex(p->cc);
    prs_expr(p);
    return lint_unknown_node(p);
  }
  return n;
}

Node *prs_expr(Prs *p) { return prs_expr2(p, NULL, FALSE); }

/* ------------------------------------------------------------ calls */

/* tos lint: F, whose name was at at, and what comes behind it.  Can the call
 * be read as usual? */
static Node *lint_call(Prs *p, CHashFun *f, LintPos at) {
  CCmpCtrl *cc = p->cc;
  Node *n = NULL;
  if (f->flags & LINT_ARGS_UNKNOWN) {          /* there was an error in them */
    n = lint_unknown_node(p);
    if (f->return_class) n->cls = f->return_class;
    if (cc->token == '(') {
      Lex(cc);
      any_args(p);
    }
  } else if (cc->token != '(' && !lint_starts_exp(cc)) {
    CMemberLst *m = f->member_lst_and_root;
    I64 i = f->arg_cnt;
    while (i > 0 && m->flags & MLF_DFT_AVAILABLE) i--, m = m->next;
    if (i <= 0) return NULL;
    lint_at(at, 603, "'%s' needs ( ) here: its argument '%s' has no default", f->str ? (char *)f->str : "This function", m->str);
    n = lint_unknown_node(p);
    if (f->return_class) n->cls = f->return_class;
  }
  return n;
}

Node *prs_call(Prs *p, CHashFun *f, Node *fp) {
  CCmpCtrl *cc = p->cc;
  Bool is_print = FALSE, needs_paren, first = TRUE, missing = FALSE;
  LintPos at;
  if (lint_on) at = f ? lint_fun_at : lint_pos;
  if (!f && !fp) {                       /* "fmt",args; or 'c'; */
    if (cc->token == TK_CHAR_CONST) {
      if (!(f = (CHashFun *)HashFind((U8 *)"PutChars", cc->htc.hash_table_lst, HTT_FUN, 1)))
        ERR(cc, 604, "Missing header for Print() and PutChars() at ");
      if (!cc->cur_i64) Lex(cc);
    } else {
      if (!(f = (CHashFun *)HashFind((U8 *)"Print", cc->htc.hash_table_lst, HTT_FUN, 1)))
        ERR(cc, 604, "Missing header for Print() and PutChars() at ");
      if (!cc->cur_str || !*cc->cur_str) Lex(cc);
      is_print = TRUE;
    }
  } else if (fp)
    f = fp->fsig;
  if (lint_on && !is_print) {
    Node *n = lint_call(p, f, at);
    if (n) return n;
  }
  Node *call = node_new(p, Bt(&f->flags, Ff_INTERNAL) ? N_INTRIN : N_CALL);
  if (call->kind == N_INTRIN) {
    call->op = (I32)(I64)f->exe_addr;
    if (!is_pure_ic(call->op)) obj_live = TRUE;
  }
  if (fp) {
    call->a = node_rvalue(p, fp);
    call->a = copy_node(p, call->a);
    call->a->fsig = NULL;
    call->fsig = f;
  } else
    call->fun = f;
  call->cls = f->return_class ? f->return_class : ht_i64;

  I64 cap = f->arg_cnt + 8, n = 0;
  Node **args = palloc(p, cap * sizeof(Node *));
  CMemberLst *m = f->member_lst_and_root;
  CHashClass *last_class = NULL;
  if (cc->token == '(') {
    Lex(cc);
    needs_paren = TRUE;
  } else
    needs_paren = FALSE;
  for (I64 i = f->arg_cnt; i > 0; i--, m = m->next) {
    if (!first) {
      if (is_print) {
        if (cc->token == ',') Lex(cc);
        else if (cc->token != ';') LexExcept(cc, (U8 *)"Expecting ',' at ");
      } else if (needs_paren) {
        if (cc->token == ',') Lex(cc);
        else if (cc->token != ')') ERR(cc, 402, "Expecting ',' at ");
      }
    }
    if (lint_on && needs_paren && !(m->flags & MLF_DFT_AVAILABLE) && (cc->token == ')' || cc->token == ',')) {
      if (!missing) lint(602, "Argument %ld of '%s' is missing: '%s'", (long)n + 1, f->str ? (char *)f->str : "the function", m->str);
      missing = TRUE;
      args[n++] = lint_unknown_node(p);
      first = FALSE;
      continue;
    }
    Node *a;
    if (m->flags & MLF_DFT_AVAILABLE && (cc->token == ')' || cc->token == ',' || !needs_paren)) {
      I64 dv = m->dft_val;
      if (m->flags & MLF_LASTCLASS && last_class) dv = (I64)cls_base(last_class)->str;
      Obj *var = obj_on ? obj_dft(m) : NULL;
      if (m->flags & (MLF_STR_DFT_AVAILABLE | MLF_LASTCLASS)) {
        if (obj_on) obj_str(dv);
        a = addr_node(p, dv, ht_ptr_u8);
      } else if (var && !var->sym) { /* tos build: =char_bmp_alpha, an array */
        a = addr_node(p, dv, m->member_class);
        a->base = var->refs->base;
      } else if (var) {              /* =gr.dc is what gr.dc is then */
        a = node_new(p, N_GLOBAL);
        a->base = var->refs->base;
        a->gaddr = (U8 *)a->base + var->refs->add;
        a->cls = var->sym;
      } else
        a = num_node(p, dv, m->member_class);
    } else {
      const Bool in_arg = p->in_arg;
      p->in_arg = TRUE;
      a = node_rvalue(p, prs_expr(p));
      p->in_arg = in_arg;
#ifndef TOS_RT                  /* Spawn(,,,1), AutoComplete(ON) */
      if (obj_program && !(is_cnum(a) && (a->ival == -1 || !a->ival))) {
        if (m->str && !StrCmp(m->str, (U8 *)"target_cpu")) obj_cpus = TRUE;
        if (f->str && !StrCmp(f->str, (U8 *)"AutoComplete")) obj_ac = TRUE;
      }
#endif
      last_class = fwdc(a->cls);
      CHashClass *pc = fwdc(m->member_class);
      /* ToF64() of an F64, and ToI64() of an integer, is that number: these
       * do not first make their argument what they then convert.  Nor does
       * ToBool() of a constant: ToBool(0.5) is TRUE, though ToBool(f) of an
       * F64 of 0.5 looks at ToI64(f). */
      Bool f64 = isF(a->cls) && !a->cls->ptr_stars_cnt;
      if (call->kind == N_INTRIN && ((call->op == IC_TO_F64 && f64) || (call->op == IC_TO_I64 && !f64) ||
                                     (call->op == IC_TO_BOOL && a->kind == N_FNUM))) {
      } else if (pc->raw_type == RT_F64 && !pc->ptr_stars_cnt && !m->dim.next && !isF(a->cls))
        a = conv_to(p, a, ht_f64);
      else if ((pc->raw_type != RT_F64 || pc->ptr_stars_cnt) && isF(a->cls) && !a->cls->ptr_stars_cnt)
        a = conv_to(p, a, ht_i64);
    }
    args[n++] = a;
    first = FALSE;
  }
  call->nfixed = (I32)n;
  if (m && m->flags & MLF_DOT_DOT_DOT) {
    if ((is_print && cc->token != ';') || (!is_print && needs_paren && cc->token != ')')) {
      do {
        if (!first) {
          if (cc->token == ',') Lex(cc);
          else ERR(cc, is_print ? 401 : 402, is_print ? "',' or ';' is missing" : "',' or ')' is missing");
        }
        if (n == cap) {
          Node **na = palloc(p, cap * 2 * sizeof(Node *));
          memcpy(na, args, n * sizeof(Node *));
          args = na;
          cap *= 2;
        }
        args[n++] = node_rvalue(p, prs_expr(p));
        first = FALSE;
      } while (cc->token == ',');
    }
  }
  if (needs_paren) {
    if (lint_on && cc->token && cc->token != ')' && (cc->token == ',' || !n)) {
      if (!missing) lint_too_many(f);
      any_args(p);
    } else if (cc->token == ')') Lex(cc);
    else LexExcept(cc, (U8 *)"Missing ')' at ");
  }
  call->args = args;
  call->nargs = (I32)n;
  if (lint_on) lint_called(p, f, call, at);
  else if (call->kind == N_INTRIN) {
    if (n < intrin_args(call->op)) LexExcept(cc, (U8 *)"Too few args for an _intern at ");
    if (!intrin_known(call->op) && !intrin_helper(call->op)) LexExcept(cc, (U8 *)"Intrinsic not supported ");
  }
  if (call->kind == N_INTRIN && call->op == IC_TO_BOOL && n == 1 && (is_cnum(args[0]) || args[0]->kind == N_FNUM)) {
    Node *a = args[0], *r;           /* an I64 now, not a Bool */
    r = num_node(p, a->kind == N_NUM ? a->ival != 0 : fix_on(p->cc, FIX_FLOAT_COMPARE) ? a->fval != 0 : f2i(a->fval) != 0, ht_i64);
    r->late = a->late;
    return r;
  }
  if (call->kind == N_INTRIN && n == 1 && (call->op == IC_TO_I64 || call->op == IC_TO_F64)) {
    Node *a = args[0], *r;
    if (call->op == IC_TO_I64 && a->kind == N_FNUM) return num_node(p, trunc_i64(a->fval), ht_i64);      /* x/ToI64(8.0) is a shift */
    if (a->kind == N_FNUM) return a;
    if (is_cnum(a)) {
      if (call->op == IC_TO_F64) return fnum_node(p, (F64)a->ival);
      r = num_node(p, a->ival, ht_i64);
      r->late = a->late;
      return r;
    }
    /* Nothing is left in TempleOS's code of ToF64() of an F64 and ToI64()
     * of an integer: x is read when it is needed in ToF64(x)-++x, too.
     * But of a smaller integer in memory it then reads 8 bytes: that is
     * its fault, and is not copied. */
    if (isF(a->cls) ? call->op == IC_TO_F64 : call->op == IC_TO_I64 && (!node_is_lval(a) || cls_val_size(a->cls) == 8)) {
      r = node_new(p, N_CAST);
      r->op = IC_NOP1;
      r->a = a;
      r->cls = call->cls;
      return r;
    }
  }
  if (call->kind == N_INTRIN && (call->op == IC_BSF || call->op == IC_BSR) && is_cnum(args[0])) {
    Node *r = copy_node(p, args[0]);
    r->ival = !r->ival ? -1 : call->op == IC_BSF ? __builtin_ctzll(r->ival) : 63 - __builtin_clzll(r->ival);
    return r;
  }
  return call;
}

Node *prs_print_stmt(Prs *p) { return prs_call(p, NULL, NULL); }
