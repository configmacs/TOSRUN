/* module.c --- TempleOS's own compiler, running in TOSRUN: Cmp(), and Load()
 * for the files it makes.
 *
 * TOSRUN's compiler puts a program in memory and runs it.  The files that
 * TempleOS is made of, Kernel.BIN and Compiler.BIN, are Cmp()'s work.  Only
 * TempleOS's compiler makes the same ones, so Cmp() runs that: TOSRUN's
 * compiler reads its source as it is on the drive, and it does the rest.
 * What comes out has the same bytes as in TempleOS (tests/aot.py).
 *
 * It is read as what it is there, a module (MODULE(): CCF_AOT_COMPILE):
 *   - It has names of its own.  What it imports is what Adam has by that name:
 *     module_import().  Its own statements run when all of it is there.
 *   - It is to do what it does in TempleOS, so the built-in patches are off
 *     in it (fix_on()), and it calculates F64s with the FPU (x87_op()).
 *
 * Each task that calls Cmp() has one, in its own heaps: a task may be killed
 * at any time, and all that it had goes with it.
 *
 * Code that this compiler makes finds Fs and Gs through the segment
 * registers.  In a Linux process FS belongs to the C library, and GS to
 * nobody: seg_fix() changes the instructions, when the code is to run here.
 */
#include "gen.h"
#include <math.h>

typedef struct Module {
  struct Module *next;
  CTask *task;
  U8 *cmp, *stmt;                  /* its Cmp() and its LexStmt2Bin() */
  CTask *adam;                     /* adam_task, to it */
} Module;

static Module *modules;            /* each is in its task's memory */
static U8 modules_lock;

static Module *module_of(CTask *t) {
  spin_lock_bit(&modules_lock, 0);
  Module *m = modules;
  while (m && m->task != t) m = m->next;
  spin_unlock_bit(&modules_lock, 0);
  return m;
}

static void module_in(Module *m) {
  spin_lock_bit(&modules_lock, 0);
  m->next = modules;
  modules = m;
  spin_unlock_bit(&modules_lock, 0);
}

/* The task ends, and its memory with it. */
void module_task_gone(CTask *t) {
  if (!__atomic_load_n(&modules, __ATOMIC_RELAXED)) return;
  spin_lock_bit(&modules_lock, 0);
  for (Module **m = &modules; *m;)
    if ((*m)->task == t) *m = (*m)->next;
    else m = &(*m)->next;
  spin_unlock_bit(&modules_lock, 0);
}

/* ------------------------------------------------------------ FS: and GS:
 *
 * TempleOS's code has XOR EAX,EAX first, for there is no short form without
 * a register, and then an instruction with FS:[RAX+disp].  Together they are
 * 6 bytes or more: room for a CALL to a stub that does the same.  The
 * code keeps its length, so all distances in it stay right. */

/* The length of the instruction at s if its operand is [RAX+disp], or 0. */
static I64 rax_ins(const U8 *s, I64 n) {
  I64 i = 0, imm = 0;
  if (n > 0 && (s[0] & 0xF0) == 0x40 && s[i++] & 3) return 0;    /* another base, or an index */
  if (n < i + 3) return 0;
  const U8 op = s[i++];
  if (op == 0x0F) {
    switch (s[i++]) {
      case 0xB6: case 0xB7: case 0xBE: case 0xBF:                /* MOVZX MOVSX */
      case 0xA3: case 0xAB: case 0xB3: case 0xBB: case 0xAF: break;    /* BT BTS BTR BTC IMUL */
      case 0xBA: imm = 1; break;
      default: return 0;
    }
  } else if (op < 0x40 ? (op & 7) > 3 : op != 0x63 && (op < 0x84 || op > 0x8B)) {
    const U8 sub = s[i] >> 3 & 7;
    switch (op) {
      case 0x80: case 0x83: case 0xC6: imm = 1; break;
      case 0x81: case 0xC7: imm = 4; break;
      case 0xF6: imm = sub < 2 ? 1 : 0; break;
      case 0xF7: imm = sub < 2 ? 4 : 0; break;
      case 0xFE: if (sub > 1) return 0; break;
      case 0xFF: if (sub > 1 && sub != 6) return 0; break;       /* INC DEC PUSH */
      default: return 0;
    }
  }
  const U8 rm = s[i++];
  if (rm & 7 || rm >= 0xC0) return 0;
  i += (rm >> 6 == 1 ? 1 : rm >> 6 == 2 ? 4 : 0) + imm;
  return i <= n ? i : 0;
}

