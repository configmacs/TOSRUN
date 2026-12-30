/* prs_stmt.c --- HolyC statements and declarations (Compiler/PrsStmt.HC,
 * PrsVar.HC, PrsLib.HC).  Code for statements is generated as they are
 * parsed; expressions go through prs_exp.c trees. */
#include "prs_int.h"

U8 *rt_untry_thunk, *rt_undef_extern;
extern void hc_SysTry(void);    /* arch.S, HolyC ABI */

/* ------------------------------------------------------------ helpers */

U8 *prs_str_const(const U8 *s, I64 len) {
  U8 *r = MAlloc(len + 1, CODE_TASK);
  if (len) memcpy(r, s, len);
  r[len] = 0;
  if (obj_on) obj_new(OB_STR, r, len + 1, r);
  return r;
}

/* A JIT global or static variable's storage.  TempleOS MAllocs it, so
 * with sys_heap_init_flag it holds sys_heap_init_val, and with
 * sys_var_init_flag it is filled with sys_var_init_val; TOS starts it
 * at zero otherwise, as TempleOS does that of a module.  With data_heap it
 * can have more than 2 GB. */
static U8 *var_data_new(CCmpCtrl *cc, I64 size, Bool data_heap) {
  static U8 none[8];
  if (lint_on) return none;
  CTask *heap = data_heap ? NULL : CODE_TASK;
  if (MODULE(cc)) return CAlloc(size, heap);
  U8 *r = sys_heap_init_flag ? MAlloc(size, heap) : CAlloc(size, heap);
  if (sys_var_init_flag) memset(r, sys_var_init_val, size);
  if (obj_on) obj_new(OB_DATA, r, size, NULL);
  return r;
}

void prs_init_prs(Prs *p, CCmpCtrl *cc, CHashFun *fun) {
  memset(p, 0, sizeof(*p));
  p->cc = cc;
  p->fun = fun;
  p->code = code_new();
  p->deep = stk_deep();
}

static void asm_fun_fixups(Prs *p, U8 *code);
static void ibufs_free(Prs *p);

void prs_free_prs(Prs *p) {
  ibufs_free(p);
  prs_mem_free(p);
  GotoLbl *g = p->gotos;
  while (g) {
    GotoLbl *n = g->next;
    Free(g->name);
    free(g);
    g = n;
  }
  p->gotos = NULL;
  while (p->asm_blks) {             /* left by an error */
    AsmBlk *b = p->asm_blks;
    p->asm_blks = b->next;
    Free(b->aot);
    free(b);
  }
  code_free(p->code);
  p->code = NULL;
}

U8 *prs_code_finish(Prs *p, I64 *_size) { return code_link(p->code, CODE_TASK, _size); }

/* Trace(ON): what the compiler has made. */
void prs_trace(CCmpCtrl *cc, U8 *code, I64 size) {
#ifndef TOS_RT
  if (Bt(&cc->opts, OPTf_TRACE)) Un(code, size, 64);
#endif
}

void hash_src_file_set(CCmpCtrl *cc, CHashSrcSym *h, I64 line_offset) {
  CLexFile *f = cc->lex_include_stk;
  if (!f) return;
  I64 line = f->line_num + line_offset;
  if (line < 1) line = 1;
  renew(&h->src_link, MStrPrint((U8 *)"FL:%s,%d", f->full_name ? f->full_name : (U8 *)"", line));
  if (Bt(&cc->opts, OPTf_KEEP_PRIVATE)) h->type |= HTF_PRIVATE;
  renew(&h->idx, cc->cur_help_idx && *cc->cur_help_idx ? StrNew(cc->cur_help_idx, NULL) : NULL);
}

/* Compile one expression and run it (PrsVarInit, default args). */
I64 eval_expr(CCmpCtrl *cc, I64 *_type) {
  I64 type = RT_I64;
  U8 *code = LexExpression2Bin(cc, &type);
  if (lint_on) {
    if (_type) *_type = type;
    return lint_result;
  }
  if (!code) throw_(CH8("Compiler"));
  if (obj_on) obj_ready(cc, code_obj);
  I64 r = hc_call_code(code);
  Free(code);
  if (_type) *_type = type;
  return r;
}

static void member_lst_del(CMemberLst *m) {
  while (m) {
    CMemberLst *n = m->next;
    CMemberLstMeta *mm = m->meta;
    while (mm) {
      CMemberLstMeta *n2 = mm->next;
      Free(mm->str);
      if (mm->flags & MLMF_IS_STR) Free((U8 *)mm->user_data);
      Free(mm);
      mm = n2;
    }
    CArrayDim *d = m->dim.next;
    while (d) {
      CArrayDim *n2 = d->next;
      Free(d);
      d = n2;
    }
    if (m->flags & MLF_STR_DFT_AVAILABLE) Free((U8 *)m->dft_val);
    Free(m->str);
    Free(m);
    m = n;
  }
}

void ClassMemberLstDel(CHashClass *c) {
  member_lst_del(c->member_lst_and_root);
  c->size = 0;
  c->last_in_member_lst = (CMemberLst *)&c->member_lst_and_root;
  c->member_lst_and_root = NULL;
  c->member_class_base_root = NULL;
  c->member_cnt = 0;
  if (c->type & HTT_FUN) ((CHashFun *)c)->arg_cnt = 0;
}

/* The number of a 64-bit register name (REG_RAX ...), or -1. */
static I64 reg_num(const U8 *s) {
  static const char *regs[] = {"RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI",
                               "R8",  "R9",  "R10", "R11", "R12", "R13", "R14", "R15"};
  for (size_t i = 0; i < ARRAY_LEN(regs); i++)
    if (!strcmp((const char *)s, regs[i])) return (I64)i;
  return -1;
}

/* reg, or reg RSI */
static I64 prs_reg(CCmpCtrl *cc) {
  if (Lex(cc) != TK_IDENT) return REG_ALLOC;
  const I64 r = reg_num(cc->cur_str);
  if (r < 0) return REG_ALLOC;
  Lex(cc);
  return r;
}

/* ------------------------------------------------------------ types */

/* The type that the compiler is at. */
static CHashClass *type_here(CCmpCtrl *cc) {
  CHashClass *t = cc->token == TK_IDENT ? (CHashClass *)cc->hash_entry : NULL;
  if (t && t->type & (HTT_CLASS | HTT_INTERNAL_TYPE)) return t;
  if (lint_on) return lint_type(cc);
  LexExcept(cc, (U8 *)"Expecting type at ");
  return NULL;
}

static Bool dim_unknown;          /* tos lint: a size in the last [] can't be known */

static void prs_array_dims(Prs *p, I64 mode, CArrayDim *dim) {
  CCmpCtrl *cc = p->cc;
  dim->next = NULL;
  dim->cnt = 0;
  dim->total_cnt = 1;
  if (lint_on) dim_unknown = FALSE;
  if (cc->token != '[') return;
  if (MODE1(mode) == PRS1B_FUN_ARG) SOFT(cc, 306, "No arrays in fun args at ");
  do {
    I64 j;
    LintPos at;
    if (Lex(cc) == ']' && !dim->next)
      j = -1;                       /* [] : size from the initializer */
    else {
      if (lint_on) at = lint_pos;
      if ((j = LexExpressionI64(cc)) < 0 && !lint_on) LexExcept(cc, (U8 *)"Invalid array size at ");
      if (lint_on && (lint_unknown || j < 0)) {
        if (j < 0) lint_at(at, 305, "The size of this array is %ld", (long)j);
        dim_unknown = TRUE;
        j = 1;
      }
    }
    CArrayDim *d = MAlloc(sizeof(CArrayDim), NULL);
    d->next = NULL;
    CArrayDim *d1 = dim;
    while (TRUE) {
      d1->total_cnt = size_mul(d1->total_cnt, j);
      if (!d1->next) {
        d1->next = d;
        break;
      }
      d1 = d1->next;
    }
    d->cnt = j;
    d->total_cnt = 1;
    if (cc->token != ']') LexExcept(cc, (U8 *)"Missing ']' at ");
  } while (Lex(cc) == '[');
}

CHashClass *prs_type(Prs *p, CHashClass **_tmpc1, I64 *_mode, CMemberLst *m, U8 **_ident,
                     CHashFun **_fun_ptr, CHashExport **_tmpex, CArrayDim *dim, I64 fsp_flags) {
  CCmpCtrl *cc = p->cc;
  I64 k, ptr_stars_cnt, mode = *_mode;
  CHashClass *tmpc1 = *_tmpc1, *tmpc2;
  CHashFun *fun_ptr = NULL;
  CHashExport *tmpex = NULL;
  if (lint_on) lint_name = lint_pos;
pt_start:
  if (!tmpc1 || !(tmpc1->type & (HTT_CLASS | HTT_INTERNAL_TYPE))) LexExcept(cc, (U8 *)"Invalid class at ");
  ptr_stars_cnt = 0;
  while (cc->token == '*') {
    if (lint_on && ptr_stars_cnt == PTR_STARS_NUM) {
      lint(303, "This is the star number %d of the type, and one more than there can be", PTR_STARS_NUM + 1);
      while (Lex(cc) == '*');
      break;
    }
    Lex(cc);
    tmpc1++;
    if (++ptr_stars_cnt > PTR_STARS_NUM) LexExcept(cc, (U8 *)"Too many *'s at ");
  }
  k = PrsKeyWord(cc);
  if (k == KW_UNION || k == KW_CLASS) {
    Lex(cc);
    tmpc2 = prs_class(p, k, fsp_flags, MODE0(mode) == PRS0_EXTERN);
    tmpc2->fwd_class = tmpc1;
    tmpc1 = tmpc2;
    if (_tmpc1) *_tmpc1 = tmpc1;
    mode = PRS0_NULL | PRS1_NULL;
    goto pt_start;
  }
  if (cc->token == '(') {
    if (Lex(cc) != '*') ERR(cc, 304, "Expecting '*' at ");
    ptr_stars_cnt = 1;
    while (Lex(cc) == '*') ptr_stars_cnt++;
    if (ptr_stars_cnt > PTR_STARS_NUM) ERR(cc, 303, "Too many *'s at ");
  } else
    ptr_stars_cnt = -1;
  if (_ident) {
    if (cc->token == TK_IDENT) {
      if (lint_on) lint_name = lint_pos;
      tmpex = (CHashExport *)cc->hash_entry;
      *_ident = cc->cur_str;
      cc->cur_str = NULL;
      Lex(cc);
    } else {
      if (!MODE1(mode))
        *_ident = NULL;
      else if (cc->token == ',' || cc->token == ';' || cc->token == ')') {
        tmpex = NULL;
        *_ident = StrNew((U8 *)"_anon_", NULL);
        if (m) m->flags |= MLF_NO_UNUSED_WARN;
      } else
        ERR(cc, 302, "Expecting identifier at ");
    }
  }
  if (ptr_stars_cnt >= 0) {
    if (cc->token != ')') ERR(cc, 304, "Missing ')' at ");
    if (Lex(cc) != '(') ERR(cc, 304, "Expecting '(' at ");
    LintPos at;
    if (lint_on) at = lint_name;
    fun_ptr = prs_fun_join(p, tmpc1, NULL, fsp_flags) + ptr_stars_cnt;
    if (lint_on) lint_name = at;
    tmpc1 = ht_types[RT_PTR] + ptr_stars_cnt;
  }
  prs_array_dims(p, mode, dim);
  tmpc2 = OptClassFwd(tmpc1);
  if (tmpc2->ptr_stars_cnt) {
    tmpc2 -= tmpc2->ptr_stars_cnt;
    if (tmpc2->type & HTT_INTERNAL_TYPE && !tmpc2->size) {
      if (lint_on) lint_at(lint_name, 311, "Use U8 * instead of U0 *");
      else LexWarn(cc, (U8 *)"use \"U8 *\" instead of \"U0 *\" at ");
    }
  }
  if (_mode) *_mode = mode;
  if (_fun_ptr) *_fun_ptr = fun_ptr;
  if (_tmpex) *_tmpex = tmpex;
  return tmpc1;
}

