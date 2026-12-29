/* left.c --- what a program leaves behind in the system when it ends.
 *
 * A program can give the system functions of its own: a wall paper, a key
 * device, an interrupt's handler, a job for another CPU.  When its task
 * ends TempleOS frees the memory that they are in, and goes on calling
 * them: that works until somebody else gets the memory.  TOSRUN keeps the
 * memory of a task that has ended for as long as something of the system
 * leads into it: so these go on working, however long.
 *
 * And one that throws would do so for ever, a key device's even in the
 * report of its own exception.  So the system's own is put back for it. */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"
#include "../host/host.h"

/* The task gives a lock back.  A <CTRL-ALT-c> that has waited for that is lost. */
static void lock_end(HeldDoc *h, CTask *task) {
  CDoc *doc = h->doc;
  h->doc = NULL;
  if (!doc || !in_mem((U64)doc, sizeof(CDoc)) || doc->doc_signature != DOC_SIGNATURE_VAL || doc->owning_task != task) return;
  if (LBtr(&doc->flags, DOCf_BREAK_UNLOCKED)) {
    LBtr(&task->task_flags, TASKf_BREAK_LOCKED);
    LBtr(&task->task_flags, TASKf_PENDING_BREAK);
  }
  doc->owning_task = NULL;
  LBtr(&doc->locked_flags, DOClf_LOCKED);
}

void doc_locks_end(CTask *task) {
  HeldDoc *held = heap_docs(task->code_heap);
  for (int i = 0; held && i < HEAP_DOCS; i++) lock_end(&held[i], task);
}

/* except.c: a throw is about to land in the frame at rbp, or in one outside
 * of that.  A function that is gone then can't give its locks back. */
void doc_locks_unwound(void *rbp) {
  HeldDoc *held = heap_docs(Fs->code_heap);
  for (int i = 0; held && i < HEAP_DOCS; i++)
    if (held[i].doc && frame_later(Fs, (U64)held[i].frame, (U64)rbp)) lock_end(&held[i], Fs);
}

/* DocLock() and DocUnlock(), which note who holds what: a task that ends,
 * and a function that an exception comes out of, give their locks back.
 * In TempleOS everybody else waits for ever: for the window manager, when
 * something in a window's text has thrown. */
OWN_FRAME Bool HostDocLock(CDoc *doc) {
  if (Bt(&doc->locked_flags, DOClf_LOCKED) && doc->owning_task == Fs) return FALSE;
  for (I64 since = 0; LBts(&doc->locked_flags, DOClf_LOCKED); Yield())
    if (TaskValidate(doc->owning_task)) since = 0;
    else if (!since) since = cnts.jiffies;
    else if (cnts.jiffies - since > JIFFY_FREQ / 2) break;            /* nobody has it: something wrote over the document */
  if (doc->owning_task != Fs) LBEqu(&doc->flags, DOCf_BREAK_UNLOCKED, BreakLock(Fs));
  doc->owning_task = Fs;
  void **frame = __builtin_frame_address(0);         /* of the function that called DocLock(), HolyC, which came here through a thunk */
  for (int i = 0; i < 3 && on_stk(Fs, (U64)frame, 0); i++) frame = *frame;
  HeldDoc *held = heap_docs(Fs->code_heap);
  for (int i = 0; held && i < HEAP_DOCS; i++)
    if (!held[i].doc) {
      held[i] = (HeldDoc){doc, frame};
      break;
    }
  return TRUE;
}

Bool HostDocUnlock(CDoc *doc) {
  if (!Bt(&doc->locked_flags, DOClf_LOCKED) || doc->owning_task != Fs) return FALSE;
  HeldDoc *held = heap_docs(Fs->code_heap);
  for (int i = 0; held && i < HEAP_DOCS; i++)
    if (held[i].doc == doc) held[i].doc = NULL;
  doc->owning_task = NULL;
  Bool unlock_break = Bt(&doc->flags, DOCf_BREAK_UNLOCKED);
  LBtr(&doc->locked_flags, DOClf_LOCKED);
  if (unlock_break) BreakUnlock(Fs);
  return TRUE;
}

/* ------------------------------------------------------------ who leads into an ended task's memory? */

typedef struct Left {
  U32 code, data;                   /* its heaps, by their numbers */
} Left;

