/* exe.c --- running HolyC: the JIT execute loop (Kernel/KTask.HC
 * ExeCmdLine, Compiler/CMain.HC Exe*), #exe{} blocks, and the glue that
 * lets HolyC call kernel functions written in C.
 */
#include "prs_int.h"
#include <math.h>

CHashTable *sys_hash_root;

/* ------------------------------------------------------------ C function registry */

static U64 *nat_set;
static I64 nat_cap, nat_cnt;

static void nat_add(U64 a) {
  if ((nat_cnt + 1) * 2 > nat_cap) {
    I64 oc = nat_cap;
    U64 *os = nat_set;
    nat_set = need_mem(calloc(oc ? oc * 2 : 1024, sizeof(U64)));
    nat_cap = oc ? oc * 2 : 1024;
    nat_cnt = 0;
    for (I64 i = 0; i < oc; i++)
      if (os[i]) nat_add(os[i]);
    free(os);
  }
  U64 h = (a * 0x9E3779B97F4A7C15ULL) >> 20;
  for (I64 i = 0;; i++) {
    U64 *s = &nat_set[(h + i) & (nat_cap - 1)];
    if (*s == a) return;
    if (!*s) {
      *s = a;
      nat_cnt++;
      return;
    }
  }
}

Bool native_is_c(I64 addr) {
  if (!nat_cap || !addr) return FALSE;
  U64 h = ((U64)addr * 0x9E3779B97F4A7C15ULL) >> 20;
  for (I64 i = 0;; i++) {
    U64 s = nat_set[(h + i) & (nat_cap - 1)];
    if (s == (U64)addr) return TRUE;
    if (!s) return FALSE;
  }
}

/* Make a C function or variable visible to HolyC as a kernel symbol.
 * A HolyC `extern` declaration of the same name binds to it. */
void native_export(const char *name, void *addr, Bool is_c_fun) {
  CHashExport *e = (CHashExport *)CAlloc(sizeof(CHashExport), adam_task);
  e->str = StrNew((const U8 *)name, adam_task);
  e->type = HTT_EXPORT_SYS_SYM | HTF_IMM;
  e->val = (I64)addr;
  HashAdd((CHash *)e, sys_hash_root);
  if (is_c_fun) nat_add((U64)addr);
}

/* ------------------------------------------------------------ thunks
 *
 * A thunk is entered with the HolyC convention (args on the stack, the
 * first at [RBP+16]) and calls a System V C function.  It keeps RSI,
 * RDI, R10 and R11, which HolyC callers expect to survive. */

typedef struct TB { U8 b[512]; I64 n; } TB;
static void tb(TB *t, int cnt, ...) {
  va_list ap;
  va_start(ap, cnt);
  while (cnt--) t->b[t->n++] = (U8)va_arg(ap, int);
  va_end(ap);
}
static void tb32(TB *t, U32 v) { memcpy(t->b + t->n, &v, 4); t->n += 4; }
static void tb64(TB *t, U64 v) { memcpy(t->b + t->n, &v, 8); t->n += 8; }

/* mov reg,[rbp+disp32] / lea reg,[rbp+disp32] for reg 0..15 */
static void tb_rbp(TB *t, U8 opc, int reg, I32 disp) {
  tb(t, 3, 0x48 | ((reg & 8) ? 4 : 0), opc, 0x85 | ((reg & 7) << 3));
  tb32(t, (U32)disp);
}

/* Every thunk, by address, with the C function it calls and, when the C
 * function's name is not TempleOS's, the TempleOS name: FunSegFind()
 * names a thunk after its function, as TempleOS names its kernel's. */
typedef struct ThunkEnt { U8 *start; I64 size; void *fn; const char *name; } ThunkEnt;
static ThunkEnt *thunks;
static I64 nthunks, capthunks;
static U8 thunks_lock;

static void thunk_reg(U8 *start, I64 size, void *fn) {
  spin_lock_bit(&thunks_lock, 0);
  if (nthunks == capthunks) {
    const I64 cap = capthunks ? capthunks * 2 : 512;
    ThunkEnt *t = realloc(thunks, cap * sizeof(ThunkEnt));
    if (!t) {
      spin_unlock_bit(&thunks_lock, 0);
      throw_(CH8("OutMem"));
    }
    thunks = t;
    capthunks = cap;
  }
  I64 i = nthunks++;
  for (; i > 0 && thunks[i - 1].start > start; i--) thunks[i] = thunks[i - 1];
  thunks[i] = (ThunkEnt){start, size, fn, NULL};
  spin_unlock_bit(&thunks_lock, 0);
}

static ThunkEnt *thunk_ent(U8 *addr) {          /* under thunks_lock */
  I64 lo = 0, hi = nthunks - 1;
  while (lo <= hi) {
    I64 mid = (lo + hi) >> 1;
    if (addr < thunks[mid].start)
      hi = mid - 1;
    else if (addr >= thunks[mid].start + thunks[mid].size)
      lo = mid + 1;
    else
      return &thunks[mid];
  }
  return NULL;
}

static void thunk_name(U8 *thunk, const char *name) {
  spin_lock_bit(&thunks_lock, 0);
  ThunkEnt *e = thunk_ent(thunk);
  if (e) e->name = name;
  spin_unlock_bit(&thunks_lock, 0);
}

