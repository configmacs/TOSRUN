/* mend.c --- what programs write over, put right.
 *
 * A program can write to all of TempleOS's memory: to the CTask structures
 * that the scheduler goes by, to the symbols of its terminal, to the text
 * in it.  When one does, TempleOS stops, sooner or later.  Here the few
 * members of a CTask that TOSRUN can't go on without are in a book as well,
 * in memory of TOSRUN's own.  When the scheduler comes to a task that is not
 * as it should be, or something faults, tasks_mend() compares: it puts
 * back what is in the book, and ends the program whose task it is.  And a
 * task that faults, or that <CTRL-ALT-c> interrupts, has its symbols and
 * its documents looked through (task_mend()): where a list in them is
 * broken, it ends there.
 *
 * Some of this runs in a signal handler: it takes no memory, and prints
 * nothing; mend_say() does that later.
 */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"
#include "../host/host.h"

typedef struct Entry {
  struct Entry *more;              /* the next one in the same place of the table */
  struct Entry *older, *newer;     /* all of them, in the order they were made */
  struct Entry *next, *last;       /* the ring of its CPU; NULL: it is in none */
  CTask *task, *parent;
  CCPU *gs;
  CTaskStk *stk;
  CHeapCtrl *code_heap, *data_heap;
  CHashTable *hash_table;
  I64 rsp, stk_size;
  Bool sys;                        /* Adam, a Seth task, the window manager: these go on */
  Bool child;                      /* it is in the list of its parent's children */
  Bool seen, hurt;
  I32 prompt_faults;               /* in a row */
  U8 name[TASK_NAME_LEN];
} Entry;

static Entry *table[1024], *oldest, *newest;
static Entry *spare;               /* those of tasks that have ended */
static U8 lock;
static I32 says;                   /* how many were hurt, and nobody has said so yet */

void book_open(void) { spin_lock_bit(&lock, 0); }
void book_close(void) { spin_unlock_bit(&lock, 0); }

#define HASH(t) (((U64)(t) >> 3) * 0x9E3779B97F4A7C15ULL >> 54)
static Entry **place(CTask *t) {
  Entry **p = &table[HASH(t)];
  while (*p && (*p)->task != t) p = &(*p)->more;
  return p;
}

static void note(Entry *e) {
  CTask *t = e->task;
  e->gs = t->gs;
  e->stk = t->stk;
  e->stk_size = t->stk ? t->stk->stk_size : 0;
  e->rsp = t->rsp;
}

/* A task was made.  The book is open for this one and those below.  FALSE:
 * no memory.  Then it must be in no ring: those beside it there would look
 * as if a program had written over them. */
Bool book_new(CTask *t, Bool sys) {
  Entry **p = place(t), *e = spare;
  if (*p) return TRUE;
  if (e) {
    spare = e->newer;
    memset(e, 0, sizeof *e);
  } else if (!(e = calloc(1, sizeof *e)))
    return FALSE;
  e->task = t;
  e->parent = t->parent_task;
  e->code_heap = t->code_heap;
  e->data_heap = t->data_heap;
  e->hash_table = t->hash_table;
  e->sys = sys;
  memcpy(e->name, t->task_name, TASK_NAME_LEN - 1);
  note(e);
  if ((e->older = newest)) newest->newer = e;
  else oldest = e;
  newest = e;
  __atomic_store_n(p, e, __ATOMIC_RELEASE);
  return TRUE;
}

/* It has another stack, or another CPU. */
void book_note(CTask *t) {
  Entry *e = *place(t);
  if (e) note(e);
}

/* The CPU has switched from it to another one: for this the book isn't
 * open, and that is why entries are never freed.  Another CPU can take an
 * entry on the way for a new task meanwhile, and the way ends there or
 * leads to other ones: then it is looked up again. */
void book_rsp(CTask *t) {
  if (!t) return;
  Entry *e = __atomic_load_n(&table[HASH(t)], __ATOMIC_ACQUIRE);
  for (int n = 0; e && e->task != t; e = n++ < 1000 ? __atomic_load_n(&e->more, __ATOMIC_ACQUIRE) : NULL) {}
  if (!e) {
    book_open();
    e = *place(t);
    book_close();
  }
  if (e) e->rsp = t->rsp;
}

