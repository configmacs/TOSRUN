/* linkdata.c --- tosrun -o: what a program's text speaks of.
 *
 * TempleOS programs do not only run code, they read text as well: DolDoc's
 * commands, menus, the registry and PopUp() go through the lexer, some
 * through the whole compiler, while the program runs.  These look up
 * names, and no code refers to what they find.  So the words in the
 * program's strings are looked up here, in this TOSRUN's tables, as they
 * would be if the program ran in it; what they name goes into the program,
 * with a copy of its entry for the program's own table.
 *
 * A word may also be plain English.  Functions and variables come in only
 * where the text looks like code that uses them, or when the program has
 * them anyway.
 *
 * Strings name files, too: those that are there go into the program
 * (kernel/file.c finds them where the host has none of that name). */
#include "../tosrun.h"
#include "../kernel/kernel.h"
#include "../hc/hc.h"
#include "host.h"
#include "link.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>

/* ------------------------------------------------------------ words */

enum {
  W_SEEN = 1,                      /* it is in a string of the program's */
  W_WHOLE = 2,                     /* ... which says nothing else */
  W_FUN = 4, W_VAR = 8,            /* it stands where a function's name, or a variable's, does */
  W_LOOKED = 16,                   /* found[] is set */
  W_CALL = 32                      /* a string of HolyC's that says nothing else: CallExtStr() */
};

typedef struct Word {
  struct Word *next;               /* in its bucket */
  U8 how;                          /* W_ */
  U8 in[2];                        /* found[] is in the program */
  CHash *found[2];                 /* what it names for Adam, and for the program */
  Sec *str;                        /* the word itself, as a constant */
  Sec *from;                       /* the text that has it: for TOSRUN_LINK=why: */
  I64 len, declared;               /* declared: in that text, by itself */
  char text[];
} Word;

static Word *buckets[4096], **words;
static I64 nwords, capwords;

static Word *word_get(const char *s, I64 len) {
  U32 h = 5381;
  for (I64 i = 0; i < len; i++) h = h * 33 + (U8)s[i];
  Word **b = &buckets[h % ARRAY_LEN(buckets)], *w;
  for (w = *b; w; w = w->next)
    if (w->len == len && !memcmp(w->text, s, len)) return w;
  w = host_need(calloc(1, sizeof *w + len + 1));
  memcpy(w->text, s, len);
  w->len = len;
  w->next = *b;
  *b = w;
  if (nwords == capwords) words = host_need(realloc(words, (capwords = capwords ? 2 * capwords : 1024) * sizeof *words));
  return words[nwords++] = w;
}

static Bool ident(I64 ch) { return ch == '_' || ch >= 128 || isalnum((int)ch); }

/* Does s[b..e) stand where code has a variable?  Next to an operator, and
 * not as in a sentence, with a space after it. */
static Bool like_var(const U8 *s, I64 size, I64 b, I64 e) {
  I64 prev = b ? s[b - 1] : 0, next = e < size ? s[e] : 0, then = e + 1 < size ? s[e + 1] : 0;
  if (next == '.') return ident(then) && !isdigit((int)then);
  if (next == '-') return then == '>' || then == '-' || then == '=';
  if (next && strchr("=[+*<>|^&", (int)next)) return TRUE;
  if (prev && strchr("=+*<>|^&![", (int)prev)) return TRUE;
  if (prev == '(' || prev == ',') return next == ')' || next == ',';
  return FALSE;
}

/* Is the word at s[b..) one that the text declares, "I64 Name("?  Then it
 * is not TempleOS's. */
static Bool declared(const U8 *s, I64 b) {
  static const char *const no[] = {"return", "else", "do", "case", "in", "try", "catch", "lock", "goto", NULL};
  I64 e = b, a;
  while (e && s[e - 1] == '*') e--;
  if (!e || s[e - 1] != ' ') return FALSE;
  while (e && s[e - 1] == ' ') e--;
  for (a = e; a && ident(s[a - 1]); a--) {}
  if (a == e || isdigit(s[a])) return FALSE;
  for (const char *const *n = no; *n; n++)
    if ((I64)strlen(*n) == e - a && !memcmp(*n, s + a, e - a)) return FALSE;
  Word *type = word_get((const char *)s + a, e - a);
  CHash *h = HashFind((U8 *)type->text, Fs->hash_table, HTT_CLASS | HTT_INTERNAL_TYPE, 1);
  return h != NULL;
}

