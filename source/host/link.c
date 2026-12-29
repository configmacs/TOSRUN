/* link.c --- tosrun -o: a program as one executable that runs without TOSRUN.
 *
 * It gets the parts it needs, each as small as it comes: functions,
 * variables and strings.  There are two kinds.  HolyC, the program's own
 * and TempleOS's, is what the compiler put in memory (hc/obj.h).  C is
 * TOSRUN's kernel, compiled a second time for this (source/rt/) and carried
 * along in the tosrun binary as an archive of object files.
 *
 * From the program's statements choose() finds all that it needs, as a
 * garbage collector does.  The rest is what ld does with a static
 * program: give everything an address, fill in the addresses, write an
 * ELF file. */
#include "../tosrun.h"
#include "../kernel/kernel.h"
#include "../hc/obj.h"
#include "host.h"
#include "link.h"
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

/* ------------------------------------------------------------ tables */

Sec **secs;
I64 nsecs;
static I64 capsecs;

Sec *sec_new(const char *name, const char *file, I64 seg, I64 size, I64 align, const U8 *bytes) {
  Sec *s = host_need(calloc(1, sizeof *s));
  *s = (Sec){.name = name, .file = file, .seg = (U8)seg, .size = size, .align = align ? align : 1, .bytes = bytes};
  if (nsecs == capsecs) secs = host_need(realloc(secs, (capsecs = capsecs ? 2 * capsecs : 4096) * sizeof *secs));
  return secs[nsecs++] = s;
}

Rel *rel_new(Sec *s, I64 pos, I64 type, Sec *to, Sym *sym, I64 add) {
  if (s->nrels == s->cap) s->rels = host_need(realloc(s->rels, (s->cap = s->cap ? 2 * s->cap : 4) * sizeof *s->rels));
  s->rels[s->nrels] = (Rel){.pos = (U32)pos, .type = (U8)type, .to = to, .sym = sym, .add = add};
  return &s->rels[s->nrels++];
}

/* Symbols by name; those with a file are that file's own. */
#define SYM_HASH 8192
static struct SymEnt { struct SymEnt *next; Sym s; } *sym_tab[SYM_HASH];

static Sym *sym_get(const char *name, const char *file, Bool make) {
  U32 h = 5381;
  for (const char *p = name; *p; p++) h = h * 33 + (U8)*p;
  struct SymEnt **t = &sym_tab[h % SYM_HASH], *e;
  for (e = *t; e; e = e->next)
    if (!strcmp(e->s.name, name) && !file == !e->s.file && (!file || !strcmp(file, e->s.file))) return &e->s;
  if (!make) return NULL;
  e = host_need(calloc(1, sizeof *e));
  e->s = (Sym){.name = name, .file = file};
  e->next = *t;
  *t = e;
  return &e->s;
}

/* ------------------------------------------------------------ the object files */

static Bool is_strings(const Elf64_Shdr *s) {
  return s->sh_flags & SHF_MERGE && s->sh_flags & SHF_STRINGS && s->sh_entsize == 1;
}

/* A section of strings, in pieces, so that a program gets only its own. */
static void split(Sec *s) {
  I64 n = 0;
  for (I64 i = 0; i < s->size; i++) n += !s->bytes[i];
  s->pieces = host_need(calloc(n + 1, sizeof *s->pieces));
  for (I64 i = 0, start = 0; i < s->size; i++)
    if (!s->bytes[i]) {
      Sec *p = sec_new((const char *)s->bytes + start, s->file, SEG_RODATA, i + 1 - start, s->align, s->bytes + start);
      p->text = !strncmp(p->name, "\x1F\x1F", 2) ? TEXT_C_CODE : TEXT_C;
      s->pieces[s->npieces++] = (struct Piece){start, p};
      start = i + 1;
    }
}

static Sec *piece(Sec *s, I64 *off) {
  I64 lo = 0, hi = s->npieces - 1;
  while (lo < hi) {
    I64 mid = (lo + hi + 1) / 2;
    if (s->pieces[mid].off <= *off) lo = mid;
    else hi = mid - 1;
  }
  *off -= s->pieces[lo].off;
  return s->pieces[lo].sec;
}

static void object_load(const U8 *b) {
  const Elf64_Ehdr *eh = (const Elf64_Ehdr *)b;
  const Elf64_Shdr *sh = (const Elf64_Shdr *)(b + eh->e_shoff);
  const char *shstr = (const char *)b + sh[eh->e_shstrndx].sh_offset, *file = "?";
  I64 n = eh->e_shnum;
  Sec **sec = host_need(calloc(n, sizeof *sec));
  const Elf64_Sym *syms = NULL;
  const char *str = NULL;
  I64 nsyms = 0;
  for (I64 i = 0; i < n; i++)
    if (sh[i].sh_type == SHT_SYMTAB) {
      syms = (const Elf64_Sym *)(b + sh[i].sh_offset);
      nsyms = sh[i].sh_size / sizeof *syms;
      str = (const char *)b + sh[sh[i].sh_link].sh_offset;
    }
  for (I64 i = 0; i < nsyms; i++)
    if (ELF64_ST_TYPE(syms[i].st_info) == STT_FILE) file = str + syms[i].st_name;
  for (I64 i = 0; i < n; i++) {
    const char *name = shstr + sh[i].sh_name;
    I64 f = sh[i].sh_flags;
    if (!(f & SHF_ALLOC) || sh[i].sh_type == SHT_NOTE) continue;
    Bool nobits = sh[i].sh_type == SHT_NOBITS;
    I64 seg = !strncmp(name, ".rtinit.", 8) ? SEG_INIT : f & SHF_TLS ? (nobits ? SEG_TBSS : SEG_TDATA)
              : f & SHF_EXECINSTR ? SEG_TEXT : !(f & SHF_WRITE) ? SEG_RODATA : nobits ? SEG_BSS : SEG_DATA;
    sec[i] = sec_new(name, file, seg, sh[i].sh_size, sh[i].sh_addralign, nobits ? NULL : b + sh[i].sh_offset);
    if (is_strings(&sh[i])) split(sec[i]);
  }
  Sym **own = host_need(calloc(nsyms, sizeof *own));
  for (I64 i = 1; i < nsyms; i++) {
    const Elf64_Sym *y = &syms[i];
    I64 bind = ELF64_ST_BIND(y->st_info), type = ELF64_ST_TYPE(y->st_info);
    if (type == STT_FILE || type == STT_SECTION) continue;
    const char *name = str + y->st_name;
    if (bind == STB_LOCAL) {
      if (y->st_shndx < n && sec[y->st_shndx]) {
        own[i] = host_need(calloc(1, sizeof(Sym)));
        *own[i] = (Sym){name, file, sec[y->st_shndx], (I64)y->st_value, (I64)y->st_size};
        Sym *s = sym_get(name, file, TRUE);
        if (!s->sec) *s = *own[i];
      }
      continue;
    }
    own[i] = sym_get(name, NULL, TRUE);
    if (y->st_shndx == SHN_COMMON && !own[i]->sec) {
      own[i]->sec = sec_new(name, file, SEG_BSS, y->st_size, y->st_value, NULL);
    } else if (y->st_shndx != SHN_UNDEF && y->st_shndx < n) {
      if (own[i]->sec) host_die("-o: %s is defined twice, in %s and %s", name, own[i]->sec->file, file);
      own[i]->sec = sec[y->st_shndx];
      own[i]->val = (I64)y->st_value;
      own[i]->size = (I64)y->st_size;
    }
  }
  for (I64 i = 0; i < n; i++) {
    if (sh[i].sh_type != SHT_RELA || !sec[sh[i].sh_info]) continue;
    const Elf64_Rela *r = (const Elf64_Rela *)(b + sh[i].sh_offset);
    for (I64 k = 0; k < (I64)(sh[i].sh_size / sizeof *r); k++) {
      I64 y = ELF64_R_SYM(r[k].r_info), type = ELF64_R_TYPE(r[k].r_info), add = r[k].r_addend;
      Sec *to = NULL;
      if (ELF64_ST_TYPE(syms[y].st_info) == STT_SECTION)
        to = sec[syms[y].st_shndx];
      else if (own[y] && own[y]->file) {
        to = own[y]->sec;
        add += own[y]->val;
      }
      if (to && to->pieces) {
        I64 bias = type == R_X86_64_PC32 || type == R_X86_64_PLT32 ? 4 : 0, off = add + bias;
        to = piece(to, &off);
        add = off - bias;
      }
      Rel *e = rel_new(sec[sh[i].sh_info], r[k].r_offset, type, to, to ? NULL : own[y], add);
      e->weak = !to && type != R_X86_64_NONE && ELF64_ST_BIND(syms[y].st_info) == STB_WEAK && syms[y].st_shndx == SHN_UNDEF;
    }
  }
  free(own);
  free(sec);
}