static Bool leads_in(const Left *l, U64 a) {
  const U32 heap = heap_num_at(a);
  return heap && (heap == l->code || heap == l->data);
}

/* The eight bytes at p?  A number looks like an address now and then: so
 * only the start of a block counts. */
static Bool one_leads_in(const Left *l, const U8 *p) {
  U64 a;
  memcpy(&a, p, 8);
  return !(a & 7) && leads_in(l, a) && is_block((void *)a);
}

/* Any of the n bytes at p, every so many of them? */
static Bool any_leads_in(const Left *l, const void *p, I64 n, I64 step) {
  for (I64 i = 0; i + 8 <= n; i += step)
    if (one_leads_in(l, (const U8 *)p + i)) return TRUE;
  return FALSE;
}

/* The same for a table of n functions, which can be in the middle of an asm block. */
static Bool any_fun_in(const Left *l, void *table, I64 n) {
  for (I64 i = 0; i < n; i++)
    if (leads_in(l, ((U64 *)table)[i])) return TRUE;
  return FALSE;
}

#ifdef TOSRUN_RT                   /* a stand-alone program: ExePutS() needs this file */

/* All variables: they are in one piece. */
static Bool vars_lead_in(const Left *l) {
  extern U8 rt_data[], rt_data_end[];   /* the linker's */
  return any_leads_in(l, rt_data, rt_data_end - rt_data, 1);     /* HolyC packs its classes */
}

#else

extern U8 *tosrun_idt[256];

/* What the class has at p: its members that are pointers, or as large as one. */
static Bool class_leads_in(const Left *l, const U8 *p, const CHashClass *c, int depth) {
  if (c->ptr_stars_cnt || !c->member_lst_and_root) return c->size == 8 && one_leads_in(l, p);
  if (depth > 20) return FALSE;
  if (c->base_class && class_leads_in(l, p, c->base_class, depth + 1)) return TRUE;
  for (const CMemberLst *m = c->member_lst_and_root; m; m = m->next) {
    if (!m->member_class) continue;
    const I64 size = m->fun_ptr ? 8 : m->member_class->size, cnt = m->dim.next ? m->dim.total_cnt : 1;
    if (size <= 0 || m->offset < 0 || cnt > c->size || m->offset + cnt * size > c->size) continue;
    for (I64 i = 0; i < cnt; i++) {
      const U8 *at = p + m->offset + i * size;
      if (m->fun_ptr ? one_leads_in(l, at) : class_leads_in(l, at, m->member_class, depth + 1)) return TRUE;
    }
  }
  return FALSE;
}

/* The system's variables: C's, by name, and Adam's. */
static Bool vars_lead_in(const Left *l) {
  if (any_fun_in(l, keydev.fp_ctrl_alt_cbs, 26) || any_fun_in(l, tosrun_idt, 256) ||
      any_fun_in(l, sys_extern_table, EXT_EXTS_NUM) || any_leads_in(l, cpu_structs, mp_cnt * sizeof(CCPU), 8))
    return TRUE;
  for (CHashTable *t = adam_task->hash_table; t; t = t->next)
    for (I64 i = 0; i <= t->mask; i++)
      for (CHashGlblVar *v = (CHashGlblVar *)t->body[i]; v; v = (CHashGlblVar *)v->next)
        if (v->type & HTT_GLBL_VAR && v->data_addr && v->var_class) {
          const I64 size = v->fun_ptr ? 8 : v->var_class->size, cnt = v->dim.next ? v->dim.total_cnt : 1;
          if (size < 8 || !mem_readable(v->data_addr, size * cnt)) continue;
          for (I64 k = 0; k < cnt; k++) {
            const U8 *at = v->data_addr + k * size;
            if (v->fun_ptr ? one_leads_in(l, at) : class_leads_in(l, at, v->var_class, 0)) return TRUE;
          }
        }
  return FALSE;
}

#endif

static Bool task_leads_in(CTask *t, void *l) {
  return leads_in(l, (U64)heap_start_of(t->code_heap)) || leads_in(l, (U64)t->draw_it) || leads_in(l, (U64)t->task_end_cb);
}

/* Is the memory of a task that has ended still in use?  Only functions are
 * given to the system: a task that has compiled none leaves nothing.  (In a
 * stand-alone program its own are always there.) */