/* The words in a text that the program may read. */
static void read_text(const U8 *s, I64 size, Sec *from) {
  static I64 texts;
  texts++;
  for (I64 i = 0; i < size;) {     /* first, those that it declares */
    if (!ident(s[i])) {
      i++;
      continue;
    }
    I64 b = i;
    while (i < size && ident(s[i])) i++;
    if (!isdigit(s[b]) && declared(s, b)) word_get((const char *)s + b, i - b)->declared = texts;
  }
  for (I64 i = 0; i < size;) {
    if (!ident(s[i])) {
      i++;
      continue;
    }
    I64 b = i;
    while (i < size && ident(s[i])) i++;
    if (isdigit(s[b])) continue;
    Word *w = word_get((const char *)s + b, i - b);
    I64 n = i;
    while (n < size && s[n] == ' ') n++;
    I64 how = w->how;
    w->how |= W_SEEN;
    if ((!b || !s[b - 1]) && (i == size || !s[i])) w->how |= W_WHOLE | (from->text == TEXT_HC ? W_CALL : 0);
    if (w->declared != texts) {
      if ((n < size && (s[n] == '(' || s[n] == ';')) || (b && s[b - 1] == '&')) w->how |= W_FUN;
      if ((n < size && (s[n] == '=' || s[n] == ';')) || like_var(s, size, b, i)) w->how |= W_VAR;
    }
    if (w->how != how) w->from = from;
  }
}

/* The same for the text of a document: what it says is for people, but its
 * commands may have code (macros, menus) and names of #defines. */
static void read_doc(const U8 *s, I64 size, Sec *from) {
  for (I64 i = 0; i < size; i++) {
    if (s[i] != '$') continue;
    I64 b = i++;
    while (i < size && s[i] != '$') i++;
    if (i < size && i > b + 1 && memcmp(s + b, "$LK", 3)) read_text(s + b, i + 1 - b, from);
  }
}

/* ------------------------------------------------------------ copies of table entries */

/* What there is a copy of, by address. */
static struct Copy { struct Copy *next; const void *of; Sec *sec; } *copies[4096];

static Sec **copy_of(const void *p) {
  struct Copy **b = &copies[((U64)p >> 3) * 0x9E3779B1u % ARRAY_LEN(copies)], *c;
  for (c = *b; c; c = c->next)
    if (c->of == p) return &c->sec;
  c = host_need(calloc(1, sizeof *c));
  c->of = p;
  c->next = *b;
  *b = c;
  return &c->sec;
}

static void *dup_bytes(const void *p, I64 n) {
  void *b = host_need(malloc(n));
  memcpy(b, p, n);
  return b;
}

/* The pointer at s+pos is to to+add. */
static void ref(Sec *s, I64 pos, Sec *to, I64 add) {
  if (!to) return;
  rel_new(s, pos, R_X86_64_64, to, NULL, add);
  if (s->live) need(to, s);
}

static Sec *str_sec(const U8 *st) {
  if (!st) return NULL;
  Word *w = word_get((const char *)st, (I64)strlen((const char *)st));
  if (!w->str) w->str = sec_new(w->text, "", SEG_RODATA, w->len + 1, 1, (U8 *)w->text);
  return w->str;
}

static Sec *class_sec(CHashClass *c);
static Sec *fun_sec(CHashFun *f, I64 n);

/* c may be a pointer's class, one of the entries that follow the class's
 * own, and the class may be a function's. */
static void class_ref(Sec *s, I64 pos, CHashClass *c) {
  if (!c) return;
  CHashClass *b = cls_base(c);
  ref(s, pos, cls_is_fun(c) ? fun_sec((CHashFun *)b, PTR_STARS_NUM + 1) : class_sec(b), (U8 *)c - (U8 *)b);
}

static void dim_ref(Sec *s, I64 pos, const CArrayDim *d) {
  for (; d; d = d->next, pos = offsetof(CArrayDim, next)) {
    CArrayDim *n = dup_bytes(d, sizeof *d);
    n->next = NULL;
    Sec *to = sec_new("dimension", "", SEG_RODATA, sizeof *n, 8, (U8 *)n);
    ref(s, pos, to, 0);
    s = to;
  }
}

static Sec *t_syms, *t_own, *t_dfts;

/* The default value v is for an argument that was compiled in this TOSRUN.
 * Its value here is of no use to the program if it is an address, or if it
 * comes from a variable: then rt_dfts_set() does it. */