static void prs_var_lst(Prs *p, CHashClass *tmpc, I64 mode, I64 union_base);

CHashClass *prs_class(Prs *p, I64 keyword, I64 fsp_flags, Bool is_extern) {
  CCmpCtrl *cc = p->cc;
  CHashClass *tmpc, *base_class;
  if (cc->token != TK_IDENT) ERR(cc, 302, "Expecting identifier at ");
  if (is_extern) {
    tmpc = cls_new();
    tmpc->str = cc->cur_str;
    cc->cur_str = NULL;
    HashAdd((CHash *)tmpc, cc->htc.glbl_hash_table);
    LBts(&tmpc->flags, Cf_EXTERN);
    hash_src_file_set(cc, (CHashSrcSym *)tmpc, 0);
    Lex(cc);
    return tmpc;
  }
  tmpc = (CHashClass *)HashSingleTableFind(cc->cur_str, cc->htc.glbl_hash_table, HTT_CLASS, 1);
  if (tmpc) {
    if (!Bt(&tmpc->flags, Cf_EXTERN))
      tmpc = NULL;
    else if (tmpc->use_cnt < 3)    /* its name here and this find make 2 */
      UnusedExternWarning(cc, tmpc);
  }
  if (tmpc) {
    Free(tmpc->src_link);
    tmpc->src_link = NULL;
    Free(tmpc->idx);
    tmpc->idx = NULL;
  } else {
    tmpc = cls_new();
    tmpc->str = cc->cur_str;
    cc->cur_str = NULL;
    HashAdd((CHash *)tmpc, cc->htc.glbl_hash_table);
  }
  LBtr(&tmpc->flags, Cf_EXTERN);
  if (fsp_flags & FSF_PUBLIC) tmpc->type |= HTF_PUBLIC;
  tmpc->use_cnt = 0;
  hash_src_file_set(cc, (CHashSrcSym *)tmpc, cc->last_U16 == '\n' ? -1 : 0);
  if (Lex(cc) == ':') {
    if (Lex(cc) != TK_IDENT || !(base_class = (CHashClass *)cc->hash_entry) || !(base_class->type & HTT_CLASS)) {
      if (!lint_on) LexExcept(cc, (U8 *)"Invalid class at ");
      base_class = lint_type(cc);
    }
    if (Lex(cc) == ',') {
      SOFT(cc, 308, "Only one base class allowed at this time at ");
      while (cc->token && cc->token != '{' && cc->token != ';') Lex(cc);
    }
    tmpc->base_class = base_class;
    tmpc->size += base_class->size;
  }
  base_class = tmpc->base_class;
  if (lint_on) tmpc->base_class = lint_any;      /* until it is complete: nobody knows what else it has */
  if (keyword == KW_UNION)
    prs_var_lst(p, tmpc, PRS0_NULL | PRS1_CLASS | PRSF_UNION, 0);
  else
    prs_var_lst(p, tmpc, PRS0_NULL | PRS1_CLASS, 0);
  tmpc->base_class = base_class;
  tmpc->size += tmpc->neg_offset;
  return tmpc;
}

static void prs_dot_dot_dot(Prs *p, CHashFun *f, I64 reg) {
  CCmpCtrl *cc = p->cc;
  Bts(&f->flags, Ff_DOT_DOT_DOT);
  Lex(cc);
  CMemberLst *m = member_new();
  m->flags = MLF_DOT_DOT_DOT;
  m->reg = reg;
  m->member_class = ht_i64;
  m->str = StrNew((U8 *)"argc", NULL);
  m->offset = f->size;
  m->size = 8;
  m->dim.total_cnt = 1;
  f->size += 8;
  member_add(cc, m, (CHashClass *)f, PRS1B_FUN_ARG);
  m = member_new();
  m->flags = MLF_DOT_DOT_DOT;
  m->reg = reg;
  m->member_class = ht_i64;
  m->str = StrNew((U8 *)"argv", NULL);
  m->dim.total_cnt = 127;
  CArrayDim *d = MAlloc(sizeof(CArrayDim), NULL);
  d->next = NULL;
  d->cnt = 127;
  d->total_cnt = 1;
  m->dim.next = d;
  m->offset = f->size;
  m->size = 8;
  f->size += 8;
  member_add(cc, m, (CHashClass *)f, PRS1B_FUN_ARG);
  if (cc->token == ')') Lex(cc);
}

static void prs_static_init(Prs *p, CMemberLst *m);

/* With obj_on: the default value of argument m, just compiled, may be in
 * memory that the program will not have. */
static void dft_note(CCmpCtrl *cc, CMemberLst *m) {
  const ExpVar *v = &last_exp_var;
  if (!obj_is_address(m->dft_val)) return;
  if (v->addr)
    obj_dft_add(m, v->base, v->addr, v->cls);
  else
    host_log("tos: %s,%ld: a default argument that tos build can't keep", (char *)cc->lex_include_stk->full_name,
             (long)cc->lex_include_stk->line_num);
}

