/* emit.c --- the code of a function or a statement while it is made:
 * labels, the fields that refer to them and to what is elsewhere, and how
 * it gets to its place in the code heap.
 */
#include "emit.h"

Code *code_new(void) {
  Code *c = need_mem(calloc(1, sizeof(Code)));
  c->cap = 1024;
  if (!(c->buf = malloc(c->cap))) {
    free(c);
    throw_(CH8("OutMem"));
  }
  return c;
}

void code_free(Code *c) {
  if (!c) return;
  free(c->buf);
  free(c->rel);
  free(c->fix);
  free(c->cst);
  free(c->tab);
  free(c->data);
  free(c->ref);
  free(c->lines);
  free(c);
}

void code_grow(Code *c, I64 n) {
  I64 cap = c->cap;
  while (c->len + n > cap) cap *= 2;
  if (cap > I32_MAX) throw_(CH8("OutMem"));        /* places in it are of 32 bits */
  c->buf = need_mem(realloc(c->buf, cap));
  c->cap = cap;
}

/* The debug lines (CDbgInfo): a line is noted with the offset of its
 * first code, as TempleOS notes the first instruction of each line. */
void code_line(Code *c) {
  if (c->line_pending != c->line_last) {
    c->lines = grown(c->lines, c->nlines, &c->linecap, 32, 2 * sizeof(I64));
    c->lines[2 * c->nlines] = c->line_pending;
    c->lines[2 * c->nlines + 1] = c->len;
    c->nlines++;
    c->line_last = c->line_pending;
  }
  c->line_pending = 0;
}

I64 code_lines(Code *c, I64 **_pairs) {
  *_pairs = c->lines;
  return c->nlines;
}

/* The field at pos holds an address: that of the thing at base, plus add. */
void code_note(Code *c, I64 pos, I64 kind, Bool mem, I64 base, I64 add) {
  if (!obj_on) return;
  c->ref = grown(c->ref, c->nref, &c->refcap, 16, sizeof(ObjRef));
  c->ref[c->nref++] = (ObjRef){(U32)pos, (U8)kind, (U8)mem, NULL, base, add};
}

void code_fix(Code *c, I64 pos, I64 kind, Label *l) {
  c->fix = grown(c->fix, c->nfix, &c->fixcap, 32, sizeof(Fix));
  c->fix[c->nfix++] = (Fix){(U32)pos, (U8)kind, l};
}

void code_rel(Code *c, I64 pos, I64 target) {
  c->rel = grown(c->rel, c->nrel, &c->relcap, 16, sizeof(Reloc));
  c->rel[c->nrel++] = (Reloc){(U32)pos, target};
}

void code_data(Code *c, I64 pos, Bool tab, I64 off) {
  c->data = grown(c->data, c->ndata, &c->datacap, 16, sizeof(DataRef));
  c->data[c->ndata++] = (DataRef){(U32)pos, tab, (U32)off};
}

I64 code_const(Code *c, I64 v) {
  for (I64 i = c->ncst; i-- > 0 && i > c->ncst - 32;)
    if (c->cst[i] == v) return 8 * i;
  c->cst = grown(c->cst, c->ncst, &c->cstcap, 8, sizeof(I64));
  c->cst[c->ncst] = v;
  return 8 * c->ncst++;
}

Label *label_new(Prs *p) {
  Label *l = palloc(p, sizeof(Label));
  l->pos = -1;
  l->next = p->code->labels;
  return p->code->labels = l;
}

I64 label_pos(Label *l) { return l->pos; }

/* ------------------------------------------------------------ short jumps */

typedef struct Jump {
  I64 pos;                /* its field */
  I64 before;             /* the bytes that the jumps before it no longer need */
  I32 to;                 /* how many jumps are before its label */
  I32 cut;                /* the bytes it does not need itself */
  Fix *f;
} Jump;

/* How many of the jumps are before pos. */
static I64 jumps_to(const Jump *v, I64 n, I64 pos) {
  I64 lo = 0, hi = n;
  while (lo < hi) {
    const I64 i = (lo + hi) / 2;
    if (v[i].pos < pos) lo = i + 1;
    else hi = i;
  }
  return lo;
}

/* All jumps have been made with 32 bits.  Those that need only 8 lose the
 * rest, and what comes after them moves up. */
