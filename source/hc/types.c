/* types.c --- HolyC types as TempleOS CHashClass entries.
 *
 * Every class is allocated as PTR_STARS_NUM+1 consecutive entries; entry
 * n is the class with n '*'s (Compiler/PrsLib.HC PrsClassNew).  Function
 * types are CHashFun arrays the same way.
 */
#include "hc.h"
#include "prs_int.h"

CHashClass *ht_types[RT_RTS_NUM];
CHashClass *ht_u0, *ht_i64, *ht_u64, *ht_f64, *ht_u8, *ht_i8, *ht_bool,
    *ht_i16, *ht_u16, *ht_i32, *ht_u32;

CHashClass *cls_new(void) {
  CHashClass *res = (CHashClass *)CAlloc(sizeof(CHashClass) * (PTR_STARS_NUM + 1), CODE_TASK);
  for (int i = 0; i <= PTR_STARS_NUM; i++) {
    res[i].type = HTT_CLASS;
    res[i].raw_type = RT_PTR;
    res[i].size = 8;
    res[i].ptr_stars_cnt = i;
  }
  res->last_in_member_lst = (CMemberLst *)&res->member_lst_and_root;
  res->size = 0;
  return res;
}

CHashFun *fun_new(void) {
  CHashFun *res = (CHashFun *)CAlloc(sizeof(CHashFun) * (PTR_STARS_NUM + 1), CODE_TASK);   /* code reads exe_addr from here */
  for (int i = 0; i <= PTR_STARS_NUM; i++) {
    res[i].type = HTT_FUN;
    res[i].raw_type = RT_PTR;
    res[i].size = 8;
    res[i].ptr_stars_cnt = i;
  }
  res->last_in_member_lst = (CMemberLst *)&res->member_lst_and_root;
  res->size = 0;
  return res;
}

CHashClass *cls_ptr(CHashClass *c) {
  if (c->ptr_stars_cnt >= PTR_STARS_NUM) return c;   /* caller reports */
  if (cls_is_fun(c)) return (CHashClass *)((CHashFun *)c + 1);
  return c + 1;
}

CHashClass *cls_deref(CHashClass *c) {
  if (!c->ptr_stars_cnt) return c;
  if (cls_is_fun(c)) return (CHashClass *)((CHashFun *)c - 1);
  return c - 1;
}

CHashClass *cls_base(CHashClass *c) {
  I64 n = c->ptr_stars_cnt;
  if (cls_is_fun(c)) return (CHashClass *)((CHashFun *)c - n);
  return c - n;
}

CHashClass *OptClassFwd(CHashClass *c) {
  CHashClass *c1;
  while ((c1 = c->fwd_class)) c = c1;
  return c;
}

I64 cls_raw(CHashClass *c) {
  if (c->ptr_stars_cnt) return RT_PTR;
  c = OptClassFwd(c);
  if (c->ptr_stars_cnt) return RT_PTR;
  return c->raw_type;
}

Bool cls_is_f64(CHashClass *c) { return !c->ptr_stars_cnt && cls_raw(c) == RT_F64 && OptClassFwd(c)->type & HTT_INTERNAL_TYPE; }

Bool cls_is_int(CHashClass *c) {
  if (c->ptr_stars_cnt) return FALSE;
  CHashClass *f = OptClassFwd(c);
  if (!(f->type & HTT_INTERNAL_TYPE) || f->ptr_stars_cnt) return FALSE;
  I64 r = f->raw_type;
  return r >= RT_I8 && r <= RT_U64;
}

Bool cls_is_unsigned(CHashClass *c) {
  I64 r = cls_raw(c);
  return r == RT_U8 || r == RT_U16 || r == RT_U32 || r == RT_U64;
}

I64 cls_size(CHashClass *c) {
  if (c->ptr_stars_cnt) return 8;
  return c->size;
}

/* TempleOS goes by the raw type, not by the size: a class or union without a
 * base type is an I64, whatever is in it. */
I64 cls_val_size(CHashClass *c) {
  switch (cls_raw(c)) {
    case RT_I8: case RT_U8: return 1;
    case RT_I16: case RT_U16: return 2;
    case RT_I32: case RT_U32: return 4;
    default: return 8;
  }
}

CMemberLst *member_new(void) {
  CMemberLst *m = (CMemberLst *)CAlloc(sizeof(CMemberLst), NULL);
  m->reg = REG_UNDEF;     /* 0 would mean RAX */
  return m;
}