Bool task_left_in_use(CTask *task) {
  if (!heap_code_in(task->code_heap)) return FALSE;
  Left l = {heap_num(task->code_heap), heap_num(task->data_heap)};
  for (CKeyDevEntry *k = keydev.put_key_head.next; k != &keydev.put_key_head; k = k->next)
    if (leads_in(&l, (U64)k->put_key) || leads_in(&l, (U64)k->put_s)) return TRUE;
  for (I64 i = 0; i < mp_cnt; i++)
    if (job_leads(i, (Bool (*)(void *, U64))leads_in, &l)) return TRUE;
  return any_task(task_leads_in, &l) || vars_lead_in(&l);
}

#ifndef TOSRUN_RT

/* ------------------------------------------------------------ hooks that throw, or lead nowhere */

typedef struct Hook {
  const char *name;
  void **at, *std;                  /* what the system had there last */
  Bool data;                        /* no function, but something that the system can't do without */
} Hook;

enum { HK_KBD = 4, HK_ADAM = HK_KBD + 26, HK_KFIFO = HK_ADAM + 20, HK_NUM = HK_KFIFO + 2 };
static Hook hooks[HK_NUM] = {
    {"fp_update_ctrls", &fp_update_ctrls, NULL, FALSE}, {"fp_set_std_palette", &fp_set_std_palette, NULL, FALSE},
    {"fp_getstr2", &fp_getstr2, NULL, FALSE}, {"fp_doc_put", &fp_doc_put, NULL, FALSE},
    [HK_ADAM] = {"gr.fp_final_scrn_update", NULL, NULL, FALSE}, {"gr.fp_wall_paper", NULL, NULL, FALSE},
    {"gr.fp_draw_ms", NULL, NULL, FALSE}, {"gr.fp_draw_grab_ms", NULL, NULL, FALSE},
    {"gr.to_8_bits", NULL, NULL, TRUE}, {"gr.to_8_colors", NULL, NULL, TRUE}, {"gr.scrn_image", NULL, NULL, TRUE},
    {"gr.dc", NULL, NULL, TRUE}, {"gr.dc1", NULL, NULL, TRUE}, {"gr.dc2", NULL, NULL, TRUE},
    {"gr.dc_cache", NULL, NULL, TRUE}, {"gr.text_base", NULL, NULL, TRUE}, {"gr.win_z_buf", NULL, NULL, TRUE},
    {"gr.win_uncovered_bitmap", NULL, NULL, TRUE}, {"wall", NULL, NULL, TRUE}, {"winmgr.t", NULL, NULL, TRUE},
    {"gr.zoomed_dc", NULL, NULL, TRUE}, {"gr.vga_text_cache", NULL, NULL, TRUE}, {"gr.sprite_hash", NULL, NULL, TRUE},
    {"gr.empty_sprite", NULL, NULL, TRUE},
    [HK_KFIFO] = {"kbd.fifo2", (void **)&kbd.fifo2, NULL, TRUE},
    {"kbd.scan_code_fifo", (void **)&kbd.scan_code_fifo, NULL, TRUE}};

/* Adam's variables: the kernel knows them by name only. */
static void hooks_find(void) {
  for (int i = HK_ADAM; i < HK_KFIFO; i++) {
    U8 var[32];
    const char *dot = strchrnul(hooks[i].name, '.');
    snprintf((char *)var, sizeof var, "%.*s", (int)(dot - hooks[i].name), hooks[i].name);
    CHashGlblVar *v = (CHashGlblVar *)HashFind(var, adam_task->hash_table, HTT_GLBL_VAR, 1);
    CMemberLst *m = v && *dot ? MemberFind((U8 *)dot + 1, v->var_class) : NULL;
    if (v && (m || !*dot)) hooks[i].at = (void **)(v->data_addr + (m ? m->offset : 0));
  }
  for (int i = HK_KBD; keydev.fp_ctrl_alt_cbs && i < HK_ADAM; i++) {
    hooks[i].name = "a CtrlAltCBSet() function";
    hooks[i].at = (void **)keydev.fp_ctrl_alt_cbs + (i - HK_KBD);
  }
}

/* A program's, for the rest is C functions and Adam's. */
static Bool of_program(void *f) { return mem_of_program((U64)f); }

/* Can that be the system's own?  Functions are in TOSRUN itself or Adam's;
 * data is there from the start, and a new one is a block of memory. */