static Bool is_push(const U8 *s) {
  if ((s[0] & 0xF0) == 0x40) s++;
  return s[0] == 0xFF && (s[1] & 0x38) == 0x30;
}

/* The stub for that instruction, which has n bytes.  zero: XOR EAX,EAX, too.
 * All registers and flags are then as in TempleOS. */
static I64 seg_stub_code(U8 *b, Bool gs, Bool zero, const U8 *s, I64 n) {
  U8 *const start = b;
  const I64 rex = (s[0] & 0xF0) == 0x40, at = rex + (s[rex] == 0x0F ? 2 : 1);    /* its ModRM is there */
  const I32 off = gs ? tls_off_cpu : tls_off_task;
  const Bool push = is_push(s);
  const int base = !push && (s[at] >> 3 & 7) == RDX ? RCX : RDX;    /* one that it doesn't use */
#define B(...) do { const U8 _b[] = {__VA_ARGS__}; memcpy(b, _b, sizeof _b); b += sizeof _b; } while (0)
  if (zero) B(0x33, 0xC0);
  B(0x50 | base);                                 /* push base */
  B(0x64, 0x48, 0x8B, 0x04 | base << 3, 0x25);    /* mov base,fs:[off] */
  memcpy(b, &off, 4);
  b += 4;
  if (push) {
    B(0x48, 0x8B);                                /* mov rdx,[rdx+disp] */
    B((s[at] & 0xC0) | RDX << 3 | RDX);
    memcpy(b, s + at + 1, n - at - 1);
    b += n - at - 1;
    B(0x48, 0x87, 0x54, 0x24, 0x08);              /* xchg [rsp+8],rdx: the value goes where the return address was */
    B(0x48, 0x87, 0x14, 0x24);                    /* xchg [rsp],rdx */
  } else {
    memcpy(b, s, n);
    b[at] |= base;
    b += n;
    B(0x58 | base);                               /* pop base */
  }
  B(0xC3);
#undef B
  return b - start;
}

/* The stub, made once for each such instruction. */
static U8 *seg_stub(Bool gs, Bool zero, const U8 *s, I64 n) {
  typedef struct Stub { U8 *code; U8 how, n, ins[14]; } Stub;
  static Stub stubs[1024];
  static I64 cnt;
  static U8 lock;
  const U8 how = (U8)(gs | zero << 1);
  U8 *t = NULL;
  for (I64 i = 0;; i++) {
    if (i == __atomic_load_n(&cnt, __ATOMIC_ACQUIRE)) {
      if (!t) {                                   /* nothing that can throw happens under the lock */
        U8 b[64];
        const I64 len = seg_stub_code(b, gs, zero, s, n);
        t = MAlloc(len, (CTask *)adam_task->code_heap);
        memcpy(t, b, len);
      }
      spin_lock_bit(&lock, 0);
      const Bool last = i == cnt;
      if (last && cnt < (I64)ARRAY_LEN(stubs)) {
        stubs[cnt] = (Stub){.code = t, .how = how, .n = (U8)n};
        memcpy(stubs[cnt].ins, s, n);
        __atomic_store_n(&cnt, cnt + 1, __ATOMIC_RELEASE);
      }
      spin_unlock_bit(&lock, 0);
      if (last) return t;
    }
    if (stubs[i].how == how && stubs[i].n == n && !memcmp(stubs[i].ins, s, n)) return stubs[i].code;
  }
}

/* At src is such code, for dst: put there what does the same here.  Returns
 * how many bytes that were, or 0. */