static void prs_var_lst(Prs *p, CHashClass *tmpc, I64 mode, I64 union_base) {
  if (DEEP(p)) {
    deeper(p, prs_var_lst, (I64)tmpc, mode, union_base);
    return;
  }
  CCmpCtrl *cc = p->cc;
  I64 old_flags = cc->flags, k, i;
  if (MODE1(mode) == PRS1B_CLASS) cc->flags |= CCF_CLASS_DOL_OFFSET;
  if (((MODE1(mode) != PRS1B_LOCAL_VAR && MODE1(mode) != PRS1B_STATIC_LOCAL_VAR) || mode & PRSF_UNION) &&
      (cc->token == '(' || cc->token == '{'))
    Lex(cc);
  while (TRUE) {
    cc->class_dol_offset = mode & PRSF_UNION ? union_base : tmpc->size;
    while (cc->token == ';') Lex(cc);
    while (cc->token == '$') {
      if (Lex(cc) != '=') LexExcept(cc, (U8 *)"Expecting '=' at ");
      Lex(cc);
      cc->class_dol_offset = LexExpression(cc);
      if (-cc->class_dol_offset > tmpc->neg_offset) tmpc->neg_offset = -cc->class_dol_offset;
      if (mode & PRSF_UNION)
        union_base = cc->class_dol_offset;
      else
        tmpc->size = cc->class_dol_offset;
      if (cc->token != ';') LexExcept(cc, (U8 *)"Missing ';' at");
      Lex(cc);
    }
    if (cc->token == ')' || cc->token == '}') {
      Lex(cc);
      goto done;
    }
    I64 reg = REG_UNDEF;
  restart1:
    switch (PrsKeyWord(cc)) {
      case KW_REG:
        reg = prs_reg(cc);
        goto restart1;
      case KW_NOREG:
        reg = REG_NONE;
        Lex(cc);
        goto restart1;
    }
    if (cc->token == TK_ELLIPSIS && MODE1(mode) == PRS1B_FUN_ARG) {
      prs_dot_dot_dot(p, (CHashFun *)tmpc, reg);
      goto done;
    }
    k = PrsKeyWord(cc);
    if (lint_on && k != KW_UNION) cc->hash_entry = (CHashGeneric *)type_here(cc);
    CHash *tmph = cc->token == TK_IDENT ? (CHash *)cc->hash_entry : NULL;
    if (!tmph) LexExcept(cc, (U8 *)"Expecting type at ");
    if (k == KW_UNION) {
      Lex(cc);
      prs_var_lst(p, tmpc, mode | PRSF_UNION, tmpc->size);
      continue;
    }
    if (!(tmph->type & (HTT_CLASS | HTT_INTERNAL_TYPE))) LexExcept(cc, (U8 *)"Expecting type at ");
    Bool first = TRUE;
  restart2:;
    CHashClass *tmpc1 = (CHashClass *)tmph;
    Lex(cc);    /* skip type or ',' */
    CMemberLst *m = member_new();
    m->reg = reg;            /* before the type, it is about the first one */
    reg = REG_UNDEF;
    if (MODE1(mode) == PRS1B_STATIC_LOCAL_VAR) {
      m->flags |= MLF_STATIC;
      m->reg = REG_NONE;
    }
    if (MODE1(mode) == PRS1B_FUN_ARG || MODE1(mode) == PRS1B_LOCAL_VAR) {
    restart3:
      switch (PrsKeyWord(cc)) {
        case KW_REG:
          m->reg = prs_reg(cc);
          goto restart3;
        case KW_NOREG:
          m->reg = REG_NONE;
          Lex(cc);
          goto restart3;
      }
    }
    I64 mode2 = mode;
    m->member_class = prs_type(p, &tmpc1, &mode2, m, &m->str, &m->fun_ptr, NULL, &m->dim, 0);
    if (m->fun_ptr) m->flags |= MLF_FUN;
    member_add(cc, m, tmpc, first ? MODE1(mode) : PRS1B_NULL);
    if (lint_on) lint_var(m);
    tmpc->member_cnt++;
    CHashClass *tmpc2 = m->member_class;
    i = size_mul(tmpc2->size, m->dim.total_cnt);
    if (tmpc->size > SIZE_LIM || tmpc->size < -SIZE_LIM) throw_(CH8("OutMem"));      /* all together */
    switch (MODE1(mode)) {
      case PRS1B_STATIC_LOCAL_VAR:
        if (mode & PRSF_UNION) LexExcept(cc, (U8 *)"Static unions are not implemented ");
        if (i < 0) i = 0;
        m->static_data = var_data_new(cc, (i + 7) & ~7, FALSE);
        if (cc->token == '=') prs_static_init(p, m);
        m->use_cnt = 0;
        break;
      case PRS1B_LOCAL_VAR:
        if (mode & PRSF_UNION) {
          if (union_base - tmpc->size < i)
            i = union_base - i - tmpc->size;
          else
            i = 0;
        }
        if (i >= 8)
          tmpc->size = (tmpc->size - i) & ~7;
        else if (i >= 4)
          tmpc->size = (tmpc->size - i) & ~3;
        else if (i >= 2)
          tmpc->size = (tmpc->size - i) & ~1;
        else
          tmpc->size -= i;
        m->offset = tmpc->size;
        m->size = i;
        if (cc->token == '=') {
          Lex(cc);
          if (lint_on && (cc->token == '{' || m->dim.next)) {
            lint(329, m->dim.next ? "An array of a function can't begin with values, if it isn't static"
                                  : "A variable of a function can't begin with a list of values, if it isn't static");
            lint_skip_value(cc);
            break;
          }
          Node *lv = node_new(p, N_LOCAL);
          lv->var = m;
          lv->ival = m->offset;
          lv->cls = m->member_class;
          lv->dim = m->dim.next;
          if (!can_set(lv->cls)) {
            if (!lint_on) LexExcept(cc, (U8 *)"Invalid lval at ");
            lint_at(lint_name, 502, "A whole class or union can't be set");
          }
          if (lint_on) lint_op = lint_pos;
          Node *rv = prs_expr2(p, NULL, TRUE);
          if (!node_is_lval(lv) || lv->dim) LexExcept(cc, (U8 *)"Invalid lval at ");
          assign_u0_check(p, lv->cls, rv);
          Node *as = node_new(p, N_ASSIGN);
          as->a = lv;
          as->b = conv_to(p, rv, lv->cls);
          as->cls = lv->cls;
          gen_expr(p, as);
          p->has_code = TRUE;
          m->use_cnt = 0;
        }
        break;
      case PRS1B_FUN_ARG:
        if (mode & PRSF_UNION) {
          m->offset = union_base;
          if (tmpc->size - union_base < 8) tmpc->size = 8 + union_base;
        } else {
          m->offset = tmpc->size;
          tmpc->size += 8;
        }
        m->size = 8;
        if (cc->token == '=') {
          Lex(cc);
          if (PrsKeyWord(cc) == KW_LASTCLASS) {
            m->flags |= MLF_LASTCLASS;
            Lex(cc);
          } else {
            I64 old2 = cc->flags, type;
            cc->flags &= ~CCF_HAS_MISC_DATA;
            m->dft_val = eval_expr(cc, &type);
            if (obj_on && !(cc->flags & CCF_HAS_MISC_DATA)) dft_note(cc, m);
            CHashClass *c2 = fwdc(tmpc2);
            if (c2->raw_type == RT_F64 && !c2->ptr_stars_cnt) {
              if (type != RT_F64) m->dft_val = f2i((F64)m->dft_val);
            } else if (type == RT_F64)
              m->dft_val = (I64)i2f(m->dft_val);
            if (cc->flags & CCF_HAS_MISC_DATA) {
              m->dft_val = (I64)StrNew((U8 *)m->dft_val, NULL);
              m->flags |= MLF_STR_DFT_AVAILABLE;
            }
            cc->flags |= old2 & CCF_HAS_MISC_DATA;
          }
          m->flags |= MLF_DFT_AVAILABLE;
        }
        break;
      case PRS1B_CLASS:
        if (mode & PRSF_UNION) {
          m->offset = union_base;
          if (tmpc->size - union_base < i) tmpc->size = i + union_base;
        } else {
          m->offset = tmpc->size;
          tmpc->size += i;
        }
        m->size = i;
        cc->class_dol_offset = mode & PRSF_UNION ? union_base : tmpc->size;
        while (cc->token == TK_IDENT) {
          if (lint_on && lint_member_ends(cc)) goto next_member;
          CMemberLstMeta *meta = MAlloc(sizeof(CMemberLstMeta), NULL);
          meta->next = m->meta;
          m->meta = meta;
          meta->str = cc->cur_str;
          meta->flags = 0;
          cc->cur_str = NULL;
          if (Lex(cc) == TK_STR) {
            meta->user_data = (I64)LexExtStr(cc, NULL, TRUE);
            meta->flags |= MLMF_IS_STR;
          } else
            meta->user_data = LexExpression(cc);
        }
        break;
    }
    switch (cc->token) {
      case ',':
        if (MODE1(mode) == PRS1B_FUN_ARG && !(mode & PRSF_UNION))
          Lex(cc);
        else {
          first = FALSE;
          goto restart2;
        }
        break;
      case ')':
      case '}':
        Lex(cc);
        goto done;
      case ';':
        Lex(cc);
        if ((MODE1(mode) == PRS1B_LOCAL_VAR || MODE1(mode) == PRS1B_STATIC_LOCAL_VAR) && !(mode & PRSF_UNION))
          goto done;
        break;
      default:
        if (lint_on && MODE1(mode) == PRS1B_FUN_ARG && !(mode & PRSF_UNION)) lint_throw(cc, 402, "',' or ')' is missing");
        if (lint_on && cc->token == '(' && m->str) {
          if (MODE1(mode) == PRS1B_CLASS) lint_at(lint_name, 310, "'%s' is a function: a class has none", m->str);
          else lint_at(lint_name, 313, "'%s' is a function in a function", m->str);
          lint_skip_parens(cc);
          if (cc->token == '{') lint_skip_block(cc);
          else if (cc->token == ';') Lex(cc);
          if (MODE1(mode) == PRS1B_CLASS) break;
          goto done;
        }
        if (!lint_on) LexExcept(cc, (U8 *)"Missing ';' at");
        lint_no_semicolon(cc);
        if (MODE1(mode) != PRS1B_CLASS && !(mode & PRSF_UNION)) goto done;
    }
  next_member:;
  }
done:
  cc->flags = (cc->flags & ~(CCF_CLASS_DOL_OFFSET | CCF_DONT_MAKE_RES)) |
              (old_flags & (CCF_CLASS_DOL_OFFSET | CCF_DONT_MAKE_RES));
}

/* MemberLstCmp: the first cnt members have the same names, types and
 * defaults (a function and the header it was declared with). */
static Bool member_lst_cmp(CMemberLst *m1, CMemberLst *m2, I64 cnt) {
  while (m1 && m2 && cnt--) {
    if (StrCmp(m1->str, m2->str) || m1->member_class != m2->member_class ||
        m1->member_class_base != m2->member_class_base)
      return FALSE;
    if (m1->flags & MLF_DFT_AVAILABLE || m2->flags & MLF_DFT_AVAILABLE) {
      if ((m1->flags & (MLF_DFT_AVAILABLE | MLF_STR_DFT_AVAILABLE)) !=
          (m2->flags & (MLF_DFT_AVAILABLE | MLF_STR_DFT_AVAILABLE)))
        return FALSE;
      if (m1->flags & MLF_STR_DFT_AVAILABLE) {
        if (StrCmp((U8 *)m1->dft_val, (U8 *)m2->dft_val)) return FALSE;
      } else if (m1->dft_val != m2->dft_val)
        return FALSE;
    }
    m1 = m1->next;
    m2 = m2->next;
  }
  return cnt < 0 || (!m1 && !m2);
}

CHashFun *prs_fun_join(Prs *p, CHashClass *ret, U8 *name, I64 fsp_flags) {
  CCmpCtrl *cc = p->cc;
  CHashFun *f = NULL;
  CMemberLst *header_lst = NULL;
  CHashClass *header_return = NULL;
  I64 header_arg_cnt = 0;
  LintPos at;
  if (lint_on) at = lint_name;
  if (name) {
    f = (CHashFun *)HashSingleTableFind(name, cc->htc.glbl_hash_table, HTT_FUN, 1);
    if (f && (f->type & HTF_IMPORT || !Bt(&f->flags, Cf_EXTERN))) f = NULL;
    if (f && f->use_cnt < 3)       /* its name here and this find make 2 */
      UnusedExternWarning(cc, (CHashClass *)f);
  }
  if (f) {
    Free(f->src_link);
    f->src_link = NULL;
    Free(f->idx);
    f->idx = NULL;
    Free(name);
    header_arg_cnt = f->arg_cnt;
    header_return = f->return_class;
    header_lst = f->member_lst_and_root;
    f->member_lst_and_root = NULL;
    ClassMemberLstDel((CHashClass *)f);
  } else {
    f = fun_new();
    f->str = name;
    f->clobbered_reg_mask = REGG_CLOBBERED + REGG_STK_TMP;    /* for TempleOS's own compiler: calls in its #exe{} */
    f->exe_addr = lint_on ? NULL : undef_stub(f);
    LBts(&f->flags, Cf_EXTERN);
    f->flags |= fsp_flags & FSG_FUN_FLAGS1;
    if (name) HashAdd((CHash *)f, cc->htc.glbl_hash_table);
  }
  if (fsp_flags & FSF_PUBLIC)
    f->type |= HTF_PUBLIC;
  else
    f->type &= ~HTF_PUBLIC;
  f->used_reg_mask = REGG_CLOBBERED + REGG_SAVED + REGG_STK_TMP;
  f->return_class = ret;
  f->use_cnt = 0;
  hash_src_file_set(cc, (CHashSrcSym *)f, 0);
  CHashFun *saved_fun = cc->htc.fun;
  CHashFun *saved_lvl = cc->htc.local_var_lst;
  cc->htc.local_var_lst = NULL;    /* default args see globals only */
  if (lint_on) f->flags |= LINT_ARGS_UNKNOWN;
  prs_var_lst(p, (CHashClass *)f, PRS0_NULL | PRS1_FUN_ARG, 0);
  if (lint_on) f->flags &= ~LINT_ARGS_UNKNOWN;
  cc->htc.local_var_lst = saved_lvl;
  cc->htc.fun = saved_fun;
  f->arg_cnt = f->member_cnt;
  if (0 < f->arg_cnt << 3 && f->arg_cnt << 3 <= I16_MAX && !Bt(&f->flags, Ff_DOT_DOT_DOT)) LBts(&f->flags, Ff_RET1);
  for (CMemberLst *m = f->member_lst_and_root; m; m = m->next) m->offset += 16;
  f->size = 0;
  if (header_return) {
    if (lint_on) {
      if (!Bt(&cc->opts, OPTf_WARN_HEADER_MISMATCH));
      else if (f->return_class != header_return) lint_at(at, 316, "'%s' has another type than its extern", f->str);
      else if (!member_lst_cmp(f->member_lst_and_root, header_lst, header_arg_cnt))
        lint_at(at, 316, "'%s' has other arguments than its extern", f->str);
    } else if (Bt(&cc->opts, OPTf_WARN_HEADER_MISMATCH)) {
      if (f->return_class != header_return) {
        cmp_print_warn("Fun Header return mismatch '%s'\n", (I64)f->str, 0, 0, 0);
        cc->warning_cnt++;
      }
      if (!member_lst_cmp(f->member_lst_and_root, header_lst, header_arg_cnt)) {
        cmp_print_warn("Fun header args mismatch '%s'\n", (I64)f->str, 0, 0, 0);
        cc->warning_cnt++;
      }
    }
    member_lst_del(header_lst);
  }
  return f;
}