/* The C function of the thunk addr is in, or NULL; its TempleOS name, if
 * it has one the C name does not give. */
void *thunk_fn(U8 *addr, U8 **_start, const char **_name) {
  void *res = NULL;
  spin_lock_bit(&thunks_lock, 0);
  ThunkEnt *e = thunk_ent(addr);
  if (e) {
    res = e->fn;
    if (_start) *_start = e->start;
    if (_name) *_name = e->name;
  }
  spin_unlock_bit(&thunks_lock, 0);
  return res;
}

/* A thunk that there is for this C function, or NULL. */
U8 *thunk_of(void *fn) {
  U8 *res = NULL;
  spin_lock_bit(&thunks_lock, 0);
  for (I64 i = 0; i < nthunks && !res; i++)
    if (thunks[i].fn == fn) res = thunks[i].start;
  spin_unlock_bit(&thunks_lock, 0);
  return res;
}

/* argtypes: 'i' integer/pointer, 'f' F64, 'a' address of that slot
 * (HolyC argv).  rettype: 'i' (I64, pointer), 'f' (F64), 'v' (none), or
 * a narrow integer the thunk widens, since HolyC callers use all of RAX
 * and C leaves the upper bits undefined: 'B' U8/Bool, 'b' I8, 'W' U16,
 * 'w' I16, 'D' U32, 'd' I32. */
U8 *native_thunk_raw(void *fn, I64 nargs, const char *argtypes, char rettype, I64 pop_bytes) {
  static const int iregs[6] = {7, 6, 2, 1, 8, 9};    /* rdi rsi rdx rcx r8 r9 */
  TB t = {.n = 0};
  I64 ni = 0, nf = 0, nstack = 0;
  I64 where[64];        /* >=0 register index, <0 stack position -1-k */
  const Bool r9 = fn == (void *)SysUntry;            /* R9 stays as it is: see hc_SysTry in arch.S */
  if (nargs > 64) Panic("native_thunk_raw: too many args");
  for (I64 i = 0; i < nargs; i++) {
    if (argtypes[i] == 'f')
      where[i] = nf < 8 ? 100 + nf++ : -1 - nstack++;
    else
      where[i] = ni < 6 ? ni++ : -1 - nstack++;
  }
  tb(&t, 1, 0x55);                      /* push rbp */
  tb(&t, 3, 0x48, 0x89, 0xE5);          /* mov rbp,rsp */
  tb(&t, 1, 0x56);                      /* push rsi */
  tb(&t, 1, 0x57);                      /* push rdi */
  tb(&t, 2, 0x41, 0x52);                /* push r10 */
  tb(&t, 2, 0x41, 0x53);                /* push r11 */
  if (r9) tb(&t, 2, 0x41, 0x51);        /* push r9 */
  tb(&t, 4, 0x48, 0x83, 0xE4, 0xF0);    /* and rsp,-16 */
  tb(&t, 1, 0xFC);                      /* cld: C code relies on it, TempleOS's doesn't */
  if (nstack & 1) tb(&t, 4, 0x48, 0x83, 0xEC, 0x08);
  for (I64 k = nstack - 1; k >= 0; k--)
    for (I64 i = 0; i < nargs; i++)
      if (where[i] == -1 - k) {
        if (argtypes[i] == 'a') {
          tb_rbp(&t, 0x8D, 0, (I32)(16 + 8 * i));   /* lea rax,[rbp+..] */
          tb(&t, 1, 0x50);
        } else {
          tb(&t, 2, 0xFF, 0xB5);                   /* push qword [rbp+disp32] */
          tb32(&t, (U32)(16 + 8 * i));
        }
      }
  for (I64 i = 0; i < nargs; i++) {
    I32 disp = (I32)(16 + 8 * i);
    if (where[i] >= 100) {                         /* movq xmmN,[rbp+disp] */
      int x = (int)(where[i] - 100);
      tb(&t, 4, 0xF3, 0x0F, 0x7E, 0x85 | (x << 3));
      tb32(&t, (U32)disp);
    } else if (where[i] >= 0)
      tb_rbp(&t, argtypes[i] == 'a' ? 0x8D : 0x8B, iregs[where[i]], disp);
  }
  tb(&t, 1, 0xB8);                                 /* mov eax,nf */
  tb32(&t, (U32)nf);
  tb(&t, 2, 0x49, 0xBB);                           /* mov r11,imm64 */
  I64 fn_pos = t.n;
  tb64(&t, (U64)fn);
  tb(&t, 3, 0x41, 0xFF, 0xD3);                     /* call r11 */
  switch (rettype) {
    case 'f': tb(&t, 5, 0x66, 0x48, 0x0F, 0x7E, 0xC0); break;   /* movq rax,xmm0 */
    case 'B': tb(&t, 3, 0x0F, 0xB6, 0xC0); break;               /* movzx eax,al */
    case 'b': tb(&t, 4, 0x48, 0x0F, 0xBE, 0xC0); break;         /* movsx rax,al */
    case 'W': tb(&t, 3, 0x0F, 0xB7, 0xC0); break;               /* movzx eax,ax */
    case 'w': tb(&t, 4, 0x48, 0x0F, 0xBF, 0xC0); break;         /* movsx rax,ax */
    case 'D': tb(&t, 2, 0x89, 0xC0); break;                     /* mov eax,eax */
    case 'd': tb(&t, 3, 0x48, 0x63, 0xC0); break;               /* movsxd rax,eax */
  }
  tb(&t, 4, 0x64, 0x83, 0x3C, 0x25);               /* cmp dword fs:[irq_missed],0 */
  I64 missed_pos = t.n;
  tb32(&t, (U32)((U8 *)&irq_missed - (U8 *)__builtin_thread_pointer()));
  tb(&t, 3, 0, 0x75, 0);                           /* jne late */
  I64 back = t.n;
  tb(&t, 4, 0x48, 0x8D, 0x65, r9 ? 0xD8 : 0xE0);   /* lea rsp,[rbp-32] */
  if (r9) tb(&t, 2, 0x41, 0x59);
  tb(&t, 2, 0x41, 0x5B);
  tb(&t, 2, 0x41, 0x5A);
  tb(&t, 1, 0x5F);
  tb(&t, 1, 0x5E);
  tb(&t, 1, 0x5D);
  if (pop_bytes) {
    tb(&t, 1, 0xC2);
    t.b[t.n++] = (U8)(pop_bytes & 0xFF);
    t.b[t.n++] = (U8)(pop_bytes >> 8);
  } else
    tb(&t, 1, 0xC3);
  t.b[back - 1] = (U8)(t.n - back);
  tb(&t, 1, 0xE8);                                 /* late: call tos_irq_ret: an interrupt has come in there */
  I64 ret_pos = t.n;
  tb32(&t, 0);
  tb(&t, 2, 0xEB, (int)(back - t.n - 2));          /* jmp back */
  /* Thunks outlive the task that asked for them: Adam's code heap. */
  U8 *code = MAlloc(t.n, (CTask *)adam_task->code_heap);
  const I32 to_ret = (I32)((I64)tos_irq_ret - (I64)(code + ret_pos + 4));
  memcpy(t.b + ret_pos, &to_ret, 4);
  memcpy(code, t.b, t.n);
  __builtin___clear_cache((char *)code, (char *)code + t.n);
  thunk_reg(code, t.n, fn);
  if (obj_on) {
    Obj *o = obj_new(OB_THUNK, code, t.n, t.b);
    obj_ref(o, fn_pos, RF_ABS64, FALSE, (I64)fn, 0);
    obj_ref(o, missed_pos, RF_IRQ, FALSE, 0, 0);
    obj_ref(o, ret_pos, RF_IRQ_RET, FALSE, 0, 0);
  }
  return code;
}