/* TaskQueIns() put it in a ring: where it is in there. */
void book_queued(CTask *t) {
  Entry *e = *place(t), *next = *place(t->next_task);
  if (!e || !next) return;
  if (!next->next) next->next = next->last = next;     /* a Seth task by itself */
  e->next = next;
  e->last = next->last;
  next->last->next = e;
  next->last = e;
}

static void unqueue(Entry *e) {
  if (!e->next) return;
  e->next->last = e->last;
  e->last->next = e->next;
  e->next = e->last = NULL;
}

void book_unqueued(CTask *t) {
  Entry *e = *place(t);
  if (e) unqueue(e);
}

void book_child(CTask *t) {
  Entry *e = *place(t);
  if (e) e->child = TRUE;
}

/* The task has ended. */
void book_gone(CTask *t) {
  Entry **p = place(t), *e = *p;
  if (!e) return;
  unqueue(e);
  *p = e->more;
  if (e->older) e->older->newer = e->newer;
  else oldest = e->newer;
  if (e->newer) e->newer->older = e->older;
  else newest = e->older;
  e->newer = spare;
  spare = e;
}

/* ------------------------------------------------------------ lists */

#define LIST_MAX 5000000           /* longer: it goes round and round */

/* Go through a list whose entries, of size bytes, start with next and
 * last.  Where it is broken it ends from now on.  FALSE: it was broken.
 * The head is in *in, of in_size bytes, which has no entry in it, but
 * other lists' heads: these look like one. */
static Bool list_mend(void *in, U64 in_size, void *head_, U64 size, Bool (*ok)(void *e)) {
  CQue *head = head_, *last = head, *e;
  I64 n = 0;
  while ((e = last->next) != head && in_mem((U64)e, size) && (U64)e - (U64)in >= in_size && e->last == last &&
         n++ < LIST_MAX && (!ok || ok(e)))
    last = e;
  if (e == head && head->last == last) return TRUE;
  last->next = head;
  head->last = last;
  return FALSE;
}

static Bool str_ok(const U8 *s) { return !s || in_mem((U64)s, 1); }

static Bool job_ok(void *e) {
  CMemUsed *m = (CMemUsed *)e - 1;
  return in_mem((U64)m, sizeof *m) && heap_block_at(m->hc, (U64)e) && m->size >= (I64)(sizeof *m + sizeof(CJob));
}

static I64 block_size(void *p) { return in_mem((U64)p - sizeof(CMemUsed), 16) ? ((CMemUsed *)p - 1)->size - (I64)sizeof(CMemUsed) : 0; }

static Bool entry_ok(void *e_) {
  CDocEntryBase *e = e_;
  if (e->type_u8 >= DOCT_TYPES_NUM || !str_ok(e->tag)) return FALSE;
  if (block_size(e) < (I64)sizeof(CDocEntry)) return TRUE;     /* text, for one, has no more */
  CDocEntry *d = e_;
  return str_ok(d->define_str) && str_ok(d->aux_str) && str_ok(d->bin_ptr_link) && str_ok(d->html_link) &&
         str_ok(d->left_macro) && str_ok(d->right_macro) &&
         (!(e->de_flags & DOCEF_HAS_BIN) || !d->bin_data || in_mem((U64)d->bin_data, sizeof(CDocBin)));
}

static Bool bin_ok(void *b_) {
  CDocBin *b = b_;
  return str_ok(b->tag) && str_ok(b->data);
}

static Bool is_doc(CDoc *d) { return in_mem((U64)d, sizeof(CDoc)) && d->doc_signature == DOC_SIGNATURE_VAL; }