/* ------------------------------------------------------------ initializers */

typedef struct IBuf {
  struct IBuf *next;               /* those of the Prs: they go with it after an error */
  U8 *d;
  I64 len, cap;
  struct IFix { I64 off; ObjRef ref; Obj *code; I32 size, conv; Bool adr; } *fix;   /* with obj_on: see init_note() */
  I64 nfix;
} IBuf;

/* With obj_on: d+off gets the value of the expression whose code is co.
 * That is a constant, or an address, or known only when the program runs. */
static Bool init_note(IBuf *b, I64 off, Obj *co, I64 size, I64 conv) {
  Bool known = !obj_live;
  for (I64 i = 0; i < co->nrefs; i++) known &= !co->refs[i].mem && co->refs[i].kind != RF_REL32;
  if (known && !co->nrefs) return TRUE;
  b->fix = need_mem(realloc(b->fix, (b->nfix + 1) * sizeof *b->fix));
  struct IFix *f = &b->fix[b->nfix++];
  *f = (struct IFix){.off = off, .size = (I32)size, .conv = (I32)conv, .code = co};
  if (known && co->nrefs == 1 && size == 8 && !conv) {
    f->adr = TRUE;
    f->ref = co->refs[0];
  }
  co->keep = TRUE;
  return known;
}

/* Is v in the thing r refers to, or just after it?  Else it was calculated
 * with the address: StrLen("abc"). */
static Bool in_thing(const ObjRef *r, I64 v) {
  I64 size = r->obj ? MaxI64(r->obj->size, 1) : 1;
  return v == r->base + r->add || (v >= r->base && v <= r->base + size);
}

static void ibufs_free(Prs *p) {
  for (IBuf *b = p->ibufs; b; b = b->next) {
    free(b->d);
    free(b->fix);
  }
  p->ibufs = NULL;
}

/* The variable's memory is at addr now, and gets its values. */
static void init_done(Prs *p, IBuf *b, void *addr, I64 size) {
  CCmpCtrl *cc = p->cc;
  if (lint_on) {
    ibufs_free(p);
    return;
  }
  if (addr) memcpy(addr, b->d, size);
  Obj *o = obj_on ? obj_at((I64)addr) : NULL;
  if (o) {
    free(o->bytes);
    o->bytes = NULL;
    o->bytes = need_mem(malloc(size ? size : 1));
    memcpy(o->bytes, b->d, size);
    o->size = size;
    for (I64 i = 0; i < b->nfix; i++) {
      struct IFix *f = &b->fix[i];
      I64 v = 0;
      if (f->adr) memcpy(&v, b->d + f->off, 8);
      if (obj_exe && !f->adr) continue;         /* its value is that which it has now */
      if (!f->adr || !in_thing(&f->ref, v)) {
        ObjInit *in = obj_init_add(f->code, cc);
        in->var = o;
        in->off = f->off;
        in->size = f->size;
        in->conv = f->conv;
        in->done = !obj_program;
      } else
        obj_ref(o, f->off, RF_ABS64, FALSE, f->ref.base, v - f->ref.base);
    }
  }
  ibufs_free(p);                   /* it is the only one */
}

static void ib_need(IBuf *b, I64 n) {
  if (n > b->cap) {
    const I64 c = MaxI64(n, MaxI64(b->cap * 2, 64));
    if (c > 32 << 20 && !host_mem_left(c)) throw_(CH8("OutMem"));
    if (b->d) {
      b->d = need_mem(realloc(b->d, c));
      memset(b->d + b->cap, 0, c - b->cap);
    } else
      b->d = need_mem(calloc(1, c));
    b->cap = c;
  }
  if (n > b->len) b->len = n;
}

/* PrsVarInit/PrsVarInit2: values are computed by running the expression
 * now, so initializers may call functions. */
static void init_more(CCmpCtrl *cc, const char *of) {      /* tos lint: more values than there is room for */
  if (!dim_unknown) lint(499, "There are more values than the %s has %s", of, *of == 'a' ? "elements" : "members");
  lint_skip_list(cc);
}

static void init_obj(Prs *p, IBuf *b, I64 off, CHashClass *c, CArrayDim *d) {
  if (DEEP(p)) {
    deeper(p, init_obj, (I64)b, off, (I64)c, (I64)d);
    return;
  }
  CCmpCtrl *cc = p->cc;
  CHashClass *cf = fwdc(c);
  if (d) {
    I64 esz = size_mul(d->total_cnt, cls_size(c));
    if (!cf->ptr_stars_cnt && (cf->raw_type == RT_I8 || cf->raw_type == RT_U8) && cc->token == TK_STR) {
      I64 len;
      U8 *st = LexExtStr(cc, &len, TRUE);
      if (d->cnt < 0) d->cnt = len;
      ib_need(b, off + d->cnt);
      memcpy(b->d + off, st, MinI64(d->cnt, len));
      Free(st);
      return;
    }
    Bool brace = FALSE;
    if (cc->token == '{') {
      Lex(cc);
      brace = TRUE;
    }
    if (d->cnt < 0) {
      I64 cnt = 0;
      while (cc->token != '}') {
        if (!cc->token) ERR(cc, 425, "Missing '}' at ");
        ib_need(b, off + (cnt + 1) * esz);
        init_obj(p, b, off + cnt * esz, c, d->next);
        if (cc->token == ',') Lex(cc);
        cnt++;
      }
      Lex(cc);
      d->cnt = cnt;
    } else {
      ib_need(b, off + size_mul(d->cnt, esz));
      for (I64 i = 0; i < d->cnt; i++) {
        if (brace && cc->token == '}') break;
        init_obj(p, b, off + i * esz, c, d->next);
        if (cc->token == ',') Lex(cc);
      }
      if (lint_on && brace && cc->token != '}') init_more(cc, "array");
      if (cc->token == '}') Lex(cc);   /* as TempleOS: { and } are optional here */
    }
    return;
  }
  if (!cf->ptr_stars_cnt && cf->member_lst_and_root && !(cf->type & HTT_INTERNAL_TYPE)) {
    if (cc->token != '{') LexExcept(cc, (U8 *)"Expecting '{' at ");
    Lex(cc);
    ib_need(b, off + cf->size);
    for (CMemberLst *m = cf->member_lst_and_root; m; m = m->next) {
      if (cc->token == '}') break;
      init_obj(p, b, off + m->offset, m->member_class, m->dim.next);
      if (cc->token == ',') Lex(cc);
    }
    if (lint_on && cc->token != '}') init_more(cc, "class");
    if (cc->token != '}') LexExcept(cc, (U8 *)"Missing '}' at ");
    Lex(cc);
    return;
  }
  if (lint_on && cc->token == '{' && lint_is_any(c)) {
    lint_skip_block(cc);
    return;
  }
  I64 type, r = 0, sz = cls_size(cf);
  obj_live = FALSE;
  U8 *code = LexExpression2Bin(cc, &type);
  if (lint_on) return;
  if (!code) throw_(CH8("Compiler"));
  Bool tf = cf->raw_type == RT_F64 && !cf->ptr_stars_cnt, tof = type != RT_F64 && tf, toi = type == RT_F64 && !tf;
  Obj *co = obj_on ? code_obj : NULL;
  if (!co || init_note(b, off, co, sz, toi ? 1 : tof ? 2 : 0) || !obj_program || obj_exe) {
    if (co) obj_ready(cc, co);
    r = hc_call_code(code);
    Free(code);
  }                                /* else the program runs it, or obj_ready() */
  if (toi)
    r = (I64)i2f(r);
  else if (tof)
    r = f2i((F64)r);
  ib_need(b, off + sz);
  memcpy(b->d + off, &r, MinI64(sz, 8));
}

/* The values for data of class c with dims hdr: for init_done(). */
static IBuf *prs_init_data(Prs *p, CHashClass *c, CArrayDim *hdr, I64 *_size) {
  IBuf *b = palloc(p, sizeof *b);
  b->next = p->ibufs;
  p->ibufs = b;
  if (hdr->total_cnt > 0) ib_need(b, size_mul(hdr->total_cnt, cls_size(c)));
  init_obj(p, b, 0, c, hdr->next);
  if (hdr->next && hdr->total_cnt < 0) hdr->total_cnt = size_mul(hdr->next->cnt, hdr->next->total_cnt);
  I64 size = size_mul(hdr->total_cnt, cls_size(c));
  ib_need(b, size);
  *_size = size;
  return b;
}

static void prs_static_init(Prs *p, CMemberLst *m) {
  CCmpCtrl *cc = p->cc;
  Lex(cc);   /* skip = */
  I64 size;
  Bool undef = m->dim.total_cnt < 0;
  IBuf *b = prs_init_data(p, m->member_class, &m->dim, &size);
  if (undef && !lint_on) renew(&m->static_data, var_data_new(cc, (size + 7) & ~7, FALSE));
  init_done(p, b, m->static_data, size);
}

/* ------------------------------------------------------------ functions */

/* The address of the first code of each source line of the function, for
 * SrcLineNum() and the debugger; body[num_lines] is the end of the code. */
static CDbgInfo *dbg_info_new(Prs *p, U8 *code, I64 size) {
  I64 *pairs, n = code_lines(p->code, &pairs), min_line = p->min_line, max_line = p->max_line;
  if (max_line < min_line) max_line = min_line;
  I64 num_lines = max_line - min_line + 1;
  CDbgInfo *di = CAlloc(offsetof(CDbgInfo, body) + sizeof(U32) * (num_lines + 1), CODE_TASK);
  di->min_line = (U32)min_line;
  di->max_line = (U32)max_line;
  di->body[0] = (U32)(I64)code;
  for (I64 k = 0; k < n; k++) {
    I64 line = pairs[2 * k], off = pairs[2 * k + 1];
    if (min_line <= line && line <= max_line && !di->body[line - min_line])
      di->body[line - min_line] = (U32)(I64)(code + off);
  }
  di->body[num_lines] = (U32)(I64)(code + size);
  return di;
}

/* An asm block of the function jumps to the label (OptPass3 counts it). */
static Bool asm_refs_label(Prs *p, const U8 *name) {
  for (AsmBlk *b = p->asm_blks; b; b = b->next) {
    CAOTImportExport *head = (CAOTImportExport *)&b->aot->next_ie;
    for (CAOTImportExport *ie = b->aot->next_ie; ie != head; ie = ie->next)
      if (IET_REL_I0 <= ie->type && ie->type <= IET_IMM_I64 && ie->str && ie->flags & IEF_GOTO_LABEL &&
          !StrCmp(ie->str, name))
        return TRUE;
  }
  return FALSE;
}