static void dft_ref(Sec *s, CMemberLst *m, CMemberLst *n) {
  const I64 pos = offsetof(CMemberLst, dft_val);
  Obj *var = obj_dft(m), *o;
  if (m->flags & (MLF_STR_DFT_AVAILABLE | MLF_LASTCLASS)) {
    n->dft_val = 0;
    o = obj_at(m->dft_val);
    ref(s, pos, o && o->kind == OB_STR ? obj_sec(o) : str_sec((U8 *)m->dft_val), 0);
  } else if (var) {
    const ObjRef *r = var->refs;
    I64 off = 0, at = t_dfts->size;
    Sec *to = r->obj ? obj_sec(r->obj) : addr_sec(r->base, &off, TRUE);
    if (!var->sym) {
      n->dft_val = 0;
      ref(s, pos, to, off + r->add);
      return;
    }
    CHashClass *c = OptClassFwd(var->sym);
    I64 conv = cls_size(c) | (I64)(c->ptr_stars_cnt || cls_is_unsigned(c)) << 8;
    n->dft_val = 0;
    memcpy(room(t_dfts, 24) + 16, &conv, 8);
    ref(t_dfts, at, s, pos);
    ref(t_dfts, at + 8, to, off + r->add);
  }
}

static Sec *member_sec(CMemberLst *m) {
  Sec **p = copy_of(m);
  if (*p) return *p;
  CMemberLst *n = dup_bytes(m, sizeof *m);
  Sec *s = *p = sec_new((char *)m->str, "", SEG_DATA, sizeof *n, 8, (U8 *)n);
  n->next = n->left = n->right = n->left_class_base = n->right_class_base = NULL;
  n->str = n->static_data = NULL;
  n->member_class = n->member_class_base = NULL;
  n->meta = NULL;
  n->use_cnt = 0;
  n->dim.next = NULL;
  n->fun_ptr = NULL;
  ref(s, offsetof(CMemberLst, str), str_sec(m->str), 0);
  class_ref(s, offsetof(CMemberLst, member_class), m->member_class);
  class_ref(s, offsetof(CMemberLst, fun_ptr), (CHashClass *)m->fun_ptr);
  dim_ref(s, offsetof(CMemberLst, dim), m->dim.next);
  Sec *at = s;
  I64 pos = offsetof(CMemberLst, meta);
  for (CMemberLstMeta *e = m->meta; e; e = e->next) {
    CMemberLstMeta *f = dup_bytes(e, sizeof *e);
    Sec *to = sec_new("format", "", SEG_RODATA, sizeof *f, 8, (U8 *)f);
    f->next = NULL;
    f->str = NULL;
    ref(to, offsetof(CMemberLstMeta, str), str_sec(e->str), 0);
    if (e->flags & MLMF_IS_STR) {
      f->user_data = 0;
      ref(to, offsetof(CMemberLstMeta, user_data), str_sec((U8 *)e->user_data), 0);
    } else if (obj_is_address(e->user_data)) {
      I64 off;
      Obj *o = obj_at(e->user_data);          /* output_fun &Name */
      Sec *what = addr_sec(e->user_data, &off, o && (I64)o->addr == e->user_data);
      if (what) f->user_data = 0;
      ref(to, offsetof(CMemberLstMeta, user_data), what, off);
    }
    ref(at, pos, to, 0);
    at = to;
    pos = offsetof(CMemberLstMeta, next);
  }
  if (m->flags & (MLF_DFT_AVAILABLE | MLF_LASTCLASS)) dft_ref(s, m, n);
  return s;
}

/* What is common to all kinds of entries. */
static void entry_clear(CHashSrcSym *h) {
  h->next = NULL;
  h->str = h->src_link = h->idx = h->import_name = NULL;
  h->use_cnt = 0;
  h->dbg_info = NULL;
  h->ie_lst = NULL;
}

/* Entries i of the class c's, in s, whose bytes are d. */
static void class_entry(Sec *s, I64 pos, CHashClass *c, CHashClass *d) {
  entry_clear((CHashSrcSym *)d);
  d->member_lst_and_root = d->member_class_base_root = d->last_in_member_lst = NULL;
  d->base_class = d->fwd_class = NULL;
  ref(s, pos + offsetof(CHashClass, str), str_sec(c->str), 0);
  class_ref(s, pos + offsetof(CHashClass, base_class), c->base_class);
  class_ref(s, pos + offsetof(CHashClass, fwd_class), c->fwd_class);
}

/* The classes that are in the program.  A class has only the members that
 * its text names, or all if it names the class for itself, as DocForm()
 * wants it. */
static struct Class { CHashClass *c; Sec *sec; Bool all; } *classes;
static I64 nclasses, capclasses;

static Sec *class_sec(CHashClass *c) {
  Sec **p = copy_of(c);
  if (*p) return *p;
  const I64 n = PTR_STARS_NUM + 1;
  CHashClass *d = dup_bytes(c, n * sizeof *c);
  Sec *s = *p = sec_new(c->str ? (char *)c->str : "class", "", SEG_DATA, n * sizeof *c, 8, (U8 *)d);
  if (nclasses == capclasses) classes = host_need(realloc(classes, (capclasses = capclasses ? 2 * capclasses : 256) * sizeof *classes));
  classes[nclasses++] = (struct Class){c, s, FALSE};
  for (I64 i = 0; i < n; i++) class_entry(s, i * sizeof *c, c + i, d + i);
  return s;
}