/* FALSE: it was broken. */
static Bool doc_mend(CDoc *d) {
  CTask *who = d->owning_task;
  if (Bt(&d->locked_flags, DOClf_LOCKED) && who != Fs && TaskValidate(who) && who->gs != Gs) return TRUE;     /* at work on it */
  Bool ok = list_mend(d, sizeof *d, &d->head, sizeof(CDocEntryBase), entry_ok);
  ok &= list_mend(d, sizeof *d, &d->bin_head, sizeof(CDocBin), bin_ok);
  ok &= list_mend(d, sizeof *d, &d->undo_head, 32, NULL);
  CDocEntryBase *e = d->head.next, *cur = (CDocEntryBase *)d->cur_entry;
  while (e != &d->head && e != cur) e = e->next;
  if (e != cur) {
    d->cur_entry = (CDocEntry *)&d->head;
    d->cur_col = 0;
    ok = FALSE;
  }
  if (!str_ok(d->dollar_buf)) d->dollar_buf = NULL, d->dollar_buf_size = d->dollar_buf_ptr = 0;
  return ok;
}

static Bool symbol_ok(CHash *h) { return sym_mem(h, sizeof(CHashGeneric)) && sym_name_ok(h->str); }

static Bool is_table(CHashTable *h) {
  return sym_mem(h, sizeof(CHashTable)) && h->mask >= 0 && h->mask < 1 << 20 && !(h->mask & (h->mask + 1)) &&
         sym_mem(h->body, (U64)(h->mask + 1) * 8);
}

static Bool table_mend(CHashTable *h) {
  Bool ok = TRUE;
  for (I64 i = 0; i <= h->mask; i++) {
    CHash **p = (CHash **)&h->body[i];
    for (I64 n = 0; *p; p = &(*p)->next)
      if (n++ > SYM_CHAIN_MAX || !symbol_ok(*p)) {
        *p = NULL;
        ok = FALSE;
        break;
      }
  }
  return ok;
}

/* What else a CTask leads to.  FALSE: some of it was broken.  A broken list
 * ends where it is, and a pointer leads to nothing. */
static Bool links_mend(CTask *t) {
  Bool ok = list_mend(t, sizeof *t, &t->next_cc, 16, NULL);
  ok &= list_mend(t, sizeof *t, &t->next_ctrl, sizeof(CCtrl), NULL);
  ok &= list_mend(t, sizeof *t, &t->next_ode, sizeof(CMathODE), NULL);
#define DROP(ptr, right) do { if (t->ptr && !(right)) t->ptr = NULL, ok = FALSE; } while (0)
  DROP(dbg_task, TaskValidate(t->dbg_task));
  DROP(draw_it, is_hc_code((U64)t->draw_it));
  DROP(bpt_lst, in_mem((U64)t->bpt_lst, sizeof(CBpt)));
  DROP(next_settings, is_block(t->next_settings));
  DROP(cur_menu, is_block(t->cur_menu));
  DROP(cur_dir, in_mem((U64)t->cur_dir, 1));
#undef DROP
  if (drv_slot(t->cur_dv) < 0) t->cur_dv = drv_in_slot(blkdev.boot_drv_let), ok = FALSE;
  return ok;
}

/* A lock in a CTask is held for microseconds.  When it isn't given back,
 * nobody has it: a program wrote over the flags, or was thrown out while it
 * had the lock. */
void lock_lost(void *bits, I64 bit) {
  F64 end = 0;
  for (; Bt(bits, bit); cpu_pause())
    if (!end) end = tS() + 0.2;
    else if (tS() > end) {
      LBtr(bits, bit);
      return;
    }
}

/* The task faulted, or doesn't come to an end: in_c, in C code, so that
 * the system's symbols can be broken too. */