static I64 seg_fix(U8 *dst, const U8 *src, I64 n) {
  I64 at = 2, len;
  Bool zero = n > 5 && src[0] == 0x33 && src[1] == 0xC0;
  if (!zero) return 0;
  while (at + 1 < n && (src[at] == 0x64 || src[at] == 0x65) && (len = rax_ins(src + at + 1, n - at - 1))) {
    const I64 from = zero ? at - 2 : at, size = at + 1 + len - from;
    if (size < 5) break;                          /* no room for the CALL */
    const I32 rel = (I32)((I64)seg_stub(src[at] == 0x65, zero, src + at + 1, len) - (I64)(dst + from + 5));
    at += 1 + len;
    dst[from] = 0xE8;
    memcpy(dst + from + 1, &rel, 4);
    memset(dst + from + 5, OC_NOP, size - 5);
    zero = FALSE;
  }
  return zero ? 0 : at;
}

/* Its MemCpy().  OptPass789A() puts each piece of code in its place with that. */
static U8 *cmp_mem_cpy(U8 *dst, U8 *src, I64 cnt) {
  const I64 n = cnt > 5 && !((U64)dst >> 32) ? seg_fix(dst, src, cnt) : 0;
  memcpy(dst + n, src + n, cnt > n ? cnt - n : 0);
  return dst;
}

/* ------------------------------------------------------------ names */

/* What Adam has by this name.  The oldest of them: TempleOS's compiler is
 * linked when it starts, and doesn't know what somebody calls so later. */
static I64 adam_address(const U8 *name) {
  I64 res = 0, v;
  CHash *h;
  for (I64 i = 1; (h = HashFind(name, adam_task->hash_table, HTT_FUN | HTT_GLBL_VAR | HTT_EXPORT_SYS_SYM, i)); i++) {
    if (h->type & HTT_FUN) v = Bt(&((CHashFun *)h)->flags, Cf_EXTERN) ? 0 : (I64)((CHashFun *)h)->exe_addr;
    else if (h->type & HTT_GLBL_VAR) v = (I64)((CHashGlblVar *)h)->data_addr;
    else v = ((CHashExport *)h)->val;
    if (v) res = v;
  }
  return res;
}

/* ExeCmdLine() (Kernel/KTask.HC) for the #exe{} blocks in what Cmp() reads:
 * TempleOS's compiler compiles those, too. */
static I64 cmp_exe_cmd_line(CCmpCtrl *cc, Module *m) {
  I64 res = 0;
  while (cc->token && (cc->token != '}' || !(cc->flags & CCF_EXE_BLK))) {
    I64 type = RT_I64;
    cc->flags &= ~CCF_HAS_MISC_DATA;
    U8 *code = (U8 *)hc_call(m->stmt, 3, (I64[3]){(I64)cc, (I64)&type, CMPF_PRS_SEMICOLON});
    if (code == (U8 *)INVALID_PTR) continue;
    if (!(cc->flags & CCF_JUST_LOAD)) {
      const F64 t0 = tS();
      res = hc_call_code(code);
      Fs->answer = res;
      Fs->answer_type = type;
      Fs->answer_time = tS() - t0;
      Fs->new_answer = TRUE;
      cc->pmt_line = 0;
    }
    if (!(cc->flags & CCF_HAS_MISC_DATA)) Free(code);
  }
  return cc->flags & CCF_JUST_LOAD ? !cc->error_cnt : res;
}

/* The one that HolyC calls: the module is its second argument. */
static I64 exe_cmd_line_of(Module *m) {
  U8 *s = MAlloc(17, CODE_TASK);
  const I32 mod = (I32)(I64)m, to = (I32)((I64)c2hc((void *)cmp_exe_cmd_line, "ii", 'i') - (I64)(s + 14));
  memcpy(s, (U8[17]){0x68, 0, 0, 0, 0,             /* push m */
                     0xFF, 0x74, 0x24, 0x10,       /* push [rsp+16]: cc */
                     0xE8, 0, 0, 0, 0,             /* call */
                     0xC2, 8, 0}, 17);             /* ret 8 */
  memcpy(s + 1, &mod, 4);
  memcpy(s + 10, &to, 4);
  return (I64)s;
}

/* Pow10I64() with TempleOS's table, for the numbers in what Cmp() reads:
 * the patch float-literals has another. */