/* The members of c that are in the program, in a list and a tree, as
 * member_add() makes them. */
static void members_join(Sec *s, CHashClass *c) {
  typedef struct Node { struct Node *left, *right; CMemberLst *m; Sec *sec; } Node;
  Node *root = NULL, *last = NULL;
  for (CMemberLst *m = c->member_lst_and_root; m; m = m->next) {
    Sec *in = *copy_of(m);
    if (!in) continue;
    Node *n = host_need(calloc(1, sizeof *n)), **at = &root;
    *n = (Node){.m = m, .sec = in};
    Node *up = NULL;
    Bool left = FALSE;
    while (*at) {
      up = *at;
      left = StrCmp(up->m->str, m->str) <= 0;
      at = left ? &up->left : &up->right;
    }
    *at = n;
    if (up)
      ref(up->sec, left ? offsetof(CMemberLst, left) : offsetof(CMemberLst, right), in, 0);
    else
      ref(s, offsetof(CHashClass, member_lst_and_root), in, 0);
    if (last) ref(last->sec, offsetof(CMemberLst, next), in, 0);
    last = n;
  }
  if (last) ref(s, offsetof(CHashClass, last_in_member_lst), last->sec, 0);
  else ref(s, offsetof(CHashClass, last_in_member_lst), s, offsetof(CHashClass, member_lst_and_root));
}

/* The function f, or, with n entries, a function as a type. */
static Sec *fun_sec(CHashFun *f, I64 n) {
  Sec **p = copy_of((U8 *)f + (n > 1));
  if (*p) return *p;
  CHashFun *d = dup_bytes(f, n * sizeof *f);
  Sec *s = *p = sec_new(f->str ? (char *)f->str : "function", "", SEG_DATA, n * sizeof *f, 8, (U8 *)d);
  for (I64 i = 0; i < n; i++) {
    class_entry(s, i * sizeof *f, (CHashClass *)(f + i), (CHashClass *)(d + i));
    d[i].return_class = NULL;
    d[i].ext_lst = NULL;
    class_ref(s, i * sizeof *f + offsetof(CHashFun, return_class), f[i].return_class);
  }
  for (CMemberLst *m = f->member_lst_and_root; m; m = m->next) member_sec(m);
  members_join(s, (CHashClass *)f);
  if (n == 1 && !Bt(&f->flags, Ff_INTERNAL)) {
    I64 off;
    Sec *code = addr_sec((I64)f->exe_addr, &off, TRUE);
    d->exe_addr = NULL;
    ref(s, offsetof(CHashFun, exe_addr), code, off);
  }
  return s;
}

static Sec *var_sec(CHashGlblVar *g) {
  CHashGlblVar *d = dup_bytes(g, sizeof *g);
  Sec *s = sec_new((char *)g->str, "", SEG_DATA, sizeof *d, 8, (U8 *)d);
  I64 off;
  entry_clear((CHashSrcSym *)d);
  d->flags |= GVF_ALIAS;           /* its data is not from a heap */
  d->var_class = NULL;
  d->fun_ptr = NULL;
  d->dim.next = NULL;
  d->data_addr = NULL;
  d->data_addr_rip = 0;
  ref(s, offsetof(CHashGlblVar, str), str_sec(g->str), 0);
  class_ref(s, offsetof(CHashGlblVar, var_class), g->var_class);
  class_ref(s, offsetof(CHashGlblVar, fun_ptr), (CHashClass *)g->fun_ptr);
  dim_ref(s, offsetof(CHashGlblVar, dim), g->dim.next);
  Sec *data = addr_sec((I64)g->data_addr, &off, TRUE);
  ref(s, offsetof(CHashGlblVar, data_addr), data, off);
  return s;
}

/* A label of an asm block. */
static Sec *label_sec(CHashExport *h) {
  CHashExport *d = dup_bytes(h, sizeof *h);
  Sec *s = sec_new((char *)h->str, "", SEG_DATA, sizeof *d, 8, (U8 *)d);
  I64 off;
  entry_clear((CHashSrcSym *)d);
  ref(s, offsetof(CHashExport, str), str_sec(h->str), 0);
  Sec *to = addr_sec(h->val, &off, TRUE);
  if (to) d->val = 0;              /* else it is a number */
  ref(s, offsetof(CHashExport, val), to, off);
  return s;
}