void task_mend(CTask *t, Bool in_c) {
  if (!TaskValidate(t)) return;
  Bool syms = TRUE, text = TRUE;
  int n = 0;
  for (CHashTable **h = &t->hash_table; *h && n < 256; h = &(*h)->next, n++) {
    if (!is_table(*h)) {
      *h = *h == adam_task->hash_table ? NULL : adam_task->hash_table;
      syms = FALSE;
      if (!*h || !is_table(*h)) break;
    }
    if ((*h != adam_task->hash_table && *h != adam_task->hash_table->next) || in_c) syms &= table_mend(*h);
  }
  CDoc **docs[] = {&t->put_doc, &t->display_doc, &t->border_doc};
  for (int i = 0; i < 3; i++) {
    CDoc *d = *docs[i];
    if (!d || (i && d == t->put_doc)) continue;
    if (is_doc(d)) text &= doc_mend(d);
    else {
      *docs[i] = NULL;
      text = FALSE;
    }
  }
  if ((t == Fs || t->gs == Gs) && !links_mend(t)) {            /* else that CPU may be at them now */
    if (!t->cur_dir) t->cur_dir = StrNew((U8 *)"/", adam_task);
    host_log("tosrun: %s: its CTask was written over: some of what it leads to is lost", t->task_name);
  }
  /* Its command line, and the debugger's, looks for jobs before it reads a key. */
  lock_lost(&t->task_flags, TASKf_TASK_LOCK);
  task_lock(&t->srv_ctrl.flags, JOBCf_LOCKED);
  const Bool jobs = task_lists_mend(t);
  spin_unlock_bit(&t->srv_ctrl.flags, JOBCf_LOCKED);
  if (!jobs) host_log("tosrun: %s: its jobs were written over: some are lost", t->task_name);
  if (!syms) host_log("tosrun: %s: its symbols were written over: some are lost", t->task_name);
  if (!text) host_log("tosrun: %s: its text was written over: some is lost", t->task_name);
}

/* Is the running task in a call of that function? */
static Bool in_call_of(const char *name) {
  U64 rbp = (U64)__builtin_frame_address(0);
  for (int i = 0; i < 100 && in_mem(rbp, 16) && !(rbp & 7); i++) {
    U64 *f = (U64 *)rbp;
    I64 off;
    CHash *h = is_hc_code(f[1]) ? FunSegFind((U8 *)f[1], &off) : NULL;
    if (h && h->str && !strcmp((char *)h->str, name)) return TRUE;
    if (f[0] <= rbp) break;
    rbp = f[0];
  }
  return FALSE;
}

/* The window manager has been at the same window for so long, and has never
 * waited: it can go round and round in what a program wrote over.  Nobody
 * sees anything else meanwhile. */
void winmgr_stuck(I64 secs) {
  CTask *t = winmgr_at();
  if (!t) return;
  task_mend(t, FALSE);
  if (secs < 3) return;
  const Bool odes = in_call_of("ODEsUpdate");
  if (in_call_of("DocUpdateTaskDocs")) {
    CDoc *docs[] = {t->put_doc, t->display_doc, t->border_doc};
    for (int i = 0; i < 3; i++) {
      CDoc *d = docs[i];
      if (!d) continue;
      QueInit(&d->head);
      d->cur_entry = (CDocEntry *)&d->head;
      d->cur_col = 0;
    }
    host_log("tosrun: %s: its text was written over: all of it is lost", t->task_name);
  } else if (odes && !in_call_of("ODECallDerivative"))         /* that has a time limit, but in a broken list */
    host_log("tosrun: %s: its ODEs don't come to an end: they stand still", t->task_name);
  else if (secs < 10 || !prog_unattended())
    return;                        /* its program draws: <CTRL-ALT-c> ends that */
  else if (odes)
    host_log("tosrun: %s: what its ODEs call doesn't come to an end: they stand still", t->task_name);
  else {
    host_log("tosrun: %s: what draws in its window doesn't come to an end: it has gone", t->task_name);
    ctrls_threw();
    t->draw_it = NULL;
  }
  Fs->rip = (I64)C2HC(Break, "", 'v');     /* its own catch goes on with the next window */
}

/* ------------------------------------------------------------ tasks */

static CTask *child_head(CTask *t) {
  return (CTask *)((U8 *)&t->next_child_task - offsetof(CTask, next_sibling_task));
}

/* The members that a program may change are right if they make sense.
 * RSP and the exception frames can be told only for a task of this CPU. */
