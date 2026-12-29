/* glbls.c --- kernel globals (Kernel/KGlbls.HC) and their boot-time
 * setup (SysGlblsInit and SysGrInit in Kernel/KMain.HC).
 *
 * HolyC code sees these through the extern declarations in KernelB.HH
 * and KernelC.HH, so their layouts are the TempleOS ones (source/gen/tosrun.h).
 * TempleOS classes are packed; the globals are aligned here because
 * several CPUs update fields like cnts.jiffies and kbd.scan_code with
 * locked instructions. */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"
#include <time.h>
#include <math.h>
#include <sys/mman.h>
#include "../gen/fonts.h"      /* sys_font_std, sys_font_cyrillic (native FontStd.HC.Z) */

#define GLBL __attribute__((aligned(64)))

CJob sys_macro_head GLBL;
CTask *sys_macro_task;
CDoc *sys_clip_doc;

U8 *rev_bits_table,   /* table with U8 bits reversed */
    *set_bits_table;  /* table with count of set bits in a U8 */
CDate local_time_offset;
F64 sys_os_version = 5.030;
#ifdef TOSRUN_RT
F64 *pow10_I64 = pow10_tab;
#else
F64 *pow10_I64;
#endif

CAutoCompleteDictGlbls acd GLBL;
CAutoCompleteGlbls ac GLBL;
CCntsGlbls cnts GLBL;
CDbgGlbls dbg GLBL;
CDevGlbls dev GLBL;
CGridGlbls ms_grid GLBL;
CMsStateGlbls ms GLBL, ms_last GLBL;
CKbdStateGlbls kbd GLBL;
CKeyDevGlbls keydev GLBL;
CMsHardStateGlbls ms_hard GLBL, ms_hard_last GLBL;
CScrnCastGlbls scrncast GLBL;
CTextGlbls text GLBL;

/* HolyC function pointers: Adam fills them in. */
void *fp_getstr2, *fp_update_ctrls, *fp_doc_put, *fp_set_std_palette;

/* The VGA memory TempleOS writes in raw mode: one bit per pixel, all
 * planes alike (white on black).  The host shows it until the window
 * manager draws its first frame. */

U8 *SysGetStr2(I64 flags);
void KeyDevInit(void);
void ProgressBarsRst(U8 *path);
I64 HPET(void);
I64 TimeCal(void);
CDate Now(void);

/* ------------------------------------------------------------ setup
 *
 * A program that tosrun -o makes does only what is for things that it has
 * (RT_INIT, rt/rt.h). */

RT_INIT_HC(10, sys_cache_line_width) {
  U32 a, b, c, d;
  __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
  extern I64 sys_cache_line_width;
  sys_cache_line_width = ((b >> 8) & 0xFF) * 8;
  if (!sys_cache_line_width) sys_cache_line_width = 64;
}

RT_INIT(10, sys_macro_head) { QueInit(&sys_macro_head); }

RT_INIT(10, rev_bits_table) {
  rev_bits_table = CAlloc(256, adam_task);
  for (I64 i = 0; i < 256; i++)
    for (I64 j = 0; j < 8; j++)
      if (i >> (7 - j) & 1) rev_bits_table[i] |= 1 << j;
}

RT_INIT(10, set_bits_table) {
  set_bits_table = CAlloc(256, adam_task);
  for (I64 i = 0; i < 256; i++) set_bits_table[i] = __builtin_popcountll(i);
}

RT_INIT(10, HPET_start) { HPET_start = HPET(); }

/* Counters: KGlbls.HC starts them at {1,0,2676302000,...}; here the TSC is
 * measured and the HPET is the host's monotonic clock in ns. */
RT_INIT(10, cnts) {
  cnts.jiffies = 1;
  cnts.HPET_freq = HPET_FREQ;
  cnts.HPET_kHz_freq = HPET_FREQ / 1000;
  if (!HPET_start) init_HPET_start();
  cnts.HPET_initial = HPET_start;
}

#ifdef TOSRUN_RT
void rt_tsc(void) {
  if (cnts.time_stamp_calibrated) return;
  TimeCal();
  const I64 t = HPET();
  while (HPET() - t < HPET_FREQ / 1000) {}
  cnts.time_stamp_freq_initial = TimeCal();
}
#endif

RT_INIT(40, scrncast) {
  QueInit(&scrncast.snd_head);
  scrncast.t0_now = Now();
  scrncast.t0_tS = tS();
}

/* dev.uncached_alias+phys is physical memory to TempleOS, for the
 * registers of devices: here the IOAPIC and local APIC pages
 * (0xFEC00000..0xFEE00FFF) are plain memory, where a program's writes
 * stay (EOI, IOAPIC routing) and change nothing, and reads give back
 * what was written, 0 at first ("not busy").  The rest of it is not
 * there: a program that reaches further faults. */
RT_INIT_HC(40, dev) {
  QueInit(&dev.pci_head);
  QueInit(&dev.mem32_head);
  U8 *apic = mmap(NULL, LAPIC_BASE + 0x1000 - IOAPIC_REG, PROT_READ | PROT_WRITE,
                  MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (apic != MAP_FAILED) dev.uncached_alias = apic - IOAPIC_REG;
}

RT_INIT_HC(40, dbg) { dbg.fun_seg_cache = CAlloc(FUN_SEG_CACHE_SIZE * sizeof(CFunSegCache), adam_task); }

/* SysGrInit: 640x480 16-color mode. */
RT_INIT(10, text) {
  text.cols = RAW_COLS;
  text.rows = RAW_ROWS;
}

static void raw_init(void) {
  text.font = sys_font_std;
  text.aux_font = sys_font_cyrillic;
  text_right();
  *(I64 *)&text.border_chars[2] = 0x0908070605040302LL;
  *(U32 *)&text.border_chars[10] = 0x0D0C0B0A;
  LBts(&sys_run_level, RLf_VGA);
}
#ifdef TOSRUN_RT
RT_INIT(40, rt_gfx) { raw_init(); }
RT_INIT_CON(40, sys_font_std) { text.font = sys_font_std; }
#else
void glbls_init(void) {
  init_hc_sys_cache_line_width();
  init_sys_macro_head();
  init_rev_bits_table();
  init_set_bits_table();
  fp_getstr2 = c2hc(SysGetStr2, "i", 'p');
  KeyDevInit();
  pow10_table();
  init_cnts();
  TimeCal();                       /* since the start of main() */
  init_scrncast();
  ProgressBarsRst(NULL);
  init_hc_dev();
  init_hc_dbg();
  init_text();
  raw_init();
}
#endif