static F64 cmp_pow10(I64 i) { return i > 308 ? INFINITY : i < -308 ? 0.0 : x87_pow10((F64)i); }

/* What TempleOS's compiler gets instead of the kernel's. */
static I64 own_address(Module *m, const U8 *name) {
  if (!StrCmp(name, (U8 *)"ExeCmdLine")) return exe_cmd_line_of(m);
  if (!StrCmp(name, (U8 *)"Pow10I64")) return (I64)c2hc((void *)cmp_pow10, "i", 'f');
  if (!StrCmp(name, (U8 *)"_MEMCPY")) return (I64)c2hc((void *)cmp_mem_cpy, "iii", 'i');
  /* It puts its table of opcodes, registers and types behind Adam's
   * names.  TOSRUN's is there already. */
  return StrCmp(name, (U8 *)"adam_task") ? 0 : (I64)&m->adam;
}

static Module *module_new(void) {
  Module *m = CAlloc(sizeof(Module), CODE_TASK);
  m->task = Fs;
  m->adam = CAlloc(sizeof(CTask), NULL);
  m->adam->hash_table = HashTableNew(16, NULL);
  return m;
}

/* A C function is called through the thunk that it has already. */
static I64 callable(I64 a) { return native_is_c(a) ? (I64)thunk_of((void *)a) : a; }

/* The address of what f, or the variable, of this name is here; or 0. */
I64 module_import(CHashFun *f, const U8 *name) {
  I64 a = own_address(module_of(Fs), name);
  if (a) return a;
  a = adam_address(name);
  if (!native_is_c(a)) return a;
  const I64 t = callable(a);
  return t ? t : f ? (I64)native_thunk_fun(f, (void *)a) : 0;
}

/* ------------------------------------------------------------ Cmp() */

/* What compiling it changes in the task. */
typedef struct Before {
  CHashTable *names;
  CHashFun *last_fun;
  CDrv *cur_dv;
  U8 *cur_dir;
  I64 answer, answer_type;
  F64 answer_time;
  Bool new_answer;
} Before;

static void back(CTask *t, Before *b) {
  t->hash_table = b->names;
  t->last_fun = b->last_fun;
  t->answer = b->answer;
  t->answer_type = b->answer_type;
  t->answer_time = b->answer_time;
  t->new_answer = b->new_answer;
  if (!b->cur_dir) return;
  t->cur_dv = b->cur_dv;
  renew(&t->cur_dir, b->cur_dir);
  b->cur_dir = NULL;
}

static U8 *module_fun(CHashTable *names, const char *name) {
  CHashFun *f = (CHashFun *)HashSingleTableFind((U8 *)name, names, HTT_FUN, 1);
  if (!f || Bt(&f->flags, Cf_EXTERN)) {
    PrintErr((U8 *)"::/Compiler/Compiler.PRJ has no %s().\n", (I64)name);
    throw_(CH8("Compiler"));
  }
  return f->exe_addr;
}

static void module_compile(Module *m, CCmpCtrl *cc, CHashTable *names) {
  I64 n = 0, cap = 0;
  U8 **todo = NULL;                               /* its statements */
  Lex(cc);
  while (cc->token) {
    U8 *code = LexStmt2Bin(cc, NULL, CMPF_PRS_SEMICOLON);
    if (code == (U8 *)INVALID_PTR) continue;
    if (n == cap) {
      U8 **more = MAlloc((cap = MaxI64(2 * cap, 16)) * 8, NULL);
      if (n) memcpy(more, todo, n * 8);
      Free(todo);
      todo = more;
    }
    todo[n++] = code;
  }
  if (cc->error_cnt) throw_(CH8("Compiler"));
  m->cmp = module_fun(names, "Cmp");
  m->stmt = module_fun(names, "LexStmt2Bin");
  Fs->hash_table = names;                         /* what they define is the module's */
  for (I64 i = 0; i < n; i++) {
    hc_call_code(todo[i]);
    Free(todo[i]);
  }
  Free(todo);
}