/* The archive (ar) that build.sh puts in tosrun. */
extern const U8 rt_archive[], rt_archive_end[];

static void archive_load(void) {
  for (const U8 *p = rt_archive + 8; p + 60 <= rt_archive_end;) {
    char num[11] = {0};
    memcpy(num, p + 48, 10);
    I64 size = strtol(num, NULL, 10);
    const U8 *b = p + 60;
    if (size > 64 && !memcmp(b, ELFMAG, SELFMAG)) {
      U8 *own = aligned_alloc(16, (size + 15) & ~15);      /* its tables, on even addresses */
      memcpy(own, b, size);
      object_load(own);
    }
    p = b + ((size + 1) & ~1);
  }
}

/* ------------------------------------------------------------ TOSRUN's own C code
 *
 * HolyC refers to C functions and variables of the TOSRUN that runs, by
 * address.  The binary's symbol table says what is there, and the archive
 * has the program's version of it under the same name. */

typedef struct Own { I64 addr, size; char *name, *file; Bool local; } Own;
static Own *owns;
static I64 nowns;

static int own_cmp(const void *a, const void *b) {
  const Own *x = a, *y = b;
  return x->addr != y->addr ? (x->addr > y->addr) - (x->addr < y->addr) : (x->size > y->size) - (x->size < y->size);
}

static void own_load(void) {
  I64 size;
  const U8 *b = host_file_get("/proc/self/exe", &size);
  if (!b) host_die("-o: can't read the tosrun binary: %s", strerror(errno));
  const Elf64_Ehdr *eh = (const Elf64_Ehdr *)b;
  const Elf64_Shdr *sh = (const Elf64_Shdr *)(b + eh->e_shoff);
  for (I64 i = 0; i < eh->e_shnum; i++) {
    if (sh[i].sh_type != SHT_SYMTAB) continue;
    const Elf64_Sym *y = (const Elf64_Sym *)(b + sh[i].sh_offset);
    I64 n = sh[i].sh_size / sizeof *y;
    char *str = (char *)b + sh[sh[i].sh_link].sh_offset, *file = NULL;
    if (!(owns = calloc(n, sizeof *owns))) host_die("-o: no memory");
    for (I64 k = 1; k < n; k++) {
      I64 type = ELF64_ST_TYPE(y[k].st_info);
      if (type == STT_FILE) file = str + y[k].st_name;
      if ((type != STT_FUNC && type != STT_OBJECT && type != STT_NOTYPE) || !y[k].st_value || y[k].st_shndx >= SHN_LORESERVE)
        continue;
      owns[nowns++] = (Own){(I64)y[k].st_value, (I64)y[k].st_size, str + y[k].st_name,
                            ELF64_ST_BIND(y[k].st_info) == STB_LOCAL ? file : NULL, ELF64_ST_BIND(y[k].st_info) == STB_LOCAL};
    }
  }
  if (!nowns) host_die("-o: the tosrun binary has no symbol table (it was stripped)");
  for (I64 i = 0; i < nowns; i++)        /* two files can have a static function of the same name */
    if (owns[i].local && !owns[i].file) host_die("-o: the tosrun binary has no file names in its symbol table (strip -g needs --keep-file-symbols)");
  qsort(owns, nowns, sizeof *owns, own_cmp);
}

/* What is at addr: *off from the start of the symbol. */
static const Own *own_at(I64 addr, I64 *off) {
  I64 lo = 0, hi = nowns - 1;
  while (lo < hi) {
    I64 mid = (lo + hi + 1) / 2;
    if (owns[mid].addr <= addr) lo = mid;
    else hi = mid - 1;
  }
  for (I64 i = lo; i >= 0 && i > lo - 64; i--)
    if (owns[i].addr <= addr && (addr < owns[i].addr + owns[i].size || addr == owns[i].addr)) {
      *off = addr - owns[i].addr;
      return &owns[i];
    }
  return NULL;
}

/* ------------------------------------------------------------ the HolyC side */

Sec *obj_sec(Obj *o) {
  if (o->node) return o->node;
  const char *name = o->name ? o->name : o->kind == OB_STR ? (char *)o->bytes : o->kind == OB_ASM ? "asm" : "?";
  Bool code = o->kind == OB_CODE || o->kind == OB_THUNK || o->kind == OB_ASM, slot = o->kind == OB_FUN_SLOT || o->kind == OB_VAR_SLOT;
  static const U8 zeros[8];
  Sec *s = sec_new(name, o->file ? o->file : "", o->has_asm ? SEG_ASM : code ? SEG_HC : o->bytes || slot ? SEG_DATA : SEG_BSS,
                   o->size, o->kind == OB_STR ? 1 : o->size >= 64 ? 16 : 8, slot ? zeros : o->bytes);
  s->hc = TRUE;
  s->text = o->kind == OB_STR ? TEXT_HC : TEXT_NONE;
  s->obj = o;
  return o->node = s;
}

static int unresolved;