/* COCDel's look at the labels, in the order they were first named: a
 * warning for each one never used; then an error for the last one never
 * defined. */
static void goto_labels_check(Prs *p) {
  CCmpCtrl *cc = p->cc;
  I64 n = 0, i;
  GotoLbl *g, *undef = NULL, **v;
  for (g = p->gotos; g; g = g->next) n++;
  if (!n) return;
  v = palloc(p, n * sizeof(GotoLbl *));
  for (g = p->gotos, i = n; g; g = g->next) v[--i] = g;
  for (i = 0; i < n; i++) {
    g = v[i];
    if (!g->defined)
      undef = g;
    else if (!g->use_cnt && !asm_refs_label(p, g->name)) {
      cmp_print_warn("Unused label %s\n", (I64)g->name, 0, 0, 0);
      LexWarn(cc, (U8 *)"Unused label at ");
    }
  }
  if (undef) {
    PrintErr((U8 *)"Undefined goto label %s\n", undef->name);
    LexExcept(cc, (U8 *)"Undefined goto label at ");
  }
}

/* The function's args and local vars that were never used, and the
 * no_warn ones that were.  The link is to where the function ends. */
static void unused_vars_warn(CCmpCtrl *cc, CHashFun *f) {
  CLexFile *lf = cc->lex_include_stk;
  for (CMemberLst *m = f->member_lst_and_root; m; m = m->next) {
    if (m->flags & MLF_NO_UNUSED_WARN) {
      if (m->use_cnt > 1 && StrCmp(m->str, (U8 *)"_anon_"))
        cmp_print_warn("Unneeded no_warn\n $LK,\"FL:%s,%d\"$ '%s' in '%s'\n", (I64)lf->full_name, lf->line_num,
                       (I64)m->str, (I64)f->str);
    } else if (!m->use_cnt && Bt(&cc->opts, OPTf_WARN_UNUSED_VAR))
      cmp_print_warn("Unused var\n $LK,\"FL:%s,%d\"$ '%s' in '%s'\n", (I64)lf->full_name, lf->line_num,
                     (I64)m->str, (I64)f->str);
  }
}

static void prs_fun_body(Prs *fp, CHashFun *f) {
  CCmpCtrl *cc = fp->cc;
  cc->htc.local_var_lst = f;
  cc->htc.fun = f;
  if ((Bt(&f->flags, Ff_RET1) || Bt(&f->flags, Ff_ARGPOP)) && !Bt(&f->flags, Ff_NOARGPOP))
    fp->ret_pop = f->arg_cnt * 8;
  if (!lint_on) adam_patch_body(cc, f->str);   /* name is freed if the function was declared before */
  cc->flags &= ~CCF_HAS_RETURN;
  if (lint_on) {
    const LintPos at = lint_name;
    const Bool empty = cc->token == ';';
    if (empty) lint_at(at, 309, "'%s' is no prototype without extern, but a function that does nothing", f->str);
    prs_stmt(fp, 0, NULL, 0);
    lint_labels(fp, asm_refs_label);
    if (!empty && lint_fun_end(fp, f, at)) regs_choose(fp);     /* it has warnings, too */
    asm_fun_fixups(fp, NULL);
    LBtr(&f->flags, Cf_EXTERN);
    return;
  }
  prs_stmt(fp, 0, NULL, 0);
  if (f->return_class->size && !(cc->flags & CCF_HAS_RETURN))
    LexWarn(cc, (U8 *)"Function should return val ");
  regs_choose(fp);
  goto_labels_check(fp);
  gen_end(fp);
  f->size &= ~7;
  I64 size;
  U8 *code = prs_code_finish(fp, &size);
  heap_code_here(code);
  Obj *o = obj_on ? code_obj : NULL;
  asm_fun_fixups(fp, code);
  if (o) {
    o->keep = TRUE;
    obj_name(o, cc, f->str);
    memcpy(o->bytes, code, size);        /* its asm blocks are complete now */
  }
  prs_trace(cc, code, size);
  renew(&f->dbg_info, dbg_info_new(fp, code, size));
  f->exe_addr = code;
  LBtr(&f->flags, Cf_EXTERN);
  if (!MODULE(cc)) imports_resolve(f->str);
}

static void prs_fun(Prs *outer, CHashClass *ret, U8 *name, I64 fsp_flags) {
  CCmpCtrl *cc = outer->cc;
  Prs fp;
  CLexFile *fun_file = cc->lex_include_stk;
  I64 min_line = fun_file->line_num;     /* PrsFun: from the parameters on */
  LintPos at;
  cc->flags &= ~CCF_NO_REG_OPT;
  if (lint_on) {
    lint_fun_begin();
    at = lint_name;
  } else
    adam_patch_decl(cc, name);       /* adam_patch.c: hardware functions TOS replaces */
  CHashFun *f = prs_fun_join(outer, ret, name, fsp_flags);
  if (lint_on) lint_name = at;
  prs_init_prs(&fp, cc, f);
  fp.fun_file = fun_file;
  fp.min_line = fp.max_line = min_line;
  KTRY {
    prs_fun_body(&fp, f);
  } KCATCH {
    prs_free_prs(&fp);
    rethrow();
  } KEND
  prs_free_prs(&fp);
  if (!lint_on) unused_vars_warn(cc, f);
  cc->htc.local_var_lst = NULL;
  cc->htc.fun = NULL;
}

static void import_check(CCmpCtrl *cc) {
  if (!MODULE(cc)) LexExcept(cc, (U8 *)"import not needed at ");
}
/* Is an extern an import?  So a module includes the kernel's headers. */
static Bool to_import(CCmpCtrl *cc) { return Bt(&cc->opts, OPTf_EXTERNS_TO_IMPORTS); }
#ifdef TOS_RT
#define module_import(f, name) 0
#endif

/* PrsGlblVarLst */
static void prs_glbl_var_lst(Prs *p, I64 saved_mode, CHashClass *saved_tmpc, I64 saved_val, I64 fsp_flags) {
  CCmpCtrl *cc = p->cc;
  while (TRUE) {
    U8 *st = NULL;
    CHashFun *fun_ptr = NULL;
    CHashExport *tmpex = NULL;
    CArrayDim dim;
    CHashClass *tmpc = prs_type(p, &saved_tmpc, &saved_mode, NULL, &st, &fun_ptr, &tmpex, &dim, fsp_flags);
    if (!st) return;
    Bool is_array = dim.next != NULL;
    I64 val = saved_val, mode = saved_mode;
    /* Many functions of TempleOS's kernel and compiler are only names here, without an address
     * (exports.c).  So an extern of one of those is the program's own, still to come. */
    if (tmpex && MODE0(mode) == PRS0_EXTERN && !MODULE(cc) && tmpex->type & HTT_EXPORT_SYS_SYM && tmpex->val) {
      val = tmpex->val;
      mode = PRS0__EXTERN | PRS1_NOT_REALLY__EXTERN;
    }
    if (cc->token == '(') {
      CHashFun *f;
      switch (MODE0(mode)) {
        case PRS0__INTERN:
          f = prs_fun_join(p, tmpc, st, fsp_flags);
          f->exe_addr = (U8 *)val;
          Bts(&f->flags, Ff_INTERNAL);
          LBtr(&f->flags, Cf_EXTERN);
          return;
        case PRS0__EXTERN:
          if (!(fsp_flags & FSF__) && (mode & 0xFF00) != PRS1_NOT_REALLY__EXTERN)
            LexExcept(cc, (U8 *)"Expecting label with underscore at ");
          f = prs_fun_join(p, tmpc, st, fsp_flags);
          if (val) {                       /* (else a call says what is missing) */
            f->exe_addr = !lint_on && native_is_c(val) ? native_thunk_fun(f, (void *)val) : (U8 *)val;
            LBtr(&f->flags, Cf_EXTERN);
            if (!MODULE(cc)) imports_resolve(f->str);
          }
          if (MODE0(saved_mode) == PRS0__EXTERN) LBts(&f->flags, Ff__EXTERN);
          return;
        case PRS0_EXTERN:
          prs_fun_join(p, tmpc, st, fsp_flags);
          return;
        case PRS0__IMPORT:
          if (!(fsp_flags & FSF__)) LexExcept(cc, (U8 *)"Expecting label with underscore at ");
          /* fall through */
        case PRS0_IMPORT:
          import_check(cc);
          f = prs_fun_join(p, tmpc, st, fsp_flags);
          f->type |= HTF_IMPORT;
          if ((val = module_import(f, MODE0(mode) == PRS0__IMPORT ? (U8 *)val : f->str))) {
            f->exe_addr = (U8 *)val;
            LBtr(&f->flags, Cf_EXTERN);
          }
          return;
        default:
          prs_fun(p, tmpc, st, fsp_flags);
          return;
      }
    }
    LintPos at;
    if (lint_on) at = lint_name;
    Bool undef = dim.total_cnt < 0;
    I64 cnt = undef ? 0 : dim.total_cnt;
    I64 j = size_mul(fun_ptr ? 8 : tmpc->size, cnt);
    CHashGlblVar *g = (CHashGlblVar *)CAlloc(sizeof(CHashGlblVar), CODE_TASK), *own = NULL;
    Bool has_alias = FALSE;
    const Bool data_heap = !obj_on && Bt(&cc->opts, OPTf_GLBLS_ON_DATA_HEAP);      /* (tos build places them itself) */
    switch (MODE0(mode)) {
      case PRS0__EXTERN:
        g->data_addr = (U8 *)val;
        g->type = HTT_GLBL_VAR;
        g->flags |= GVF_ALIAS;
        break;
      case PRS0__IMPORT:
      case PRS0_IMPORT:
        import_check(cc);
        g->data_addr = (U8 *)module_import(NULL, MODE0(mode) == PRS0__IMPORT ? (U8 *)val : st);
        g->type = HTT_GLBL_VAR | HTF_IMPORT;
        g->flags |= GVF_IMPORT;
        break;
      case PRS0_EXTERN:
        g->type = HTT_GLBL_VAR | HTF_UNRESOLVED;
        break;
      default:
#ifdef TOS_RT                   /* RegExe(): the program's own variable, which was in the registry when it was made */
        own = (CHashGlblVar *)HashSingleTableFind(st, cc->htc.glbl_hash_table, HTT_GLBL_VAR, 1);
        if (own && (mem_addr((U64)own) || fwdc(own->var_class) != fwdc(tmpc) || (!undef && own->size != j))) own = NULL;
#endif
        g->data_addr = own ? own->data_addr : var_data_new(cc, j ? j : 1, data_heap);
        if (own) g->flags |= GVF_ALIAS;
        else if (data_heap) g->flags |= GVF_DATA_HEAP;
        g->type = HTT_GLBL_VAR;
        if (tmpex && tmpex->type & HTT_GLBL_VAR && tmpex->type & HTF_UNRESOLVED &&
            MHeapCtrl(tmpex) == MHeapCtrl(g))    /* an extern of this task's */
          has_alias = TRUE;
        break;
    }
    g->dim.next = dim.next;
    if (fsp_flags & FSF_PUBLIC) g->type |= HTF_PUBLIC;
    g->var_class = tmpc;
    g->str = st;
    g->size = j;
    g->dim.total_cnt = cnt;
    g->use_cnt = 0;
    hash_src_file_set(cc, (CHashSrcSym *)g, cc->last_U16 == '\n' ? -1 : 0);
    if (MODE0(mode) == PRS0_EXTERN) g->flags |= GVF_EXTERN;
    if (fun_ptr) {
      g->fun_ptr = fun_ptr;
      g->flags |= GVF_FUN;
    }
    if (is_array) g->flags |= GVF_ARRAY;
    HashAdd((CHash *)g, cc->htc.glbl_hash_table);
    if (cc->token == '=') {
      Lex(cc);
      CArrayDim hdr = dim;
      hdr.total_cnt = undef ? -1 : cnt;
      I64 size;
      IBuf *b = prs_init_data(p, fun_ptr ? ht_ptr_u8 : tmpc, &hdr, &size);
      if (own && undef && size == own->size) {
        g->size = size;
        g->dim.total_cnt = hdr.total_cnt;
      } else if (undef || size > j) {
        void *old = MODE0(mode) == PRS0_NULL && !own && !lint_on ? g->data_addr : NULL;
        g->data_addr = var_data_new(cc, size ? size : 1, data_heap);
        Free(old);
        g->size = size;
        g->dim.total_cnt = hdr.total_cnt;
      }
      init_done(p, b, g->data_addr, size);
    }
    if (obj_on) obj_name(obj_at((I64)g->data_addr), cc, g->str);
    if (!MODULE(cc) && !(g->flags & GVF_EXTERN)) imports_resolve(g->str);
    if (has_alias) {
      CHashGlblVar *old = (CHashGlblVar *)tmpex;
      if (old->use_cnt < 2 && lint_on)
        lint_at(at, 315, "Nothing used the extern of '%s'", old->str);
      else if (old->use_cnt < 2) {
        cmp_print_warn("Unused extern '%s'\n", (I64)old->str, 0, 0, 0);
        cc->warning_cnt++;
      }
      old->flags |= GVF_ALIAS;
      old->data_addr = g->data_addr;
    }
    if (cc->token == ',')
      Lex(cc);
    else {
      if (cc->token != ';') {
        if (!lint_on) LexExcept(cc, (U8 *)"Missing ';' at");
        lint_no_semicolon(cc);
        return;
      }
      Lex(cc);
      return;
    }
  }
}