/* The one of this task, which has none yet.  NULL: there are errors in it. */
static Module *module_load(void) {
  CTask *const t = Fs;
  Before was = {t->hash_table, t->last_fun,    t->cur_dv,      NULL,
                t->answer,     t->answer_type, t->answer_time, t->new_answer};
  Module *const m = module_new();
  CHashTable *const names = HashTableNew(1024, NULL);
  names->next = cmp.asm_hash;
  was.cur_dir = StrNew(t->cur_dir, t);
  CCmpCtrl *const cc = CmpCtrlNew((U8 *)"#include \"::/Compiler/Compiler.PRJ.Z\"", CCF_DONT_FREE_BUF | CCF_AOT_COMPILE, NULL);
  cc->htc.define_hash_table = cc->htc.hash_table_lst = cc->htc.glbl_hash_table = cc->htc.local_hash_table = names;
  module_in(m);
  QueIns(cc, t->last_cc);
  Bool volatile ok = TRUE;
  KTRY {
    module_compile(m, cc, names);
  } KCATCH {
    const I64 ch = t->except_ch;
    QueRem(cc);
    CmpCtrlDel(cc);
    module_task_gone(t);
    back(t, &was);
    if (ch != CH8("Compiler")) {
      t->except_ch = ch;
      rethrow();
    }
    ok = FALSE;
  } KEND
  if (!ok) return NULL;
  QueRem(cc);
  CmpCtrlDel(cc);
  back(t, &was);
  return m;
}

static Module *module_get(void) {
  Module *m = module_of(Fs);
  return m && m->stmt ? m : module_load();
}

I64 Cmp(U8 *filename, U8 *map_name, U8 *out_name, I64 mapfile_drv_let) {
  Module *m = module_get();
  const I64 res = m ? hc_call(m->cmp, 4, (I64[4]){(I64)filename, (I64)map_name, (I64)out_name, mapfile_drv_let}) : 1;
  Yield();                         /* TempleOS's waits for the disk */
  return res;
}

/* ------------------------------------------------------------ Load() (Kernel/KLoad.HC) */

I64 imports_pending;               /* CHashImports, of any task */

/* The part of a .BIN file behind its code: what goes where. */
typedef struct Table {
  U8 *at, *end;                    /* the file's last byte is before end */
  U8 *base;                        /* of its code */
  I64 flags;                       /* LDF_ */
  Module *cmp;                     /* the file has TempleOS's compiler in it */
} Table;

typedef struct Entry { I64 type, i; U8 *start, *name; } Entry;

static void bad_module(void) { throw_(CH8("BinModul")); }

/* FALSE: that was all. */
static Bool entry(Table *t, Entry *e) {
  if (t->at >= t->end) bad_module();
  e->start = t->at;
  if (!(e->type = *t->at)) return FALSE;
  if (t->end - t->at < 6) bad_module();
  e->i = *(U32 *)(t->at + 1);
  e->name = t->at + 5;
  U8 *z = memchr(e->name, 0, t->end - e->name);
  if (!z) bad_module();
  t->at = z + 1;
  return TRUE;
}

static I64 number(Table *t, I64 size) {
  I64 res = 0;
  if (t->end - t->at < size) bad_module();
  memcpy(&res, t->at, size);
  t->at += size;
  return size == 4 ? (I32)res : res;
}

/* The list of e->i places in the code that get v added. */
static void add_all(Table *t, Entry *e, I64 v, Bool wide) {
  if (e->i > (t->end - t->at) / 4) bad_module();
  for (I64 j = 0; j < e->i; j++) {
    U8 *p = t->base + (U32)number(t, 4);
    if (wide) *(I64 *)p += v;
    else *(I32 *)p += (I32)v;
  }
}

static void skip(Table *t, I64 size) {
  if (size > t->end - t->at) bad_module();
  t->at += size;
}

static void export_add(const U8 *name, I64 val) {
  CHashExport *x = CAlloc(sizeof(CHashExport), NULL);
  x->str = StrNew(name, NULL);
  x->type = HTT_EXPORT_SYS_SYM | HTF_IMM;
  x->val = val;
  HashAdd((CHash *)x, Fs->hash_table);
}