/* A function of TOSRUN that programs can't have: calling it says so. */
static Sec *missing(const char *name) {
  if (tosrun_verbose) host_log("tosrun: -o: no %s for programs", name);
  unresolved++;
  static const U8 stub[] = {0xBF, 0, 0, 0, 0, 0xE9, 0, 0, 0, 0};     /* mov edi,name; jmp rt_missing */
  Sec *s = sec_new(name, "", SEG_TEXT, sizeof stub, 1, stub);
  rel_new(s, 1, R_X86_64_32, sec_new("name", "", SEG_RODATA, (I64)strlen(name) + 1, 1, (const U8 *)name), NULL, 0);
  rel_new(s, 6, R_X86_64_PC32, NULL, sym_get("rt_missing", NULL, TRUE), -4);
  return s;
}

/* The program's version of what TOSRUN has at addr. */
static Sym *c_sym(I64 addr, I64 *off) {
  const Own *w = own_at(addr, off);
  if (!w) return NULL;
  char *at = strchr(w->name, '@');           /* the C library's: "ceil@GLIBC_2.2.5" */
  if (at) *at = 0;
  Sym *y = sym_get(w->name, w->file, FALSE);
  if (!y || !y->sec) y = sym_get(w->name, NULL, FALSE);      /* static in one build only */
  if (!y || !y->sec) {
    y = sym_get(w->name, w->file, TRUE);
    if (!y->sec) y->sec = missing(w->name);
  }
  return y;
}

/* Where the program has what TOSRUN has at addr, HolyC's or C's; NULL if it
 * does not, unless make. */
Sec *addr_sec(I64 addr, I64 *off, Bool make) {
  Obj *o = obj_at(addr);
  *off = 0;
  if (o) {
    *off = addr - (I64)o->addr;
    return make ? obj_sec(o) : o->node;
  }
  const Own *w = own_at(addr, off);
  if (!w) return NULL;
  Sym *y = make ? c_sym(addr, off) : sym_get(w->name, w->file, FALSE);
  if (!y) y = sym_get(w->name, NULL, FALSE);
  if (!y || !y->sec) return NULL;
  *off += y->val;
  return y->sec;
}

/* TempleOS's own tools for its user: the keys of DolDoc's editor start
 * them, and the links and menus of its documents do.  A program has those
 * that it uses itself.  What else refers to them doesn't bring them in:
 * without them, their keys do nothing. */
static struct Tool {
  const char *name, *from;         /* from: only if this function refers to it */
  const char *text[2];             /* what a text of the program's has that wants it */
  const char *with;                /* a function that the program has if it wants it */
  const char *in;                  /* one that it must have, too: where it is of use */
  Bool wanted;
} tools[] = {
    {"Ed"}, {"FileMgr"}, {"FindWiz"}, {"AutoComplete"}, {"ACMan"}, {"ACFillIn"}, {"ACDDef"}, {"ACDFillin"}, {"EdMacroUtil"},
    {"PlaySysMacro"}, {"PopUpPickDir"}, {"PopUpPickFile"}, {"AdamFile"}, {"PopUpFile"}, {"GodDoodle"}, {"GodSong"},
    {"GodBiblePassage"}, {"GodWord"}, {"EdCodeTools"}, {"EdInsWidgetWiz"}, {"EdSpriteEd"}, {"EdSpriteIns"},
    {"DocMenu", "DocPutKey"}, {"DocLinkFile", "DocPutKey"}, {"god", "DocPutKey"}, {"GodBitsIns", "DocPutKey"},
    {"EdLeftClickLink", NULL, {"$LK"}, NULL, "DocTermNew"}, {"PopUp", "DocEntryRun", {"PU"}}, {"PopUpPickLst", "DocEntryRun", {"$LS"}},
    {"In", "DocEntryRun", {"LM=", "RM="}},
    {"InStr", "DocEntryRun", {"LM=", "RM="}}, {"GrUpdateTaskODEs", "GrUpdateTasks", {NULL}, "ODENew"},
};

static const char *tool_name(const Obj *o) {
  return !o ? NULL : o->kind == OB_CODE || o->kind == OB_DATA || o->kind == OB_THUNK ? o->name
         : o->kind == OB_FUN_SLOT ? (char *)((CHashFun *)o->sym)->str : NULL;
}

static struct Tool *tool_find(const Obj *o) {
  const char *name = tool_name(o);
  if (name && !o->program)
    for (size_t i = 0; i < ARRAY_LEN(tools); i++)
      if (!strcmp(tools[i].name, name)) return &tools[i];
  return NULL;
}

/* A reference of s's to o that is only for the case that the program has o. */
static Bool tool_ref(const Sec *s, const Obj *o) {
  if (s->obj->kind == OB_FUN_SLOT) return FALSE;
  if (s->obj->program) {           /* AutoComplete; is common, and turns it off */
    const char *name = tool_name(o);
    return name && !o->program && !obj_ac && !strcmp(name, "AutoComplete");
  }
  const struct Tool *t = tool_find(o), *own = tool_find(s->obj);
  return t && !t->wanted && (!own || own->from) && (!t->from || (s->obj->name && !strcmp(s->obj->name, t->from)));
}

/* The files that this function's strings name are for the tools: the help,
 * the user's notes, the Bible. */
static Bool tool_files(const char *fun) {
  return !strcmp(fun, "DocPutKey") || !strcmp(fun, "DocLinkFile") || !strcmp(fun, "EdLinkCvt");
}

void tools_text(const U8 *s, I64 size) {
  for (size_t i = 0; i < ARRAY_LEN(tools); i++)
    for (I64 k = 0; k < 2 && tools[i].text[k]; k++)
      if (memmem(s, size, tools[i].text[k], strlen(tools[i].text[k]))) tools[i].wanted = TRUE;
}

static Bool tools_round(void) {
  Bool more = FALSE;
  for (size_t i = 0; i < ARRAY_LEN(tools); i++) {
    struct Tool *t = &tools[i];
    if (t->with) {
      Sec *s = hc_fun(t->with);
      if (s->live) t->wanted = TRUE;
    }
    if (!t->wanted || hc_fun(t->name)->live || (t->in && !hc_fun(t->in)->live)) continue;
    Sec *from = t->from ? hc_fun(t->from) : NULL;
    if (from && !from->live) continue;
    need(hc_fun(t->name), from);
    more = TRUE;
  }
  return more;
}

/* What is there instead of the function f: it returns 0. */
static Sec *stand_in(const CHashFun *f) {
  Bool pops = (Bt(&f->flags, Ff_RET1) || Bt(&f->flags, Ff_ARGPOP)) && !Bt(&f->flags, Ff_NOARGPOP);
  U8 code[] = {0x31, 0xC0, 0xC2, (U8)(f->arg_cnt << 3), (U8)(f->arg_cnt >> 5)};      /* xor eax,eax; ret 8*args */
  if (!pops) code[2] = 0xC3;
  Sec *s = sec_new("(not in the program)", "", SEG_TEXT, pops ? 5 : 3, 1, memcpy(host_need(malloc(sizeof code)), code, sizeof code));
  s->live = TRUE;
  return s;
}