/* ------------------------------------------------------------ statements */

/* ( condition ) */
static Node *prs_cond(Prs *p) {
  if (lint_on) return lint_condition(p, '(', ')');
  CCmpCtrl *cc = p->cc;
  if (cc->token != '(') LexExcept(cc, (U8 *)"Expecting '(' at ");
  Lex(cc);
  Node *c = prs_expr(p);
  if (cc->token != ')') LexExcept(cc, (U8 *)"Missing ')' at ");
  Lex(cc);
  return c;
}

static void prs_if(Prs *p, I64 try_cnt, Label *lb_break) {
  CCmpCtrl *cc = p->cc;
  Node *c = prs_cond(p);
  Label *lb = label_new(p);
  gen_jz(p, c, lb);
  prs_stmt(p, try_cnt, lb_break, CMPF_PRS_SEMICOLON);
  if (PrsKeyWord(cc) == KW_ELSE) {
    Lex(cc);
    Label *lb1 = label_new(p);
    gen_jmp(p, lb1);
    label_here(p, lb);
    prs_stmt(p, try_cnt, lb_break, CMPF_PRS_SEMICOLON);
    label_here(p, lb1);
  } else
    label_here(p, lb);
}

static void prs_while(Prs *p, I64 try_cnt) {
  Label *lb = label_new(p), *lb_done = label_new(p);
  label_here(p, lb);
  Node *c = prs_cond(p);
  gen_jz(p, c, lb_done);
  prs_stmt(p, try_cnt, lb_done, CMPF_PRS_SEMICOLON);
  gen_jmp(p, lb);
  label_here(p, lb_done);
}

static void prs_do_while(Prs *p, I64 try_cnt) {
  CCmpCtrl *cc = p->cc;
  const LintPos at = lint_word;
  Label *lb = label_new(p), *lb_done = label_new(p);
  label_here(p, lb);
  prs_stmt(p, try_cnt, lb_done, CMPF_PRS_SEMICOLON);
  if (PrsKeyWord(cc) != KW_WHILE) {
    if (!lint_on) LexExcept(cc, (U8 *)"Missing 'while' at");
    lint_at(at, 416, "This do has no while (condition); at its end");
    return;
  }
  Lex(cc);
  Node *c = prs_cond(p);
  gen_jnz(p, c, lb);
  label_here(p, lb_done);
  if (cc->token != ';') {
    if (!lint_on) LexExcept(cc, (U8 *)"Missing ';' at");
    lint_no_semicolon(cc);
  } else
    Lex(cc);
}

static void prs_for(Prs *p, I64 try_cnt) {
  CCmpCtrl *cc = p->cc;
  if (cc->token != '(') LexExcept(cc, (U8 *)"Expecting '(' at ");
  Lex(cc);
  prs_stmt(p, try_cnt, NULL, CMPF_PRS_SEMICOLON);
  Label *lb = label_new(p), *lb_done = label_new(p);
  label_here(p, lb);
  Node *c = lint_on ? lint_for_condition(p) : prs_expr(p);
  gen_jz(p, c, lb_done);
  if (cc->token != ';' && !lint_on) LexExcept(cc, (U8 *)"Missing ';' at");
  if (cc->token == ';') Lex(cc);
  /* What follows is any statement, and comes after the body. */
  struct Step *s = p->last_step;
  if (cc->token != ')') prs_stmt(p, try_cnt, NULL, 0);
  s = gen_cut(p, s);
  if (lint_on) lint_close(cc, ')');
  if (cc->token != ')' && !lint_on) LexExcept(cc, (U8 *)"Missing ')' at ");
  if (cc->token == ')') Lex(cc);
  prs_stmt(p, try_cnt, lb_done, CMPF_PRS_SEMICOLON);
  gen_paste(p, s);
  gen_jmp(p, lb);
  label_here(p, lb_done);
}

typedef struct SwCase { struct SwCase *next; Label *label; I64 val; LintPos at[]; } SwCase;       /* at: for tos lint only */

static SwCase *sw_case(Prs *p, SwCase *next, Label *label, I64 val, LintPos at) {
  SwCase *c = palloc(p, sizeof(SwCase) + (lint_on ? sizeof(LintPos) : 0));
  c->next = next;
  c->label = label;
  c->val = val;
  if (lint_on) c->at[0] = at;
  return c;
}

/* The : behind a case, default, start or end. */
static void sw_colon(CCmpCtrl *cc) {
  if (cc->token == ':')
    Lex(cc);
  else
    SOFT(cc, 412, "Expecting ':' at ");
}