/* HolyC-callable address of a C function, cached.  Any C function that
 * goes into TempleOS data as a function pointer must go through this:
 * HolyC code calls such pointers with the HolyC convention, and C code
 * calls them with hc_call(). */
U8 *c2hc(void *fn, const char *argtypes, char rettype) {
  static struct { void *fn; U8 *thunk; } map[1024];         /* one for each C2HC(), at most */
  static I64 cnt;
  static U8 lock;
  U8 *t = NULL;
  for (I64 i = 0;; i++) {
    if (i == __atomic_load_n(&cnt, __ATOMIC_ACQUIRE)) {
      /* Nothing that can throw happens under the lock.  Two CPUs may make
       * one at once: each does. */
      if (!t) {
        const I64 n = (I64)strlen(argtypes);
        t = native_thunk_raw(fn, n, argtypes, rettype, n * 8);
      }
      spin_lock_bit(&lock, 0);
      const Bool last = i == cnt;
      if (last && cnt < (I64)ARRAY_LEN(map)) {
        map[cnt].fn = fn;
        map[cnt].thunk = t;
        __atomic_store_n(&cnt, cnt + 1, __ATOMIC_RELEASE);
      }
      spin_unlock_bit(&lock, 0);
      if (last) return t;
    }
    if (map[i].fn == fn) return map[i].thunk;
  }
}

/* The thunk return code for a HolyC return class. */
static char ret_code(CHashClass *c) {
  if (!c) return 'i';
  if (c->ptr_stars_cnt) return 'i';
  CHashClass *f = OptClassFwd(c);
  if (f->ptr_stars_cnt) return 'i';
  switch (f->raw_type) {
    case RT_F64: return 'f';
    case RT_U0: return 'v';
    case RT_I8: return 'b';
    case RT_U8: return 'B';
    case RT_I16: return 'w';
    case RT_U16: return 'W';
    case RT_I32: return 'd';
    case RT_U32: return 'D';
  }
  return 'i';
}

static Bool cls_is_f64_val(CHashClass *c) {
  return c && !c->ptr_stars_cnt && OptClassFwd(c)->raw_type == RT_F64 && !OptClassFwd(c)->ptr_stars_cnt;
}

/* Thunk for a C function, from the HolyC prototype in f.  Variable
 * arguments reach C as (..., I64 argc, I64 *argv). */