static Bool of_system(const Hook *h, void *p) {
  extern char __executable_start[], end[];
  const U64 a = (U64)p;
  if (p == h->std || (a >= (U64)__executable_start && a < (U64)end)) return TRUE;
  if (!mem_of_system(a) || !in_mem(a, 8)) return !p && !h->data;
  return !h->data || !h->std || is_block(p);
}

/* Variables that never change, but every program can write to them. */
static void vars_right(void) {
  static U32 level;
  text_right();
  if (hc_adam_task != adam_task) hc_adam_task = adam_task;
  if (hc_mp_cnt < 1 || hc_mp_cnt > mp_cnt) hc_mp_cnt = mp_cnt;
  if (cpu_structs_ptr != cpu_structs) cpu_structs_ptr = cpu_structs;
  sys_bps_right();
  if (sys_focus_task && !TaskValidate(sys_focus_task)) sys_focus_task = NULL;
  if (scrncast.dc && !is_block(scrncast.dc)) scrncast.dc = NULL;          /* the next picture makes one */
  if (scrncast.record && !scrncast.print_fmt) scrncast.record = FALSE;    /* nobody has started it */
  level |= sys_run_level & 0xFFFF & ~(1 << RLf_AUTO_COMPLETE);      /* all others only come */
  if ((sys_run_level & level) != level) sys_run_level |= level;
}

/* A font is no code, and may lie anywhere. */
static Bool font_gone(void *f) { return !mem_readable(f, 256 * FONT_HEIGHT) || (of_program(f) && mem_is_free((U64)f)); }

/* For each frame: note the system's own hooks, and see that no other one leads to memory that nobody has. */
void hooks_check(void) {
  vars_right();
  if (font_gone(text.font)) text.font = sys_font_std;
  if (font_gone(text.aux_font)) text.aux_font = sys_font_cyrillic;
  if (!hooks[HK_ADAM].at) hooks_find();
  for (int i = 0; i < HK_NUM; i++) {
    Hook *h = &hooks[i];
    if (!h->at) continue;
    void *f = *h->at;
    if (of_system(h, f))
      h->std = f;
    else if (!of_program(f) || (h->data ? !is_block(f) : mem_is_free((U64)f))) {
      *h->at = h->std;
      host_log("tosrun: %s led to memory that nobody has: the system's own is back", h->name);
    }
  }
}

/* Is one of the callers in the function f?  Or f no function at all, and what faulted at rip? */
static Bool threw_in(void *f, U8 **callers, U64 rip) {
  if (f && (U64)f == rip) return TRUE;
  if (!of_program(f) || mem_is_free((U64)f)) return FALSE;
  for (int i = 0; i < TASK_EXCEPT_CALLERS; i++)
    if (in_block_of(f, (U64)callers[i])) return TRUE;
  return FALSE;
}

/* Something throws (except.c), or will (kdbg.c); out: out of the report
 * of a fault or an exception.  A key device may throw on purpose, for the
 * program that prints to catch: but not that. */
void hooks_threw(I64 ch, Bool out, U64 rip) {
  if (ch == CH8("Break")) return;                       /* the user did */
  if (!out && ch != CH8("Fault") && Fs != sys_winmgr_task) return;
  if (Fs == sys_winmgr_task) {
    hooks_check();
    ctrls_threw();
  }
  U8 *callers[TASK_EXCEPT_CALLERS] = {NULL};
  frames_visible(__builtin_frame_address(0), Fs, callers, TASK_EXCEPT_CALLERS);
  for (CKeyDevEntry *k = keydev.put_key_head.next, *next; k != &keydev.put_key_head; k = next) {
    next = k->next;
    if (threw_in(k->put_key, callers, rip) || threw_in(k->put_s, callers, rip)) {
      KeyDevRem(k);
      host_log("tosrun: a KeyDevAdd() function threw: it is no key device any more");
    }
  }
  for (int i = 0; i < HK_NUM; i++) {
    Hook *h = &hooks[i];
    if (!h->at || *h->at == h->std) continue;
    if (h->data ? Fs == sys_winmgr_task : threw_in(*h->at, callers, rip)) {
      *h->at = h->std;
      host_log(h->data ? "tosrun: the window manager threw: %s is the system's own again"
                       : "tosrun: %s threw: the system's own is back", h->name);
    }
  }
}

#endif
