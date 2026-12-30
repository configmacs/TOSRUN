/* regs.c --- which variables of a function are kept in registers: those
 * that TempleOS keeps there (OptPass3.HC).
 *
 * It counts how often each argument and local variable is mentioned, and
 * whether that reads or changes it on the spot or needs its address.  Those
 * whose address nobody needs get the registers, the most mentioned first.
 *
 * This is for speed, but not only.  A register has 64 bits, whatever the
 * class of the variable in it: a U8 there can be 300.  So programs do what
 * they do in TempleOS only if the same variables are in registers.
 *
 * F64s are all in memory in TempleOS.  Here they may be in XMM8 to XMM15,
 * where no program can tell (f64s_give()).
 */
#include "gen.h"

#define REG_USE_MIN 4       /* so often a variable has to be used to get one */

/* The registers that a function keeps for its caller. */
static U32 keep_regs = BIT(RSI) | BIT(RDI) | BIT(R10) | BIT(R11) | BIT(R12) | BIT(R13) | BIT(R14) | BIT(R15);

typedef struct Cand {
  CMemberLst *m;
  I64 from, to;           /* where it is, from RBP */
  I64 score;
  I64 lea;                /* how often its address is needed, other than to read or change it */
  I64 use;                /* how often it is read or changed, one in a loop counting for more */
  Bool set;               /* of an F64: something changes it */
} Cand;

typedef struct Scan {
  Prs *p;
  Cand *v;                /* those that TempleOS chooses from */
  Cand *asked;            /* those with a register of their own: reg RSI x */
  Cand *f64;
  I64 n, nasked, nf64;
  I64 step, weight;       /* the one it is at */
  I64 calls;              /* how often something is called, counted as use is */
  U8 f64_ref;             /* the address of an argument is needed (1), or that of a local F64 (2) */
} Scan;

/* The address RBP+disp is mentioned; on_spot: to read what is there, or to
 * change it, so many times. */
static void mention(Scan *s, I64 disp, I64 on_spot) {
  Cand *v = s->v;
  for (I64 i = 0; i < s->n; i++)
    if (v[i].from <= disp && disp < v[i].to) {
      v[i].lea++;
      v[i].score++;
      break;
    }
  for (I64 i = 0; i < s->nasked; i++)
    if (s->asked[i].from <= disp && disp < s->asked[i].to && !(on_spot && s->asked[i].from == disp)) s->asked[i].lea++;
  if (!on_spot) return;
  for (I64 i = 0; i < s->n; i++)
    if (v[i].from == disp) {
      v[i].lea--;
      v[i].score++;
      v[i].use += on_spot * s->weight;
      break;
    }
}

/* The same for the F64s.  on_spot is 0 if it is something else that is read
 * or changed there. */
static void mention_f64(Scan *s, I64 disp, I64 on_spot, Bool set) {
  Cand *v = s->f64;
  for (I64 i = 0; i < s->nf64; i++) {
    if (disp < v[i].from || v[i].to <= disp) continue;
    if (!on_spot || disp != v[i].from) v[i].lea++;
    v[i].use += on_spot * s->weight;
    v[i].set |= set;
  }
}

static void scan(Scan *s, Node *n);

/* Is n the address of a local array, plus a constant?  Then *n is on the spot, too. */
static Bool in_array(Node *n, I64 *_disp) {
  I64 d = 0;
  while (TRUE) {
    if (n->kind == N_ADDR && n->a->kind == N_LOCAL && n->a->dim) {
      *_disp = d + n->a->ival;
      return TRUE;
    }
    if (n->kind == N_CAST) n = n->a;
    else if (n->kind == N_BIN && (n->op == IC_ADD || n->op == IC_SUB) && n->b->kind == N_NUM && !n->b->is_addr) {
      d += n->op == IC_ADD ? n->b->ival : -n->b->ival;
      n = n->a;
    } else
      return FALSE;
  }
}

static void scan_lval(Scan *s, Node *n, I64 on_spot, Bool set) {
  I64 d;
  if (n->kind == N_LOCAL) {
    const Bool f64 = isF(n->cls) && !n->dim;
    mention(s, n->ival, n->by_ref ? 0 : on_spot);
    mention_f64(s, n->ival, f64 ? on_spot : 0, set);
    if (!on_spot) s->f64_ref |= n->ival > 0 ? 1 : f64 ? 2 : 0;
  } else if (n->kind == N_DEREF) {
    if (in_array(n->a, &d)) {
      mention(s, d + n->ival, on_spot);
      mention_f64(s, d + n->ival, 0, set);
    } else
      scan(s, n->a);
  }
}

/* x op= y for an F64 x: does that change its bits, and not the number? */
static Bool bits_op(Node *n) {
  return n->kind == N_OPASSIGN && n->op != IC_ADD && n->op != IC_SUB && n->op != IC_MUL && n->op != IC_DIV && n->op != IC_MOD;
}