U8 *native_thunk_fun(CHashFun *f, void *fn) {
  char at[72];
  I64 n = 0;
  CMemberLst *m = f->member_lst_and_root;
  for (I64 i = 0; i < f->arg_cnt && m; i++, m = m->next) {
    if (n >= 62) {
      PrintErr((U8 *)"Too many args for a function of the kernel: '%s'\n", f->str);
      throw_(CH8("Compiler"));
    }
    at[n++] = cls_is_f64_val(m->member_class) && !m->dim.next ? 'f' : 'i';
  }
  Bool varargs = Bt(&f->flags, Ff_DOT_DOT_DOT);
  if (varargs) {
    at[n++] = 'i';
    at[n++] = 'a';
  }
  at[n] = 0;
  const char rt = fn == (void *)BFieldExtU32 ? 'i' : ret_code(f->return_class);    /* a field may have more than 32 bits */
  Bool pops = (Bt(&f->flags, Ff_RET1) || Bt(&f->flags, Ff_ARGPOP)) && !Bt(&f->flags, Ff_NOARGPOP);
  if (varargs) pops = FALSE;
  U8 *t = native_thunk_raw(fn, n, at, rt, pops ? f->arg_cnt * 8 : 0);
  thunk_name(t, (const char *)f->str);
  if (obj_on) obj_at((I64)t)->name = need_mem(strdup((const char *)f->str));
  return t;
}

/* ------------------------------------------------------------ runtime stubs */

static void undef_extern_c(CHashFun *f) {
  Print((U8 *)"Undefined extern function: %s\n", f && f->str ? f->str : (U8 *)"?");
  throw_(CH8("UndefExt"));
}

/* Per-function stub for an extern that has no body yet: reports the name. */
U8 *undef_stub(CHashFun *f) {
  TB t = {.n = 0};
  tb(&t, 2, 0x48, 0xBF);                 /* mov rdi,imm64 */
  tb64(&t, (U64)f);
  tb(&t, 2, 0x48, 0xB8);                 /* mov rax,imm64 */
  tb64(&t, (U64)undef_extern_c);
  tb(&t, 4, 0x48, 0x83, 0xE4, 0xF0);     /* and rsp,-16 */
  tb(&t, 2, 0xFF, 0xD0);                 /* call rax */
  tb(&t, 2, 0x0F, 0x0B);                 /* ud2 */
  U8 *code = MAlloc(t.n, CODE_TASK);
  memcpy(code, t.b, t.n);
  return code;
}

I64 port_in(I64 port, I64 size);              /* kernel/io.c */
void port_out(I64 port, I64 val, I64 size);
static I64 in8(I64 p) { return port_in(p, 1); }
static I64 in16(I64 p) { return port_in(p, 2); }
static I64 in32(I64 p) { return port_in(p, 4); }
static void out8(I64 p, I64 v) { port_out(p, v, 1); }
static void out16(I64 p, I64 v) { port_out(p, v, 2); }
static void out32(I64 p, I64 v) { port_out(p, v, 4); }
static I64 strlen_c(const U8 *s) { return s ? StrLen(s) : 0; }