static void tools_end(void) {
  for (I64 i = 0; i < nsecs; i++) {
    Sec *s = secs[i];
    if (!s->live || !s->obj) continue;
    for (I64 k = 0; k < s->nrels; k++) {
      Rel *r = &s->rels[k];
      if (!r->tool) continue;
      r->tool = r->weak = FALSE;
      const Obj *o = r->to->obj;
      if (o->kind == OB_DATA) {    /* gfx.c keeps the keys away that would use it */
        if (!r->to->live) r->type = R_X86_64_NONE;
        continue;
      }
      const CHashFun *f = o->kind == OB_FUN_SLOT ? o->sym : HashFind((U8 *)o->name, adam_task->hash_table, HTT_FUN, 1);
      const Obj *code = o->kind == OB_FUN_SLOT ? obj_at((I64)f->exe_addr) : o;
      if (code && code->node && ((Sec *)code->node)->live) {
        need(r->to, s);
        continue;
      }
      if (o->kind == OB_FUN_SLOT) {
        static const U8 zeros[8];
        Sec *slot = sec_new("(not in the program)", "", SEG_DATA, 8, 8, zeros);
        slot->live = TRUE;
        rel_new(slot, 0, R_X86_64_64, stand_in(f), NULL, 0);
        r = &s->rels[k];
        r->to = slot;
      } else if (r->type == R_X86_64_PC32)
        r->to = stand_in(f);
      else
        r->type = R_X86_64_NONE;   /* its address: NULL */
    }
  }
  need_all();
}

/* An object's references, once the program is known to need it. */
static void obj_rels(Sec *s) {
  Obj *o = s->obj;
  static const U8 types[] = {R_X86_64_32, R_X86_64_64, R_X86_64_PC32, R_X86_64_TPOFF32, R_X86_64_TPOFF32, R_X86_64_TPOFF32,
                             R_X86_64_PC32};
  static const char *const names[] = {[RF_TASK] = "cur_task", [RF_CPU] = "cur_cpu", [RF_IRQ] = "irq_missed",
                                      [RF_IRQ_RET] = "tosrun_irq_ret"};
  if (o->bad) host_die("-o: %s: an asm block with a 16-bit address", s->file);
  if (o->kind == OB_FUN_SLOT || o->kind == OB_VAR_SLOT) {
    CHashFun *f = o->sym;
    I64 to = o->kind == OB_FUN_SLOT ? (I64)f->exe_addr : (I64)((CHashGlblVar *)o->sym)->data_addr;
    if (o->kind == OB_FUN_SLOT && Bt(&f->flags, Cf_EXTERN)) {
      rel_new(s, 0, R_X86_64_64, missing(s->name), NULL, 0);
      return;
    }
    obj_ref(o, 0, RF_ABS64, FALSE, to, 0);
  }
  for (I64 i = 0; i < o->nrefs; i++) {
    ObjRef *r = &o->refs[i];
    I64 bias = types[r->kind] == R_X86_64_PC32 ? -4 : 0, off = 0;
    if (r->kind >= RF_TASK)
      rel_new(s, r->pos, types[r->kind], NULL, sym_get(names[r->kind], NULL, TRUE), bias)->weak = r->kind == RF_IRQ_RET;
    else if (r->obj) {
      Rel *n = rel_new(s, r->pos, types[r->kind], obj_sec(r->obj), NULL, r->add + bias);
      n->tool = n->weak = tool_ref(s, r->obj);
      if (r->obj->kind == OB_STR && !o->program && o->name && tool_files(o->name)) n->to->names_read = TRUE;
    } else {
      Sym *y = c_sym(r->base, &off);
      if (y) y->sec->hc_ref = TRUE;
      if (y)
        rel_new(s, r->pos, types[r->kind], y->sec, NULL, y->val + off + r->add + bias);
      else {
        host_log("tosrun: -o: %s (%s) refers to %#lx+%ld, which is nothing a program can have", s->name, s->file, (long)r->base,
                 (long)r->add);
        unresolved++;
      }
    }
  }
}

/* A HolyC function of TempleOS's by its name, for C that calls it. */
Sec *hc_fun(const char *name) {
  CHashFun *f = (CHashFun *)HashFind((U8 *)name, adam_task->hash_table, HTT_FUN, 1);
  Obj *o = f && !Bt(&f->flags, Cf_EXTERN) ? obj_at((I64)f->exe_addr) : NULL;
  return o ? obj_sec(o) : missing(name);
}

/* ------------------------------------------------------------ what the program needs */

static Sec *todo;

/* Does the program use TempleOS's windows and graphics?  If all is found
 * and it does not, it is one for the console. */
static Bool graphics, console;
static const Sec *graphics_for;    /* what made it so: for TOSRUN_LINK= */

/* The registry is a document, but nobody sees it: what its functions need
 * makes no window.  It comes later, when that is settled. */
static Sec *later;
static Bool is_unseen(const Sec *s) {
  return s->obj && s->obj->kind == OB_CODE && strstr(s->file, "Adam/ARegistry.HC") && !strstr(s->name, "PopUp");
}

void need(Sec *s, Sec *why) {
  if (!s || s->live) return;
  s->live = TRUE;
  s->why = why;
  Sec **list = !graphics && !console && is_unseen(s) ? &later : &todo;
  s->next = *list;
  *list = s;
}

/* ... and all that these need. */
void need_all(void) {
  while (todo) {
    Sec *s = todo;
    todo = s->next;
    if (s->obj) obj_rels(s);
    for (I64 i = 0; i < s->nrels; i++) {
      Rel *r = &s->rels[i];
      if (r->weak) continue;
      if (!r->to) {
        Sym *y = r->sym;
        if (!y->sec) y->sec = !strncmp(y->name, "hc.", 3) ? hc_fun(y->name + 3) : missing(y->name);
        r->to = y->sec;
        r->add += y->val;
      }
      need(r->to, s);
    }
  }
}

Sec *sym_sec(const char *name) {
  Sym *y = sym_get(name, NULL, FALSE);
  return y ? y->sec : NULL;
}

void need_sym(const char *name) {
  if (!sym_sec(name)) host_die("-o: the archive has no %s", name);
  need(sym_sec(name), NULL);
  need_all();
}

Bool live(const char *name) {
  Sec *s = sym_sec(name);
  return s && s->live;
}

/* Does s refer to one of these functions or variables of the kernel's? */
static Bool refers_to(const Sec *s, const char *const *names) {
  for (I64 k = 0; k < s->nrels; k++) {
    const Sec *to = s->rels[k].to;
    for (const char *const *n = names; *n && to; n++)
      if (to == sym_sec(*n) || (to->obj && to->obj->kind == OB_THUNK && !strcmp(to->name, *n))) return TRUE;
  }
  return FALSE;
}