static Sec *define_sec(CHashDefineStr *h) {
  CHashDefineStr *d = dup_bytes(h, sizeof *h);
  Sec *s = sec_new((char *)h->str, "", SEG_DATA, sizeof *d, 8, (U8 *)d);
  entry_clear((CHashSrcSym *)d);
  d->data = NULL;
  d->sub_idx = NULL;
  ref(s, offsetof(CHashDefineStr, str), str_sec(h->str), 0);
  if (h->cnt < 0) {
    ref(s, offsetof(CHashDefineStr, data), str_sec(h->data), 0);
    read_text(h->data, (I64)strlen((char *)h->data), s);
    return s;
  }
  const U8 *e = h->data;           /* a list: strings, and an empty one */
  while (*e) e += strlen((char *)e) + 1;
  Sec *data = sec_new((char *)h->str, "", SEG_RODATA, e + 1 - h->data, 1, dup_bytes(h->data, e + 1 - h->data));
  Sec *idx = sec_new((char *)h->str, "", SEG_RODATA, 8 * h->cnt, 8, host_need(calloc(h->cnt + 1, 8)));
  ref(s, offsetof(CHashDefineStr, data), data, 0);
  ref(s, offsetof(CHashDefineStr, sub_idx), idx, 0);
  for (I64 i = 0; i < h->cnt; i++) ref(idx, 8 * i, data, h->sub_idx[i] - h->data);
  read_text(h->data, e - h->data, s);        /* the names of colors, for $$FG,...$$ */
  return s;
}

/* ------------------------------------------------------------ what goes in */

static Bool lexer, compiler;       /* the program has them */

/* The entry a word names: for the program, in the tables of the task that
 * compiled it, and for Adam's code. */
static void word_look(Word *w) {
  const I64 mask = HTT_DEFINE_STR | HTT_CLASS | HTT_INTERNAL_TYPE | HTT_FUN | HTT_GLBL_VAR;
  CHashTable *t = Fs->hash_table;
  for (; t && t != adam_task->hash_table && !w->found[1]; t = t->next)
    w->found[1] = HashSingleTableFind((U8 *)w->text, t, mask | HTT_EXPORT_SYS_SYM, 1);
  w->found[0] = HashFind((U8 *)w->text, adam_task->hash_table, mask, 1);
  w->how |= W_LOOKED;
}

static Bool code_like(const Word *w, I64 how, I64 addr) {
  I64 off;
  if (w->how & how) return TRUE;
  Sec *s = addr_sec(addr, &off, FALSE);
  return s && s->live;
}

/* The copy of the entry, if it is time for that. */
static Sec *word_entry(const Word *w, CHash *h) {
  if (h->type & HTT_DEFINE_STR) return lexer || w->how & W_WHOLE ? define_sec((CHashDefineStr *)h) : NULL;
  if (h->type & (HTT_CLASS | HTT_INTERNAL_TYPE)) {
    if (Bt(&((CHashClass *)h)->flags, Cf_EXTERN) || !(compiler || w->how & W_WHOLE)) return NULL;
    return class_sec((CHashClass *)h);
  }
  if (!compiler) return NULL;
  if (h->type & HTT_FUN) {
    CHashFun *f = (CHashFun *)h;
    if (Bt(&f->flags, Cf_EXTERN)) return NULL;
    if (Bt(&f->flags, Ff_INTERNAL) ? !(w->how & W_FUN) : !code_like(w, W_FUN, (I64)f->exe_addr)) return NULL;
    return fun_sec(f, 1);
  }
  if (h->type & HTT_EXPORT_SYS_SYM)
    return !(h->type & HTF_UNRESOLVED) && code_like(w, W_FUN | W_VAR, ((CHashExport *)h)->val) ? label_sec((CHashExport *)h) : NULL;
  CHashGlblVar *g = (CHashGlblVar *)h;
  if (g->flags & GVF_EXTERN || !g->data_addr || !code_like(w, W_VAR, (I64)g->data_addr)) return NULL;
  I64 off;
  Sec *var = w->how & W_VAR ? addr_sec((I64)g->data_addr, &off, TRUE) : NULL;
  if (var) var->hc_ref = TRUE;          /* the text is HolyC code that uses it: with its set-up */
  return var_sec(g);
}

/* CallExtStr("Name"): the program needs the function, not its entry. */
static Bool word_call(Word *w) {
  Bool more = FALSE;
  if (!(w->how & W_LOOKED)) word_look(w);
  for (I64 i = 0; i < 2; i++) {
    CHashFun *f = (CHashFun *)w->found[i];
    I64 off;
    if (!f || !(f->type & HTT_FUN) || Bt(&f->flags, Cf_EXTERN) || Bt(&f->flags, Ff_INTERNAL)) continue;
    Sec *s = addr_sec((I64)f->exe_addr, &off, TRUE);
    if (!s || s->live) continue;
    need(s, w->from);
    more = TRUE;
  }
  return more;
}