static void prs_switch(Prs *p, I64 try_cnt) {
  CCmpCtrl *cc = p->cc;
  Bool nobound, dft_found = FALSE;
  I64 k_start = I64_MIN, k_end, lo = I64_MAX, hi = I64_MIN;
  SwCase *header = NULL;
  SubSw head, *ss;
  Label *lb_dft, *lb_fwd_case, *lb_entry;
  const LintPos sw_at = lint_word;
  LintPos at;
  Bool unknown = FALSE;           /* tos lint: not all cases are known */
  Bool k_unknown = FALSE;         /* and the last one isn't */
  if (cc->token == '(')
    nobound = FALSE;
  else if (cc->token == '[')
    nobound = TRUE;
  else
    ERR(cc, 412, "Expecting '(' or '[' at ");
  if (!lint_on) Lex(cc);
  head.next = head.last = &head;
  head.lb_break = label_new(p);
  head.lb_start = NULL;
  lb_dft = label_new(p);
  Node *sel = conv_to(p, lint_on ? lint_condition(p, nobound ? '[' : '(', nobound ? ']' : ')') : prs_expr(p), ht_i64);
  if (!lint_on) {
    if (nobound) {
      if (cc->token != ']') LexExcept(cc, (U8 *)"Missing ']' at ");
    } else if (cc->token != ')')
      LexExcept(cc, (U8 *)"Missing ')' at ");
    Lex(cc);
  }
  if (cc->token != '{') ERR(cc, 412, "Expecting '{' at ");
  Lex(cc);
  Switch *sw = gen_switch(p, sel);
  while (TRUE) {
    while (cc->token && cc->token != '}') {
    sw_cont:
      switch (PrsKeyWord(cc)) {
        case KW_END:
          goto sw_sub_end;
        case KW_START: {
          Lex(cc);
          sw_colon(cc);
          ss = palloc(p, sizeof(SubSw));
          ss->next = &head;
          ss->last = head.last;
          head.last->next = ss;
          head.last = ss;
          ss->lb_break = label_new(p);
          lb_fwd_case = label_new(p);
          gen_jmp(p, lb_fwd_case);
          ss->lb_start = label_new(p);
          label_here(p, ss->lb_start);
          const I64 start_cnt = p->step_cnt;
          while (cc->token && cc->token != '}') {
            switch (PrsKeyWord(cc)) {
              case KW_END:
                label_here(p, lb_fwd_case);
                goto sw_sub_end;
              case KW_START:
              case KW_CASE:
              case KW_DFT:
                if (p->step_cnt == start_cnt) {
                  ss->lb_start = NULL;
                  label_here(p, lb_fwd_case);
                } else {
                  gen_ret(p);
                  label_here(p, lb_fwd_case);
                  gen_call_label(p, ss->lb_start);
                }
                goto sw_cont;
              default:
                prs_stmt(p, try_cnt, NULL, CMPF_PRS_SEMICOLON);
            }
          }
          label_here(p, lb_fwd_case);
          break;
        }
        case KW_CASE:
          if (lint_on) at = lint_pos;
          lb_fwd_case = NULL;
          if (head.next != &head) {
            lb_fwd_case = label_new(p);
            gen_jmp(p, lb_fwd_case);
          }
          Lex(cc);
          lb_entry = label_new(p);
          label_here(p, lb_entry);
          if (head.next != &head) {
            for (ss = head.next; ss != &head; ss = ss->next)
              if (ss->lb_start) gen_call_label(p, ss->lb_start);
            label_here(p, lb_fwd_case);
          }
          if (cc->token == ':')
            k_start = k_start == I64_MIN ? 0 : k_start + 1;
          else {
            k_start = LexExpressionI64(cc);
            k_unknown = lint_on && lint_unknown;
          }
          if (k_unknown) {
            unknown = TRUE;
            if (cc->token == TK_ELLIPSIS) {
              Lex(cc);
              k_start = LexExpressionI64(cc);
              k_unknown = lint_unknown;
            }
            sw_colon(cc);
            break;
          }
          if (k_start < lo) lo = k_start;
          if (k_start > hi) hi = k_start;
          if (cc->token == ':') {
            Lex(cc);
            header = sw_case(p, header, lb_entry, k_start, at);
          } else if (cc->token == TK_ELLIPSIS) {
            Lex(cc);
            k_end = LexExpressionI64(cc);
            sw_colon(cc);
            if (lint_on && lint_unknown) {
              unknown = k_unknown = TRUE;
              break;
            }
            if (k_end < lo) lo = k_end;
            if (k_end > hi) hi = k_end;
            if (k_start > k_end) {
              if (lint_on) lint_at(at, 426, "The range %ld...%ld is backwards", (long)k_start, (long)k_end);
              I64 t = k_start;
              k_start = k_end;
              k_end = t;
            }
            if ((U64)k_end - (U64)k_start > 0xFFFF) {
              if (!lint_on) LexExcept(cc, (U8 *)"switch range error at ");
              lint_at(at, 414, "This range has more than 65535 values");
              unknown = TRUE;
              break;
            }
            for (I64 i = 0; i <= k_end - k_start; i++) header = sw_case(p, header, lb_entry, k_start + i, at);
            k_start = k_end;
          } else
            sw_colon(cc);
          break;
        case KW_DFT:
          lb_fwd_case = NULL;
          if (head.next != &head) {
            lb_fwd_case = label_new(p);
            gen_jmp(p, lb_fwd_case);
          }
          Lex(cc);
          label_here(p, lb_dft);
          sw_colon(cc);
          if (head.next != &head) {
            for (ss = head.next; ss != &head; ss = ss->next)
              if (ss->lb_start) gen_call_label(p, ss->lb_start);
            label_here(p, lb_fwd_case);
          }
          dft_found = TRUE;
          break;
        default:
          prs_stmt(p, try_cnt, head.last->lb_break, CMPF_PRS_SEMICOLON);
      }
    }
  sw_sub_end:
    ss = head.last;
    label_here(p, ss->lb_break);
    if (ss == &head) {
      if (cc->token != '}') ERR(cc, cc->token ? 412 : 425, "Missing '}' at ");
      Lex(cc);
      break;
    }
    ss->last->next = ss->next;
    ss->next->last = ss->last;
    if (PrsKeyWord(cc) != KW_END) {
      SOFT(cc, 412, "Missing 'end' at ");
      continue;
    }
    Lex(cc);
    sw_colon(cc);
  }
  if (!dft_found) label_here(p, lb_dft);
  if (0 < lo && lo <= 16) lo = 0;
  I64 range = hi - lo + 1;
  if (lo > hi || !(0 < range && range <= 0xFFFF)) {
    if (!lint_on) LexExcept(cc, (U8 *)"switch range error at ");
    if (lo > hi && !unknown) lint_at(sw_at, 414, "This switch has no case");
    else if (lo <= hi && !unknown) lint_at(sw_at, 414, "The cases of this switch go from %ld to %ld, which is too far for its table", (long)lo, (long)hi);
    return;
  }
  Label **table = palloc(p, range * sizeof(Label *));
  if (lint_on) {                   /* the first case of a value is the last one in the list */
    SwCase *back = NULL;
    while (header) {
      SwCase *c = header;
      header = c->next;
      c->next = back;
      back = c;
    }
    header = back;
  }
  for (SwCase *c = header; c; c = c->next) {
    if (table[c->val - lo]) {
      if (!lint_on) LexExcept(cc, (U8 *)"Duplicate case at ");
      lint_at(c->at[0], 413, "The switch has a case %ld already", (long)c->val);
    }
    table[c->val - lo] = c->label;
  }
  sw->lo = lo;
  sw->range = range;
  sw->table = table;
  sw->dft = lb_dft;
  sw->nobound = nobound;
}

#ifdef TOS_RT                   /* in TOS, hc_init() does it */
RT_INIT(41, prs_stmt) { rt_untry_thunk = native_thunk_raw((void *)SysUntry, 0, "", 'v', 0); }
#endif

static void prs_try(Prs *p, I64 try_cnt) {
  CCmpCtrl *cc = p->cc;
  const LintPos at = lint_word;
  Label *lb_catch = label_new(p), *lb_done = label_new(p), *lb_untry = label_new(p);
  p->has_try = TRUE;
  cc->flags |= CCF_NO_REG_OPT;
  gen_push_label_addr(p, lb_untry);
  gen_push_label_addr(p, lb_catch);
  gen_call_abs(p, (void *)hc_SysTry);
  if (lint_on) lint_block_begin(p, FALSE);
  prs_stmt(p, try_cnt + 1, NULL, CMPF_PRS_SEMICOLON);
  if (lint_on) lint_block_end(FALSE);
  label_here(p, lb_untry);
  gen_call_abs(p, rt_untry_thunk);
  gen_jmp(p, lb_done);
  if (PrsKeyWord(cc) != KW_CATCH) {
    if (!lint_on) LexExcept(cc, (U8 *)"Missing 'catch' at");
    lint_at(at, 417, "This try has no catch");
    return;
  }
  Lex(cc);
  label_here(p, lb_catch);
  if (lint_on) lint_block_begin(p, TRUE);
  prs_stmt(p, try_cnt + 1, NULL, CMPF_PRS_SEMICOLON);
  if (lint_on) lint_block_end(TRUE);
  gen_ret(p);
  label_here(p, lb_done);
}

/* An assembled block at the current point of a function; it is fixed up
 * when the function is linked (asm_fun_fixups). */
static void asm_emit(Prs *p, CAOT *aot) {
  AsmBlk *b = need_mem(calloc(1, sizeof(AsmBlk))), **pp = &p->asm_blks;
  b->aot = aot;
  b->lbls = p->asm_lbls;
  p->asm_lbls = NULL;
  while (*pp) pp = &(*pp)->next;     /* keep them in order */
  *pp = b;
  gen_asm(p, b);
  p->has_code = TRUE;
}

/* In tos lint there is no code: it makes the labels known. */
static void asm_fun_fixups(Prs *p, U8 *code) {
  AsmBlk *b = p->asm_blks;
  p->asm_blks = NULL;
  while (b) {
    AsmBlk *n = b->next;
    b->aot->buf = code;
    b->aot->rip = lint_on ? 0 : label_pos(b->at);
    asm_fixup(p->cc, b->aot, p);
    free(b);
    b = n;
  }
}

GotoLbl *goto_find(Prs *p, const U8 *name) {
  for (GotoLbl *g = p->gotos; g; g = g->next)
    if (!StrCmp(g->name, name)) return g;
  return NULL;
}

GotoLbl *goto_new(Prs *p, U8 *name) {
  Label *l = label_new(p);
  GotoLbl *g = need_mem(calloc(1, sizeof(GotoLbl)));
  g->name = name;
  g->l = l;
  g->next = p->gotos;
  p->gotos = g;
  return g;
}

static void prs_no_warn(Prs *p) {
  CCmpCtrl *cc = p->cc;
  while (cc->token == TK_IDENT) {
    CMemberLst *m = cc->local_var_entry;
    if (m) m->flags |= MLF_NO_UNUSED_WARN;
    if (m && lint_on) lint_no_warn(m);
    else if (!m) SOFT(cc, 319, "Expecting local var at ");
    if (Lex(cc) == ',')
      Lex(cc);
    else if (cc->token != ';')
      LexExcept(cc, (U8 *)"Expecting ',' at ");
  }
}

static void expr_stmt(Prs *p, Node *n) {
  if (lint_on && !p->fun) lint_ran(p, n);
  gen_expr(p, n);
  p->has_code = TRUE;
  p->last_expr = n;
}

/* PrsStmt.  Returns TRUE for an asm block (unused). */
Bool prs_stmt(Prs *p, I64 try_cnt, Label *lb_break, I64 cmp_flags) {
  return lint_on ? lint_stmt(p, try_cnt, lb_break, cmp_flags) : prs_stmt2(p, try_cnt, lb_break, cmp_flags);
}

