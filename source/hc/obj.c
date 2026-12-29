/* obj.c --- the notes about compiled code that tosrun -o links from.
 * See obj.h. */
#include "hc.h"

Bool obj_on, obj_cpus, obj_cpus_now, obj_ac, obj_live;
I64 obj_exe;
CTask *obj_task;
Obj **objs;
I64 objs_num;
static I64 objs_cap;
ObjInit **obj_inits;
I64 obj_inits_num;
static I64 inits_cap;

/* ------------------------------------------------------------ by address */

static Obj **map;                  /* open addressing; a freed object's place is TOMB */
static I64 map_cap, map_used;
#define TOMB ((Obj *)1)

static I64 hash(I64 a) { return (I64)(((U64)a * 0x9E3779B97F4A7C15ULL) >> 24); }

static void map_put(Obj *o) {
  if ((map_used + 1) * 2 > map_cap) {
    Obj **old = map;
    I64 n = map_cap;
    map_cap = map_cap ? map_cap * 2 : 1 << 14;
    map = host_need(calloc(map_cap, sizeof *map));
    map_used = 0;
    for (I64 i = 0; i < n; i++)
      if (old[i] && old[i] != TOMB) map_put(old[i]);
    free(old);
  }
  for (I64 h = hash((I64)o->addr);; h++) {
    Obj **p = &map[h & (map_cap - 1)];
    if (*p && *p != TOMB && (*p)->addr != o->addr) continue;
    if (!*p) map_used++;
    *p = o;
    return;
  }
}

static Obj **map_find(I64 addr) {
  if (!map_cap) return NULL;
  for (I64 h = hash(addr);; h++) {
    Obj **p = &map[h & (map_cap - 1)];
    if (!*p) return NULL;
    if (*p != TOMB && (I64)(*p)->addr == addr) return p;
  }
}

static Obj *asms;                  /* those with labels inside them */
static U8 lock;                    /* all this: any CPU may compile */

static Obj *at(I64 addr) {
  Obj **p = map_find(addr);
  if (p) return *p;
  Obj *ends = NULL;                /* a label may be behind the last byte: END-START is a size */
  for (Obj *o = asms; o; o = o->live_as) {
    if (o->freed || addr < (I64)o->addr || addr > (I64)o->addr + o->size) continue;
    if (addr < (I64)o->addr + o->size) return o;
    ends = o;
  }
  return ends;
}

Obj *obj_at(I64 addr) {
  spin_lock_bit(&lock, 0);
  Obj *o = at(addr);
  spin_unlock_bit(&lock, 0);
  return o;
}

/* ------------------------------------------------------------ objects */

/* The current folder: the program's Cd()s run while it is compiled, and a
 * string may be the name of a file in it. */
static char *cur_dir(void) {
  static char *last;
  U8 *dir = DirCur(NULL, NULL);
  if (!last || strcmp(last, (char *)dir)) last = host_need(strdup((char *)dir));
  Free(dir);
  return last;
}

Obj *obj_new(I64 kind, void *addr, I64 size, const void *bytes) {
  Obj *o = host_need(calloc(1, sizeof *o));
  o->kind = (U8)kind;
  o->addr = addr;
  o->size = size;
  o->program = obj_program;
  if (kind == OB_STR && o->program) o->file = cur_dir();
  if (bytes) {
    o->bytes = host_need(malloc(size ? size : 1));
    memcpy(o->bytes, bytes, size);
  }
  spin_lock_bit(&lock, 0);
  if (objs_num == objs_cap) {
    objs_cap = objs_cap ? objs_cap * 2 : 1 << 12;
    objs = host_need(realloc(objs, objs_cap * sizeof *objs));
  }
  o->idx = (U32)objs_num;
  objs[objs_num++] = o;
  map_put(o);
  spin_unlock_bit(&lock, 0);
  if (kind == OB_ASM) obj_labels(o);
  return o;
}

void obj_labels(Obj *o) {
  if (o->labels) return;
  spin_lock_bit(&lock, 0);
  o->labels = TRUE;
  o->live_as = asms;
  asms = o;
  spin_unlock_bit(&lock, 0);
}

Obj *obj_around(I64 addr) {
  Obj *res = NULL;
  spin_lock_bit(&lock, 0);
  for (I64 i = objs_num - 1; i >= 0 && !res; i--) {
    Obj *o = objs[i];
    if (!o->freed && (I64)o->addr <= addr && addr < (I64)o->addr + (o->size ? o->size : 1)) res = o;
  }
  spin_unlock_bit(&lock, 0);
  return res;
}

extern char __executable_start[], end[];