static Bool word_enter(Word *w) {
  Bool more = FALSE;
  if (!(w->how & W_LOOKED)) word_look(w);
  for (I64 i = 0; i < 2; i++) {
    if (!w->found[i] || w->in[i]) continue;
    Sec *s = word_entry(w, w->found[i]), *t = i ? t_own : t_syms;
    if (!s) continue;
    I64 at = t->size;
    room(t, 8);
    need(s, w->from);
    ref(t, at, s, 0);
    w->in[i] = more = TRUE;
  }
  return more;
}

static Bool class_members(struct Class *k) {
  Bool more = FALSE;
  if (k->c->str) {
    const Word *w = word_get((char *)k->c->str, (I64)strlen((char *)k->c->str));
    if (w->how & W_WHOLE && !(k->c->type & HTT_INTERNAL_TYPE)) k->all = TRUE;
  }
  for (CMemberLst *m = k->c->member_lst_and_root; m; m = m->next) {
    if (*copy_of(m) || !(k->all || word_get((char *)m->str, (I64)strlen((char *)m->str))->how & W_SEEN)) continue;
    Sec *s = k->sec;               /* classes[] may move */
    need(member_sec(m), s);
    more = TRUE;
  }
  return more;
}

/* The compiler's own pointers to the types it knows. */
static void types_set(void) {
#define V(name) {#name, &name, 1}
  static const struct { const char *name; CHashClass **v; I64 n; } vars[] = {
      {"ht_types", ht_types, RT_RTS_NUM}, V(ht_u0), V(ht_i64), V(ht_u64), V(ht_f64), V(ht_u8), V(ht_i8), V(ht_bool), V(ht_i16),
      V(ht_u16), V(ht_i32), V(ht_u32)};
#undef V
  for (size_t i = 0; i < ARRAY_LEN(vars); i++) {
    Sec *s = sym_sec(vars[i].name);
    if (!s || !s->live || s->nrels) continue;
    s->seg = SEG_DATA;
    s->bytes = host_need(calloc(vars[i].n, 8));
    for (I64 k = 0; k < vars[i].n; k++) class_ref(s, 8 * k, vars[i].v[k]);
  }
}

/* ------------------------------------------------------------ files */

U8 *link_dir, *link_cd;            /* the program's folder, and the current one when it was compiled */
static Sec *t_files, *t_dir;
static Bool said_files;

/* The folders of a program are those of TOSRUN, with one difference: the one
 * its source is in is the one that it is started in, wherever that may be
 * (t_dir; file.c, host_resolve2()). */
static const char *in_dir(const char *name) {
  I64 n = (I64)strlen((char *)link_dir);
  if (link_dir[n - 1] == '/') n--;
  return !strncasecmp(name, (char *)link_dir, n) && name[n] == '/' ? name + n : NULL;
}

/* name: "C:/Doc/X.DD.Z", or a folder, "D:/Src/"; data malloc'ed. */
static void file_entry(const char *name, const U8 *data, I64 size, I64 datetime, Sec *from) {
  I64 at = t_files->size;
  I64 *e = (I64 *)room(t_files, 32);
  e[2] = size;
  e[3] = datetime;
  need(str_sec((U8 *)name), from);
  ref(t_files, at, str_sec((U8 *)name), 0);
  if (data) ref(t_files, at + 8, sec_new(name, "", SEG_RODATA, size, 16, data), 0);
}

static Bool file_known(const char *name) {
  static char **known;
  static I64 n;
  for (I64 i = 0; i < n; i++)
    if (!strcasecmp(known[i], name)) return TRUE;
  known = host_need(realloc(known, (n + 1) * sizeof *known));
  known[n++] = host_need(strdup(name));
  return FALSE;
}

/* The texts of these files: code matters if the program has the compiler. */
static struct TextFile { U8 *s; I64 size; Sec *from; Bool doc, read; } *file_texts;
static I64 nfile_texts;

static void file_names(const U8 *s, I64 size, Bool own, Sec *from);

/* The file full, a whole TempleOS name; own: the program wants it, not
 * Adam's code; from: the text that names it. */