/* n, something in memory or a variable, is read: is it a U0, or an empty class? */
static void warn_u0(Scan *s, Node *n) {
  if (!by_address(n) && !cls_size(OptClassFwd(n->cls))) pend_warn(s->p, "Dereference U0 ", s->step);
}

static void scan(Scan *s, Node *n) {
  if (DEEP(s->p)) {
    stk_go_on((void *)scan, (I64[6]){(I64)s, (I64)n}, &s->p->deep);
    return;
  }
  switch (n->kind) {
    case N_NUM: case N_FNUM: case N_STR: case N_FUNADDR: case N_RIP: return;
    case N_GLOBAL: case N_DEREF: case N_LOCAL:
      warn_u0(s, n);
      scan_lval(s, n, !by_address(n), FALSE);
      return;
    case N_ADDR: scan_lval(s, n->a, 0, FALSE); return;
    case N_ASSIGN: case N_OPASSIGN:
      scan_lval(s, n->a, n->kind == N_ASSIGN ? 1 : 3, TRUE);
      if (n->a->kind == N_LOCAL && bits_op(n)) mention_f64(s, n->a->ival, 0, TRUE);
      scan(s, n->b);
      return;
    case N_PREINC: case N_PREDEC: case N_POSTINC: case N_POSTDEC:
      warn_u0(s, n->a);
      scan_lval(s, n->a, 3, TRUE);
      return;
    case N_CALL: case N_INTRIN: case N_CMPCHAIN:
      if (n->kind == N_CALL && n->a) scan(s, n->a);
      if (n->kind == N_CALL || (n->kind == N_INTRIN && !intrin_known(n->op))) s->calls += s->weight;
      for (I64 i = 0; i < n->nargs; i++) scan(s, n->args[i]);
      return;
    default:
      if (n->kind == N_BIN && n->op == IC_POWER) s->calls += s->weight;
      scan(s, n->a);
      if (n->b) scan(s, n->b);
  }
}

static void warn_var(CHashFun *fun, CCmpCtrl *cc, const char *what, CMemberLst *m) {
  if (lint_on) {
    lint_reg_var(what, m);
    return;
  }
  CLexFile *f = cc->lex_include_stk;
  char fmt[100];
  snprintf(fmt, sizeof fmt, "%s\n $LK,\"FL:%%s,%%d\"$ '%%s' in '%%s'\n", what);
  cmp_print_warn(fmt, (I64)f->full_name, f->line_num, (I64)m->str, (I64)fun->str);
}

/* TempleOS's quick sort, by the score, the highest first: those of the same
 * score come out in the order in which it leaves them. */
static void sort(Cand *v, I64 n) {
  Cand *l = v, *r = v + n - 1, pivot, t;
  if (n < 2) return;
  pivot = v[n / 2];
  do {
    while (l->score > pivot.score) l++;
    while (r->score < pivot.score) r--;
    if (l <= r) {
      t = *l;
      *l++ = *r;
      *r-- = t;
    }
  } while (l <= r);
  I64 i = r + 1 - v;
  if (1 < i && i < n) sort(v, i);
  i = v + n - l;
  if (1 < i && i < n) sort(l, i);
}

/* The variables of f: into s->v those that TempleOS chooses from, into
 * s->asked those that have a register, and into s->f64 the F64s.  Returns
 * the registers that those of s->asked have. */
static U32 vars_list(Scan *s, CHashFun *f) {
  U32 used = 0;
  I64 n = 0;
  for (CMemberLst *m = f->member_lst_and_root; m; m = m->next) n++;
  s->v = palloc(s->p, 3 * (n + 1) * sizeof(Cand));
  s->asked = s->v + n + 1;
  s->f64 = s->asked + n + 1;
  for (CMemberLst *m = f->member_lst_and_root; m; m = m->next) {
    const Cand c = {.m = m, .from = m->offset, .to = m->offset + MaxI64(1, m->size)};
    if (0 <= m->reg && m->reg < REG_REGS_NUM) {
      Bts(&used, m->reg);
      s->asked[s->nasked++] = c;
    } else if (m->reg == REG_ALLOC || (m->reg != REG_NONE && rawt(m->member_class) != RT_F64)) {
      s->v[s->n] = c;
      if (m->reg == REG_ALLOC) s->v[s->n].score = (I64)(I64_MAX / 2);
      s->n++;
    } else if (m->reg != REG_NONE && !m->dim.next && !(m->flags & MLF_STATIC) && m->size == 8)
      s->f64[s->nf64++] = c;
  }
  return used;
}

/* Sorts s->v, and leaves those that are mentioned and whose address nobody
 * needs.  With REG_UNDEF they wait for a register. */