static Bool is_right(Entry *e) {
  CTask *t = e->task;
  if (e->gs == Gs) {
    CExcept *x = t->last_except, *head = (CExcept *)&t->next_except;
    if (t != task_running() && t->rsp != e->rsp) return FALSE;
    if (x != head && (!in_mem((U64)x, sizeof(CExcept)) || x->next != head)) return FALSE;
  }
  return t->addr == t && t->task_signature == TASK_SIGNATURE_VAL && t->gs == e->gs &&
         (!e->next || (t->next_task == e->next->task && t->last_task == e->last->task)) &&
         t->stk == e->stk && (!e->stk || e->stk->stk_size == e->stk_size) && heap_ok(t->code_heap) &&
         heap_ok(t->data_heap) && is_table(t->hash_table) && (!e->parent || TaskValidate(t->parent_task));
}

/* *rsp is where to go on with it: a program can write over CTask.rsp at any time. */
Bool book_right(CTask *t, I64 *rsp) {
  Entry *e = *place(t);
  if (rsp) *rsp = e ? e->rsp : t->rsp;
  return e ? is_right(e) : TaskValidate(t);
}

static void put_back(Entry *e) {
  CTask *t = e->task;
  t->addr = t;
  t->task_signature = TASK_SIGNATURE_VAL;
  t->gs = e->gs;
  if (e->next) {
    t->next_task = e->next->task;
    t->last_task = e->last->task;
  }
  t->stk = e->stk;
  if (e->stk && e->stk->stk_size != e->stk_size) {
    e->stk->stk_size = e->stk_size;
    if (!in_mem((U64)e->stk->next_stk, sizeof(CTaskStk))) e->stk->next_stk = NULL;
  }
  if (tosrun_cpu_task[e->gs->num] != t && t != task_running()) t->rsp = e->rsp;
  if (!heap_ok(t->code_heap)) t->code_heap = e->code_heap;
  if (!heap_ok(t->data_heap)) t->data_heap = e->data_heap;
  if (!is_table(t->hash_table)) t->hash_table = e->hash_table;
  t->parent_task = e->parent;
  e->hurt = TRUE;
}

/* The lists that TaskEnd() goes through. */
Bool task_lists_mend(CTask *t) {
  Bool jobs = list_mend(t, sizeof *t, &t->srv_ctrl.next_waiting, sizeof(CJob), job_ok);
  jobs &= list_mend(t, sizeof *t, &t->srv_ctrl.next_done, sizeof(CJob), job_ok);
  if (!TaskValidate(t->next_input_filter_task) || !TaskValidate(t->last_input_filter_task))
    t->next_input_filter_task = t->last_input_filter_task = t;
  if (t->popup_task && !TaskValidate(t->popup_task)) t->popup_task = NULL;
  return jobs;
}

/* How many faults have come to a task's command line, or the debugger's in
 * that task, since it last read a line?  one_more: now. */
I64 prompt_faults(CTask *t, Bool one_more) {
  book_open();
  Entry *e = *place(t);
  const I64 n = e ? e->prompt_faults += one_more : 0;
  book_close();
  return n;
}

void prompt_read(CTask *t) {
  book_open();
  Entry *e = *place(t);
  if (e) e->prompt_faults = 0;
  book_close();
}

/* What the rest of TOSRUN goes by.  A program's task ends. */
static void rest_right(Entry *e) {
  static U8 root[2] = "/";
  CTask *t = e->task;
  task_lists_mend(t);
  list_mend(t, sizeof *t, &t->next_except, sizeof(CExcept), NULL);
  links_mend(t);
  if (!t->cur_dir) t->cur_dir = root;
  if (t->put_doc && !is_doc(t->put_doc)) t->put_doc = NULL;
  if (t->display_doc && !is_doc(t->display_doc)) t->display_doc = NULL;
  if (t->border_doc && !is_doc(t->border_doc)) t->border_doc = NULL;
  LBtr(&t->srv_ctrl.flags, JOBCf_LOCKED);
  if (e->sys) {
    t->task_flags &= ~(1 << TASKf_KILL_TASK | 1 << TASKf_SUSPENDED | 1 << TASKf_AWAITING_MSG | 1 << TASKf_TASK_LOCK);
    t->wake_jiffy = 0;
  } else {
    t->popup_task = NULL;
    t->task_end_cb = NULL;
    t->rip = 0;
    t->task_flags = 1 << TASKf_KILL_TASK;
  }
}