Bool prs_stmt2(Prs *p, I64 try_cnt, Label *lb_break, I64 cmp_flags) {
  if (DEEP(p)) return (Bool)deeper(p, prs_stmt2, try_cnt, (I64)lb_break, cmp_flags);
  CCmpCtrl *cc = p->cc;
  I64 i, fsp_flags = 0;
  CHashExport *tmpex;
  while (TRUE) {
    while (cc->token == ',') Lex(cc);
    if (lint_on) lint_stmt_begin(p);
    if (p->fun && cc->lex_include_stk == p->fun_file) gen_line(p, cc->lex_include_stk->line_num);
    if (cc->token == '{') {
      Lex(cc);
      while (cc->token != '}' && cc->token != TK_EOF) prs_stmt(p, try_cnt, lb_break, CMPF_PRS_SEMICOLON);
      if (cc->token == TK_EOF) ERR(cc, 425, "Missing '}' at ");
      if (p->fun && cc->lex_include_stk == p->fun_file) p->max_line = cc->lex_include_stk->line_num;
      if (Lex(cc) != ',') goto sm_done;
    } else if (cc->token == ';') {
      if (cmp_flags & CMPF_PRS_SEMICOLON) Lex(cc);
      if (cc->token != ',') goto sm_done;
    } else if (cc->token == TK_IDENT) {
      if ((tmpex = (CHashExport *)cc->hash_entry)) {
        if (tmpex->type & HTT_KEYWORD) {
          i = ((CHashGeneric *)tmpex)->user_data0;
          switch (i) {
            case KW_ASM:
              if (p->fun) {
                asm_emit(p, asm_join(p, CMPF_ASM_BLK));
              } else {
                asm_fixup(cc, asm_join(p, CMPF_ASM_BLK), NULL);
                fsp_flags = FSF_ASM;
              }
              Lex(cc);   /* skip } of asm{} */
              if (cc->token != ',') goto sm_done;
              break;
            case KW_LOCK:
            case KW_TRY:
            case KW_IF:
            case KW_FOR:
            case KW_WHILE:
            case KW_DO:
            case KW_SWITCH:
              if (lint_on) lint_word = lint_pos;
              Lex(cc);
              p->has_code = TRUE;
              switch (i) {
                case KW_LOCK:
                  p->lock_cnt++;
                  prs_stmt(p, try_cnt, NULL, CMPF_PRS_SEMICOLON);
                  p->lock_cnt--;
                  break;
                case KW_TRY: prs_try(p, try_cnt); break;
                case KW_IF: prs_if(p, try_cnt, lb_break); break;
                case KW_FOR: prs_for(p, try_cnt); break;
                case KW_WHILE: prs_while(p, try_cnt); break;
                case KW_DO: prs_do_while(p, try_cnt); break;
                case KW_SWITCH: prs_switch(p, try_cnt); break;
              }
              if (i == KW_FOR || i == KW_TRY) p->last_expr = NULL;      /* something else comes last */
              if (cc->token != ',') goto sm_done;
              break;
            case KW__EXTERN:
            case KW__IMPORT:
            case KW_EXTERN:
            case KW_IMPORT:
            case KW__INTERN: {
              if (p->fun) SOFT(cc, 312, "Not allowed in fun");
              Lex(cc);
              CHashClass *t;
              switch (i) {
                case KW__EXTERN: {
                  if (to_import(cc)) goto sm_underscore_import;
                  if (cc->token != TK_IDENT || !(tmpex = (CHashExport *)cc->hash_entry) ||
                      !(tmpex->type & HTT_EXPORT_SYS_SYM)) {
                    if (!lint_on) {
                      Print((U8 *)"%s\n", cc->cur_str ? cc->cur_str : (U8 *)"");
                      LexExcept(cc, (U8 *)"Expecting system sym at ");
                    }
                    if (cc->token != TK_IDENT) lint_throw(cc, 302, "The name of an asm label is missing");
                    lint_no_label(lint_pos, cc->cur_str, "There is no asm label '%s'");
                    tmpex = NULL;
                  }
                  if (*cc->cur_str == '_') fsp_flags |= FSF__;
                  I64 v = tmpex ? tmpex->val : 0;
                  Lex(cc);
                  t = type_here(cc);
                  Lex(cc);
                  prs_glbl_var_lst(p, PRS0__EXTERN | PRS1_NULL, t, v, fsp_flags);
                  break;
                }
                case KW__IMPORT:
                sm_underscore_import: {
                  if (cc->token != TK_IDENT) ERR(cc, 302, "Expecting system sym at ");
                  if (*cc->cur_str == '_') fsp_flags |= FSF__;
                  U8 *name = cc->cur_str;
                  cc->cur_str = NULL;
                  Lex(cc);
                  t = type_here(cc);
                  Lex(cc);
                  prs_glbl_var_lst(p, PRS0__IMPORT | PRS1_NULL, t, (I64)name, fsp_flags);
                  Free(name);
                  break;
                }
                case KW_IMPORT:
                  t = type_here(cc);
                  Lex(cc);
                  prs_glbl_var_lst(p, PRS0_IMPORT | PRS1_NULL, t, 0, fsp_flags);
                  break;
                case KW_EXTERN: {
                  if (cc->token != TK_IDENT) LexExcept(cc, (U8 *)"Expecting type at ");
                  I64 k = PrsKeyWord(cc);
                  if (k == KW_CLASS || k == KW_UNION) {
                    Lex(cc);
                    prs_class(p, k, fsp_flags, TRUE);
                    fsp_flags &= FSF_ASM;
                    goto sm_semicolon;
                  }
                  t = type_here(cc);
                  Lex(cc);
                  prs_glbl_var_lst(p, (to_import(cc) ? PRS0_IMPORT : PRS0_EXTERN) | PRS1_NULL, t, 0, fsp_flags);
                  break;
                }
                case KW__INTERN: {
                  I64 v = LexExpressionI64(cc);
                  t = type_here(cc);
                  Lex(cc);
                  prs_glbl_var_lst(p, PRS0__INTERN | PRS1_NULL, t, v, fsp_flags);
                  break;
                }
              }
              if (lint_on && p->fun) goto sm_done;
              fsp_flags &= FSF_ASM;
              break;
            }
            case KW_STATIC:
              fsp_flags = FSF_STATIC | (fsp_flags & FSF_ASM);
              Lex(cc);
              break;
            case KW_INTERRUPT:
              fsp_flags = FSF_INTERRUPT | FSF_NOARGPOP | (fsp_flags & (FSG_FUN_FLAGS2 | FSF_ASM));
              Lex(cc);
              break;
            case KW_HASERRCODE:
              fsp_flags = FSF_HASERRCODE | (fsp_flags & (FSG_FUN_FLAGS2 | FSF_ASM));
              Lex(cc);
              break;
            case KW_ARGPOP:
              fsp_flags = FSF_ARGPOP | (fsp_flags & (FSG_FUN_FLAGS2 | FSF_ASM));
              Lex(cc);
              break;
            case KW_NOARGPOP:
              fsp_flags = FSF_NOARGPOP | (fsp_flags & (FSG_FUN_FLAGS2 | FSF_ASM));
              Lex(cc);
              break;
            case KW_PUBLIC:
              fsp_flags = FSF_PUBLIC | (fsp_flags & (FSG_FUN_FLAGS2 | FSF_ASM));
              Lex(cc);
              break;
            case KW_RETURN: {
              if (lint_on && lint_return(p)) goto sm_semicolon;
              if (!p->fun) LexExcept(cc, (U8 *)"Not in fun.  Can't return a val ");
              for (I64 j = 0; j < try_cnt; j++) gen_call_abs(p, rt_untry_thunk);
              Node *v = NULL;
              if (Lex(cc) != ';') {
                if (!p->fun->return_class->size) {
                  if (lint_on) lint(320, "'%s' is a U0 function, and returns a value", p->fun->str);
                  else LexWarn(cc, (U8 *)"Function should NOT return val ");
                }
                v = conv_to(p, prs_expr(p), p->fun->return_class);
                cc->flags |= CCF_HAS_RETURN;
              } else if (p->fun->return_class->size && !lint_on)
                LexWarn(cc, (U8 *)"Function should return val ");
              gen_leave(p, v);
              goto sm_semicolon;
            }
            case KW_GOTO: {
              if (Lex(cc) != TK_IDENT) ERR(cc, 302, "Expecting identifier at ");
              GotoLbl *g = goto_find(p, cc->cur_str);
              if (!g) {
                g = goto_new(p, cc->cur_str);
                cc->cur_str = NULL;
              }
              g->use_cnt++;
              if (lint_on) lint_goto(p, g);
              gen_jmp(p, g->l);
              Lex(cc);
              goto sm_semicolon;
            }
            case KW_BREAK:
              if (lint_on && !lb_break) lint(403, "There is no loop or switch here that this can leave");
              Lex(cc);
              if (lint_on && !lb_break) goto sm_semicolon;
              if (!lb_break) LexExcept(cc, (U8 *)"'break' not allowed\n");
              gen_jmp(p, lb_break);
              goto sm_semicolon;
            case KW_NO_WARN:
              Lex(cc);
              prs_no_warn(p);
              goto sm_semicolon;
            case KW_UNION:
            case KW_CLASS:
              Lex(cc);
            sm_class: {
              CHashClass *c = prs_class(p, i, fsp_flags, FALSE);
              if (!p->fun && cc->token != ';') {
                prs_glbl_var_lst(p, PRS0_NULL | PRS1_NULL, c, 0, fsp_flags);
                fsp_flags &= FSF_ASM;
                break;
              }
              fsp_flags &= FSF_ASM;
              goto sm_semicolon;
            }
            default:
              if (lint_on && lint_out_of_place(cc, i)) break;
              goto sm_not_keyword_afterall;
          }
        } else {
        sm_not_keyword_afterall:
          if (tmpex->type & (HTT_CLASS | HTT_INTERNAL_TYPE)) {
            if (p->fun) {
              if (fsp_flags & FSF_STATIC)
                prs_var_lst(p, (CHashClass *)p->fun, PRS0_NULL | PRS1_STATIC_LOCAL_VAR, 0);
              else
                prs_var_lst(p, (CHashClass *)p->fun, PRS0_NULL | PRS1_LOCAL_VAR, 0);
              if (cc->token == '}') goto sm_done;
            } else {
              Lex(cc);
              prs_glbl_var_lst(p, PRS0_NULL | PRS1_NULL, (CHashClass *)tmpex, 0, fsp_flags);
            }
            fsp_flags &= FSF_ASM;
          } else if (tmpex->type & (HTT_OPCODE | HTT_ASM_KEYWORD)) {
            if (!p->fun) ERR(cc, 499, "Use Asm Blk at ");
            asm_emit(p, asm_join(p, CMPF_ASM_BLK | CMPF_ONE_ASM_INS));
            if (cc->token != ',') goto sm_done;
          } else
            goto sm_prs_exp;
        }
      } else {     /* identifier not in a hash table: local var or goto label */
        if (cc->local_var_entry) goto sm_prs_exp;
        LintPos at;
        if (lint_on) {
          at = lint_pos;
          switch (lint_unknown_stmt(p, &tmpex)) {
            case LINT_NEXT: continue;
            case LINT_IS_TYPE: goto sm_not_keyword_afterall;
            case LINT_IS_CLASS:
              i = KW_CLASS;
              goto sm_class;
            case LINT_IS_DONE: goto sm_semicolon;
            case LINT_IS_EXP: goto sm_prs_exp;
          }
        }
        if (!p->fun) {
          if (Lex(cc) == ':') LexExcept(cc, (U8 *)"No global labels at ");
          LexExcept(cc, (U8 *)"Undefined identifier at ");
        }
        GotoLbl *g = goto_find(p, cc->cur_str);
        if (!g) {
          g = goto_new(p, cc->cur_str);
          cc->cur_str = NULL;
        } else if (g->defined)
          SOFT(cc, 407, "Duplicate goto label at ");
        g->defined = TRUE;
        if (lint_on) lint_label(g, at);
        label_here(p, g->l);
        if (Lex(cc) == ':')
          Lex(cc);
        else
          LexExcept(cc, (U8 *)"Undefined identifier at ");
        if (cc->token != ',') goto sm_done;
      }
    } else if (cc->token == TK_STR || cc->token == TK_CHAR_CONST) {
      expr_stmt(p, prs_print_stmt(p));
      goto sm_semicolon;
    } else if (cc->token != TK_EOF) {
    sm_prs_exp:
      expr_stmt(p, prs_expr2(p, NULL, TRUE));
    sm_semicolon:
      if (cmp_flags & CMPF_PRS_SEMICOLON) {
        if (cc->token == ';')
          Lex(cc);
        else if (cc->token != ',') {
          if (!lint_on) LexExcept(cc, (U8 *)"Missing ';' at");
          lint_no_semicolon(cc);
        }
      }
      if (cc->token != ',') goto sm_done;
    } else
      goto sm_done;
  }
sm_done:
  return (fsp_flags & FSF_ASM) != 0;
}