static CMemberLst *MemberClassBaseFind(CHashClass *needle, CHashClass *hay) {
  CMemberLst *m = hay->member_class_base_root;
  while (m) {
    if (needle == m->member_class_base) return m;
    if (needle < m->member_class_base)
      m = m->left_class_base;
    else
      m = m->right_class_base;
  }
  return NULL;
}

/* MemberAdd (Compiler/LexLib.HC) */
void member_add(CCmpCtrl *cc, CMemberLst *m, CHashClass *c, I64 mode) {
  U8 *st = m->str;
  CMemberLst **pm, *m2;
  if (MemberFind(st, c) && StrCmp(st, (U8 *)"pad") && StrCmp(st, (U8 *)"reserved") &&
      StrCmp(st, (U8 *)"_anon_")) {
    if (lint_on) {
      lint_at(lint_name, 307, c->type & HTT_FUN ? "The function has a '%s' already" : "The class has a '%s' already", st);
      return;
    }
    LexExcept(cc, (U8 *)"Duplicate member at ");
  }
  pm = &c->member_lst_and_root;
  while ((m2 = *pm)) {
    if (StrCmp(m2->str, st) <= 0)
      pm = &m2->left;
    else
      pm = &m2->right;
  }
  *pm = m;
  if (mode == PRS1B_LOCAL_VAR) {
    m->member_class_base = cls_base(m->member_class);
    pm = &c->member_class_base_root;
    if (Bt(&cc->opts, OPTf_WARN_DUP_TYPES) && MemberClassBaseFind(m->member_class_base, c)) {
      if (lint_on) lint_at(lint_name, 314, "Another variable of this type: they can share one");
      else LexWarn(cc, (U8 *)"Duplicate type at ");
    }
    while ((m2 = *pm)) {
      if (m->member_class_base < m2->member_class_base)
        pm = &m2->left_class_base;
      else if (m->member_class_base > m2->member_class_base)
        pm = &m2->right_class_base;
      else {
        pm = NULL;
        break;
      }
    }
    if (pm) *pm = m;
  } else
    m->member_class_base = NULL;
  m->left = m->right = m->left_class_base = m->right_class_base = NULL;
  m2 = c->last_in_member_lst;
  m2->next = m;
  c->last_in_member_lst = m;
}

/* AsmInit (Compiler/AsmInit.HC): only the base entry of an internal
 * type is HTT_INTERNAL_TYPE; its pointer entries stay HTT_CLASS/RT_PTR.
 * internal_types[] keeps the last entry registered for each RT_ code,
 * so RT_I8 is Bool and RT_I64 (= RT_PTR) is I64i. */
void types_init(CHashTable *root) {
  static const struct { const char *n; I64 rt, size; } t[] = {
      {"I0i", RT_I0, 0},   {"I0", RT_I0, 0},   {"U0i", RT_U0, 0},   {"U0", RT_U0, 0},
      {"I8i", RT_I8, 1},   {"I8", RT_I8, 1},   {"Bool", RT_I8, 1},  {"U8i", RT_U8, 1},
      {"U8", RT_U8, 1},    {"I16i", RT_I16, 2}, {"U16i", RT_U16, 2}, {"I32i", RT_I32, 4},
      {"U32i", RT_U32, 4}, {"I64i", RT_I64, 8}, {"U64i", RT_U64, 8}, {"F64i", RT_F64, 8},
      {"F64", RT_F64, 8},
  };
  for (size_t i = 0; i < ARRAY_LEN(t); i++) {
    CHashClass *c = cls_new();
    c->type = HTT_INTERNAL_TYPE;
    c->raw_type = t[i].rt;
    Bts(&c->flags, Cf_INTERNAL_TYPE);
    c->size = t[i].size;
    c->str = StrNew((U8 *)t[i].n, NULL);
    HashAdd((CHash *)c, root);
    ht_types[t[i].rt] = c;
    if (!strcmp(t[i].n, "I8")) ht_i8 = c;
  }
  ht_u0 = ht_types[RT_U0];
  ht_u8 = ht_types[RT_U8];
  ht_bool = ht_types[RT_I8];
  ht_i16 = ht_types[RT_I16];
  ht_u16 = ht_types[RT_U16];
  ht_i32 = ht_types[RT_I32];
  ht_u32 = ht_types[RT_U32];
  ht_i64 = ht_types[RT_I64];
  ht_u64 = ht_types[RT_U64];
  ht_f64 = ht_types[RT_F64];
}