static Bool tree_right(void) {
  for (Entry *e = oldest; e; e = e->newer) e->seen = FALSE;
  for (Entry *p = oldest; p; p = p->newer) {
    CTask *head = child_head(p->task), *last = head;
    for (CTask *c = head->next_sibling_task; c != head; last = c, c = c->next_sibling_task) {
      Entry *e = *place(c);
      if (!e || !e->child || e->seen || c->last_sibling_task != last) return FALSE;
      e->seen = TRUE;
    }
    if (head->last_sibling_task != last) return FALSE;
  }
  for (Entry *e = oldest; e; e = e->newer)
    if (e->child && !e->seen) return FALSE;
  return TRUE;
}

static void tree_make(void) {
  for (Entry *p = oldest; p; p = p->newer) p->task->next_child_task = p->task->last_child_task = child_head(p->task);
  for (Entry *e = oldest; e; e = e->newer) {
    if (!e->child) continue;
    if (!*place(e->parent)) e->task->parent_task = e->parent = adam_task;
    CTask *head = child_head(e->parent), *last = head->last_sibling_task, *t = e->task;
    last->next_sibling_task = head->last_sibling_task = t;
    t->last_sibling_task = last;
    t->next_sibling_task = head;
  }
}

/* See that all tasks are as they should be.  TRUE: some were not. */
Bool tasks_mend(void) {
  Bool hurt = FALSE;
  book_open();
  spin_lock_bit(&sibling_lock, 0);
  for (Entry *e = oldest; e; e = e->newer)
    if (!is_right(e)) {
      put_back(e);
      hurt = TRUE;
      __atomic_add_fetch(&says, 1, __ATOMIC_RELAXED);
    }
  for (Entry *e = hurt ? oldest : NULL; e; e = e->newer)
    if (e->hurt) rest_right(e);
  if (!tree_right()) {
    tree_make();
    hurt = TRUE;
  }
  spin_unlock_bit(&sibling_lock, 0);
  book_close();
  return hurt;
}

/* TaskEnd() goes by the tree: a task's children end before it does. */
void tree_mend(void) {
  book_open();
  spin_lock_bit(&sibling_lock, 0);
  if (!tree_right()) tree_make();
  spin_unlock_bit(&sibling_lock, 0);
  book_close();
}

void mend_say(void) {
  if (!__atomic_load_n(&says, __ATOMIC_RELAXED)) return;
  book_open();
  says = 0;
  for (Entry *e = oldest; e; e = e->newer) {
    if (!e->hurt) continue;
    e->hurt = FALSE;
    host_log("tosrun: %s: its CTask was written over: %s", e->name, e->sys ? "it is as it was before" : "it ends");
  }
  book_close();
}

/* TaskEnd() can't end the task, for something in it is broken: do
 * without it.  Its memory stays. */
void task_drop(CTask *t) {
  Entry *e = *place(t);
  if (!e || e->sys) return;
  CTask *next = e->next ? e->next->task : NULL, *last = e->next ? e->last->task : NULL;
  host_log("tosrun: %s: it can't be ended as it should be", e->name);
  prog_task_end(t);
  book_open();
  spin_lock_bit(&sibling_lock, 0);
  if (next) {
    next->last_task = last;
    last->next_task = next;
  }
  t->task_signature = 0;
  for (Entry *c = oldest; c; c = c->newer)
    if (c->parent == t) {
      c->task->parent_task = c->parent = adam_task;
      LBts(&c->task->task_flags, TASKf_KILL_TASK);
    }
  book_gone(t);
  tree_make();
  spin_unlock_bit(&sibling_lock, 0);
  book_close();
  if (sys_focus_task == t) sys_focus_task = NULL;
}