/* Text with something to click, or a picture: only a window can show it.
 * A link or a color is text in a terminal, too. */
static Bool has_widget(const U8 *s, I64 size) {
  static const char names[] = "SP MA BT MU CB DA LS ";
  for (I64 i = 0; i + 3 < size; i++) {
    if (s[i] != '$' || !strchr(",+-", s[i + 3])) continue;
    for (const char *n = names; *n; n += 3)
      if (s[i + 1] == n[0] && s[i + 2] == n[1]) return TRUE;
  }
  return FALSE;
}

static Bool is_graphics(const Sec *s) {
  static const I64 scrn[] = {offsetof(CTextGlbls, font), offsetof(CTextGlbls, aux_font), offsetof(CTextGlbls, vga_alias),
                             offsetof(CTextGlbls, vga_text_alias), offsetof(CTextGlbls, raw_scrn_image)};
  static const char *const parts[] = {"Adam/Gr/", "Adam/DolDoc/", "Adam/Win", "Adam/Menu", "Adam/Ctrls/", NULL};
  static const char *const msgs[] = {"GetMsg", "ScanMsg", NULL};       /* the mouse, or keys that go up */
  static const char *const not[] = {"GetI64", "GetF64", "GetDate", NULL};       /* in DolDoc/DocGet.HC, but they read lines */
  if (s->obj && s->obj->kind == OB_STR && s->obj->program) return has_widget(s->bytes, s->size);
  if (!s->obj || s->obj->kind != OB_CODE) return FALSE;
  if (s->obj->program && refers_to(s, msgs)) return TRUE;
  if (s->obj->program)             /* it looks at the mouse, or works with the screen's memory */
    for (I64 i = 0; i < s->obj->nrefs; i++) {
      const ObjRef *r = &s->obj->refs[i];
      if (r->base == (I64)&ms || r->base == (I64)&ms_hard) return TRUE;
      if (r->base != (I64)&text) continue;
      for (I64 k = 0; k < (I64)ARRAY_LEN(scrn); k++)
        if (r->add == scrn[k]) return TRUE;
    }
  for (const char *const *p = not; *p; p++)
    if (!strcmp(s->name, *p)) return FALSE;
  for (const char *const *p = parts; *p; p++)
    if (strstr(s->file, *p)) return TRUE;
  return FALSE;
}

/* Does the program itself work with more than one CPU?  Its windows are
 * all on the first. */
static Bool wants_cpus(void) {
  static const char *const names[] = {"hc_mp_cnt", "MPInt", "MPIntAll", "JobQue", NULL};
  if (obj_cpus || (opts.cpus_given && opts.cpus > 1)) return TRUE;
  for (I64 i = 0; i < nsecs; i++)
    if (secs[i]->live && secs[i]->obj && secs[i]->obj->program && refers_to(secs[i], names)) return TRUE;
  return FALSE;
}

/* .rtinit.NUM.HOWsym (rt/rt.h): set-up that goes with sym. */
static Bool setup_wanted(const Sec *s) {
  const char *y = strchr(s->name + 8, '.') + 1;
  char how = *y == '+' || *y == '-' || *y == '=' ? *y++ : 0;
  if (how == '=') return hc_fun(y)->live;
  Sym *sym = sym_get(y, s->file, FALSE);
  if (!sym || !sym->sec) sym = sym_get(y, NULL, FALSE);
  if (!sym || !sym->sec) return FALSE;
  if (how == '-') return console && sym->sec->live;
  return sym->sec->live && (how != '+' || sym->sec->hc_ref);
}

/* TempleOS runs statements of its own when it starts.  One belongs to the
 * program if it is about a variable that the program has: it refers to
 * it, or a function that it calls does; or it sets one of the kernel's.
 * Those that give the kernel a function of DolDoc's are for windows. */
typedef struct Reach { Obj **vars; I64 n, cap; I64 *kernel, nkernel; Bool hook; } Reach;
static Reach *reaches;             /* for each of obj_inits[]: the variables */

static void reach(Obj *o, Reach *r, Obj ***seen, I64 *nseen) {
  for (I64 i = 0; i < *nseen; i++)
    if ((*seen)[i] == o) return;
  *seen = host_need(realloc(*seen, (*nseen + 1) * sizeof **seen));
  (*seen)[(*nseen)++] = o;
  if (o->kind == OB_DATA) {
    if (r->n == r->cap) r->vars = host_need(realloc(r->vars, (r->cap = r->cap ? 2 * r->cap : 8) * sizeof *r->vars));
    r->vars[r->n++] = o;
  }
  if (o->kind == OB_FUN_SLOT) {
    CHashFun *f = o->sym;
    Obj *to = Bt(&f->flags, Cf_EXTERN) ? NULL : obj_at((I64)f->exe_addr);
    if (to) reach(to, r, seen, nseen);
  }
  if (o->kind != OB_CODE) return;
  for (I64 i = 0; i < o->nrefs; i++)
    if (o->refs[i].obj && (o->refs[i].kind == RF_REL32 || o->refs[i].mem || o->refs[i].obj->kind == OB_DATA))
      reach(o->refs[i].obj, r, seen, nseen);
}

/* Is it a call of one of these, which make no sense in a program, or are
 * done in some other way (gfx.c)? */
static Bool not_for_programs(const ObjInit *in) {
  static const char *const names[] = {"Option", "Cd", "HashTablePurge", "HashPublic", "DefinePrint", "DefineLstLoad", "RegInit",
      "InsUnreg", "WallPaperInit", "MapFileLoad", "StartUpTasks", "DocTermNew", "WinVert", "WinHorz", "Spawn", "KbdTypeMatic",
      "DirMk", "CtrlAltCBSet", "KeyDevAdd", NULL};
  for (I64 i = 0; i < in->code->nrefs; i++) {
    const Obj *o = in->code->refs[i].obj;
    const char *name = o && o->name ? o->name : "";
    for (const char *const *n = names; *n; n++)
      if (!strcmp(name, *n)) return TRUE;
  }
  return FALSE;
}

