/* hash.c --- TempleOS hash tables (Kernel/KHashA.HC, KHashB.HC).
 *
 * A task's symbols live in its hash_table; tables chain through ->next
 * to the parent task's table and finally to the system table, so a
 * lookup sees the task's own symbols first.  Newer entries go to the
 * front of a bucket and hide older ones with the same name. */
#include "../tosrun.h"
#include "kernel.h"

void ClassMemberLstDel(CHashClass *c);   /* compiler */

I64 HashStr(const U8 *st) {
  if (!st) return 0;
  U64 h = 0, c;
  while ((c = *st++)) {
    U64 cf = h >> 63;              /* SHL1 RBX; ADC RBX,RAX */
    h = (h << 1) + c + cf;
  }
  U64 cf = (h >> 15) & 1;          /* SHR RBX,16 leaves bit 15 in CF */
  return (I64)(h + (h >> 16) + cf);
}

static CHash *single_find(U64 hv, const U8 *needle, CHashTable *t, I64 mask, I64 *instance, CHash ***_pp) {
  if (!*instance) return NULL;
  CHash **pp = (CHash **)&t->body[hv & t->mask], *h;
  for (I64 left = 1 << 20; (h = *pp) && left; left--) {       /* one that a program broke can go round and round */
    if (h->type & mask && *h->str == *needle && !strcmp((const char *)h->str, (const char *)needle)) {
      if (!--*instance) {
        h->use_cnt++;
        if (_pp) *_pp = pp;
        return h;
      }
    }
    pp = &h->next;
  }
  return NULL;
}

CHash *HashSingleTableFind(const U8 *needle, CHashTable *table, I64 mask, I64 instance) {
  RT_NEED(HashFind);               /* and with it the names, below */
  if (!needle || !table) return NULL;
  return single_find(HashStr(needle), needle, table, mask, &instance, NULL);
}

CHash *HashFind(const U8 *needle, CHashTable *table, I64 mask, I64 instance) {
  if (!needle) return NULL;
  U64 hv = HashStr(needle);
  for (; table; table = table->next) {
    CHash *h = single_find(hv, needle, table, mask, &instance, NULL);
    if (h) return h;
  }
  return NULL;
}

CHash **HashBucketFind(const U8 *needle, CHashTable *table) {
  return (CHash **)&table->body[HashStr(needle) & table->mask];
}

/* A task's table is searched by its child tasks too, which may run on
 * other CPUs: a new entry is linked in only when it is complete (a
 * release store), so a search never sees half of one.  As in TempleOS,
 * the tasks that add to one table take turns: there is no lock. */
void HashAdd(CHash *h, CHashTable *table) {
  CHash **b = HashBucketFind(h->str, table);
  h->next = *b;
  __atomic_store_n(b, h, __ATOMIC_RELEASE);
}

void HashAddAfter(CHash *h, CHash *pred, CHashTable *table) {
  (void)table;
  h->next = pred->next;
  __atomic_store_n(&pred->next, h, __ATOMIC_RELEASE);
}

I64 HashRemDel(CHash *h, CHashTable *table, I64 instance) {
  if (!h || !table) return FALSE;
  CHash **pp;
  CHash *f = single_find(HashStr(h->str), h->str, table, h->type & ~HTG_FLAGS_MASK & 0xFFFFFFFF, &instance, &pp);
  if (f != h) return FALSE;
  *pp = h->next;
  HashDel(h);
  return TRUE;
}

static void linked_lst_del(void *p) {
  while (p) {
    void *n = *(void **)p;
    Free(p);
    p = n;
  }
}

void HashDel(CHash *h0) {
  CHashSrcSym *h = (CHashSrcSym *)h0;
  if (!h) return;
  if (!(h->type & HTT_DICT_WORD)) Free(h->str);
  if (h->type & HTG_SRC_SYM) {
    Free(h->src_link);
    Free(h->idx);
    Free(h->import_name);
    linked_lst_del(h->ie_lst);
    if (h->type & (HTT_FUN | HTT_EXPORT_SYS_SYM)) Free(h->dbg_info);
    if (h->type & (HTT_FUN | HTT_CLASS))
      ClassMemberLstDel((CHashClass *)h);
    else if (h->type & HTT_DEFINE_STR)
      Free(((CHashDefineStr *)h)->data);
    else if (h->type & HTT_GLBL_VAR) {
      CHashGlblVar *g = (CHashGlblVar *)h;
      if (!(g->flags & GVF_ALIAS)) Free(g->data_addr);
      linked_lst_del(g->dim.next);
      if (g->fun_ptr) HashDel((CHash *)((CHashFun *)g->fun_ptr - g->fun_ptr->ptr_stars_cnt));
    }
  } else if (h->type & HTT_FILE)
    Free((void *)((CHashGeneric *)h)->user_data0);
  Free(h);
}

