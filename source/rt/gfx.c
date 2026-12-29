/* gfx.c --- a program with TempleOS's windows.
 *
 * It has a screen, a keyboard and a mouse (x11.c), Adam's window manager,
 * and a window for its text and its drawing, as large as the screen, like
 * the terminal TOSRUN runs a program in.  What TempleOS does for these when
 * it starts, StartOS.HC, is here; the statements that belong to Adam's
 * variables have run before (source/host/link.c, choose()). */
#include "../kernel/kernel.h"
#include "../hc/hc.h"
#include "../host/host.h"

void KbdMsInit(void);
CKeyDevEntry *KeyDevAdd(void *fp_put_key, void *fp_puts, I64 priority, Bool key_descs);
extern I64 (*sys_extern_table[])();
void MsInit(void);
Bool MsHardDrvrInstall(I64 dummy);
void rt_window(void);
void title_init(CTask *winmgr);    /* canvas.c */
void rt_flush_last(void);

/* HolyC functions of TempleOS's. */
#define HC(name) extern U8 name[] __asm__("hc." #name)
HC(WinMgrTask);
HC(DocNew);
HC(DocBorderNew);
HC(WinScrollsInit);
HC(WinMax);
HC(WinZBufUpdate);
HC(DocPutKey);
HC(KDDocPutS);
HC(WinToTop);
HC(WinFocus);

/* The linker wants this in a program that has some of Adam's graphics,
 * and with it comes what hangs on it (RT_INIT(..., rt_gfx)). */
__attribute__((used)) void rt_gfx(void) {
  RT_NEED(rt_desktop);
  RT_NEED(rt_adam_idle);
  RT_NEED(rt_terminal);
  RT_NEED(rt_show);
  RT_NEED(RawPutChar);
  RT_NEED(prog_out);
  RT_NEED(host_irq_poll);
  RT_NEED(host_irq_pending);
  RT_NEED(kbd_tick);
  RT_NEED(kbd_irq_ret);
}

HostView rt_view;                  /* tosrun -o with --view */

RT_INIT(15, rt_gfx) {
  if (rt_view.w) view_set(rt_view.x, rt_view.y, rt_view.w, rt_view.h);
  vga_init();
  KbdMsInit();
  MsInit();
  MsHardDrvrInstall(0);
  rt_timer();
  tosrun_at_exit(rt_flush_last);
}

/* What the program's own window shows is on stdout too. */
TextOut *prog_out(CTask *task) { return task == rt_task ? &out_std : NULL; }

/* KDDocPutKey(): a key goes to the task's document.  Without F5 and F7,
 * with which TempleOS's user runs the file and asks God for a word. */
HC_THUNK(KDDocKey, 2, B);
__attribute__((used)) static Bool KDDocKey(I64 ch, I64 sc) {
  U8 key = (U8)sc;
  if (Fs->put_doc && !(!ch && !(sc & SCF_CTRL) && (key == SC_F1 + 4 || key == SC_F1 + 6)))
    hc_call3(DocPutKey, (I64)Fs->put_doc, ch, sc);
  return FALSE;
}

/* Adam, when the statements are done. */
void rt_desktop(void) {
  KeyDevAdd(C2HC(KDDocKey, "ii", 'B'), KDDocPutS, 0x80000000, TRUE);       /* and what is printed */
  sys_extern_table[EXT_WIN_TO_TOP] = (I64 (*)())WinToTop;
  sys_extern_table[EXT_WIN_FOCUS] = (I64 (*)())WinFocus;
  Fs->win_inhibit = WIG_TASK_DFT - WIF_SELF_BORDER - WIF_SELF_GRAB_SCROLL - WIF_SELF_CTRLS;
  LBts(&Fs->display_flags, DISPLAYf_CHILDREN_NOT_ON_TOP);
  LBts(&Fs->display_flags, DISPLAYf_NOT_RAW);
  sys_winmgr_task = Spawn(WinMgrTask, NULL, (U8 *)"Window Mgr", -1, NULL, 0, 1 << JOBf_ADD_TO_QUE);
  title_init(sys_winmgr_task);
  rt_window();
}

/* The window manager's messages for Adam: nobody reads them, and a task
 * with messages does not wait. */
void rt_adam_idle(void) { FlushMsgs(NULL); }

/* A window for a task; the program's own fills the screen.  This is
 * DocTermNew() without the pull-down menu, which is for the editor and
 * the command line, and without what a right click on a file does there. */
void rt_terminal(Bool whole_screen) {
  CDoc *doc = (CDoc *)hc_call2(DocNew, 0, 0);
  doc->max_entries = 4096;
  doc->desc = CH8("Term");
  Fs->border_src = BDS_CUR_DRV;
  Fs->put_doc = Fs->display_doc = doc;
  Fs->border_doc = (CDoc *)hc_call1(DocBorderNew, (I64)doc);
  hc_call1(WinScrollsInit, (I64)Fs);
  LBts(&Fs->display_flags, DISPLAYf_NOT_RAW);
  LBts(&Fs->display_flags, DISPLAYf_SHOW);
  if (whole_screen) hc_call1(WinMax, (I64)Fs);
  else hc_call2(WinToTop, (I64)Fs, TRUE);
  hc_call0(WinZBufUpdate);
}
