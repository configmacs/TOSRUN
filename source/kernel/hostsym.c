/* hostsym.c --- names for host (C) code addresses.
 *
 * TempleOS names a code address with FunSegFind(): the function symbol at
 * or below it.  Much of the TOSRUN kernel is C, so return addresses on a
 * task's stack are often host code, and "the nearest exported symbol
 * below" names them wrongly: a static helper borrows the name of whatever
 * exported function the linker put before it.  The binary is not
 * stripped, so at start-up we read its own ELF symbol table for the
 * extent of every C function, and note the name TempleOS knows each
 * exported one by.
 *
 * Stack walks use this too: TempleOS sees a C function that HolyC calls
 * through a thunk as one frame, and does not see C helpers it has no name
 * for (frames_visible()). */
#include "../tosrun.h"
#include "kernel.h"
#include <elf.h>

Bool ChkOnStk(U8 *ptr, CTask *task);

typedef struct HostFun {
  U64 addr, size;
  const char *cname;      /* the C symbol */
  const char *tname;      /* the TempleOS export at its start, or NULL */
} HostFun;

static HostFun *funs;
static I64 nfuns;

static int fun_cmp(const void *a, const void *b) {
  const HostFun *x = a, *y = b;
  return x->addr < y->addr ? -1 : x->addr > y->addr;
}

static HostFun *fun_at(U64 addr) {
  I64 lo = 0, hi = nfuns - 1;
  while (lo <= hi) {
    I64 mid = (lo + hi) / 2;
    if (addr < funs[mid].addr)
      hi = mid - 1;
    else if (addr >= funs[mid].addr + funs[mid].size)
      lo = mid + 1;
    else
      return &funs[mid];
  }
  return NULL;
}

static Bool has_lower(const char *s) {
  for (; *s; s++)
    if (*s >= 'a' && *s <= 'z') return TRUE;
  return FALSE;
}

/* exports.c calls this for every exported C function. */
static void note_export(const char *name, void *addr) {
  HostFun *f = fun_at((U64)addr);
  if (!f || f->addr != (U64)addr) return;
  /* Several names for one function: prefer one with lower case, as
   * TempleOS's FunSegFind does ("Yield" over "_YIELD"). */
  if (!f->tname || (!has_lower(f->tname) && has_lower(name))) f->tname = name;
}

void host_syms_init(void) {
  FILE *fp = fopen("/proc/self/exe", "rb");
  if (!fp) return;
  fseek(fp, 0, SEEK_END);
  long len = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  U8 *buf = malloc(len > 0 ? len : 1);
  if (!buf || fread(buf, 1, len, fp) != (size_t)len) {
    fclose(fp);
    free(buf);
    return;
  }
  fclose(fp);
  Elf64_Ehdr *eh = (Elf64_Ehdr *)buf;
  if (len < (long)sizeof *eh || memcmp(eh->e_ident, ELFMAG, SELFMAG) || eh->e_ident[EI_CLASS] != ELFCLASS64 ||
      eh->e_shoff + (U64)eh->e_shnum * sizeof(Elf64_Shdr) > (U64)len) {
    free(buf);
    return;
  }
  Elf64_Shdr *sh = (Elf64_Shdr *)(buf + eh->e_shoff);
  for (I64 i = 0; i < eh->e_shnum; i++) {
    if (sh[i].sh_type != SHT_SYMTAB || sh[i].sh_link >= eh->e_shnum) continue;
    Elf64_Sym *sym = (Elf64_Sym *)(buf + sh[i].sh_offset);
    I64 n = sh[i].sh_size / sizeof(Elf64_Sym);
    const char *str = (const char *)buf + sh[sh[i].sh_link].sh_offset;
    const U64 str_size = sh[sh[i].sh_link].sh_size;
    char *names = malloc(str_size + 1);
    funs = calloc(n, sizeof(HostFun));
    if (!funs || !names) {
      free(names);
      break;
    }
    memcpy(names, str, str_size);
    names[str_size] = 0;
    for (I64 k = 0; k < n; k++)
      if (ELF64_ST_TYPE(sym[k].st_info) == STT_FUNC && sym[k].st_value && sym[k].st_size && sym[k].st_name < str_size) {
        funs[nfuns].addr = sym[k].st_value;
        funs[nfuns].size = sym[k].st_size;
        funs[nfuns].cname = names + sym[k].st_name;
        nfuns++;
      }
    break;
  }
  free(buf);
  if (!nfuns) return;
  qsort(funs, nfuns, sizeof(HostFun), fun_cmp);
  exports_each_fun(note_export);
}

/* The C function around addr: where it starts, the name TempleOS knows
 * it by (NULL: none) and its C name. */
Bool host_fun_find(U64 addr, U64 *start, const char **tname, const char **cname) {
  HostFun *f = fun_at(addr);
  if (!f) return FALSE;
  if (start) *start = f->addr;
  if (tname) *tname = f->tname;
  if (cname) *cname = f->cname;
  return TRUE;
}

/* ------------------------------------------------------------ stack walks */

/* What to show for a return address; NULL: TempleOS would not see it.  It
 * sees HolyC code, and C code that has a TempleOS name.  A call that never
 * returns can be the last thing in a C function: behind it is another one,
 * or nothing. */
U8 *ret_shown(U8 *ret) {
  if (mem_place((U64)ret)) return in_mem((U64)ret - THUNK_CALL, THUNK_CALL) && thunk_ret(ret) ? NULL : ret;
  const HostFun *f = fun_at((U64)ret - 1);
  if (!f || !f->tname) return NULL;
  return fun_at((U64)ret) == f ? ret : ret - 1;
}

/* Up to max return addresses, from the frame at rbp up, as TempleOS
 * would see them. */
I64 frames_visible(U8 **rbp, CTask *task, U8 **out, I64 max) {
  I64 n = 0;
  while (n < max && ChkOnStk((U8 *)rbp, task)) {
    if ((out[n] = ret_shown(rbp[1]))) n++;
    if (!(rbp = frame_up(rbp, task))) break;
  }
  return n;
}