/* The only table that TempleOS makes with more than 1024 lists, and it is in
 * Adam's heap, has AutoComplete's words: 2048 lists for 140000 of them, and
 * each word of each file on C: is looked up there as TOSRUN starts.  That
 * goes much faster with more lists, and nobody minds in which one a word is. */
#define WORD_LISTS 0x10000

CHashTable *HashTableNew(I64 size, CTask *mem_task) {
  if (size > TASK_HASH_TABLE_SIZE && size < WORD_LISTS && mem_task == adam_task) size = WORD_LISTS;
  CHashTable *t = (CHashTable *)CAlloc(sizeof(CHashTable), mem_task);
  t->body = (CHash **)CAlloc(size << 3, mem_task);
  t->mask = size - 1;
  return t;
}

void HashTableDel(CHashTable *table) {
  if (!table) return;
  for (I64 i = 0; i <= table->mask; i++) {
    CHash *h = table->body[i];
    while (h) {
      CHash *n = h->next;
      HashDel(h);
      h = n;
    }
  }
  Free(table->body);
  Free(table);
}

I64 HashTablePurge(CHashTable *table) {
  I64 res = 0;
  if (!table) return 0;
  for (I64 i = 0; i <= table->mask; i++) {
    CHash *h = table->body[i];
    while (h) {
      CHash *h1 = h->next;
      if (h->type & (HTT_FUN | HTT_GLBL_VAR)) {
        for (CHash *h2 = h->next; h2; h2 = h2->next) {
          if ((h2->type & HTT_EXPORT_SYS_SYM || (h2->type & HTG_TYPE_MASK) == HTT_INVALID) &&
              !StrCmp(h2->str, h->str)) {
            if ((h2->type & HTG_TYPE_MASK) == HTT_INVALID) h2->type = HTT_KEYWORD;
            if (h2 == h1) h1 = h2->next;
            HashRemDel(h2, table, 1);
            res++;
            break;
          }
        }
      }
      h = h1;
    }
  }
  return res;
}

CHashGeneric *HashGenericAdd(const U8 *name, I64 type, I64 u0, I64 u1, I64 u2, CTask *task) {
  if (!task) task = Fs;
  CHashGeneric *res = (CHashGeneric *)CAlloc(sizeof(CHashGeneric), task);
  res->type = type;
  res->user_data0 = u0;
  res->user_data1 = u1;
  res->user_data2 = u2;
  res->str = StrNew(name, task);
  HashAdd((CHash *)res, task->hash_table);
  return res;
}

I64 HashTypeNum(CHash *h) {
  if (!h) return -1;
  U64 t = h->type & HTG_TYPE_MASK;
  return t ? __builtin_ctzll(t) : -1;
}

I64 HashVal(CHash *h) {
  switch (HashTypeNum(h)) {
    case HTt_EXPORT_SYS_SYM: return ((CHashExport *)h)->val;
    case HTt_IMPORT_SYS_SYM: return (I64)((CHashImport *)h)->module_base;
    case HTt_DEFINE_STR:
    case HTt_CLASS:
    case HTt_INTERNAL_TYPE:
    case HTt_WORD:
    case HTt_DICT_WORD:
    case HTt_OPCODE:
    case HTt_HELP_FILE:
      return (I64)h;
    case HTt_GLBL_VAR: {
      CHashGlblVar *g = (CHashGlblVar *)h;
      return g->flags & GVF_EXTERN ? (I64)&g->data_addr : (I64)g->data_addr;
    }
    case HTt_FUN:
      return Bt(&((CHashFun *)h)->flags, Cf_EXTERN) ? (I64)h : (I64)((CHashFun *)h)->exe_addr;
    case HTt_REG:
      return ((CHashReg *)h)->reg_num | ((CHashReg *)h)->reg_type << 8;
    case HTt_KEYWORD:
    case HTt_ASM_KEYWORD:
    case HTt_MODULE:
    case HTt_FILE:
    case HTt_FRAME_PTR:
      return ((CHashGeneric *)h)->user_data0;
  }
  return 0;
}