/* A number can look like an address below 4 GiB: so there must be something at it. */
Bool obj_is_address(I64 v) {
  if (v >= (I64)__executable_start && v < (I64)end) return TRUE;
  if (!heap_num_at(v)) return FALSE;
  return v >> 32 || is_block((void *)v) || obj_at(v) || obj_around(v);
}

/* Code that ran once and is gone: nothing refers to it. */
static void forget(Obj *o) {
  free(o->bytes);
  free(o->refs);
  o->bytes = NULL;
  o->refs = NULL;
  o->size = o->nrefs = o->cap = 0;
}

void obj_freed(void *addr) {
  spin_lock_bit(&lock, 0);
  Obj **p = map_find((I64)addr);
  if (p) {
    Obj *o = *p;
    o->freed = TRUE;
    *p = TOMB;
    if (o->kind == OB_CODE && !o->keep) forget(o);
  }
  spin_unlock_bit(&lock, 0);
}

ObjRef *obj_ref(Obj *o, I64 pos, I64 kind, Bool mem, I64 base, I64 add) {
  if (o->nrefs == o->cap) {
    o->cap = o->cap ? o->cap * 2 : 8;
    o->refs = host_need(realloc(o->refs, o->cap * sizeof *o->refs));
  }
  ObjRef *r = &o->refs[o->nrefs++];
  *r = (ObjRef){(U32)pos, (U8)kind, (U8)mem, NULL, base, add};
  if (kind >= RF_TASK) return r;
  if ((r->obj = obj_at(base))) {
    r->add += base - (I64)r->obj->addr;        /* an asm block's label */
    r->base = (I64)r->obj->addr;
  }
  return r;
}

/* The place code calls an extern function through, or finds an extern
 * variable by: &CHashFun.exe_addr, &CHashGlblVar.data_addr. */
Obj *obj_slot(I64 kind, void *addr, void *sym, const U8 *name) {
  Obj *o = obj_at((I64)addr);
  if (o && o->sym == sym) return o;
  o = obj_new(kind, addr, 8, NULL);
  o->sym = sym;
  o->name = host_need(strdup(name ? (const char *)name : "?"));
  return o;
}

void obj_str(I64 addr) {
  if (addr && !obj_at(addr)) obj_new(OB_STR, (void *)addr, (I64)strlen((const char *)addr) + 1, (void *)addr);
}

static char *src_file(CCmpCtrl *cc) {
  CLexFile *f = cc->lex_include_stk;
  return host_need(strdup(f && f->full_name ? (char *)f->full_name : ""));
}

void obj_name(Obj *o, CCmpCtrl *cc, const U8 *name) {
  if (!o || o->name) return;
  o->name = host_need(strdup((const char *)name));
  o->file = src_file(cc);
}

ObjInit *obj_init_add(Obj *code, CCmpCtrl *cc) {
  CLexFile *f = cc->lex_include_stk;
  ObjInit *i = host_need(malloc(sizeof *i));
  *i = (ObjInit){.code = code, .program = obj_program};
  i->nested = obj_depth > 0 || !(i->program || Fs == adam_task);
  i->file = src_file(cc);
  i->line = f ? f->line_num : 0;
  spin_lock_bit(&lock, 0);
  if (obj_inits_num == inits_cap) {
    inits_cap = inits_cap ? inits_cap * 2 : 256;
    obj_inits = host_need(realloc(obj_inits, inits_cap * sizeof *obj_inits));
  }
  obj_inits[obj_inits_num++] = i;
  spin_unlock_bit(&lock, 0);
  return i;
}

__thread I64 obj_depth;

/* The function of a call in a statement, by its name. */
static Bool calls(const Obj *code, const char *const *names) {
  for (I64 i = 0; i < code->nrefs; i++) {
    const Obj *o = code->refs[i].obj;
    if (!o || !o->name || (o->kind != OB_THUNK && o->kind != OB_CODE && o->kind != OB_FUN_SLOT)) continue;
    for (const char *const *n = names; *n; n++)
      if (!strcmp(o->name, *n)) return TRUE;
  }
  return FALSE;
}

/* ------------------------------------------------------------ the program, while it is compiled */

void obj_exe_add(I64 n) {
  if (obj_program) obj_exe += n;
}

static U32 walk_num;

/* The references of the code, and of the program's functions that it calls,
 * until see() says TRUE. */
static Bool walk1(Obj *o, Bool (*see)(ObjRef *r, void *arg), void *arg) {
  if (o->seen == walk_num) return FALSE;
  o->seen = walk_num;
  for (I64 i = 0; i < o->nrefs; i++) {
    ObjRef *r = &o->refs[i];
    if (see(r, arg)) return TRUE;
    Obj *to = r->obj;
    if (to && to->kind == OB_FUN_SLOT) {
      CHashFun *f = to->sym;
      to = Bt(&f->flags, Cf_EXTERN) ? NULL : obj_at((I64)f->exe_addr);
    }
    if (to && to->kind == OB_CODE && to->program && walk1(to, see, arg)) return TRUE;
  }
  return FALSE;
}