static Bool statement_wanted(I64 k) {
  ObjInit *in = obj_inits[k];
  if (in->again == AGAIN_FILES) return live("rt_drives");
  if (in->program || in->nested || !in->code->bytes) return FALSE;
  if (in->var) return in->var->node && ((Sec *)in->var->node)->live;
  if (!reaches) reaches = host_need(calloc(obj_inits_num, sizeof *reaches));
  Reach *r = &reaches[k];
  if (!r->cap) {
    r->cap = 1;
    r->vars = host_need(calloc(1, sizeof *r->vars));
    Obj **seen = NULL;
    I64 n = 0;
    if (!not_for_programs(in)) {
      reach(in->code, r, &seen, &n);
      r->kernel = host_need(calloc(in->code->nrefs + 1, sizeof *r->kernel));
      const ObjRef *refs = in->code->refs;
      const Bool sets = in->code->nrefs == 2 && !refs[0].obj && refs[0].mem && refs[1].kind == RF_REL32;
      if (sets) r->n = 0;          /* sys_clip_doc=DocNew;  It is about that, and not all that DocNew() may touch */
      for (I64 i = 0; i < in->code->nrefs; i++) {        /* those that it sets: it calls nothing else */
        const ObjRef *f = &refs[i];
        if (f->kind == RF_REL32 && !sets) {
          r->nkernel = 0;
          break;
        }
        if (f->obj && f->obj->kind == OB_CODE) r->hook = TRUE;
        if (!f->obj && f->mem) r->kernel[r->nkernel++] = f->base;
      }
    }
    free(seen);
  }
  for (I64 i = 0; i < r->n; i++)
    if (r->vars[i]->node && ((Sec *)r->vars[i]->node)->live) return TRUE;
  for (I64 i = 0; i < r->nkernel && (graphics || !r->hook); i++) {
    I64 off;
    Sec *s = addr_sec(r->kernel[i], &off, FALSE);
    if (s && s->live && (s->seg == SEG_DATA || s->seg == SEG_BSS)) return TRUE;
  }
  return FALSE;
}

/* A number, or the end of a table, that the program's C code refers to. */
static void def_abs(const char *name) { sym_get(name, NULL, TRUE)->sec = sec_new(name, "", SEG_ABS, 0, 1, NULL); }
Sec *def_table(const char *name, I64 seg) { return sym_get(name, NULL, TRUE)->sec = sec_new(name, "", seg, 0, 8, NULL); }
static void set_abs(const char *name, I64 va) { sym_sec(name)->va = va; }

static Sec *t_setup, *t_adam, *t_program, *t_funs, *t_name;

static void choose(void) {
  def_abs("rt_code"), def_abs("rt_hc"), def_abs("rt_hc_end"), def_abs("rt_asm"), def_abs("rt_data"), def_abs("rt_data_end");
  def_abs("rt_tls"), def_abs("rt_tls_end"), def_abs("rt_tls_size"), def_abs("rt_tls_align");
  def_abs("rt_setup_end"), def_abs("rt_adam_end"), def_abs("rt_program_end"), def_abs("rt_funs_end");
  def_abs("rt_syms_end"), def_abs("rt_own_end"), def_abs("rt_dfts_end"), def_abs("rt_files_end");
  t_setup = def_table("rt_setup", SEG_RODATA);
  t_adam = def_table("rt_adam", SEG_RODATA);
  t_program = def_table("rt_program", SEG_RODATA);
  t_funs = def_table("rt_funs", SEG_RODATA);
  t_name = def_table("rt_name", SEG_RODATA);
  for (I64 i = 0; i < obj_inits_num; i++) {
    const ObjInit *in = obj_inits[i];         /* what messages call it */
    if (!in->code->name && asprintf(&in->code->name, "%s,%ld", in->file, (long)in->line) < 0) host_die("-o: no memory");
  }
  data_start();
  need_sym("_start");
  for (I64 i = 0; i < obj_inits_num; i++)
    if (obj_inits[i]->program && (!obj_inits[i]->done || obj_inits[i]->again == AGAIN_YES)) need(obj_sec(obj_inits[i]->code), NULL);
  if (opts.window_given) {         /* one that only wants the mouse, say, draws nothing itself */
    graphics = TRUE;
    need_sym("rt_gfx");
  }
  need_all();
  for (Bool more = TRUE; more;) {
    more = FALSE;
    for (I64 i = 0; i < nsecs; i++) {
      Sec *s = secs[i];
      if (s->live && !graphics && !console && is_graphics(s)) {
        graphics = more = TRUE;
        graphics_for = s;
        need(sym_sec("rt_gfx"), s);
        need_all();
      }
      if (s->live && s->obj && s->obj->has_asm && !live("emulate_priv")) {
        need_sym("emulate_priv");
        more = TRUE;
      }
      if (s->seg == SEG_INIT && !s->live && setup_wanted(s)) {
        need(s, NULL);
        more = TRUE;
      }
    }
    for (I64 i = 0; i < obj_inits_num; i++)
      if (!(obj_inits[i]->code->node && ((Sec *)obj_inits[i]->code->node)->live) && statement_wanted(i)) {
        need(obj_sec(obj_inits[i]->code), NULL);
        more = TRUE;
      }
    if (!live("mp_start") && wants_cpus()) {
      need_sym("mp_start");
      more = TRUE;
    }
    need_all();
    if (data_round() || tools_round()) more = TRUE;
    need_all();
    if (!more && !graphics && !console) console = more = TRUE;
    if ((graphics || console) && later) {
      Sec *last = later;
      while (last->next) last = last->next;
      last->next = todo;
      todo = later;
      later = NULL;
      more = TRUE;
      need_all();
    }
  }
  data_end();
  tools_end();
}

/* ------------------------------------------------------------ tables */

/* n more bytes, zeros. */
U8 *room(Sec *s, I64 n) {
  U8 *b = host_need(realloc((void *)s->bytes, s->size + n));
  s->bytes = b;
  memset(b + s->size, 0, n);
  s->size += n;
  return b + s->size - n;
}

static void table_init(Sec *t, const ObjInit *in) {
  I64 at = t->size, conv = (I64)in->size << 8 | in->conv;
  memcpy(room(t, 24) + 16, &conv, 8);
  rel_new(t, at, R_X86_64_64, obj_sec(in->code), NULL, 0);
  if (in->var) rel_new(t, at + 8, R_X86_64_64, obj_sec(in->var), NULL, in->off);
}

static int setup_cmp(const void *a, const void *b) {
  const Sec *x = *(Sec **)a, *y = *(Sec **)b;
  int n = atoi(x->name + 8) - atoi(y->name + 8);
  return n ? n : strcmp(x->name, y->name);
}

static int va_cmp(const void *a, const void *b) {
  const Sec *x = *(Sec **)a, *y = *(Sec **)b;
  return (x->va > y->va) - (x->va < y->va);
}

/* The program's C variables that start with what they are in this TOSRUN. */
static void copy_var(const char *name, const void *from, I64 size) {
  Sec *s = sym_sec(name);
  if (!s || !s->live) return;
  if (s->size != size) host_die("-o: %s has another size in programs", name);
  s->bytes = from;
  if (s->seg == SEG_BSS) s->seg = SEG_DATA;
}

/* A function that reports, and CallExtStr(), know by its name: HolyC's, and
 * the kernel's. */
static Bool is_named(const Sec *s) {
  return s->live && s->obj && s->obj->name && (s->obj->kind == OB_CODE || s->obj->kind == OB_THUNK);
}