/* HolyC-ABI helper for an intrinsic gen.c does not expand inline. */
U8 *intrin_helper(I64 ic) {
  static U8 *cache[256];
  if (ic < 0 || ic >= 256) return NULL;
  U8 *had = __atomic_load_n(&cache[ic], __ATOMIC_ACQUIRE);
  if (had) return had;
  U8 *r = NULL;
  const char *name = NULL;
  switch (ic) {
    case IC_STRLEN: r = native_thunk_raw((void *)strlen_c, 1, "i", 'i', 8); break;
    case IC_IN_U8: r = native_thunk_raw((void *)in8, 1, "i", 'i', 8); break;
    case IC_IN_U16: r = native_thunk_raw((void *)in16, 1, "i", 'i', 8); break;
    case IC_IN_U32: r = native_thunk_raw((void *)in32, 1, "i", 'i', 8); break;
    case IC_OUT_U8: r = native_thunk_raw((void *)out8, 2, "ii", 'v', 16); break;
    case IC_OUT_U16: r = native_thunk_raw((void *)out16, 2, "ii", 'v', 16); break;
    case IC_OUT_U32: r = native_thunk_raw((void *)out32, 2, "ii", 'v', 16); break;
  }
  switch (ic) {         /* the intrinsics' TempleOS names, for FunSegFind() */
    case IC_STRLEN: name = "StrLen"; break;
    case IC_IN_U8: name = "InU8"; break;
    case IC_IN_U16: name = "InU16"; break;
    case IC_IN_U32: name = "InU32"; break;
    case IC_OUT_U8: name = "OutU8"; break;
    case IC_OUT_U16: name = "OutU16"; break;
    case IC_OUT_U32: name = "OutU32"; break;
  }
  if (r && name) thunk_name(r, name);
  if (r && !__atomic_compare_exchange_n(&cache[ic], &had, r, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    return had;      /* another CPU made it first */
  return r;
}

I64 hc_call_code(U8 *code) { return hc_call(code, 0, NULL); }

/* ------------------------------------------------------------ compiling */

static I64 result_type(Node *n) {
  if (!n) return RT_I64;
  CHashClass *c = n->cls;
  if (c->ptr_stars_cnt || n->dim) return RT_PTR;
  c = OptClassFwd(c);
  if (c->ptr_stars_cnt) return RT_PTR;
  return c->raw_type ? c->raw_type : RT_I64;
}

__thread ExpVar last_exp_var;

static I64 address_of(Node *n) {
  while (TRUE) {
    if (n->kind == N_NUM) return n->is_addr ? n->base : 0;
    if (n->kind == N_ADDR) return n->a->kind == N_GLOBAL ? n->a->base : 0;
    if (n->kind == N_CAST) n = n->a;
    else if (n->kind != N_BIN) return 0;
    else if ((n->op == IC_ADD || n->op == IC_SUB) && n->b->kind == N_NUM && !n->b->is_addr) n = n->a;
    else if (n->op == IC_ADD && n->a->kind == N_NUM && !n->a->is_addr) n = n->b;
    else return 0;
  }
}

I64 lint_result;                   /* tos lint: the value of the last expression */

/* The code of an expression.  One that is just a number needs none, if the
 * caller has a place for it: NULL. */
static U8 *exp_code(CCmpCtrl *cc, I64 *_type, I64 *_num) {
  Prs p;
  U8 *volatile res = NULL;
  prs_init_prs(&p, cc, NULL);
  KTRY {
    Node *n = node_rvalue(&p, prs_expr(&p));
    if (!lint_on) regs_choose_now(&p);
    if (lint_on) _num = NULL;
    const Bool num = _num && ((n->kind == N_NUM && !n->is_addr) || n->kind == N_FNUM);
    if (num) *_num = n->kind == N_NUM ? n->ival : f2i(n->fval);
    else if (lint_on) lint_result = lint_value(n);
    else gen_value(&p, n);
    if (_type) *_type = result_type(n);
    last_exp_var = (ExpVar){0};
    if (n->kind == N_GLOBAL)
      last_exp_var = (ExpVar){n->base, (I64)n->gaddr, n->cls, 0};
    else if (n->kind == N_ADDR && n->a->kind == N_GLOBAL)
      last_exp_var = (ExpVar){n->a->base, (I64)n->a->gaddr, NULL, 0};
    else if (n->kind == N_NUM && n->is_addr)
      last_exp_var = (ExpVar){n->base, n->ival, NULL, 0};
    if (obj_on) last_exp_var.of = address_of(n);
    if (!num && !lint_on) {
      I64 size;
      gen_end(&p);
      res = prs_code_finish(&p, &size);
      prs_trace(cc, res, size);
    }
  } KCATCH {
    prs_free_prs(&p);
    rethrow();
  } KEND
  prs_free_prs(&p);
  return res;
}

U8 *LexExpression2Bin(CCmpCtrl *cc, I64 *_type) { return exp_code(cc, _type, NULL); }

static I64 exp_value(CCmpCtrl *cc, I64 *_type) {
  I64 r = 0;
  U8 *code = exp_code(cc, _type, &r);
  if (lint_on) return lint_result;
  if (!code) return r;
  if (obj_on) obj_ready(cc, code_obj);
  r = hc_call_code(code);
  Free(code);
  return r;
}

I64 LexExpression(CCmpCtrl *cc) {
  I64 type;
  return exp_value(cc, &type);
}

I64 LexExpressionI64(CCmpCtrl *cc) {
  I64 type, r = exp_value(cc, &type);
  return type == RT_F64 ? (I64)i2f(r) : r;
}

F64 LexExpressionF64(CCmpCtrl *cc) {
  I64 type, r = exp_value(cc, &type);
  return type == RT_F64 ? i2f(r) : (F64)r;
}

/* One statement.  INVALID_PTR when it made no code (a declaration). */
U8 *LexStmt2Bin(CCmpCtrl *cc, I64 *_type, I64 cmp_flags) {
  Prs p;
  U8 *volatile res = (U8 *)INVALID_PTR;
  if (_type) *_type = RT_I64;
  prs_init_prs(&p, cc, NULL);
  KTRY {
    prs_stmt(&p, 0, NULL, cmp_flags);
    if (p.has_code && !lint_on) {
      regs_choose(&p);
      if (_type && p.last_expr) *_type = result_type(p.last_expr);
      gen_end(&p);
      I64 size;
      res = prs_code_finish(&p, &size);
      prs_trace(cc, res, size);
    }
  } KCATCH {
    prs_free_prs(&p);
    rethrow();
  } KEND
  prs_free_prs(&p);
  return res;
}

I64 ExeCmdLine(CCmpCtrl *cc) {
  RT_NEED(prs_stream_blk);
  I64 res = 0, type;
  while (cc->token && (cc->token != '}' || !(cc->flags & CCF_EXE_BLK))) {
    cc->flags &= ~CCF_HAS_MISC_DATA;
    U8 *code = LexStmt2Bin(cc, &type, CMPF_PRS_SEMICOLON);
    if (code != (U8 *)INVALID_PTR) {
      if (obj_on && !(cc->flags & CCF_EXE_BLK) && !obj_stmt(cc, code_obj)) continue;       /* tos build: the program runs it */
      if (!(cc->flags & CCF_JUST_LOAD)) {
        Obj *co = code_obj;
        if (obj_on) obj_ready(cc, co);
        F64 t0 = tS();
        if (obj_on) obj_depth++;
        res = hc_call_code(code);
        if (obj_on) {
          obj_depth--;
          obj_exe_done(co);
        }
        Fs->answer = res;
        Fs->answer_type = type;
        Fs->answer_time = tS() - t0;
        Fs->new_answer = TRUE;
        cc->pmt_line = 0;
      }
      if (!(cc->flags & CCF_HAS_MISC_DATA)) Free(code);
    }
  }
  if (cc->flags & CCF_JUST_LOAD) return cc->error_cnt ? FALSE : TRUE;
  return res;
}

static U8 *tmp_filename(void) { return (U8 *)"~/Tmp.DD.Z"; }

static I64 exe_put_s(U8 *buf, I64 size, U8 *filename, I64 ccf_flags, CLexHashTableContext *htc, Bool *_err);

I64 ExePutS(U8 *buf, U8 *filename, I64 ccf_flags, CLexHashTableContext *htc) {
  RT_NEED(task_left_in_use);
  return exe_put_s(buf, -1, filename, ccf_flags, htc, NULL);
}

/* The same for the host's programs: *_err tells of a compile error, and
 * Ctrl-Alt-C is an exception like others. */
I64 ExePutS_err(U8 *buf, U8 *filename, I64 ccf_flags, Bool *_err) {
  return exe_put_s(buf, -1, filename, ccf_flags, NULL, _err);
}

/* A whole file of the host that is on no drive: size bytes, DolDoc text and
 * what comes after it.  Its host name stays as it is. */
I64 ExePutFile_err(U8 *buf, I64 size, U8 *filename, Bool *_err) {
  return exe_put_s(buf, size, filename, 0, NULL, _err);
}

static I64 exe_put_s(U8 *buf, I64 size, U8 *filename, I64 ccf_flags, CLexHashTableContext *htc, Bool *_err) {
  I64 res = 0;
  if (!filename) filename = tmp_filename();
  CCmpCtrl *cc = CmpCtrlNew(buf, ccf_flags | CCF_DONT_FREE_BUF, filename);
  if (size >= 0) {
    renew(&cc->lex_include_stk->full_name, StrNew(filename, NULL));
    lex_doc_attach(cc, size);
  }
  if (Fs->last_cc != (CCmpCtrl *)&Fs->next_cc) {
    cc->opts = Fs->last_cc->opts;
    if (htc) {
      cc->flags = (cc->flags & ~CCF_ASM_EXPRESSIONS) | (htc->old_flags & CCF_ASM_EXPRESSIONS);
      memcpy(&cc->htc, htc, sizeof(CLexHashTableContext));
    }
  }
  QueIns(cc, Fs->last_cc);
  KTRY {
    Lex(cc);
    res = ExeCmdLine(cc);
  } KCATCH {
    I64 ch = Fs->except_ch;
    if (ch != CH8("Compiler") && (ch != CH8("Break") || _err)) {
      QueRem(cc);
      CmpCtrlDel(cc);
      Fs->except_ch = ch;
      rethrow();
    }
    res = 0;
    if (_err) *_err = TRUE;
  } KEND
  QueRem(cc);
  CmpCtrlDel(cc);
  return res;
}

I64 ExePutS2(U8 *buf, U8 *filename, I64 ccf_flags) {
  if (!filename) filename = tmp_filename();
  CCmpCtrl *cc = CmpCtrlNew(buf, ccf_flags | CCF_DONT_FREE_BUF, filename);
  if (Fs->last_cc != (CCmpCtrl *)&Fs->next_cc) cc->opts = Fs->last_cc->opts;
  QueIns(cc, Fs->last_cc);
  I64 res = 0;
  KTRY {
    Lex(cc);
    res = ExeCmdLine(cc);
  } KCATCH {
    QueRem(cc);
    CmpCtrlDel(cc);
    rethrow();
  } KEND
  QueRem(cc);
  CmpCtrlDel(cc);
  return res;
}

I64 ExeFile(U8 *name, I64 ccf_flags) {
  U8 *name2 = ExtDft(name, (U8 *)"HC.Z"), *st = MStrPrint((U8 *)"#include \"%s\";", name2);
  I64 res = ExePutS(st, name, ccf_flags, NULL);
  Free(st);
  Free(name2);
  return res;
}

I64 ExeFile2(U8 *name, I64 ccf_flags) {
  U8 *name2 = ExtDft(name, (U8 *)"HC.Z"), *st = MStrPrint((U8 *)"#include \"%s\";", name2);
  I64 res = ExePutS2(st, name, ccf_flags);
  Free(st);
  Free(name2);
  return res;
}

/* HolyC-callable forms (varargs arrive as argc/argv) */
I64 ExePrint_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  I64 r = ExePutS(buf, NULL, 0, NULL);
  Free(buf);
  return r;
}

I64 ExePrint2_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  I64 r = ExePutS2(buf, NULL, 0);
  Free(buf);
  return r;
}