static Bool walk(Obj *o, Bool (*see)(ObjRef *r, void *arg), void *arg) {
  walk_num++;
  return walk1(o, see, arg);
}

static Bool see_call(ObjRef *r, void *names) {
  const Obj *o = r->obj;
  if (!o || !o->name || (o->kind != OB_THUNK && o->kind != OB_CODE && o->kind != OB_FUN_SLOT)) return FALSE;
  for (const char *const *n = names; *n; n++)
    if (!strcmp(o->name, *n)) return TRUE;
  return FALSE;
}

static Bool see_text(ObjRef *r, void *text) {
  return r->obj && r->obj->kind == OB_STR && r->obj->bytes && !strcmp((char *)r->obj->bytes, text);
}

/* It asks the user. */
static Bool asks(Obj *code) {
  static const char *const names[] = {"GetChar", "GetKey", "GetStr", "GetS", "GetI64", "GetF64", "GetMsg", "ScanMsg", "ScanKey",
                                      "ScanChar", "GetFileName", "GetDirName", "YorN", "PressAKey", "DocForm", "PopUpOk",
                                      "PopUpCancelOk", "PopUpNoYes", "PopUpMenu", "PopUpGetStr", "PopUpGetI64", "PopUpRangeI64",
                                      "PopUpGetF64", "PopUpRangeF64", "PopUpPickFile", "PopUpPickDir", NULL};
  return walk(code, see_call, (void *)names);
}

/* It sets how the compiler fills variables. */
static Bool sets_fill(const Obj *code) {
  for (I64 i = 0; i < code->nrefs; i++)
    if (code->refs[i].base == (I64)&sys_var_init_flag || code->refs[i].base == (I64)&sys_var_init_val) return TRUE;
  return FALSE;
}

/* Statements do what TempleOS needs to start, and those of a program are
 * the program.  These, though, are for the compiler too: what comes
 * after them would not compile without. */
Bool obj_stmt(CCmpCtrl *cc, Obj *code) {
  static const char *const now[] = {"Cd", "Option", "RegDft", "RegExe", "DefineLstLoad", "DefinePrint", "HashPublic", NULL};
  static const char *const reg[] = {"RegDft", "RegExe", NULL}, *const cd[] = {"Cd", NULL};
  ObjInit *i = obj_init_add(code, cc);
  code->keep = TRUE;
  i->done = !obj_program || i->nested || (calls(code, now) && !asks(code)) || sets_fill(code);
  if (obj_program && !i->nested) i->again = calls(code, reg) ? AGAIN_YES : calls(code, cd) ? AGAIN_FILES : AGAIN_NO;
  return i->done;
}

typedef struct Vars { Obj **v; I64 n; } Vars;

static Bool see_var(ObjRef *r, void *arg) {
  Vars *l = arg;
  if (r->base == (I64)&hc_mp_cnt) obj_cpus_now = TRUE;
  if (!r->obj || r->obj->kind != OB_DATA || !r->obj->program) return FALSE;
  for (I64 i = 0; i < l->n; i++)
    if (l->v[i] == r->obj) return FALSE;
  l->v = host_need(realloc(l->v, (l->n + 1) * sizeof *l->v));
  l->v[l->n++] = r->obj;
  return FALSE;
}

static Bool see_obj(ObjRef *r, void *o) { return r->obj == o; }

/* A variable that holds numbers, no pointers. */
static Bool is_plain_var(const Obj *o) {
  CHashGlblVar *g = o->name ? (CHashGlblVar *)HashFind((U8 *)o->name, Fs->hash_table, HTT_GLBL_VAR, 1) : NULL;
  if (!g || g->data_addr != o->addr || g->fun_ptr) return FALSE;
  const CHashClass *c = OptClassFwd(g->var_class);
  return c->type & HTT_INTERNAL_TYPE && !c->ptr_stars_cnt;
}

/* n=5; or something else that calls nothing and works with such variables. */
static Bool is_plain(const Obj *code) {
  for (I64 i = 0; i < code->nrefs; i++) {
    const ObjRef *r = &code->refs[i];
    if (r->kind == RF_REL32 || !r->mem || !r->obj || r->obj->kind != OB_DATA || !is_plain_var(r->obj)) return FALSE;
  }
  return TRUE;
}

static const char *name_of(const Obj *o) { return o->name ? o->name : "?"; }