static I64 vars_pick(Scan *s, CHashFun *f) {
  I64 n = 0;
  sort(s->v, s->n);
  while (s->n && !s->v[s->n - 1].score) s->n--;
  for (I64 i = 0; i < s->n; i++)
    if (!s->v[i].lea && s->v[i].from) {
      s->v[i].m->reg = REG_UNDEF;
      s->v[n++] = s->v[i];
    } else if (s->v[i].m->reg == REG_ALLOC) warn_var(f, s->p->cc, "Can't reg var", s->v[i].m);
  return n;
}

/* The next free one of the n registers from *_k on goes to m. */
static void give(CCmpCtrl *cc, CHashFun *f, CMemberLst *m, U32 *_used, const U8 *regs, I64 n, I64 *_k) {
  while (*_k < n && Bts(_used, regs[*_k])) (*_k)++;
  if (*_k == n) return;
  m->reg = regs[(*_k)++];
  if (m->size < 8 && m->member_class->type & HTT_INTERNAL_TYPE && !StrIMatch((U8 *)"Bool", m->member_class->str))
    warn_var(f, cc, "Using 64-bit reg var.", m);
}

/* Registers for the first of the n variables; m->reg stays REG_UNDEF for the others. */
static void vars_give(CCmpCtrl *cc, CHashFun *f, const Cand *v, I64 n, U32 used) {
  static const U8 any[] = {RSI, RDI, R10, R11, R14, R15}, no_ptr[] = {R12, R13};
  I64 k = 0;
  if (n > (I64)ARRAY_LEN(any))             /* R12 and R13 are no good for pointers */
    for (I64 i = 0; i < n && k < (I64)ARRAY_LEN(no_ptr); i++)
      if (!isP(v[i].m->member_class) && !v[i].m->dim.next) give(cc, f, v[i].m, &used, no_ptr, ARRAY_LEN(no_ptr), &k);
  k = 0;
  for (I64 i = 0; i < n && k < (I64)ARRAY_LEN(any); i++) {
    CMemberLst *m = v[i].m;
    if (m->reg < 0 && (!m->dim.next || (m->offset > 0 && StrCmp(m->str, (U8 *)"argv"))))
      give(cc, f, m, &used, any, ARRAY_LEN(any), &k);
  }
}

/* TempleOS compiles some expressions in a function at once, to have their
 * values: the 8 of a[8], case 8:, #if 8, or static I64 x=8.  At the end of
 * each it chooses registers, as at the end of the function.  So the
 * variables with reg that there are by then get theirs here, before anyone
 * has counted how often they are mentioned. */
void regs_choose_now(Prs *p) {
  CCmpCtrl *cc = p->cc;
  CHashFun *f = cc->htc.fun;
  CMemberLst *m = NULL;
  if (f && !Bt(&cc->opts, OPTf_NO_REG_VAR) && !(cc->flags & CCF_NO_REG_OPT))
    for (m = f->member_lst_and_root; m && m->reg != REG_ALLOC; m = m->next);
  if (!m) return;
  Scan s = {.p = p};
  const U32 used = vars_list(&s, f);
  const I64 n = vars_pick(&s, f);
  vars_give(cc, f, s.v, n, used);
  for (I64 i = 0; i < n; i++)
    if (s.v[i].m->reg < 0) s.v[i].m->reg = REG_ALLOC;
}

/* How often a step runs, about: 8 times as often in a loop as before it. */
static void weights(Prs *p, I64 *w, I64 n) {
  I64 k = 0, d = 0;
  for (Step *t = p->steps; t; t = t->next, k++)
    if (t->kind == S_LABEL) t->l->step = k + 1;
  k = 0;
  for (Step *t = p->steps; t; t = t->next, k++)
    if ((t->kind == S_JMP || t->kind == S_COND) && t->l->step && t->l->step <= k) {
      w[t->l->step]++;
      w[k + 1]--;
    }
  for (k = 0; k < n; k++) {
    d += w[k];
    w[k] = 1LL << 3 * MinI64(d, 6);
  }
}

/* Can jumps from HolyC get into its asm, or from there to HolyC?  Then
 * asm_vars() does not see to the variables. */
static Bool asm_jumps(Prs *p) {
  for (AsmBlk *b = p->asm_blks; b; b = b->next) {
    if (b->lbls) return TRUE;
    CAOTImportExport *head = (CAOTImportExport *)&b->aot->next_ie;
    for (CAOTImportExport *ie = b->aot->next_ie; ie != head; ie = ie->next)
      if (IET_REL_I0 <= ie->type && ie->type <= IET_IMM_I64 && ie->str && ie->flags & IEF_GOTO_LABEL) return TRUE;
  }
  return FALSE;
}