void hash_src_file_set(CCmpCtrl *cc, CHashSrcSym *h, I64 line_offset);

CHashGeneric *HashPublic(const U8 *st, I64 mask, I64 val) {
  CHashGeneric *res = (CHashGeneric *)HashFind(st, Fs->hash_table, mask, 1);
  if (!res) return NULL;
  if (val)
    res->type |= HTF_PUBLIC;
  else
    res->type &= ~HTF_PUBLIC;
  if (res->type & HTG_SRC_SYM && Fs->last_cc != (CCmpCtrl *)&Fs->next_cc)
    hash_src_file_set(Fs->last_cc, (CHashSrcSym *)res, 0);
  return res;
}

I64 HashLstAdd(const U8 *lst, I64 type, CHashTable *table) {
  I64 i = 0;
  if (lst) {
    while (*lst) {
      if (*lst == '@')
        lst++;
      else
        i++;
      CHashGeneric *h = (CHashGeneric *)CAlloc(sizeof(CHashGeneric), NULL);
      h->user_data0 = i - 1;
      h->str = StrNew(lst, NULL);
      h->type = type;
      HashAdd((CHash *)h, table);
      while (*lst++)
        ;
    }
  }
  return i;
}

I64 HashDefineLstAdd(const U8 *dname, I64 type, CHashTable *table) {
  CHashDefineStr *h = (CHashDefineStr *)HashFind(dname, Fs->hash_table, HTT_DEFINE_STR, 1);
  return h ? HashLstAdd(h->data, type, table) : 0;
}

I64 FramePtr(const U8 *name, CTask *task) {
  if (!task) task = Fs;
  CHashGeneric *h = (CHashGeneric *)HashFind(name, task->hash_table, HTT_FRAME_PTR, 1);
  return h ? h->user_data0 : 0;
}

CHashGeneric *FramePtrAdd(const U8 *name, I64 val, CTask *task) {
  return HashGenericAdd(name, HTT_FRAME_PTR, val, 0, 0, task);
}

I64 FramePtrSet(const U8 *name, I64 val, CTask *task) {
  if (!task) task = Fs;
  CHashGeneric *h = (CHashGeneric *)HashFind(name, task->hash_table, HTT_FRAME_PTR, 1);
  if (!h) return 0;
  return __atomic_exchange_n(&h->user_data0, val, __ATOMIC_SEQ_CST);
}

I64 FramePtrDel(const U8 *name, CTask *task) {
  if (!task) task = Fs;
  I64 res = 0;
  CHashGeneric *h = (CHashGeneric *)HashFind(name, task->hash_table, HTT_FRAME_PTR, 1);
  if (h) {
    res = h->user_data0;
    HashRemDel((CHash *)h, task->hash_table, 1);
  }
  return res;
}

#ifdef TOSRUN_RT
/* The names that the program's text uses, from the linker (source/host/
 * linkdata.c): those of Adam's code, and the program's own. */
extern CHash *const rt_syms[], *const rt_syms_end[], *const rt_own[], *const rt_own_end[];
/* Default values of arguments that come from variables. */
extern const struct RtDft { I64 *to; void *var; I64 size; } rt_dfts[], rt_dfts_end[];     /* size: |256: unsigned */

RT_INIT(39, HashFind) {
  RT_NEED(rt_names);
  for (CHash *const *h = rt_syms; h < rt_syms_end; h++) HashAdd(*h, adam_task->hash_table);
}

/* In the program's task, when Adam's variables have their values. */
void rt_names(void) {
  for (CHash *const *h = rt_own; h < rt_own_end; h++) HashAdd(*h, Fs->hash_table);
  for (const struct RtDft *d = rt_dfts; d < rt_dfts_end; d++) {
    I64 v = 0, n = d->size & 255, up = 64 - 8 * n;
    memcpy(&v, d->var, n);
    if (!(d->size & 256)) v = v << up >> up;
    *d->to = v;
  }
}
#endif