static void shorten(Code *c) {
  I64 n = 0, k, before;
  Bool more;
  for (I64 i = 0; i < c->nfix; i++) n += c->fix[i].kind <= FIX_JCC;
  if (!n) return;
  Jump *v = need_mem(malloc((n + 1) * sizeof(Jump)));
  for (I64 i = k = 0; i < c->nfix; i++)
    if (c->fix[i].kind <= FIX_JCC) v[k++] = (Jump){.pos = c->fix[i].pos, .f = &c->fix[i]};
  for (k = 0; k < n; k++) v[k].to = (I32)jumps_to(v, n, v[k].f->l->pos);
  do {
    more = FALSE;
    for (k = before = 0; k < n; k++) {
      v[k].before = before;
      before += v[k].cut;
    }
    v[n].before = before;
    for (k = 0; k < n; k++)
      if (!v[k].cut && fits8((v[k].f->l->pos - v[v[k].to].before) - (v[k].pos + 4 - v[k].before))) {
        v[k].cut = v[k].f->kind == FIX_JMP ? 3 : 4;
        more = TRUE;
      }
  } while (more);
  if (before) {
    I64 from = 0, to = 0;          /* moved up to here */
    for (k = 0; k < n; k++) {
      if (!v[k].cut) continue;
      const I64 at = v[k].pos - (v[k].f->kind == FIX_JMP ? 1 : 2);       /* the instruction */
      const U8 op = v[k].f->kind == FIX_JMP ? 0xEB : (U8)(0x70 | (c->buf[at + 1] & 15));
      memmove(c->buf + to, c->buf + from, at - from);
      to += at - from;
      c->buf[to] = op;
      to += 2;
      from = v[k].pos + 4;
      v[k].f->kind = FIX_SHORT;
    }
    memmove(c->buf + to, c->buf + from, c->len - from);
    c->len -= before;
#define MOVE(field) \
  while (k < n && v[k].pos < (I64)(field)) k++; \
  (field) -= v[k].before
    k = 0;
    for (I64 i = 0; i < c->nrel; i++) { MOVE(c->rel[i].pos); }
    k = 0;
    for (I64 i = 0; i < c->nref; i++) { MOVE(c->ref[i].pos); }
    k = 0;
    for (I64 i = 0; i < c->ndata; i++) { MOVE(c->data[i].pos); }
    k = 0;
    for (I64 i = 0; i < c->nlines; i++) { MOVE(c->lines[2 * i + 1]); }
    k = 0;
    for (I64 i = 0; i < c->nfix; i++) {
      MOVE(c->fix[i].pos);
      if (c->fix[i].kind == FIX_SHORT) c->fix[i].pos -= k < n && v[k].f == &c->fix[i] && v[k].cut == 4;    /* 0F 8x is one byte now */
    }
#undef MOVE
    for (Label *l = c->labels; l; l = l->next)
      if (l->pos >= 0) l->pos -= v[jumps_to(v, n, l->pos)].before;
  }
  free(v);
}

/* ------------------------------------------------------------ linking */

__thread Obj *code_obj;

/* Copy the code into the TempleOS code heap and resolve references.
 * *_size: without the constants and tables behind it. */
U8 *code_link(Code *c, CTask *mem_task, I64 *_size) {
  for (I64 i = 0; i < c->nfix; i++)
    if (c->fix[i].l->pos < 0) throw_(CH8("Compiler"));
  for (I64 i = 0; i < c->ntab; i++)
    if (c->tab[i]->pos < 0) throw_(CH8("Compiler"));
  shorten(c);
  const Bool data = c->ncst || c->ntab;
  const I64 cst = data ? (c->len + 7) & ~7 : c->len, tab = cst + 8 * c->ncst, size = tab + 4 * c->ntab;
  U8 *dst = MAlloc(size ? size : 1, mem_task);
  memcpy(dst, c->buf, c->len);
  memset(dst + c->len, 0xCC, cst - c->len);
  if (c->ncst) memcpy(dst + cst, c->cst, 8 * c->ncst);
  for (I64 i = 0; i < c->ntab; i++) ((U32 *)(dst + tab))[i] = (U32)(U64)(dst + c->tab[i]->pos);
  for (I64 i = 0; i < c->nfix; i++) {
    const Fix *f = &c->fix[i];
    if (f->kind == FIX_SHORT) dst[f->pos] = (U8)(f->l->pos - (f->pos + 1));
    else put32(dst + f->pos, f->kind == FIX_ABS ? (I64)(dst + f->l->pos) : f->l->pos - (f->pos + 4));
  }
  for (I64 i = 0; i < c->nrel; i++) put32(dst + c->rel[i].pos, c->rel[i].target - (I64)(dst + c->rel[i].pos + 4));
  for (I64 i = 0; i < c->ndata; i++) {
    const DataRef *d = &c->data[i];          /* the field has what comes after it in the instruction, negative */
    I32 after;
    memcpy(&after, dst + d->pos, 4);
    put32(dst + d->pos, (d->tab ? tab : cst) + d->off - (d->pos + 4) + after);
  }
  if (_size) *_size = c->len;
  if (obj_on) {
    code_obj = obj_new(OB_CODE, dst, size, dst);
    for (I64 i = 0; i < c->nref; i++) obj_ref(code_obj, c->ref[i].pos, c->ref[i].kind, c->ref[i].mem, c->ref[i].base, c->ref[i].add);
    for (I64 i = 0; i < c->nrel; i++) obj_ref(code_obj, c->rel[i].pos, RF_REL32, FALSE, c->rel[i].target, 0);
    for (I64 i = 0; i < c->nfix; i++)
      if (c->fix[i].kind == FIX_ABS) obj_ref(code_obj, c->fix[i].pos, RF_ABS32, FALSE, (I64)dst, c->fix[i].l->pos);
    for (I64 i = 0; i < c->ntab; i++) obj_ref(code_obj, tab + 4 * i, RF_ABS32, FALSE, (I64)dst, c->tab[i]->pos);
  }
  __builtin___clear_cache((char *)dst, (char *)dst + size);
  return dst;
}