/* All that the file does with one name.  If there is nothing of this name
 * yet, SysSymImportsResolve() comes back here later. */
static void import_one(Table *t) {
  Entry e;
  I64 v = 0;
  Bool first = TRUE, have = FALSE;
  while (entry(t, &e)) {
    if (*e.name) {
      if (!first) break;
      first = FALSE;
      v = t->cmp ? own_address(t->cmp, e.name) : 0;
      if (!v) {
        CHash *h = HashFind(e.name, Fs->hash_table, HTG_ALL - HTT_IMPORT_SYS_SYM, 1);
        if (h)
          v = callable(h->type & HTT_FUN        ? (I64)((CHashFun *)h)->exe_addr
                       : h->type & HTT_GLBL_VAR ? (I64)((CHashGlblVar *)h)->data_addr
                                                : ((CHashExport *)h)->val);
      }
      have = v != 0;
      if (!have) {
        if (!(t->flags & LDF_SILENT)) Print((U8 *)"Unresolved Reference:%s\n", e.name);
        CHashImport *x = CAlloc(sizeof(CHashImport), NULL);
        x->str = StrNew(e.name, NULL);
        x->type = HTT_IMPORT_SYS_SYM;
        x->module_header_entry = e.start;
        x->module_base = t->base;
        HashAdd((CHash *)x, Fs->hash_table);
        __atomic_add_fetch(&imports_pending, 1, __ATOMIC_RELAXED);
      }
    }
    if (!have) continue;
    U8 *p = t->base + e.i;
    switch (e.type) {
      case IET_REL_I8: *(U8 *)p = (U8)(v - (I64)p - 1); break;
      case IET_IMM_U8: *(U8 *)p = (U8)v; break;
      case IET_REL_I16: *(U16 *)p = (U16)(v - (I64)p - 2); break;
      case IET_IMM_U16: *(U16 *)p = (U16)v; break;
      case IET_REL_I32: *(U32 *)p = (U32)(v - (I64)p - 4); break;
      case IET_IMM_U32: *(U32 *)p = (U32)v; break;
      case IET_REL_I64: *(I64 *)p = v - (I64)p - 8; break;
      case IET_IMM_I64: *(I64 *)p = v; break;
    }
  }
  t->at = e.start;
}

/* Something of this name is there now: loaded modules that wait for it
 * get it. */
void SysSymImportsResolve(U8 *name, I64 ld_flags) {
  CHashImport *x;
  while ((x = (CHashImport *)HashSingleTableFind(name, Fs->hash_table, HTT_IMPORT_SYS_SYM, 1))) {
    CBinFile *f = (CBinFile *)(x->module_base - sizeof(CBinFile));
    x->type = HTT_INVALID;
    __atomic_sub_fetch(&imports_pending, 1, __ATOMIC_RELAXED);
    import_one(&(Table){.at = x->module_header_entry, .end = (U8 *)f + f->file_size, .base = x->module_base, .flags = ld_flags});
  }
}

static void load_pass1(Table t) {
  Entry e;
  while (entry(&t, &e))
    switch (e.type) {
      case IET_REL32_EXPORT: case IET_REL64_EXPORT:
      case IET_IMM32_EXPORT: case IET_IMM64_EXPORT:
        export_add(e.name, e.i + (e.type == IET_REL32_EXPORT || e.type == IET_REL64_EXPORT ? (I64)t.base : 0));
        SysSymImportsResolve(e.name, t.flags);
        break;
      case IET_REL_I0 ... IET_IMM_I64:
        t.at = e.start;
        import_one(&t);
        break;
      case IET_ABS_ADDR:
        if (t.flags & LDF_NO_ABSS) skip(&t, e.i * 4);
        else add_all(&t, &e, (I64)t.base, FALSE);
        break;
      case IET_CODE_HEAP: case IET_ZEROED_CODE_HEAP:
      case IET_DATA_HEAP: case IET_ZEROED_DATA_HEAP: {
        const Bool code = e.type == IET_CODE_HEAP || e.type == IET_ZEROED_CODE_HEAP;
        const Bool zero = e.type == IET_ZEROED_CODE_HEAP || e.type == IET_ZEROED_DATA_HEAP;
        const I64 size = number(&t, code ? 4 : 8);
        CTask *heap = code ? CODE_TASK : NULL;
        U8 *p = zero ? CAlloc(size, heap) : MAlloc(size, heap);
        if (*e.name) export_add(e.name, (I64)p);
        add_all(&t, &e, (I64)p, !code);
        break;
      }
    }
}