/* LastFun(argc,argv): call the newest function defined with the args */
I64 LastFun_hc(I64 argc, I64 *argv) {
  CHashFun *f = (CHashFun *)Fs->last_fun;
  if (!f) return 0;
  return hc_call(f->exe_addr, argc, argv);
}

I64 RunFile_hc(U8 *name, I64 ccf_flags, I64 argc, I64 *argv) {
  ExeFile(name, ccf_flags);
  return LastFun_hc(argc, argv);
}

I64 RunFile2_hc(U8 *name, I64 ccf_flags, I64 argc, I64 *argv) {
  ExeFile2(name, ccf_flags);
  return LastFun_hc(argc, argv);
}

/* ------------------------------------------------------------ options */

/* With no compiler running, a task's options live in a dummy control that
 * stays on its queue, as in TempleOS, so Option() at a command line works. */
static CCmpCtrl *opt_cc(void) {
  if (Fs->last_cc == (CCmpCtrl *)&Fs->next_cc) return NULL;
  return Fs->last_cc;
}

Bool Option(I64 num, Bool val) {
  CCmpCtrl *cc = opt_cc();
  if (!cc) return FALSE;
  return BEqu(&cc->opts, num, val);
}

Bool GetOption(I64 num) {
  CCmpCtrl *cc = opt_cc();
  return cc ? Bt(&cc->opts, num) : FALSE;
}