static Bool overlaps(CHashFun *f, CMemberLst *m) {
  for (CMemberLst *o = f->member_lst_and_root; o; o = o->next)
    if (o != m && !(o->flags & MLF_STATIC) && o->offset < m->offset + m->size && m->offset < o->offset + o->size) return TRUE;
  return FALSE;
}

/* XMM8 to XMM15 for F64s, those with the most to gain first.  No function
 * keeps these registers for its caller, so for each call they go to memory
 * and come back.  Not if there is a way to look at them there: by the
 * address of one of them, which could be used for its neighbours, too, or
 * from asm; and a catch would find them as the throw left them. */
static void f64s_give(Scan *s, CHashFun *f) {
  Prs *p = s->p;
  if (p->has_asm || p->has_try || MODULE(p->cc) || Bt(&f->flags, Ff_INTERRUPT) || Bt(&p->cc->opts, OPTf_NO_REG_VAR)) return;
  for (int x = 8; x < 16; x++) {
    Cand *best = NULL;
    I64 most = 1;
    for (Cand *v = s->f64; v < s->f64 + s->nf64; v++) {
      const Bool arg = v->from > 0;
      const I64 gain = v->use - arg - (v->set ? 2 : 1) * s->calls;
      if (gain > most && !v->lea && !(s->f64_ref & (arg ? 1 : 2)) && !overlaps(f, v->m)) {
        best = v;
        most = gain;
      }
    }
    if (!best) return;
    best->lea++;                               /* it has one */
    p->vars[p->nvars++] = (Var){.m = best->m, .off = best->from, .areg = -1, .xreg = (I8)x, .set = best->set};
  }
}

/* The function is read: choose.  p->vars says what gen.c needs to know, and
 * each member's reg becomes its register, or REG_NONE. */
void regs_choose(Prs *p) {
  CHashFun *f = p->fun;
  Scan s = {.p = p, .weight = 1};
  I64 n = 0, steps = 0, *w;
  U32 used = 0;
  if (f) used = vars_list(&s, f);
  for (Step *t = p->steps; t; t = t->next) steps++;
  w = palloc(p, (steps + 2) * sizeof(I64));
  if (s.n || s.nf64) weights(p, w, steps + 1);
  steps = 0;
  for (Step *t = p->steps; t; t = t->next) {
    s.weight = w[steps++];
    if (t->kind == S_SWITCH) scan(&s, t->sw->sel);
    else if (t->n) scan(&s, t->n);
    if (t->kind != S_LABEL) s.step++;
  }
  pend_warns_flush(p);
  if (!f) return;
  U32 have = 0;
  for (I64 i = 0; i < s.nasked; i++)
    if (Bts(&have, s.asked[i].m->reg)) warn_var(f, p->cc, "Reg in use", s.asked[i].m);
  if (!Bt(&p->cc->opts, OPTf_NO_REG_VAR) && !p->has_try) n = vars_pick(&s, f);
  p->vars = palloc(p, (n + s.nasked + s.nf64 + 1) * sizeof(Var));
  have = 0;
  for (I64 i = 0; i < s.nasked; i++) {
    Var *v = &p->vars[p->nvars++];
    CMemberLst *m = s.asked[i].m;
    *v = (Var){.m = m, .off = m->offset, .areg = -1, .asked = TRUE};
    if (Bt(&keep_regs, m->reg) && !Bts(&have, m->reg) && !s.asked[i].lea && !m->dim.next && !overlaps(f, m))
      v->reg = v->treg = (I8)m->reg;
    else {
      /* Not for a class of less than 8 bytes: to store its value would change what is next to it. */
      if (m->reg != RSP && m->reg != RBP && !m->dim.next && cls_val_size(m->member_class) <= m->size) v->areg = (I8)m->reg;
      m->reg = REG_NONE;
    }
  }
  vars_give(p->cc, f, s.v, n, used);
  const Bool jumps = p->has_asm && asm_jumps(p);
  for (I64 i = 0; i < n; i++) {
    CMemberLst *m = s.v[i].m;
    if (m->reg < 0) continue;
    Var *v = &p->vars[p->nvars++];
    *v = (Var){.m = m, .off = m->offset, .treg = (I8)m->reg, .areg = -1};
    const Bool small = m->size < 8 || cls_val_size(m->member_class) < 8;
    /* One of 64 bits is the same in memory, and that is better if it is
     * not used often enough to make up for saving the register and
     * getting it back. */
    if (jumps || (small && p->has_asm)) v->treg = 0;
    else if ((small || s.v[i].use >= REG_USE_MIN) && !overlaps(f, m)) v->reg = v->treg;
    if (!v->reg) m->reg = REG_NONE;
  }
  f64s_give(&s, f);
  for (CMemberLst *m = f->member_lst_and_root; m; m = m->next)
    if (m->reg < 0 || m->reg >= REG_REGS_NUM) m->reg = REG_NONE;
}