static void cannot_ask(CCmpCtrl *cc, const char *name) {
  LexExcept(cc, MStrPrint((U8 *)"tosrun -o can't ask the user for '%s', which it needs here, at ", name));
}

/* A variable gets the value now that it would get when the program starts,
 * and the program has it from the start. */
static void init_now(CCmpCtrl *cc, ObjInit *in) {
  if (asks(in->code)) cannot_ask(cc, name_of(in->var));
  in->now = TRUE;
  obj_ready(cc, in->code);
  obj_depth++;
  I64 v = hc_call_code(in->code->addr);
  obj_depth--;
  if (in->conv == 1) v = (I64)i2f(v);
  else if (in->conv == 2) v = f2i((F64)v);
  memcpy(in->var->addr + in->off, &v, MinI64(in->size, 8));
  if (in->size == 8 && obj_is_address(v)) return;      /* not the same one in the program */
  if (!in->var->bytes) in->var->bytes = host_need(calloc(MaxI64(in->var->size, 1), 1));
  memcpy(in->var->bytes + in->off, &v, MinI64(in->size, 8));
  in->done = TRUE;
}

/* Some things are settled while the program is compiled: the size of an
 * array, a default argument, what #exe{} does.  The variables that they are
 * calculated from may wait for the program's start; not any more. */
void obj_ready(CCmpCtrl *cc, Obj *code) {
  if (!obj_program || !code || obj_depth) return;
  Vars l = {0};
  walk(code, see_var, &l);
  for (I64 i = 0; i < obj_inits_num; i++) {
    ObjInit *in = obj_inits[i];
    if (!in->program || in->done || in->now) continue;
    for (I64 k = 0; k < l.n; k++) {
      if (in->var ? in->var != l.v[k] : !walk(in->code, see_obj, l.v[k])) continue;
      if (in->var) init_now(cc, in);
      else if (is_plain(in->code)) {
        in->now = TRUE;
        obj_ready(cc, in->code);
        hc_call_code(in->code->addr);
      } else if (!l.v[k]->bytes && !l.v[k]->told) {
        l.v[k]->told = TRUE;
        host_log("tosrun: -o: %s,%ld: '%s' is needed here, but %s,%ld only sets it when the program runs",
                 (char *)cc->lex_include_stk->full_name, (long)cc->lex_include_stk->line_num, name_of(l.v[k]), in->file, (long)in->line);
      }
      break;
    }
  }
  free(l.v);
}

/* #exe{} has run this code: what it did to the program's variables is what
 * they start with. */
void obj_exe_done(Obj *code) {
  if (!obj_program || !obj_exe || obj_depth) return;
  Vars l = {0};
  walk(code, see_var, &l);
  for (I64 i = 0; i < l.n; i++) {
    Obj *o = l.v[i];
    if (o->freed || !o->size) continue;
    Bool plain = is_plain_var(o);
    if (!o->bytes) o->bytes = host_need(calloc(o->size, 1));
    for (I64 k = 0; k < o->size; k += 8) {
      I64 n = MinI64(8, o->size - k), v = 0;
      if (!memcmp(o->bytes + k, o->addr + k, n)) continue;
      memcpy(&v, o->addr + k, n);
      if (plain || !obj_is_address(v)) memcpy(o->bytes + k, &v, n);
      else if (!o->told) {
        o->told = TRUE;
        host_log("tosrun: -o: '%s' gets an address in #exe{}, which the program can't keep", name_of(o));
      }
    }
  }
  free(l.v);
}

/* DefinePrint() in a function that a statement of the program's calls. */
Bool obj_define(CCmpCtrl *cc, const U8 *name) {
  static const char *const defs[] = {"DefinePrint", "DefineLoad", "DefineLstLoad", NULL};
  for (I64 i = 0; i < obj_inits_num; i++) {
    ObjInit *in = obj_inits[i];
    if (!in->program || in->var || in->done || in->now || !walk(in->code, see_call, (void *)defs) ||
        !walk(in->code, see_text, (void *)name))
      continue;
    if (asks(in->code)) cannot_ask(cc, (char *)name);
    in->now = TRUE;
    obj_ready(cc, in->code);
    obj_depth++;
    hc_call_code(in->code->addr);
    obj_depth--;
    return TRUE;
  }
  return FALSE;
}

void obj_dft_add(void *member, I64 base, I64 addr, CHashClass *cls) {
  Obj *o = obj_new(OB_DFT, member, 0, NULL);
  o->sym = cls;
  obj_ref(o, 0, RF_ABS64, FALSE, base, addr - base);
}

Obj *obj_dft(void *member) {
  Obj *o = obj_at((I64)member);
  return o && o->kind == OB_DFT ? o : NULL;
}