Bool Echo(Bool val) { return Option(OPTf_ECHO, val); }
Bool Trace(Bool val) { return Option(OPTf_TRACE, val); }

I64 PassTrace(I64 i) {
  CCmpCtrl *cc = opt_cc();
  if (!cc) return 0;
  I64 old = cc->pass_trace;
  if (i) cc->saved_pass_trace = i;
  cc->pass_trace = i;
  return old;
}

/* ------------------------------------------------------------ #exe{} */

/* The text of the block that StreamPrint() wrote to last, and its length. */
static __thread struct { U8 *body; I64 len; } stream;     /* a new body, "", can be where the last one was */

void prs_stream_blk(CCmpCtrl *cc) {
  CLexHashTableContext *volatile htc = (CLexHashTableContext *)MAlloc(sizeof(CLexHashTableContext), NULL);
  CStreamBlk *volatile tmpe = (CStreamBlk *)MAlloc(sizeof(CStreamBlk), NULL);
  tmpe->body = StrNew((U8 *)"", NULL);
  QueIns(tmpe, cc->last_stream_blk);
  memcpy(htc, &cc->htc, sizeof(CLexHashTableContext));
  htc->old_flags = cc->flags;
  cc->htc.next = htc;
  cc->htc.fun = NULL;
  cc->htc.local_var_lst = NULL;
  cc->htc.define_hash_table = cc->htc.hash_table_lst = cc->htc.glbl_hash_table = cc->htc.local_hash_table =
      Fs->hash_table;
  cc->flags = (cc->flags & ~(CCF_ASM_EXPRESSIONS | CCF_AOT_COMPILE)) | CCF_EXE_BLK;
  if (obj_on) obj_exe_add(1);
  struct LintExe around;
  if (lint_on) lint_exe_begin(&around);
  KTRY {
    if (cc->token == '{')
      Lex(cc);
    else if (lint_on)
      lint_throw(cc, 499, "Expecting '{' at ");
    else
      LexExcept(cc, (U8 *)"Missing '}' at ");
    while (cc->token && cc->token != '}') ExeCmdLine(cc);
  } KCATCH {
    if (obj_on) obj_exe_add(-1);
    if (lint_on) Free(lint_exe_end(&around));
    memcpy(&cc->htc, htc, sizeof(CLexHashTableContext));
    Free(htc);
    QueRem(tmpe);
    stream.body = NULL;
    Free(tmpe->body);
    Free(tmpe);
    rethrow();
  } KEND
  if (obj_on) obj_exe_add(-1);
  memcpy(&cc->htc, htc, sizeof(CLexHashTableContext));
  cc->flags = (cc->flags & ~CCF_EXE_BLK) | (htc->old_flags & (CCF_ASM_EXPRESSIONS | CCF_EXE_BLK | CCF_AOT_COMPILE));
  Free(htc);
  QueRem(tmpe);
  stream.body = NULL;
  U8 *made = lint_on ? lint_exe_end(&around) : NULL;
  if (made) renew(&tmpe->body, made);
  if (*tmpe->body) {
    LexIncludeStr(cc, (U8 *)"StreamBlk", tmpe->body, FALSE);
    if (lint_on) cc->lex_include_stk->flags |= LFSF_FROM_EXE;
  } else
    Free(tmpe->body);
  Free(tmpe);
  Lex(cc);   /* skip '}' */
}

void StreamPrint_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  CCmpCtrl *cc = Fs->last_cc;
  if (cc == (CCmpCtrl *)&Fs->next_cc)
    Print((U8 *)"Not Compiling\n");
  else {
    CStreamBlk *tmpe = cc->last_stream_blk;
    if (tmpe != (CStreamBlk *)&cc->next_stream_blk) {
      U8 *body = tmpe->body;
      const I64 len = *body && body == stream.body && !body[stream.len] ? stream.len : StrLen(body), size = StrLen(buf) + 1;
      if (len + size > MSize(body)) {
        body = MAlloc(2 * len + size, NULL);
        memcpy(body, tmpe->body, len);
        Free(tmpe->body);
        tmpe->body = body;
      }
      memcpy(body + len, buf, size);
      stream.body = body;
      stream.len = len + size - 1;
    } else
      Print((U8 *)"No exe{} blk\n");
  }
  Free(buf);
}

I64 StreamExePrint_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  I64 res = 0;
  CCmpCtrl *cc = Fs->last_cc;
  if (cc == (CCmpCtrl *)&Fs->next_cc)
    Print((U8 *)"Not Compiling\n");
  else {
    if (!(cc->flags & CCF_EXE_BLK)) LexExcept(cc, (U8 *)"StreamExePrint only allowed in AOT compiled #exe{} mode.");
    CLexHashTableContext *htc = cc->htc.next;
    if (htc) res = ExePutS(buf, NULL, 0, htc);
  }
  Free(buf);
  return res;
}