static void tables(const char *name) {
  copy_var("tosrun_fix", tosrun_fix, sizeof(Bool) * FIX_NUM);
  copy_var("pow10_tab", pow10_tab, sizeof pow10_tab);
  if (opts.cpus_given) copy_var("rt_cpus", &opts.cpus, sizeof opts.cpus);
  if (opts.b_blks != B_BLKS) copy_var("rt_b_blks", &opts.b_blks, sizeof opts.b_blks);
  copy_var("kernel_end", &kernel_end, sizeof kernel_end);
  if (opts.window_given) {
    static HostView view;
    view = view_get();
    copy_var("rt_view", &view, sizeof view);
    copy_var("view_fit", &view_fit, sizeof view_fit);
    copy_var("host_win", &host_win, sizeof host_win);
    copy_var("host_scale", &host_scale, sizeof host_scale);
  }
  strcpy((char *)room(t_name, (I64)strlen(name) + 1), name);
  Sec **setup = host_need(calloc(nsecs, sizeof *setup));
  I64 n = 0;
  for (I64 i = 0; i < nsecs; i++)
    if (secs[i]->seg == SEG_INIT && secs[i]->live) setup[n++] = secs[i];
  qsort(setup, n, sizeof *setup, setup_cmp);
  for (I64 i = 0; i < n; i++) {
    room(t_setup, 8);
    rel_new(t_setup, i * 8, R_X86_64_64, setup[i]->rels[0].to, NULL, setup[i]->rels[0].add);
    setup[i]->live = FALSE;        /* only its place in the table matters */
  }
  free(setup);
  for (I64 i = 0; i < obj_inits_num; i++) {
    ObjInit *in = obj_inits[i];
    if (!in->code->node || !((Sec *)in->code->node)->live) continue;
    if (in->program ? in->done && !in->again : in->nested) continue;
    table_init(in->program ? t_program : t_adam, in);
    if (in->var && in->var->bytes) memset(in->var->bytes + in->off, 0, in->size);      /* not what it is in this TOSRUN */
  }
  if (t_funs->live)                /* its entries' places, for now: table_funs() */
    for (I64 i = 0; i < nsecs; i++)
      if (is_named(secs[i])) room(t_funs, 12);
}

/* Once the functions have their addresses: rt_funs[]. */
static void table_funs(Sec *names) {
  Sec **f = host_need(calloc(nsecs, sizeof *f));
  I64 n = 0, at = 0;
  for (I64 i = 0; i < nsecs; i++)
    if (is_named(secs[i])) f[n++] = secs[i];
  qsort(f, n, sizeof *f, va_cmp);
  for (I64 i = 0; i < n; i++) {
    U32 e[3] = {(U32)f[i]->va, (U32)f[i]->size, (U32)(names->va + at)};
    memcpy((U8 *)t_funs->bytes + i * 12, e, 12);
    strcpy((char *)names->bytes + at, f[i]->name);
    at += (I64)strlen(f[i]->name) + 1;
  }
  free(f);
}

/* ------------------------------------------------------------ the executable */

#define BASE 0x400000
#define PAGE 4096

static I64 round_up(I64 a, I64 to) { return (a + to - 1) & -to; }

/* A part of the file that goes into memory with the rights flags. */
typedef struct Load { I64 from, to, end, flags; } Load;      /* addresses; the file has from..to; zeros up to end */

static void fill_in(const Sec *s, U8 *at, I64 tls_size) {
  for (I64 i = 0; i < s->nrels; i++) {
    const Rel *r = &s->rels[i];
    I64 v = r->add;
    if (r->type == R_X86_64_NONE) continue;
    const Sec *to = r->to;
    if (!to && r->sym->sec && r->sym->sec->live) {      /* weak, but the program has it */
      to = r->sym->sec;
      v += r->sym->val;
    }
    if (to) v += to->va;
    I64 pc = s->va + r->pos;
    switch (r->type) {
      case R_X86_64_64: memcpy(at + r->pos, &v, 8); continue;
      case R_X86_64_PC32: case R_X86_64_PLT32: v -= pc; break;
      case R_X86_64_TPOFF32: v -= tls_size; break;
      case R_X86_64_32: case R_X86_64_32S: break;
      default: host_die("-o: %s: a relocation of type %d", s->name, r->type);
    }
    if (r->type == R_X86_64_32 ? v != (U32)v : v != (I32)v) host_die("-o: %s: an address out of reach (%#lx)", s->name, (long)v);
    memcpy(at + r->pos, &v, 4);
  }
}