static void file_add(const char *full, I64 datetime, Bool own, Sec *from) {
  if (file_known(full)) return;
  U8 *host = host_path((U8 *)full);
  I64 size = 0;
  U8 *b = host ? host_file_get((char *)host, &size) : NULL;
  Free(host);
  if (!b) return;
  const char *rel = in_dir(full);
  if (rel) {
    char *name;
    if (asprintf(&name, "D:%s", rel) < 0) host_die("-o: no memory");
    file_entry(name, b, size, datetime, from);
    free(name);
  }
  if (!rel || *full != 'D') file_entry(full, b, size, datetime, from);
  if (own || tosrun_verbose) {
    host_log(said_files ? "tosrun:   %s" : "tosrun: the program has these files in it:\ntosrun:   %s", full);
    said_files = TRUE;
  }
  if (FilesFindMatch((U8 *)full, (U8 *)"*.HC*;*.HH*;*.IN*;*.PRJ*;*.DD*;*.TXT*", 0)) {
    U8 *text = FileRead((U8 *)full, &size, NULL);
    if (text) {
      size = (I64)strnlen((char *)text, size);     /* a DolDoc file: up to its pictures */
      if (own) tools_text(text, size);
      file_texts = host_need(realloc(file_texts, (nfile_texts + 1) * sizeof *file_texts));
      file_texts[nfile_texts++] =
          (struct TextFile){text, size, str_sec((U8 *)full), FilesFindMatch((U8 *)full, (U8 *)"*.DD*;*.TXT*", 0), FALSE};
      file_names(text, size, own, str_sec((U8 *)full));
    }
  }
}

/* A string that may be a file's name.  Adam's code starts in ::/. */
static void file_name(const char *s, I64 len, Bool own, Sec *from) {
  static const char *const no[] = {"~", "::/Home", "C:/Home", NULL};       /* the user's */
  char name[256];
  Bool like = FALSE;
  if (len < 3 || len >= (I64)sizeof name) return;
  if (!own && s[len - 1] == '*' && !strncmp(s, "/Adam/", 6)) {     /* GodInit() */
    CDirEntry *de = FilesFind(MStrPrint((U8 *)"::%s", (I64)s), 0);
    for (; de; de = de->next) file_add((char *)de->full_name, de->datetime, own, from);
    return;
  }
  for (I64 i = 0, part = 0; i < len; i++) {
    if (s[i] == '/' ? (part = 0) : ++part >= CDIR_FILENAME_LEN) return;
    const Bool drive = s[i] == ':' && (i == 1 || (!i && s[1] == ':'));      /* D:/ or ::/ */
    if (!Bt(char_bmp_filename, s[i]) && s[i] != '/' && !drive) return;
    if (strchr("./:", s[i])) like = TRUE;
  }
  if (!like) return;
  for (const char *const *n = no; *n; n++)
    if (!strncmp(s, *n, strlen(*n))) return;
  while (len > 3 && s[len - 1] == '/') len--;      /* a folder */
  if (s[len - 1] == '/') return;
  memcpy(name, s, len);
  name[len] = 0;
  if (!own && strncmp(name, "::/", 3)) return;
  const U8 *const dirs[] = {from && from->obj && from->obj->file ? (U8 *)from->obj->file : link_cd, link_cd, link_dir};
  for (I64 i = 0; i < 3; i++) {
    CDirEntry de;
    U8 *full = name[1] == ':' ? StrNew((U8 *)name, NULL)
               : *name == '/' ? MStrPrint((U8 *)"%c:%s", (I64)*dirs[i], (I64)name)
                              : MStrPrint((U8 *)"%s/%s", (I64)dirs[i], (I64)name);
    if (FileFind(full, &de, FUF_Z_OR_NOT_Z)) {
      const Bool home = !strncmp((char *)de.full_name, "C:/Home/", 8) && !in_dir((char *)de.full_name);
      if (!(de.attr & RS_ATTR_DIR)) {
        if (!home) file_add((char *)de.full_name, de.datetime, own, from);
      } else if (home) {
      } else if (own && !in_dir((char *)de.full_name) && !file_known((char *)de.full_name))
        file_entry(strcat(strcpy(name, (char *)de.full_name), "/"), NULL, 0, 0, from);
      Free(de.full_name);
    }
    Free(full);
    if (name[1] == ':') break;
  }
}

/* Names in quotes in a file's text. */
static void file_names(const U8 *s, I64 size, Bool own, Sec *from) {
  for (I64 i = 0; i < size; i++) {
    if (s[i] != '"') continue;
    I64 e = i + 1;
    while (e < size && s[e] != '"' && s[e] != '\n') e++;
    if (e < size && s[e] == '"') file_name((char *)s + i + 1, e - i - 1, own, from);
    i = e;
  }
}

/* --embed: a host file, or all that a folder has. */
static void embed(const char *path) {
  struct stat st;
  if (stat(path, &st)) host_die("--embed %s: %s", path, strerror(errno));
  if (S_ISDIR(st.st_mode)) {
    DIR *d = opendir(path);
    struct dirent *e;
    while (d && (e = readdir(d))) {
      char *p;
      if (*e->d_name == '.' || asprintf(&p, "%s/%s", path, e->d_name) < 0) continue;
      embed(p);
      free(p);
    }
    if (d) closedir(d);
    return;
  }
  U8 *full = drive_name(path);
  if (!full) host_die("--embed %s: it is in none of the mounted folders", path);
  file_add((char *)full, unix2cdate(st.st_mtim.tv_sec, st.st_mtim.tv_nsec), TRUE, NULL);
  Free(full);
}