/* ------------------------------------------------------------ the command line */

U8 *DirCur(CTask *task, CTask *mem_task);
U8 *GetStr(U8 *msg, U8 *dft, I64 flags);
void RawDr(CTask *task);
extern U8 *(*lex_cmd_line_pmt)(void);

/* The command line's prompt (Compiler/CMisc.HC): the last answer, the
 * directory and '>', then a line from the doc editor.  The lexer calls
 * this whenever a CCF_PMT command line runs out of text. */
/* What the last command gave, and how long it took. */
void cmd_line_answer(void) {
  CTask *t = Fs;
  if (t->new_answer) {
    I64 at, ans = t->answer;
    memcpy(&at, &t->answer_time, 8);
    if ((t->answer_type & ~1) != RT_I0) {
      if (t->answer_type == RT_F64)
        Print((U8 *)"%8.6fs ansf=%15.7g\n", at, ans);
      else
        Print((U8 *)"%8.6fs ans=0x%08X=%d\n", at, ans, ans);
    } else {
      Print((U8 *)"%8.6fs\n", at);
      t->answer = 0;
    }
    t->new_answer = FALSE;
  }
}

void cmd_line_pmt_print(void) {
  U8 *st;
  cmd_line_answer();
  if ((st = DirCur(NULL, NULL))) {
    Print((U8 *)"%s", (I64)st);
    Free(st);
  }
  PutChars('>');
}

U8 *CmdLinePmt(void) {
  CTask *t = Fs;
  U8 *st;
  prog_cmd_line();
  cmd_line_pmt_print();
  if (IsDbgMode() && IsRaw()) RawDr(NULL);
  LBts(&t->task_flags, TASKf_CMD_LINE_PMT);
  st = GetStr(NULL, NULL, GSF_SHIFT_ESC_EXIT);
  LBtr(&t->task_flags, TASKf_CMD_LINE_PMT);
  prompt_read(t);
  prog_typed(st);
  I64 i = (I64)strlen((char *)st);
  U8 *res = MAlloc(i + 1 + 2, NULL);
  memcpy(res, st, i + 1);
  i--;
  while (i >= 0 && Bt(char_bmp_white_space, res[i])) i--;
  i++;
  if (i > 0 && res[i - 1] == ';') res[i++] = ';';   /* the lexer goes one beyond */
  res[i++] = '\n';                                  /* #define goes to '\n' */
  res[i] = 0;
  Free(st);
  return res;
}

/* ------------------------------------------------------------ init */

extern void hc_SysTry(void);

void hc_init(void) {
  lex_init();
  lex_cmd_line_pmt = CmdLinePmt;
  rt_untry_thunk = native_thunk_raw((void *)SysUntry, 0, "", 'v', 0);
  rt_undef_extern = undef_stub(NULL);
}

/* ------------------------------------------------------------ CMisc */

/* __DIR__: the directory of the file being compiled, as a string. */
void StreamDir(void) {
  U8 *dirname;
  CCmpCtrl *cc = Fs->last_cc;
  if (cc == (CCmpCtrl *)&Fs->next_cc || !cc->lex_include_stk) return;
  extern U8 *DirFile(U8 *dirname, U8 *name, U8 *_extension);
  U8 *name = cc->lex_include_stk->full_name;
  if (prog_host_file() && !StrCmp(name, prog_host_file()))
    dirname = DirCur(NULL, NULL);      /* it is on no drive */
  else
    dirname = DirFile(name, NULL, NULL);
  if (!dirname && tos_fix[FIX_ROOT_DIR] && name[0] && name[1] == ':')
    dirname = MStrPrint((U8 *)"%C:/", (I64)name[0]);     /* DirFile() finds no folder for "C:/File" */
  if (dirname) {
    I64 a = (I64)dirname;
    StreamPrint_hc((U8 *)"\"%s\"", 1, &a);
    Free(dirname);
  }
}

CD2I32 *LexD2I32(CCmpCtrl *cc, CD2I32 *p) {
  if (cc->token != '(') LexExcept(cc, (U8 *)"Expecting '(' at ");
  Lex(cc);
  p->x = LexExpressionI64(cc);
  if (cc->token != ',') LexExcept(cc, (U8 *)"Expecting ',' at ");
  Lex(cc);
  p->y = LexExpressionI64(cc);
  if (cc->token != ')') LexExcept(cc, (U8 *)"Expecting ')' at ");
  Lex(cc);
  return p;
}

CD3I32 *LexD3I32(CCmpCtrl *cc, CD3I32 *p) {
  if (cc->token != '(') LexExcept(cc, (U8 *)"Expecting '(' at ");
  Lex(cc);
  p->x = LexExpressionI64(cc);
  if (cc->token != ',') LexExcept(cc, (U8 *)"Expecting ',' at ");
  Lex(cc);
  p->y = LexExpressionI64(cc);
  if (cc->token != ',') LexExcept(cc, (U8 *)"Expecting ',' at ");
  Lex(cc);
  p->z = LexExpressionI64(cc);
  if (cc->token != ')') LexExcept(cc, (U8 *)"Expecting ')' at ");
  Lex(cc);
  return p;
}