static void write_program(const char *file) {
  Load load[4] = {{0}};
  I64 nload = 0, va = BASE + sizeof(Elf64_Ehdr) + 5 * sizeof(Elf64_Phdr), tls_size = 0, tls_align = 1;
  static const I64 flags[SEG_NUM] = {[SEG_RODATA] = PF_R, [SEG_INIT] = PF_R, [SEG_TDATA] = PF_R, [SEG_TBSS] = PF_R,
      [SEG_TEXT] = PF_R | PF_X, [SEG_HC] = PF_R | PF_X, [SEG_ASM] = PF_R | PF_X, [SEG_DATA] = PF_R | PF_W,
      [SEG_BSS] = PF_R | PF_W};
  Sec *names = sec_new("function names", "", SEG_RODATA, 0, 1, NULL);
  if (t_funs->live) {
    I64 n = 0;
    names->live = TRUE;
    for (I64 i = 0; i < nsecs; i++)
      if (is_named(secs[i])) n += (I64)strlen(secs[i]->name) + 1;
    room(names, n);
  }
  load[0] = (Load){BASE, 0, 0, PF_R};
  I64 bounds[SEG_NUM][2] = {{0}};
  for (I64 seg = 0; seg < SEG_ABS; seg++) {
    Bool any = FALSE;
    for (I64 i = 0; i < nsecs && !any; i++) any = secs[i]->live && secs[i]->seg == seg;
    if (any && flags[seg] != load[nload].flags) {       /* the same page of the file, one page up in memory */
      load[nload].to = load[nload].end = va;
      va += PAGE;
      load[++nload] = (Load){va, 0, 0, flags[seg]};
    }
    if (seg == SEG_BSS) load[nload].to = va;
    bounds[seg][0] = va;
    for (I64 i = 0; i < nsecs; i++) {
      Sec *s = secs[i];
      if (!s->live || s->seg != seg) continue;
      if (seg == SEG_TDATA || seg == SEG_TBSS) {        /* its address is a place in each thread's block */
        tls_size = round_up(tls_size, s->align);
        if (s->align > tls_align) tls_align = s->align;
        s->va = tls_size;
        tls_size += s->size;
        if (seg == SEG_TDATA) va = bounds[seg][0] + tls_size;
        continue;
      }
      va = round_up(va, s->align);
      s->va = va;
      va += s->size;
    }
    bounds[seg][1] = va;
    if (seg == SEG_RODATA) va = round_up(va, 64);       /* the first thread-local variable's */
  }
  if (!load[nload].to) load[nload].to = va;
  load[nload].end = va;
  nload++;
  if (va >= RT_VARS_END) host_die("-o: the program's variables take more than %ld MB", (long)((RT_VARS_END - BASE) >> 20));
  I64 tls_block = round_up(tls_size, tls_align);
  set_abs("rt_code", bounds[SEG_TEXT][0]);
  set_abs("rt_hc", bounds[SEG_HC][0]);
  set_abs("rt_hc_end", bounds[SEG_ASM][1]);
  set_abs("rt_asm", bounds[SEG_ASM][0]);       /* rt/main.c makes it writable, where the system lets it */
  set_abs("rt_data", bounds[SEG_DATA][0]);     /* the variables */
  set_abs("rt_data_end", bounds[SEG_BSS][1]);
  set_abs("rt_tls", bounds[SEG_TDATA][0]);
  set_abs("rt_tls_end", bounds[SEG_TDATA][1]);
  set_abs("rt_tls_size", tls_block);
  set_abs("rt_tls_align", tls_align);
  set_abs("rt_setup_end", t_setup->va + t_setup->size);
  set_abs("rt_adam_end", t_adam->va + t_adam->size);
  set_abs("rt_program_end", t_program->va + t_program->size);
  set_abs("rt_funs_end", t_funs->va + t_funs->size);
  static const char *const data[] = {"rt_syms", "rt_own", "rt_dfts", "rt_files"};
  for (size_t i = 0; i < ARRAY_LEN(data); i++) {
    char end[16];
    snprintf(end, sizeof end, "%s_end", data[i]);
    set_abs(end, sym_sec(data[i])->va + sym_sec(data[i])->size);
  }
  if (t_funs->live) table_funs(names);

  /* A byte of the file is at the address less what the pages in between
   * added: each segment starts one page further than its place. */
  I64 size = load[nload - 1].to - BASE - (nload - 1) * PAGE;
  U8 *img = host_need(calloc(1, size));
  for (I64 i = 0; i < nsecs; i++) {
    Sec *s = secs[i];
    if (!s->live || !s->bytes || s->seg == SEG_ABS || s->seg == SEG_TBSS || s->seg == SEG_BSS) continue;
    I64 at = s->va;
    if (s->seg == SEG_TDATA) at += bounds[SEG_TDATA][0];
    I64 l = 0;
    while (l + 1 < nload && at >= load[l + 1].from) l++;
    U8 *p = img + at - BASE - l * PAGE;
    memcpy(p, s->bytes, s->size);
    fill_in(s, p, tls_block);
  }
  Elf64_Ehdr *eh = (Elf64_Ehdr *)img;
  *eh = (Elf64_Ehdr){.e_ident = {ELFMAG0, ELFMAG1, ELFMAG2, ELFMAG3, ELFCLASS64, ELFDATA2LSB, EV_CURRENT}, .e_type = ET_EXEC,
      .e_machine = EM_X86_64, .e_version = EV_CURRENT, .e_entry = (U64)(sym_sec("_start")->va + sym_get("_start", NULL, FALSE)->val),
      .e_phoff = sizeof *eh, .e_ehsize = sizeof *eh, .e_phentsize = sizeof(Elf64_Phdr), .e_phnum = (U16)(nload + 1)};
  Elf64_Phdr *ph = (Elf64_Phdr *)(eh + 1);
  for (I64 i = 0; i < nload; i++)
    ph[i] = (Elf64_Phdr){.p_type = PT_LOAD, .p_flags = (U32)load[i].flags, .p_offset = (U64)(load[i].from - BASE - i * PAGE),
        .p_vaddr = (U64)load[i].from, .p_paddr = (U64)load[i].from, .p_filesz = (U64)(load[i].to - load[i].from),
        .p_memsz = (U64)(load[i].end - load[i].from), .p_align = PAGE};
  ph[nload] = (Elf64_Phdr){.p_type = PT_GNU_STACK, .p_flags = PF_R | PF_W, .p_align = 16};

  char *tmp;                       /* a program that runs under that name is not touched */
  if (asprintf(&tmp, "%s.%d", file, (int)getpid()) < 0) host_die("-o: no memory");
  FILE *f = fopen(tmp, "wb");
  if (!f || fwrite(img, 1, size, f) != (size_t)size || fclose(f) || chmod(tmp, 0777 & ~umask(0)) || rename(tmp, file)) {
    int e = errno;
    unlink(tmp);
    host_die("can't write %s: %s", file, strerror(e));
  }
  free(tmp);
  free(img);
}

/* ------------------------------------------------------------ for looking into it */

static void why(Sec *s) {
  for (; s; s = s->why) fprintf(stderr, "  %.300s [%s]\n", s->name, s->file);
}

static void link_debug(const char *e) {
  I64 size[SEG_NUM] = {0}, hc = 0, cnt = 0;
  for (I64 i = 0; i < nsecs; i++)
    if (secs[i]->live) {
      size[secs[i]->seg] += secs[i]->size;
      if (secs[i]->hc) hc += secs[i]->size;
      cnt++;
    }
  fprintf(stderr, "%ld parts: text %ld, constants %ld, HolyC code %ld, asm %ld, data %ld, bss %ld; HolyC in all %ld; %d missing%s%s\n",
          (long)cnt, (long)size[SEG_TEXT], (long)size[SEG_RODATA], (long)size[SEG_HC], (long)size[SEG_ASM], (long)size[SEG_DATA],
          (long)size[SEG_BSS], (long)hc, unresolved, graphics ? "; graphics for " : "",
          graphics_for ? graphics_for->name : "");
  if (!strcmp(e, "graph"))         /* the parts, and what refers to what */
    for (I64 i = 0; i < nsecs; i++) {
      Sec *s = secs[i];
      if (!s->live) continue;
      fprintf(stderr, "@%lx %ld %.60s [%s]%s\n", (long)s->va, (long)s->size, strtok(host_need(strdup(*s->name ? s->name : "-")), "\n"), s->file,
              s->obj && s->obj->program ? " program" : "");
      for (I64 k = 0; k < s->nrels; k++)
        if (s->rels[k].to && !s->rels[k].weak) fprintf(stderr, "> %lx\n", (long)s->rels[k].to->va);
    }
  if (!strcmp(e, "list"))
    for (I64 i = 0; i < nsecs; i++)
      if (secs[i]->live) fprintf(stderr, "%8lx %7ld %d %s [%s]\n", (long)secs[i]->va, (long)secs[i]->size, secs[i]->seg, secs[i]->name, secs[i]->file);
  if (!strncmp(e, "why:", 4))
    for (I64 i = 0; i < nsecs; i++)
      if (secs[i]->live && !strcmp(secs[i]->name, e + 4)) why(secs[i]);
}

/* The program that the compiler has just read (obj_program), as file. */
void link_program(const char *file) {
  const char *slash = strrchr(file, '/'), *e = getenv("TOSRUN_LINK");
  if (obj_cpus_now && !opts.cpus_given) {     /* I64 a[mp_cnt]; */
    opts.cpus = (int)mp_cnt;
    opts.cpus_given = TRUE;
  }
  archive_load();
  own_load();
  choose();
  tables(slash ? slash + 1 : file);
  write_program(file);
  if (e) link_debug(e);
}