/* ------------------------------------------------------------ choose() in link.c calls these */

void data_start(void) {
  t_syms = def_table("rt_syms", SEG_RODATA);
  t_own = def_table("rt_own", SEG_RODATA);
  t_dfts = def_table("rt_dfts", SEG_RODATA);
  t_files = def_table("rt_files", SEG_RODATA);
  t_dir = def_table("rt_dir", SEG_RODATA);
  if (!link_dir) link_dir = link_cd = (U8 *)"D:/";
  const char *dir = *link_dir == 'D' && link_dir[3] ? (char *)link_dir + 2 : "";
  strcpy((char *)room(t_dir, (I64)strlen(dir) + 1), dir);
  if (*dir) {                      /* so that the folders above it are there */
    char *name;
    if (asprintf(&name, "%s/", link_dir) < 0) host_die("-o: no memory");
    file_entry(name, NULL, 0, 0, NULL);
    free(name);
  }
}

/* A format with %F, which prints a file. */
static Bool prints_file(const U8 *s, I64 size) {
  for (I64 i = 0; i < size; i++) {
    if (s[i] != '%') continue;
    while (++i < size && s[i] && strchr("-0123456789.*,$'/h?", s[i]));
    if (i < size && s[i] == 'F') return TRUE;
  }
  return FALSE;
}

Bool data_round(void) {
  Bool more = FALSE;
  Sec *read = sym_sec("FileRead");
  for (I64 i = 0; !read->live && i < nsecs; i++) {
    Sec *s = secs[i];
    if (!s->live || s->text != TEXT_HC || s->fmt_read) continue;
    s->fmt_read = TRUE;
    if (!prints_file(s->bytes, s->size)) continue;
    need(read, s);
    need_all();
    more = TRUE;
  }
  if (live("rt_drives")) {         /* it can read files */
    static Bool first = TRUE;
    for (I64 i = 0; first && i < opts.nembeds; i++) embed(opts.embeds[i]);
    first = FALSE;
    for (I64 i = 0; i < nsecs; i++) {
      Sec *s = secs[i];
      if (!s->live || !s->text || s->names_read) continue;
      s->names_read = TRUE;
      Bool own = s->obj && s->obj->program;
      if (!own || !opts.no_embed) file_name((char *)s->bytes, (I64)strlen((char *)s->bytes), own, s);
    }
  }
  for (I64 i = 0; i < nsecs; i++)
    if (secs[i]->live && secs[i]->text && !secs[i]->read && secs[i]->obj && secs[i]->obj->program)
      tools_text(secs[i]->bytes, secs[i]->size);
  static Bool call;                /* the program calls functions by their names */
  if (!call) call = hc_fun("CallExtStr")->live;
  if (!call && !live("HashFind") && !live("HashSingleTableFind")) return more;       /* nothing is looked up */
  lexer = live("Lex");
  compiler = live("prs_expr");
  types_set();
  for (I64 i = 0; i < nsecs; i++) {
    Sec *s = secs[i];
    if (!s->live || !s->text || s->read) continue;
    s->read = more = TRUE;
    if (s->text == TEXT_C) {       /* a name that the C code looks up? */
      I64 n = 0;
      while (n < s->size && ident(s->bytes[n])) n++;
      if (!n || n != s->size - 1) continue;
    }
    read_text(s->bytes, s->size, s);
  }
  for (I64 i = 0; i < nfile_texts; i++) {
    struct TextFile *t = &file_texts[i];
    if (t->read || (!t->doc && !compiler)) continue;
    t->read = more = TRUE;
    (t->doc ? read_doc : read_text)(t->s, t->size, t->from);
  }
  if (compiler) {    /* "text"; and 'c'; call these */
    word_get("Print", 5)->how |= W_FUN;
    word_get("PutChars", 8)->how |= W_FUN;
  }
  for (I64 i = 0; i < nwords; i++)
    if (words[i]->how & W_CALL && call) more |= word_call(words[i]);
  if (!live("HashFind") && !live("HashSingleTableFind")) return more;
  for (I64 i = 0; i < nwords; i++)
    if (words[i]->how & W_SEEN || words[i]->how & W_FUN) more |= word_enter(words[i]);
  for (I64 i = 0; i < nclasses; i++)
    if (classes[i].sec->live) more |= class_members(&classes[i]);
  need_all();
  return more;
}

void data_end(void) {
  for (I64 i = 0; i < nclasses; i++)
    if (classes[i].sec->live) members_join(classes[i].sec, classes[i].c);
  need_all();
}