/* Its statements run. */
static void load_pass2(Table t) {
  Entry e;
  while (entry(&t, &e))
    switch (e.type) {
      case IET_MAIN: hc_call_code(t.base + e.i); break;
      case IET_ABS_ADDR: skip(&t, e.i * 4); break;
      case IET_CODE_HEAP: case IET_ZEROED_CODE_HEAP: skip(&t, 4 + e.i * 4); break;
      case IET_DATA_HEAP: case IET_ZEROED_DATA_HEAP: skip(&t, 8 + e.i * 4); break;
    }
}

/* TempleOS's compiler has this function in it. */
static U8 *stmt_in(Table t) {
  Entry e;
  U8 *res = NULL;
  while (entry(&t, &e))
    switch (e.type) {
      case IET_REL32_EXPORT: if (!StrCmp(e.name, (U8 *)"LexStmt2Bin")) res = t.base + e.i; break;
      case IET_ABS_ADDR: skip(&t, e.i * 4); break;
      case IET_CODE_HEAP: case IET_ZEROED_CODE_HEAP: skip(&t, 4 + e.i * 4); break;
      case IET_DATA_HEAP: case IET_ZEROED_DATA_HEAP: skip(&t, 8 + e.i * 4); break;
    }
  return res;
}

/* Load a .BIN file.  bfh_addr==INVALID_PTR means don't care where. */
CBinFile *Load(U8 *filename, I64 ld_flags, CBinFile *bfh_addr) {
  I64 size = 0;
  U8 *name = ExtDft(filename, (U8 *)"BIN.Z");
  CBinFile *bfh = (CBinFile *)FileRead(name, &size, NULL);
  if (!bfh) {
    Free(name);
    return NULL;
  }
  if (size < (I64)sizeof(CBinFile) || bfh->bin_signature != BIN_SIGNATURE_VAL || bfh->module_align_bits > 20 ||
      bfh->patch_table_offset < (I64)sizeof(CBinFile) || bfh->patch_table_offset >= size) {
    Free(bfh);
    Free(name);
    bad_module();
  }
  if (bfh_addr == (CBinFile *)INVALID_PTR) {
    if (bfh->org == (I64)INVALID_PTR) {
      const I64 align = MaxI64(1LL << bfh->module_align_bits, 16);
      bfh_addr = MAllocAligned(size, align, CODE_TASK, -(I64)sizeof(CBinFile) & (align - 1));
    } else
      bfh_addr = (CBinFile *)bfh->org;
  }
  memcpy(bfh_addr, bfh, size);
  Free(bfh);
  bfh_addr->file_size = size;

  U8 *abs = FileNameAbs(name, 0);
  Free(name);
  FileExtRem(abs, NULL);
  if (abs[0] && abs[1] == ':' && abs[2]) HashGenericAdd(abs + 2, HTT_MODULE | HTF_PUBLIC, (I64)bfh_addr, 0, 0, NULL);
  Free(abs);

  Table t = {.at = (U8 *)bfh_addr + bfh_addr->patch_table_offset, .end = (U8 *)bfh_addr + size,
             .base = (U8 *)(bfh_addr + 1), .flags = ld_flags};
  for (U8 *p = t.base; p + 5 < t.at; p++)
    if (p[0] == 0x33 && p[1] == 0xC0 && (p[2] & 0xFE) == 0x64) p += MaxI64(seg_fix(p, p, t.at - p), 1) - 1;
  U8 *stmt = stmt_in(t);
  if (stmt) {
    t.cmp = module_new();
    t.cmp->stmt = stmt;
  }
  load_pass1(t);
  if (!(ld_flags & LDF_JUST_LOAD)) load_pass2(t);
  return bfh_addr;
}
