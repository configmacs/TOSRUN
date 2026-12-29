/* exports.c --- kernel symbols HolyC can bind to.
 *
 * Each entry becomes an HTT_EXPORT_SYS_SYM in Adam's hash table, as the
 * TempleOS kernel's export table does at boot.  When the kernel headers
 * (KernelA.HH ...) are compiled, `extern` and `_extern` declarations of
 * these names bind to the C code through thunks made from the HolyC
 * prototypes.  Names without an entry stay extern until HolyC code
 * defines them. */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"
#include <math.h>

/* ---- C versions of TempleOS assembly routines ---- */
#define EXPORT __attribute__((used)) static    /* HolyC calls it, and nobody else */
/* Kernel/KUtils.HC: REP MOVSB/STOS leave RDI, the end, in RAX, so these
 * return dst+cnt; MemCpy() "only goes fwd", byte by byte, so a copy to
 * just past its source repeats it.  MemCmp() gives -1, 0 or 1.  A count
 * below 0 does nothing (TempleOS's RCX would run off through memory). */
/* A wild count would write over everything on its way to where there is no
 * more memory.  So look there first: it faults with nothing lost. */
static inline void far_end(const void *p, I64 cnt, U64 size) {
  U64 n;
  if (cnt <= 4096) return;
  if (__builtin_mul_overflow((U64)cnt, size, &n)) n = 1UL << 63;
  (void)*(const volatile U8 *)((U64)p + n - 1);
}
/* Few bytes: REP takes some time to start. */
EXPORT U8 *k_memcpy(U8 *dst, U8 *src, I64 cnt) {
  far_end(src, cnt, 1);
  far_end(dst, cnt, 1);
  if (cnt <= 64 && (U64)(dst - src) >= 8) {        /* 8 at a time are the same as one by one */
    for (; cnt >= 8; cnt -= 8, dst += 8, src += 8) *(U64 *)dst = *(U64 *)src;
    for (; cnt > 0; cnt--) *dst++ = *src++;
    return dst;
  }
  if (cnt > 0) __asm__ volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(cnt) : : "memory");
  return dst;
}
EXPORT U8 *k_memset(U8 *dst, I64 val, I64 cnt) {
  far_end(dst, cnt, 1);
  if (cnt <= 64) {
    const U64 v = (val & 0xFF) * 0x0101010101010101UL;
    for (; cnt >= 8; cnt -= 8, dst += 8) *(U64 *)dst = v;
    for (; cnt > 0; cnt--) *dst++ = (U8)v;
    return dst;
  }
  if (cnt > 0) __asm__ volatile("rep stosb" : "+D"(dst), "+c"(cnt) : "a"(val) : "memory");
  return dst;
}
EXPORT U16 *k_memset_u16(U16 *dst, I64 val, I64 cnt) {
  far_end(dst, cnt, 2);
  if (cnt > 0) __asm__ volatile("rep stosw" : "+D"(dst), "+c"(cnt) : "a"(val) : "memory");
  return dst;
}
EXPORT U32 *k_memset_u32(U32 *dst, I64 val, I64 cnt) {
  far_end(dst, cnt, 4);
  if (cnt > 0) __asm__ volatile("rep stosl" : "+D"(dst), "+c"(cnt) : "a"(val) : "memory");
  return dst;
}
EXPORT I64 *k_memset_i64(I64 *dst, I64 val, I64 cnt) {
  far_end(dst, cnt, 8);
  if (cnt > 0) __asm__ volatile("rep stosq" : "+D"(dst), "+c"(cnt) : "a"(val) : "memory");
  return dst;
}
/* Page by page: behind the first difference there may be no memory. */
EXPORT I64 k_memcmp(U8 *a, U8 *b, I64 cnt) {
  while (cnt > 0) {
    const I64 m = MinI64(cnt, 4096 - MaxI64((U64)a & 4095, (U64)b & 4095));
    const int r = memcmp(a, b, m);
    if (r) return r > 0 ? 1 : -1;
    a += m;
    b += m;
    cnt -= m;
  }
  return 0;
}
/* _CALL and _CALL_IND skip a NULL function and return 0. */
EXPORT I64 k_call(U8 *code) { return code ? hc_call(code, 0, NULL) : 0; }
EXPORT I64 k_call_ind(U8 *fp, I64 argc, I64 *argv) { return fp ? hc_call(fp, argc, argv) : 0; }
EXPORT I64 k_xchg_i64(I64 *d, I64 v) { return __atomic_exchange_n(d, v, __ATOMIC_SEQ_CST); }
EXPORT I64 k_xchg_u32(U32 *d, I64 v) { return __atomic_exchange_n(d, (U32)v, __ATOMIC_SEQ_CST); }
EXPORT I64 k_xchg_u16(U16 *d, I64 v) { return __atomic_exchange_n(d, (U16)v, __ATOMIC_SEQ_CST); }
EXPORT I64 k_xchg_u8(U8 *d, I64 v) { return __atomic_exchange_n(d, (U8)v, __ATOMIC_SEQ_CST); }
EXPORT I64 k_bequ(void *bits, I64 bit, I64 val) {
  I64 r = Bt(bits, bit);
  if (val) Bts(bits, bit); else Btr(bits, bit);
  return r;
}
EXPORT I64 k_lbequ(void *bits, I64 bit, I64 val) { return val ? LBts(bits, bit) : LBtr(bits, bit); }
/* CMOVL then CMOVG (CMOVB, CMOVA): when lo>hi, hi wins. */
EXPORT I64 k_clamp_i64(I64 num, I64 lo, I64 hi) {
  if (num < lo) num = lo;
  if (num > hi) num = hi;
  return num;
}
EXPORT U64 k_clamp_u64(U64 num, U64 lo, U64 hi) {
  if (num < lo) num = lo;
  if (num > hi) num = hi;
  return num;
}
EXPORT F64 k_round(F64 d) { return nearbyint(d); }      /* FRNDINT, as _ROUND sets it: to nearest */
EXPORT F64 k_sign(F64 d) { return d > 0 ? 1.0 : d < 0 ? -1.0 : 0.0; }   /* FTST: NaN and -0.0 give 0.0 */
EXPORT void k_nop(void) {}
/* The task's own x87 control word: task_switch() keeps one per task. */
EXPORT I64 k_fstcw(void) { U16 w; __asm__ volatile("fnstcw %0" : "=m"(w)); return w; }
/* What HolyC calculates with SSE2 here leaves its flags in MXCSR: the same six bits. */
EXPORT I64 k_fstsw(void) {
  U16 w;
  U32 m;
  __asm__ volatile("fnstsw %0; stmxcsr %1" : "=m"(w), "=m"(m));
  return w | (m & 0x3F);
}
EXPORT void k_fldcw(I64 w) { U16 v = (U16)w; __asm__ volatile("fldcw %0" : : "m"(v)); }
EXPORT void k_fclex(void) {
  U32 m;
  __asm__ volatile("fnclex; stmxcsr %0" : "=m"(m));
  m &= ~0x3Fu;
  __asm__ volatile("ldmxcsr %0" : : "m"(m));
}
/* x87.c: KMathA.HC's routines */
F64 rt_pow10(F64), x87_exp(F64), rt_pow(F64, F64), x87_log10(F64), x87_log2(F64), x87_ln(F64);
F64 x87_arg(F64, F64), x87_sqr(F64);
EXPORT void k_sys_hlt(void) { for (;;) Yield(); }
EXPORT void k_rep_in(U8 *buf, I64 cnt, I64 port) { (void)port; memset(buf, 0xFF, cnt > 0 ? cnt : 0); }
EXPORT void k_rep_out(U8 *buf, I64 cnt, I64 port) { (void)buf; (void)cnt; (void)port; }
EXPORT void k_cpuid(U32 rax, void *res) {
  U32 a, b, c, d;
  __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(rax), "c"(0));
  I64 *r = res;                  /* CRAXRBCRCXRDX: four I64 */
  r[0] = a; r[1] = b; r[2] = c; r[3] = d;
}
EXPORT void k_set_msr(I64 msr, I64 val) { (void)msr; (void)val; }
EXPORT Bool k_far_call32(void *fp) { (void)fp; return FALSE; }   /* no 32-bit BIOS here */

I64 (*sys_extern_table[EXT_EXTS_NUM])();
I64 (**sys_extern_table_ptr)() = sys_extern_table;
I64 k_call_ext_str0(const char *name) { return k_call_ext_str((U8 *)name, 0, NULL); }

EXPORT I64 k_call_ext_num(I64 num, I64 argc, I64 *argv) {
  if (num < 0 || num >= EXT_EXTS_NUM || !sys_extern_table[num]) return 0;
  return hc_call((U8 *)sys_extern_table[num], argc, argv);
}

/* Call by name: HolyC functions take their arguments on the stack; a
 * bare C export (no HolyC prototype) gets them in registers. */
/* CallExtStr: call a function by name if it exists (skip it if it is only
 * declared, as TempleOS does with its zero exe_addr). */
#ifdef TOSRUN_RT
I64 k_call_ext_str(U8 *name, I64 argc, I64 *argv) {
  void *f = rt_fun(name);
  return f ? hc_call(f, argc, argv) : 0;
}
#else
I64 k_call_ext_str(U8 *name, I64 argc, I64 *argv) {
  CHash *h = HashFind(name, Fs->hash_table, HTT_FUN | HTT_EXPORT_SYS_SYM, 1);
  if (!h) return 0;
  if (h->type & HTT_FUN) {
    CHashFun *f = (CHashFun *)h;
    if (Bt(&f->flags, Cf_EXTERN) || !f->exe_addr) return 0;
    return hc_call(f->exe_addr, argc, argv);
  }
  U8 *addr = (U8 *)((CHashExport *)h)->val;
  if (!addr) return 0;
  if (native_is_c((I64)addr)) {
    I64 a[6] = {0};
    for (I64 i = 0; i < argc && i < 6; i++) a[i] = argv[i];
    return ((I64(*)(I64, I64, I64, I64, I64, I64))addr)(a[0], a[1], a[2], a[3], a[4], a[5]);
  }
  return hc_call(addr, argc, argv);
}
#endif

/* D3 vector math (Kernel/KMathA.HC) */
typedef struct { F64 x, y, z; } D3;
EXPORT D3 *d3_copy(D3 *d, D3 *s) { *d = *s; return d; }
EXPORT D3 *d3_equ(D3 *d, F64 x, F64 y, F64 z) { d->x = x; d->y = y; d->z = z; return d; }
EXPORT D3 *d3_zero(D3 *d) { d->x = d->y = d->z = 0; return d; }
/* The rest are x87 (x87.c), rounding where TempleOS's do. */
D3 *x87_d3_add(D3 *, D3 *, D3 *), *x87_d3_sub(D3 *, D3 *, D3 *), *x87_d3_cross(D3 *, D3 *, D3 *);
D3 *x87_d3_add_equ(D3 *, D3 *), *x87_d3_sub_equ(D3 *, D3 *);
D3 *x87_d3_mul(D3 *, F64, D3 *), *x87_d3_div(D3 *, D3 *, F64);
D3 *x87_d3_mul_equ(D3 *, F64), *x87_d3_div_equ(D3 *, F64), *x87_d3_unit(D3 *);
F64 x87_d3_dist(D3 *, D3 *), x87_d3_dist_sqr(D3 *, D3 *), x87_d3_dot(D3 *, D3 *);
F64 x87_d3_norm(D3 *), x87_d3_norm_sqr(D3 *);

/* ---- kernel globals visible to HolyC ---- */
U32 sys_run_level = 0xFF;
U8 sys_heap_dbg, sys_heap_init_flag, sys_heap_init_val, sys_mem_init_flag, sys_mem_init_val;
U8 sys_staff_mode_flag, sys_var_init_flag, sys_var_init_val;
CTask *sys_focus_task;
/* SYS_PROGRESSES: SYS_PROGRESS1.. and their _MAX/_T0/_TF/_DESC are its fields. */
CProgress sys_progresses[PROGRESS_BARS_NUM] __attribute__((aligned(64)));
I64 mp_cnt = 1, mp_cnt_initial = 1, mp_cnt_lock;
I64 hc_mp_cnt = 1;                /* HolyC's: C code does not go by what programs can write to */
CTask *hc_adam_task;
extern CCPU cpu_structs[];
CCPU *cpu_structs_ptr = cpu_structs;
U64 mem_page_size = 0x200000;
U8 *mem_heap_base, *mem_heap_limit, *mem_mapped_space, *mem_physical_space;      /* mem_init() */
U32 mem_boot_base, sys_boot_blk, sys_boot_patch_table_base, sys_boot_src = 0x61;   /* BOOT_SRC_HARDDRV */
I64 sys_ctrl_alt_flags;
CDate sys_compile_time;
U16 sys_pci_busses;
CSema sys_semas[SEMA_SEMAS_NUM] __attribute__((aligned(64)));
I64 sys_cache_line_width = 64;
CBlkPool sys_code_bp_s, sys_data_bp_s;
/* The two pools: mem.c keeps their numbers.  As in TempleOS sys_data_bp
 * is NULL where code and data share one. */
CBlkPool *sys_code_bp, *sys_data_bp;
void sys_bps_right(void) {
  sys_code_bp = &sys_code_bp_s;
  sys_data_bp = mem_data.base ? &sys_data_bp_s : NULL;
}
CGDT sys_gdt;
U32 sys_PCIBIOS_service_dir, sys_pci_services;
U32 c32_eax, c32_ebx, c32_ecx, c32_edx, c32_esi, c32_edi, c32_eflags;

extern CBlkDevGlbls blkdev;

/* functions from other kernel files */
void hc_throw(I64 ch, I64 no_log);
I64 Now(void);
void Date2Struct(CDateStruct *ds, I64 cdt);
I64 Struct2Date(CDateStruct *ds);
I64 DayOfWeek(I64 i);
I64 YearStartDate(I64 year);
I64 FirstDayOfMon(I64 i), LastDayOfMon(I64 i), FirstDayOfYear(I64 i), LastDayOfYear(I64 i);
I64 Bcd2Bin(U64 b);
void NowDateTimeStruct(CDateStruct *ds);
U8 *StrPrint_hc(U8 *, U8 *, I64, I64 *), *CatPrint_hc(U8 *, U8 *, I64, I64 *), *MStrPrint_hc(U8 *, I64, I64 *);
void Print_hc(U8 *, I64, I64 *);
void DefinePrint_hc(U8 *, U8 *, I64, I64 *);
I64 ExePrint_hc(U8 *, I64, I64 *), ExePrint2_hc(U8 *, I64, I64 *), RunFile_hc(U8 *, I64, I64, I64 *),
    RunFile2_hc(U8 *, I64, I64, I64 *), LastFun_hc(I64, I64 *), StreamExePrint_hc(U8 *, I64, I64 *);
void StreamPrint_hc(U8 *, I64, I64 *);
F64 Pow10I64(I64 i);
I64 FloorI64(I64, I64);
U8 *MPrintQ(const U8 *, I64), *MPrintq(const U8 *, I64), *MPrintDate(I64), *MPrintTime(I64);
CHash *FunSegFind(U8 *addr, I64 *_offset);
void BFieldOrU32(U8 *bf, I64 bit, U64 pattern);
void ArcEntryGet(CArcCtrl *c), ArcCompressBuf(CArcCtrl *c), ArcExpandBuf(CArcCtrl *c), ArcCtrlDel(CArcCtrl *c);
Bool ArcFinishCompression(CArcCtrl *c);
CArcCtrl *ArcCtrlNew(Bool expand, I64 compression_type);
U8 *ExpandBuf(CArcCompress *arc, CTask *mem_task);
CArcCompress *CompressBuf(const U8 *src, I64 size, CTask *mem_task);
I64 ArcDetermineCompressionType(const U8 *src, I64 size);
CHashGeneric *HashPublic(const U8 *, I64, I64);
I64 HashLstAdd(const U8 *, I64, CHashTable *), HashDefineLstAdd(const U8 *, I64, CHashTable *);
I64 FramePtr(const U8 *, CTask *), FramePtrSet(const U8 *, I64, CTask *), FramePtrDel(const U8 *, CTask *);
CHashGeneric *FramePtrAdd(const U8 *, I64, CTask *);
I64 port_in(I64, I64);
void port_out(I64, I64, I64);
void SysDefinesLoad(void);
void PutChars(U64 ch);

/* ---- symbols by their assembler names (no C prototypes needed here) */
extern char x_GetOutOfDollar[] __asm__("GetOutOfDollar");
extern char x_PrintErr_hc[] __asm__("PrintErr_hc");
extern char x_PrintWarn_hc[] __asm__("PrintWarn_hc");
extern char x_BlkDevChk[] __asm__("BlkDevChk");
extern char x_DrvChk[] __asm__("DrvChk");
extern char x_BlkDevLock[] __asm__("BlkDevLock");
extern char x_BlkDevUnlock[] __asm__("BlkDevUnlock");
extern char x_DrvLock[] __asm__("DrvLock");
extern char x_DrvUnlock[] __asm__("DrvUnlock");
extern char x_Let2BlkDev[] __asm__("Let2BlkDev");
extern char x_DrvIsWritable[] __asm__("DrvIsWritable");
extern char x_DrvMakeFreeSlot[] __asm__("DrvMakeFreeSlot");
extern char x_DrvNextFreeLet[] __asm__("DrvNextFreeLet");
extern char x_DrvDel[] __asm__("DrvDel");
extern char x_DrvBlkDevDel[] __asm__("DrvBlkDevDel");
extern char x_DrvMap[] __asm__("DrvMap");
extern char x_DskCacheInit[] __asm__("DskCacheInit");
extern char x_DskCacheInvalidate[] __asm__("DskCacheInvalidate");
extern char x_DskChg[] __asm__("DskChg");
extern char x_DrvSerialNum[] __asm__("DrvSerialNum");
/* klabels.c */
extern char tosrun_put_hex_u64[], tosrun_put_hex_u32[], tosrun_put_hex_u16[], tosrun_put_hex_u8[];
extern char tosrun_put_chars[], tosrun_put_str[], tosrun_sys_idle_pt[], tosrun_sys_ram_reboot[], tosrun_sys_ram_reboot_end[];
extern U16 mem_e801[2];
extern CMemE820 mem_e820[];
extern U64 mem_pml2, mem_pml3, mem_pml4, mem_2meg_num, mem_1gig_num, mem_512gig_num;
extern U8 coreap_16bit_init[16];
/* kextra.c */
extern char x_StrPrintHex[] __asm__("StrPrintHex");
extern char x_PutHex[] __asm__("PutHex");
extern char x_ScaleIndent[] __asm__("ScaleIndent");
extern char x_YorN[] __asm__("YorN");
extern char x_PressAKey[] __asm__("PressAKey");
extern char x_AreYouSure[] __asm__("AreYouSure");
extern char x_ScanFlags[] __asm__("ScanFlags");
extern char x_StrPrintFlags[] __asm__("StrPrintFlags");
extern char x_Str2Date[] __asm__("Str2Date");
extern char x_Color2Str[] __asm__("Color2Str");
extern char x_Str2ColorU16[] __asm__("Str2ColorU16");
extern char x_Str2ColorU32[] __asm__("Str2ColorU32");
extern char x_HashEntrySize[] __asm__("HashEntrySize");
extern char x_HashEntrySize2[] __asm__("HashEntrySize2");
extern char x_HashTableSize2[] __asm__("HashTableSize2");
extern char x_HashSrcFileSet[] __asm__("HashSrcFileSet");
extern char x_SysSymImportsResolve[] __asm__("SysSymImportsResolve");
extern char x_MemberClassBaseFind[] __asm__("MemberClassBaseFind");
extern char x_MemberLstDel[] __asm__("MemberLstDel");
extern char x_ClassMemberLstDel[] __asm__("ClassMemberLstDel");
extern char x_IsLexExpression2Bin[] __asm__("IsLexExpression2Bin");
extern char x_LexPutLine[] __asm__("LexPutLine");
extern char x_SrcLineNum[] __asm__("SrcLineNum");
extern char x_SrcFileName[] __asm__("SrcFileName");
extern char x_SrcEdLink[] __asm__("SrcEdLink");
extern char x_PutSrcLink[] __asm__("PutSrcLink");
extern char x_ToFileLine[] __asm__("ToFileLine");
extern char x_EdLite[] __asm__("EdLite");
extern char x_EdLiteFileLine[] __asm__("EdLiteFileLine");
extern char x_E[] __asm__("E");
extern char x_FixSet[] __asm__("FixSet");
extern char x_Fix[] __asm__("Fix");
extern char x_Help[] __asm__("Help");
extern char x_HeapCtrlInit[] __asm__("HeapCtrlInit");
extern char x_HeapCtrlDel[] __asm__("HeapCtrlDel");
extern char x_MemPagAlloc[] __asm__("MemPagAlloc");
extern char x_MemPagFree[] __asm__("MemPagFree");
extern char x_MemPageTable[] __asm__("MemPageTable");
extern char x_Mem32DevAlloc[] __asm__("Mem32DevAlloc");
extern char x_Mem32DevFree[] __asm__("Mem32DevFree");
extern char x_Mem64DevAlloc[] __asm__("Mem64DevAlloc");
extern char x_Mem64DevFree[] __asm__("Mem64DevFree");
extern char x_Scale2Mem[] __asm__("Scale2Mem");
extern char x_TSSBusy[] __asm__("TSSBusy");
extern char x_CoreAPSethTask[] __asm__("CoreAPSethTask");
extern char x_IntEntryGet[] __asm__("IntEntryGet");
extern char x_IntEntrySet[] __asm__("IntEntrySet");
extern char x_CInit[] __asm__("CInit");
extern char x_PCIClassFind[] __asm__("PCIClassFind");
extern char x_PCIReadU8[] __asm__("PCIReadU8");
extern char x_PCIReadU16[] __asm__("PCIReadU16");
extern char x_PCIReadU32[] __asm__("PCIReadU32");
extern char x_PCIWriteU8[] __asm__("PCIWriteU8");
extern char x_PCIWriteU16[] __asm__("PCIWriteU16");
extern char x_PCIWriteU32[] __asm__("PCIWriteU32");
extern char x_ATAIDDrvs[] __asm__("ATAIDDrvs");
extern char x_ATAMount[] __asm__("ATAMount");
extern char x_ATAProbe[] __asm__("ATAProbe");
extern char x_ATAPIStartStop[] __asm__("ATAPIStartStop");
extern char x_ATAReadBlks[] __asm__("ATAReadBlks");
extern char x_ATAWriteBlks[] __asm__("ATAWriteBlks");
extern char x_ATARep[] __asm__("ATARep");
extern char x_ATARepFind[] __asm__("ATARepFind");
extern char x_MountIDEAuto[] __asm__("MountIDEAuto");
extern char x_BlkDevAdd[] __asm__("BlkDevAdd");
extern char x_BlkPoolAdd[] __asm__("BlkPoolAdd");
extern char x_BlkPoolInit[] __asm__("BlkPoolInit");
extern char x_BlkRead[] __asm__("BlkRead");
extern char x_BlkWrite[] __asm__("BlkWrite");
extern char x_BlkWriteZero[] __asm__("BlkWriteZero");
extern char x_Clus2Blk[] __asm__("Clus2Blk");
extern char x_ClusAlloc[] __asm__("ClusAlloc");
extern char x_ClusBlkRead[] __asm__("ClusBlkRead");
extern char x_ClusBlkWrite[] __asm__("ClusBlkWrite");
extern char x_ClusNumNext[] __asm__("ClusNumNext");
extern char x_ClusRead[] __asm__("ClusRead");
extern char x_ClusWrite[] __asm__("ClusWrite");
extern char x_FAT32FreeClus[] __asm__("FAT32FreeClus");
extern char x_RedSeaFreeClus[] __asm__("RedSeaFreeClus");
extern char x_DVDImageRead[] __asm__("DVDImageRead");
extern char x_DVDImageWrite[] __asm__("DVDImageWrite");
extern char x_DrvRep[] __asm__("DrvRep");
extern char x_Fmt[] __asm__("Fmt");
extern char x_Cmp[] __asm__("Cmp");
extern char x_Load[] __asm__("Load");
extern char x_Un[] __asm__("Un");
extern char x_U[] __asm__("U");
extern char x_Ui[] __asm__("Ui");
extern char x_StrScan_hc[] __asm__("StrScan_hc");
extern char x_CmdLinePmt[] __asm__("CmdLinePmt");
extern char hc_SysTry[];           /* arch.S: the same */
extern char tosrun_call_stk_grow[];  /* sched.c: assembly, HolyC convention */
extern char x_OptClassFwd[] __asm__("OptClassFwd");
extern char x_DrvModelNum[] __asm__("DrvModelNum");
extern char x_DrvEnable[] __asm__("DrvEnable");
extern char x_BlkDevNextFreeSlot[] __asm__("BlkDevNextFreeSlot");
extern char x_BlkDevDel[] __asm__("BlkDevDel");
extern char x_HostDrvMount[] __asm__("HostDrvMount");
extern char x_HostDrvUnused[] __asm__("HostDrvUnused");
extern char x_HostDrvChk[] __asm__("HostDrvChk");
extern char x_TosrunDocPutS[] __asm__("TosrunDocPutS");
extern char x_TosrunDocInsDoc[] __asm__("TosrunDocInsDoc");
extern char x_FilesFindMatch[] __asm__("FilesFindMatch");
extern char x_Cd2DirEntry[] __asm__("Cd2DirEntry");
extern char x_FileAttr[] __asm__("FileAttr");
extern char x_FileNameChk[] __asm__("FileNameChk");
extern char x_ToggleZorNotZ[] __asm__("ToggleZorNotZ");
extern char x_FileNameTmpTxt[] __asm__("FileNameTmpTxt");
extern char x_DirFile[] __asm__("DirFile");
extern char x_CFileNameTo[] __asm__("CFileNameTo");
extern char x_Name2DirClus[] __asm__("Name2DirClus");
extern char x_Name2ParentDirClus[] __asm__("Name2ParentDirClus");
extern char x_DirContextDel[] __asm__("DirContextDel");
extern char x_DirContextNew[] __asm__("DirContextNew");
extern char x_DirNew[] __asm__("DirNew");
extern char x_DirEntryDel[] __asm__("DirEntryDel");
extern char x_DirEntryDel2[] __asm__("DirEntryDel2");
extern char x_DirTreeDel[] __asm__("DirTreeDel");
extern char x_DirTreeDel2[] __asm__("DirTreeDel2");
extern char x_DirFilesSort[] __asm__("DirFilesSort");
extern char x_DirFilesFlatten[] __asm__("DirFilesFlatten");
extern char x_PutFileLink[] __asm__("PutFileLink");
extern char x_PutDirLink[] __asm__("PutDirLink");
extern char x_FilesFind[] __asm__("FilesFind");
extern char x_HomeSet[] __asm__("HomeSet");
extern char x_Dir[] __asm__("Dir");
extern char x_DirMk[] __asm__("DirMk");
extern char x_CopySingle[] __asm__("CopySingle");
extern char x_Del[] __asm__("Del");
extern char x_FSize[] __asm__("FSize");
extern char x_FOpen[] __asm__("FOpen");
extern char x_FClose[] __asm__("FClose");
extern char x_FBlkRead[] __asm__("FBlkRead");
extern char x_FBlkWrite[] __asm__("FBlkWrite");
extern char x_StreamDir[] __asm__("StreamDir");
extern char x_LexD2I32[] __asm__("LexD2I32");
extern char x_LexD3I32[] __asm__("LexD3I32");
extern char x_HostScrnUpdate[] __asm__("HostScrnUpdate");
extern char x_HostTextRect[] __asm__("HostTextRect");
extern char x_HostDCFill[] __asm__("HostDCFill");
extern char x_HostDepthRst[] __asm__("HostDepthRst");
extern char x_HostZBufStart[] __asm__("HostZBufStart");
extern char x_HostZBufFill[] __asm__("HostZBufFill");
extern char x_HostZBufEnd[] __asm__("HostZBufEnd");
extern char x_HostWinBack[] __asm__("HostWinBack");
extern char x_HostDocLock[] __asm__("HostDocLock");
extern char x_HostIsLink[] __asm__("HostIsLink");
extern char x_HostHeapHas[] __asm__("HostHeapHas");
extern char x_HostHeapOk[] __asm__("HostHeapOk");
extern char x_HostHeapFree[] __asm__("HostHeapFree");
extern char x_HostDocUnlock[] __asm__("HostDocUnlock");
extern char x_HostFrameStart[] __asm__("HostFrameStart");
extern char x_HostKeepBlot[] __asm__("HostKeepBlot");
extern char x_HostGrBlot[] __asm__("HostGrBlot");
extern char x_HostGrPutChar[] __asm__("HostGrPutChar");
extern char x_HostGrRect[] __asm__("HostGrRect");
extern char x_HostGrHLine[] __asm__("HostGrHLine");
extern char x_HostGrVLine[] __asm__("HostGrVLine");
extern char x_HostGrLine[] __asm__("HostGrLine");
extern char x_HostGrPlot[] __asm__("HostGrPlot");
extern char x_HostGrPeek[] __asm__("HostGrPeek");
extern char x_HostGrFloodFill[] __asm__("HostGrFloodFill");
extern char x_HostTriClip[] __asm__("HostTriClip");
extern char x_HostWinLimit[] __asm__("HostWinLimit");
extern char x_HostTextCell[] __asm__("HostTextCell");
extern char x_ViewSet[] __asm__("ViewSet");
extern char x_ViewGet[] __asm__("ViewGet");
extern char x_HostTextChar[] __asm__("HostTextChar");
extern char x_HostTextLenStr[] __asm__("HostTextLenStr");
extern char x_HostTextLenAttrStr[] __asm__("HostTextLenAttrStr");
extern char x_HostTextLenAttr[] __asm__("HostTextLenAttr");
extern char x_HostScrnUpdatePlanar[] __asm__("HostScrnUpdatePlanar");
extern char x_HostScrnShot[] __asm__("HostScrnShot");
extern char x_Option[] __asm__("Option");
extern char x_GetOption[] __asm__("GetOption");
extern char x_Echo[] __asm__("Echo");
extern char x_Trace[] __asm__("Trace");
extern char x_PassTrace[] __asm__("PassTrace");
extern char x_AdamErr_hc[] __asm__("AdamErr_hc");
extern char x_AdamLog_hc[] __asm__("AdamLog_hc");
extern char x_Adam_hc[] __asm__("Adam_hc");
extern char x_B2[] __asm__("B2");
extern char x_BCnt[] __asm__("BCnt");
extern char x_B[] __asm__("B");
extern char x_Beep[] __asm__("Beep");
extern char x_BirthWait[] __asm__("BirthWait");
extern char x_Blink[] __asm__("Blink");
extern char x_BlkDevsRelease[] __asm__("BlkDevsRelease");
extern char x_BptFind[] __asm__("BptFind");
extern char x_BptR[] __asm__("BptR");
extern char x_BptS[] __asm__("BptS");
extern char x_BreakLock[] __asm__("BreakLock");
extern char x_BreakUnlock[] __asm__("BreakUnlock");
extern char x_Break[] __asm__("Break");
extern char x_Busy[] __asm__("Busy");
extern char x_CallerRep[] __asm__("CallerRep");
extern char x_CeilI64[] __asm__("CeilI64");
extern char x_CeilU64[] __asm__("CeilU64");
extern char x_Char2KeyName[] __asm__("Char2KeyName");
extern char x_Char2ScanCode[] __asm__("Char2ScanCode");
extern char x_ChkCodePtr[] __asm__("ChkCodePtr");
extern char x_ChkOnStk[] __asm__("ChkOnStk");
extern char x_ChkPtr[] __asm__("ChkPtr");
extern char x_Clamp[] __asm__("Clamp");
extern char x_CtrlAltCBSet[] __asm__("CtrlAltCBSet");
extern char x_CtrlAltDel[] __asm__("CtrlAltDel");
extern char x_D[] __asm__("D");
extern char x_Da[] __asm__("Da");
extern char x_DbgHelp[] __asm__("DbgHelp");
extern char x_DbgMode[] __asm__("DbgMode");
extern char x_Dbg_hc[] __asm__("Dbg_hc");
extern char x_DeathWait[] __asm__("DeathWait");
extern char x_Dm[] __asm__("Dm");
extern char x_Dr[] __asm__("Dr");
extern char x_DrvTextAttrGet[] __asm__("DrvTextAttrGet");
extern char x_DrvsRelease[] __asm__("DrvsRelease");
extern char x_EndianI64[] __asm__("EndianI64");
extern char x_EndianU16[] __asm__("EndianU16");
extern char x_EndianU32[] __asm__("EndianU32");
extern char x_Exit[] __asm__("Exit");
extern char x_Fault2[] __asm__("Fault2");
extern char x_FifoI64Cnt[] __asm__("FifoI64Cnt");
extern char x_FifoI64Del[] __asm__("FifoI64Del");
extern char x_FifoI64Flush[] __asm__("FifoI64Flush");
extern char x_FifoI64Ins[] __asm__("FifoI64Ins");
extern char x_FifoI64New[] __asm__("FifoI64New");
extern char x_FifoI64Peek[] __asm__("FifoI64Peek");
extern char x_FifoI64Rem[] __asm__("FifoI64Rem");
extern char x_FifoU8Cnt[] __asm__("FifoU8Cnt");
extern char x_FifoU8Del[] __asm__("FifoU8Del");
extern char x_FifoU8Flush[] __asm__("FifoU8Flush");
extern char x_FifoU8Ins[] __asm__("FifoU8Ins");
extern char x_FifoU8New[] __asm__("FifoU8New");
extern char x_FifoU8Peek[] __asm__("FifoU8Peek");
extern char x_FifoU8Rem[] __asm__("FifoU8Rem");
extern char x_FloorU64[] __asm__("FloorU64");
extern char x_FlushMsgs[] __asm__("FlushMsgs");
extern char x_Freq2Ona[] __asm__("Freq2Ona");
extern char x_G2[] __asm__("G2");
extern char x_G[] __asm__("G");
extern char x_GetChar[] __asm__("GetChar");
extern char x_GetKey[] __asm__("GetKey");
extern char x_GetMsg[] __asm__("GetMsg");
extern char x_GetS[] __asm__("GetS");
extern char x_GetStr[] __asm__("GetStr");
extern char x_GridInit[] __asm__("GridInit");
extern char x_HPET[] __asm__("HPET");
extern char x_InFile[] __asm__("InFile");
extern char x_InStr_hc[] __asm__("InStr_hc");
extern char x_In_hc[] __asm__("In_hc");
extern char x_InputFilterTask[] __asm__("InputFilterTask");
extern char x_IsDbgMode[] __asm__("IsDbgMode");
extern char x_IsMute[] __asm__("IsMute");
extern char x_IsRaw[] __asm__("IsRaw");
extern char x_IsSilent[] __asm__("IsSilent");
extern char x_IsSingleUser[] __asm__("IsSingleUser");
extern char x_IsSuspended[] __asm__("IsSuspended");
extern char x_IsSysDbg[] __asm__("IsSysDbg");
extern char x_JobCtrlInit[] __asm__("JobCtrlInit");
extern char x_JobDel[] __asm__("JobDel");
extern char x_JobQueDel[] __asm__("JobQueDel");
extern char x_JobQue[] __asm__("JobQue");
extern char x_JobResGet[] __asm__("JobResGet");
extern char x_JobResScan[] __asm__("JobResScan");
extern char x_JobRunOne[] __asm__("JobRunOne");
extern char x_JobsHndlr[] __asm__("JobsHndlr");
extern char x_KbdHndlr[] __asm__("KbdHndlr");
extern char x_KbdInit[] __asm__("KbdInit");
extern char x_KbdLEDsSet[] __asm__("KbdLEDsSet");
extern char x_KbdMsCmdAck_hc[] __asm__("KbdMsCmdAck_hc");
extern char x_KbdMsEvtTime[] __asm__("KbdMsEvtTime");
extern char x_KbdMsHndlr[] __asm__("KbdMsHndlr");
extern char x_KbdMsInit[] __asm__("KbdMsInit");
extern char x_KbdMsRst[] __asm__("KbdMsRst");
extern char x_KbdMsgsQue[] __asm__("KbdMsgsQue");
extern char x_KbdTypeMatic[] __asm__("KbdTypeMatic");
extern char x_KeyDescSet_hc[] __asm__("KeyDescSet_hc");
extern char x_KeyDevAdd[] __asm__("KeyDevAdd");
extern char x_KeyDevInit[] __asm__("KeyDevInit");
extern char x_KeyDevRem[] __asm__("KeyDevRem");
extern char x_Kill[] __asm__("Kill");
extern char x_Let2BlkDevType[] __asm__("Let2BlkDevType");
extern char x_Let2Let[] __asm__("Let2Let");
extern char x_LinkedLstCnt[] __asm__("LinkedLstCnt");
extern char x_LinkedLstCopy[] __asm__("LinkedLstCopy");
extern char x_LinkedLstDel[] __asm__("LinkedLstDel");
extern char x_LinkedLstSize[] __asm__("LinkedLstSize");
extern char x_MPHalt[] __asm__("MPHalt");
extern char x_MPIntAll[] __asm__("MPIntAll");
extern char x_MPInt[] __asm__("MPInt");
extern char x_MPNMInt[] __asm__("MPNMInt");
extern char x_Max[] __asm__("Max");
extern char x_Min[] __asm__("Min");
extern char x_MsHardDrvrInstall[] __asm__("MsHardDrvrInstall");
extern char x_MsHardSet[] __asm__("MsHardSet");
extern char x_MsInit[] __asm__("MsInit");
extern char x_MsSet[] __asm__("MsSet");
extern char x_MsUpdate[] __asm__("MsUpdate");
extern char x_Msg[] __asm__("Msg");
extern char x_Mute[] __asm__("Mute");
extern char x_Ona2Freq[] __asm__("Ona2Freq");
extern char x_Panic_hc[] __asm__("Panic_hc");
extern char x_PopUpPrint_hc[] __asm__("PopUpPrint_hc");
extern char x_PopUp[] __asm__("PopUp");
extern char x_PortNop[] __asm__("PortNop");
extern char x_PostMsgWait[] __asm__("PostMsgWait");
extern char x_PostMsg[] __asm__("PostMsg");
extern char x_ProgressBarsRst[] __asm__("ProgressBarsRst");
extern char x_PutKey[] __asm__("PutKey");
extern char x_QSortI64[] __asm__("QSortI64");
extern char x_QSort[] __asm__("QSort");
extern char x_QueCnt[] __asm__("QueCnt");
extern char x_QueCopy[] __asm__("QueCopy");
extern char x_QueDel[] __asm__("QueDel");
extern char x_QueSize[] __asm__("QueSize");
extern char x_QueVectU8Del[] __asm__("QueVectU8Del");
extern char x_QueVectU8Get[] __asm__("QueVectU8Get");
extern char x_QueVectU8New[] __asm__("QueVectU8New");
extern char x_QueVectU8Put[] __asm__("QueVectU8Put");
extern char x_RandI16[] __asm__("RandI16");
extern char x_RandI32[] __asm__("RandI32");
extern char x_RandI64[] __asm__("RandI64");
extern char x_RandU16[] __asm__("RandU16");
extern char x_RandU32[] __asm__("RandU32");
extern char x_RandU64[] __asm__("RandU64");
extern char x_Rand[] __asm__("Rand");
extern char x_RawD[] __asm__("RawD");
extern char x_RawDm[] __asm__("RawDm");
extern char x_RawDr[] __asm__("RawDr");
extern char x_RawPrint_hc[] __asm__("RawPrint_hc");
extern char x_RawPutChar[] __asm__("RawPutChar");
extern char x_Raw[] __asm__("Raw");
extern char x_Reboot[] __asm__("Reboot");
extern char x_RoundI64[] __asm__("RoundI64");
extern char x_S[] __asm__("S");
extern char x_ScanChar[] __asm__("ScanChar");
extern char x_ScanCode2Char[] __asm__("ScanCode2Char");
extern char x_ScanCode2KeyName[] __asm__("ScanCode2KeyName");
extern char x_ScanKey[] __asm__("ScanKey");
extern char x_ScanMsg[] __asm__("ScanMsg");
extern char x_ScrnCast[] __asm__("ScrnCast");
extern char x_Seed[] __asm__("Seed");
extern char x_Silent[] __asm__("Silent");
extern char x_SingleUser[] __asm__("SingleUser");
extern char x_SleepUntil[] __asm__("SleepUntil");
extern char x_Sleep[] __asm__("Sleep");
extern char x_SndRst[] __asm__("SndRst");
extern char x_Snd[] __asm__("Snd");
extern char x_Spaces2Tabs[] __asm__("Spaces2Tabs");
extern char x_SpawnQue[] __asm__("SpawnQue");
extern char x_Spawn[] __asm__("Spawn");
extern char x_SrvCmdLine[] __asm__("SrvCmdLine");
extern char x_SrvTaskCont[] __asm__("SrvTaskCont");
extern char x_StkRep[] __asm__("StkRep");
extern char x_Suspend[] __asm__("Suspend");
extern char x_SysDbg[] __asm__("SysDbg");
extern char x_SysGetStr2[] __asm__("SysGetStr2");
extern char x_SysTimerRead[] __asm__("SysTimerRead");
extern char x_Tabs2Spaces[] __asm__("Tabs2Spaces");
extern char x_TaskCaller[] __asm__("TaskCaller");
extern char x_TaskDerivedValsUpdate[] __asm__("TaskDerivedValsUpdate");
extern char x_TaskEnd[] __asm__("TaskEnd");
extern char x_TaskExe[] __asm__("TaskExe");
extern char x_TaskFocusNext[] __asm__("TaskFocusNext");
extern char x_TaskKillDying[] __asm__("TaskKillDying");
extern char x_TaskMsg[] __asm__("TaskMsg");
extern char x_TaskQueInsChild[] __asm__("TaskQueInsChild");
extern char x_TaskQueIns[] __asm__("TaskQueIns");
extern char x_TaskQueRem[] __asm__("TaskQueRem");
extern char x_TaskRegAddr[] __asm__("TaskRegAddr");
extern char x_TaskRstAwaitingMsg[] __asm__("TaskRstAwaitingMsg");
extern char x_TaskStkNew[] __asm__("TaskStkNew");
extern char x_TaskText[] __asm__("TaskText");
extern char x_TaskValidate[] __asm__("TaskValidate");
extern char x_TaskWait[] __asm__("TaskWait");
extern char x_TimeCal[] __asm__("TimeCal");
extern char x_UnusedStk[] __asm__("UnusedStk");
extern char x_UserCmdLine[] __asm__("UserCmdLine");
extern char x_UserTaskCont[] __asm__("UserTaskCont");
extern char x_User_hc[] __asm__("User_hc");
extern char x_VGAFlush[] __asm__("VGAFlush");
extern char x_WinDerivedValsUpdate[] __asm__("WinDerivedValsUpdate");
extern char x_WinInside[] __asm__("WinInside");
extern char x_XTalkStrWait_hc[] __asm__("XTalkStrWait_hc");
extern char x_XTalkStr_hc[] __asm__("XTalkStr_hc");
extern char x_XTalkWait_hc[] __asm__("XTalkWait_hc");
extern char x_XTalk_hc[] __asm__("XTalk_hc");
extern char x_ac[] __asm__("ac");
extern char x_acd[] __asm__("acd");
extern char x_char_bmp_alpha[] __asm__("char_bmp_alpha");
extern char x_char_bmp_alpha_numeric[] __asm__("char_bmp_alpha_numeric");
extern char x_char_bmp_alpha_numeric_no_at[] __asm__("char_bmp_alpha_numeric_no_at");
extern char x_char_bmp_dec_numeric[] __asm__("char_bmp_dec_numeric");
extern char x_char_bmp_dec_numeric_dot[] __asm__("char_bmp_dec_numeric_dot");
extern char x_char_bmp_displayable[] __asm__("char_bmp_displayable");
extern char x_char_bmp_filename[] __asm__("char_bmp_filename");
extern char x_char_bmp_hex_numeric[] __asm__("char_bmp_hex_numeric");
extern char x_char_bmp_macro[] __asm__("char_bmp_macro");
extern char x_char_bmp_non_eol[] __asm__("char_bmp_non_eol");
extern char x_char_bmp_non_eol_white_space[] __asm__("char_bmp_non_eol_white_space");
extern char x_char_bmp_printable[] __asm__("char_bmp_printable");
extern char x_char_bmp_safe_dollar[] __asm__("char_bmp_safe_dollar");
extern char x_char_bmp_white_space[] __asm__("char_bmp_white_space");
extern char x_char_bmp_word[] __asm__("char_bmp_word");
extern char x_char_bmp_zero_cr_nl_cursor[] __asm__("char_bmp_zero_cr_nl_cursor");
extern char x_char_bmp_zero_tab_cr_nl_cursor[] __asm__("char_bmp_zero_tab_cr_nl_cursor");
extern char x_char_bmp_zero_tab_cr_nl_cursor_dollar[] __asm__("char_bmp_zero_tab_cr_nl_cursor_dollar");
extern char x_cmp[] __asm__("cmp");
extern char x_cnts[] __asm__("cnts");
extern char x_core0_start_mp[] __asm__("core0_start_mp");
extern char x_dbg[] __asm__("dbg");
extern char x_dev[] __asm__("dev");
extern char x_fp_doc_put[] __asm__("fp_doc_put");
extern char x_fp_getstr2[] __asm__("fp_getstr2");
extern char x_fp_set_std_palette[] __asm__("fp_set_std_palette");
extern char x_fp_update_ctrls[] __asm__("fp_update_ctrls");
extern char x_kbd[] __asm__("kbd");
extern char x_keydev[] __asm__("keydev");
extern char x_local_time_offset[] __asm__("local_time_offset");
extern char x_mon_start_days1[] __asm__("mon_start_days1");
extern char x_mon_start_days2[] __asm__("mon_start_days2");
extern char x_ms[] __asm__("ms");
extern char x_ms_grid[] __asm__("ms_grid");
extern char x_ms_hard[] __asm__("ms_hard");
extern char x_ms_hard_last[] __asm__("ms_hard_last");
extern char x_ms_last[] __asm__("ms_last");
extern char x_pow10_I64[] __asm__("pow10_I64");
extern char x_rev_bits_table[] __asm__("rev_bits_table");
extern char x_scrncast[] __asm__("scrncast");
extern char x_set_bits_table[] __asm__("set_bits_table");
extern char x_sys_clip_doc[] __asm__("sys_clip_doc");
extern char x_sys_font_cyrillic[] __asm__("sys_font_cyrillic");
extern char x_sys_font_std[] __asm__("sys_font_std");
extern char x_sys_macro_head[] __asm__("sys_macro_head");
extern char x_sys_macro_task[] __asm__("sys_macro_task");
extern char x_sys_num_spawned_tasks[] __asm__("sys_num_spawned_tasks");
extern char x_sys_os_version[] __asm__("sys_os_version");
extern char x_sys_task_being_scrn_updated[] __asm__("sys_task_being_scrn_updated");
extern char x_sys_winmgr_task[] __asm__("sys_winmgr_task");
extern char x_text[] __asm__("text");
extern char x_uasm[] __asm__("uasm");

typedef struct Export { const char *name; void *addr; Bool fn; } Export;
#define F(n, f) {n, (void *)(f), TRUE},
#define V(n, v) {n, (void *)(v), FALSE},

#ifndef TOSRUN_RT
static const Export exports[] = {
    /* KernelA.HH _extern labels */
    F("_BEQU", k_bequ) F("_LBEQU", k_lbequ) F("_BIT_FIELD_EXT_U32", BFieldExtU32) F("_BIT_FIELD_OR_U32", BFieldOrU32)
    V("MEM_BOOT_BASE", &mem_boot_base) V("SYS_BOOT_BLK", &sys_boot_blk)
    V("SYS_BOOT_PATCH_TABLE_BASE", &sys_boot_patch_table_base) V("SYS_BOOT_SRC", &sys_boot_src)
    V("SYS_RUN_LEVEL", &sys_run_level)
    F("_CALL", k_call) F("_CALL_IND", k_call_ind) F("_CALLEXTSTR", k_call_ext_str) F("_CALLEXTNUM", k_call_ext_num)
    V("SYS_EXTERN_TABLE", &sys_extern_table_ptr) F("_FAR_CALL32", k_far_call32)
    V("C32_EAX", &c32_eax) V("C32_EBX", &c32_ebx) V("C32_ECX", &c32_ecx) V("C32_EDX", &c32_edx)
    V("C32_ESI", &c32_esi) V("C32_EDI", &c32_edi) V("C32_EFLAGS", &c32_eflags)
    V("SYS_CACHE_LINE_WIDTH", &sys_cache_line_width) V("SYS_CODE_BP", &sys_code_bp) V("SYS_DATA_BP", &sys_data_bp)
    V("SYS_GDT", &sys_gdt) V("SYS_PCIBIOS_SERVICE_DIR", &sys_PCIBIOS_service_dir)
    V("SYS_PCI_SERVICES", &sys_pci_services)
    F("_YIELD", Yield) F("_TASK_END_NOW", TaskEndNow) F("_TASK_CONTEXT_RESTORE", TaskContextRestore)
    F("_REP_IN_U8", k_rep_in) F("_REP_IN_U16", k_rep_in) F("_REP_IN_U32", k_rep_in)
    F("_REP_OUT_U8", k_rep_out) F("_REP_OUT_U16", k_rep_out) F("_REP_OUT_U32", k_rep_out)
    F("_ARG", x87_arg) F("_CEIL", ceil) F("_CLAMP_I64", k_clamp_i64) F("_CLAMP_U64", k_clamp_u64) F("_EXP", x87_exp)
    F("_FCLEX", k_fclex) F("_FLDCW", k_fldcw) F("_FLOOR", floor) F("_FSTCW", k_fstcw) F("_FSTSW", k_fstsw)
    F("_LN", x87_ln) F("_LOG10", x87_log10) F("_LOG2", x87_log2) F("_POW", rt_pow) F("_POW10", rt_pow10)
    F("_ROUND", k_round) F("_SIGN", k_sign) F("_SQR", x87_sqr) F("_TRUNC", trunc)
    F("_D3_ADD", x87_d3_add) F("_D3_ADD_EQU", x87_d3_add_equ) F("_D3_COPY", d3_copy) F("_D3_CROSS", x87_d3_cross)
    F("_D3_DIST", x87_d3_dist) F("_D3_DIST_SQR", x87_d3_dist_sqr) F("_D3_DIV", x87_d3_div)
    F("_D3_DIV_EQU", x87_d3_div_equ) F("_D3_DOT", x87_d3_dot) F("_D3_EQU", d3_equ) F("_D3_MUL", x87_d3_mul)
    F("_D3_MUL_EQU", x87_d3_mul_equ) F("_D3_NORM", x87_d3_norm) F("_D3_NORM_SQR", x87_d3_norm_sqr)
    F("_D3_SUB", x87_d3_sub) F("_D3_SUB_EQU", x87_d3_sub_equ) F("_D3_UNIT", x87_d3_unit) F("_D3_ZERO", d3_zero)
    F("_MEMCMP", k_memcmp) F("_MEMCPY", k_memcpy) F("_MEMSET", k_memset) F("_MEMSET_I64", k_memset_i64)
    F("_MEMSET_U16", k_memset_u16) F("_MEMSET_U32", k_memset_u32)
    V("SYS_HEAP_DBG_FLAG", &sys_heap_dbg) V("SYS_HEAP_INIT_FLAG", &sys_heap_init_flag)
    V("SYS_HEAP_INIT_VAL", &sys_heap_init_val) V("SYS_MEM_INIT_FLAG", &sys_mem_init_flag)
    V("SYS_MEM_INIT_VAL", &sys_mem_init_val) V("SYS_STAFF_MODE_FLAG", &sys_staff_mode_flag)
    V("SYS_VAR_INIT_FLAG", &sys_var_init_flag) V("SYS_VAR_INIT_VAL", &sys_var_init_val)
    V("MEM_HEAP_BASE", &mem_heap_base) V("MEM_HEAP_LIMIT", &mem_heap_limit) V("MEM_MAPPED_SPACE", &mem_mapped_space)
    V("MEM_PHYSICAL_SPACE", &mem_physical_space) V("SYS_FOCUS_TASK", &sys_focus_task)
    V("SYS_COMPILE_TIME", &sys_compile_time) V("SYS_CTRL_ALT_FLAGS", &sys_ctrl_alt_flags)
    V("SYS_PROGRESS1", &sys_progresses[0].val) V("SYS_PROGRESS1_MAX", &sys_progresses[0].max)
    V("SYS_PROGRESS1_T0", &sys_progresses[0].t0) V("SYS_PROGRESS1_TF", &sys_progresses[0].tf)
    V("SYS_PROGRESS1_DESC", sys_progresses[0].desc)
    V("SYS_PROGRESS2", &sys_progresses[1].val) V("SYS_PROGRESS2_MAX", &sys_progresses[1].max)
    V("SYS_PROGRESS2_T0", &sys_progresses[1].t0) V("SYS_PROGRESS2_TF", &sys_progresses[1].tf)
    V("SYS_PROGRESS2_DESC", sys_progresses[1].desc)
    V("SYS_PROGRESS3", &sys_progresses[2].val) V("SYS_PROGRESS3_MAX", &sys_progresses[2].max)
    V("SYS_PROGRESS3_T0", &sys_progresses[2].t0) V("SYS_PROGRESS3_TF", &sys_progresses[2].tf)
    V("SYS_PROGRESS3_DESC", sys_progresses[2].desc)
    V("SYS_PROGRESS4", &sys_progresses[3].val) V("SYS_PROGRESS4_MAX", &sys_progresses[3].max)
    V("SYS_PROGRESS4_T0", &sys_progresses[3].t0) V("SYS_PROGRESS4_TF", &sys_progresses[3].tf)
    V("SYS_PROGRESS4_DESC", sys_progresses[3].desc)
    V("SYS_PROGRESSES", sys_progresses)
    V("SYS_CPU_STRUCTS", &cpu_structs_ptr) V("SYS_MP_CNT", &hc_mp_cnt) V("SYS_MP_CNT_INITIAL", &mp_cnt_initial)
    V("SYS_MP_CNT_LOCK", &mp_cnt_lock) V("SYS_SEMAS", sys_semas) V("SYS_PCI_BUSES", &sys_pci_busses)
    F("_CPUID", k_cpuid) F("_LXCHG_I64", k_xchg_i64) F("_LXCHG_U32", k_xchg_u32) F("_LXCHG_U16", k_xchg_u16)
    F("_LXCHG_U8", k_xchg_u8) F("_XCHG_I64", k_xchg_i64) F("_XCHG_U32", k_xchg_u32) F("_XCHG_U16", k_xchg_u16)
    F("_XCHG_U8", k_xchg_u8) F("_SET_MSR", k_set_msr) F("_SYS_HLT", k_sys_hlt) V("MEM_PAGE_SIZE", &mem_page_size)
    F("_STRCMP", StrCmp) F("_STRCPY", StrCpy) F("_STRICMP", StrICmp) F("_STRIMATCH", StrIMatch)
    F("_STRMATCH", StrMatch) F("_STRNCMP", StrNCmp) F("_STRNICMP", StrNICmp)
    F("_HASH_ADD", HashAdd) F("_HASH_ADD_AFTER", HashAddAfter) F("_HASH_BUCKET_FIND", HashBucketFind)
    F("_HASH_FIND", HashFind) F("_HASH_SINGLE_TABLE_FIND", HashSingleTableFind) F("_HASH_STR", HashStr)
    F("_HASH_REM_DEL", HashRemDel)
    F("_FREE", Free) F("_MALLOC", MAlloc) F("_MHEAP_CTRL", MHeapCtrl) F("_MSIZE", MSize) F("_MSIZE2", MSize2)

    /* functions by name (KernelB.HH, KernelC.HH) */
    F("throw", hc_throw) F("PutExcept", PutExcept) F("SysUntry", SysUntry) F("Caller", Caller)
    F("CAlloc", CAlloc) F("MAllocIdent", MAllocIdent) F("CAllocAligned", CAllocAligned)
    F("MAllocAligned", MAllocAligned) F("StrNew", StrNew) F("AStrNew", AStrNew) F("ACAlloc", ACAlloc)
    F("AMAlloc", AMAlloc) F("AMAllocIdent", AMAllocIdent)
    F("StrPrint", StrPrint_hc) F("CatPrint", CatPrint_hc) F("MStrPrint", MStrPrint_hc) F("Print", Print_hc)
    F("StrPrintJoin", StrPrintJoin) F("PutS", PutS) F("PutChars", PutChars) F("StrPrintFunSeg", StrPrintFunSeg)
    F("MPrintQ", MPrintQ) F("MPrintq", MPrintq) F("MPrintDate", MPrintDate) F("MPrintTime", MPrintTime)
    F("FunSegFind", FunSegFind)
    F("StrOcc", StrOcc) F("StrFirstOcc", StrFirstOcc) F("StrLastOcc", StrLastOcc) F("StrFirstRem", StrFirstRem)
    F("StrLastRem", StrLastRem) F("StrUtil", StrUtil) F("MStrUtil", MStrUtil) F("StrFind", StrFind)
    F("WildMatch", WildMatch) F("LstSub", LstSub) F("LstMatch", LstMatch) F("Str2I64", Str2I64)
    F("Str2F64", Str2F64) F("ToLower", ToLower)
    F("HashTableNew", HashTableNew) F("HashDel", HashDel) F("HashTableDel", HashTableDel)
    F("HashTablePurge", HashTablePurge) F("HashGenericAdd", HashGenericAdd) F("HashTypeNum", HashTypeNum)
    F("HashVal", HashVal) F("HashPublic", HashPublic) F("HashLstAdd", HashLstAdd)
    F("HashDefineLstAdd", HashDefineLstAdd) F("FramePtr", FramePtr) F("FramePtrAdd", FramePtrAdd)
    F("FramePtrSet", FramePtrSet) F("FramePtrDel", FramePtrDel)
    F("Define", Define) F("DefineSub", DefineSub) F("DefineCnt", DefineCnt) F("DefineMatch", DefineMatch)
    F("DefineLoad", DefineLoad) F("DefineLstLoad", DefineLstLoad) F("DefinePrint", DefinePrint_hc)
    F("Now", Now) F("Date2Struct", Date2Struct) F("Struct2Date", Struct2Date) F("DayOfWeek", DayOfWeek)
    F("YearStartDate", YearStartDate) F("FirstDayOfMon", FirstDayOfMon) F("LastDayOfMon", LastDayOfMon)
    F("FirstDayOfYear", FirstDayOfYear) F("LastDayOfYear", LastDayOfYear) F("Bcd2Bin", Bcd2Bin)
    F("Pow10I64", Pow10I64) F("FloorI64", FloorI64) F("tS", tS)
    F("ArcEntryGet", ArcEntryGet) F("ArcCompressBuf", ArcCompressBuf) F("ArcExpandBuf", ArcExpandBuf)
    F("ArcCtrlDel", ArcCtrlDel) F("ArcFinishCompression", ArcFinishCompression) F("ArcCtrlNew", ArcCtrlNew)
    F("ExpandBuf", ExpandBuf) F("CompressBuf", CompressBuf) F("ArcDetermineCompressionType", ArcDetermineCompressionType)
    F("FileRead", FileRead) F("FileWrite", FileWrite) F("FileNameAbs", FileNameAbs) F("ExtDft", ExtDft)
    F("ExtChg", ExtChg) F("FileFind", FileFind) F("DirCur", DirCur) F("Let2Drv", Let2Drv) F("Drv2Let", Drv2Let)
    F("Drv", Drv) F("FileExtDot", FileExtDot) F("FileExtRem", FileExtRem) F("DirNameAbs", DirNameAbs)
    F("IsDotZ", IsDotZ) F("IsDotC", IsDotC) F("Cd", Cd) F("IsDir", IsDir)
    V("blkdev", &blkdev)

    /* the canvas (canvas.c), for Adam's drawing functions (adam_patch.c) */
    F("HostTextRect", x_HostTextRect) F("HostDCFill", x_HostDCFill) F("HostDepthRst", x_HostDepthRst)
    F("HostZBufStart", x_HostZBufStart) F("HostZBufFill", x_HostZBufFill) F("HostZBufEnd", x_HostZBufEnd)
    F("HostWinBack", x_HostWinBack) F("HostFrameStart", x_HostFrameStart) F("HostKeepBlot", x_HostKeepBlot)
    F("HostGrBlot", x_HostGrBlot) F("HostGrPutChar", x_HostGrPutChar) F("HostGrRect", x_HostGrRect)
    F("HostGrHLine", x_HostGrHLine) F("HostGrVLine", x_HostGrVLine) F("HostGrLine", x_HostGrLine)
    F("HostGrPlot", x_HostGrPlot) F("HostGrPeek", x_HostGrPeek) F("HostGrFloodFill", x_HostGrFloodFill)
    F("HostTriClip", x_HostTriClip) F("HostWinLimit", x_HostWinLimit) F("HostTextCell", x_HostTextCell)
    F("ViewSet", x_ViewSet) F("ViewGet", x_ViewGet) F("_HOST_TEXT_CHAR", x_HostTextChar)
    F("_HOST_TEXT_LEN_STR", x_HostTextLenStr) F("_HOST_TEXT_LEN_ATTR_STR", x_HostTextLenAttrStr)
    F("_HOST_TEXT_LEN_ATTR", x_HostTextLenAttr) F("HostDocLock", x_HostDocLock)
    F("HostIsLink", x_HostIsLink) F("HostHeapHas", x_HostHeapHas) F("HostHeapOk", x_HostHeapOk) F("HostHeapFree", x_HostHeapFree)
    F("HostDocUnlock", x_HostDocUnlock)

    /* compiler (CompilerB.HH) */
    F("ExePutS", ExePutS) F("ExePutS2", ExePutS2) F("ExeFile", ExeFile) F("ExeFile2", ExeFile2)
    F("ExePrint", ExePrint_hc) F("ExePrint2", ExePrint2_hc) F("RunFile", RunFile_hc) F("RunFile2", RunFile2_hc)
    F("_LAST_FUN", LastFun_hc) F("HostScrnUpdate", x_HostScrnUpdate) F("HostScrnUpdatePlanar", x_HostScrnUpdatePlanar) F("HostScrnShot", x_HostScrnShot) F("Option", x_Option) F("GetOption", x_GetOption) F("Echo", x_Echo) F("Trace", x_Trace)
    F("PassTrace", x_PassTrace) F("StreamPrint", StreamPrint_hc) F("StreamExePrint", StreamExePrint_hc)
    F("ExeCmdLine", ExeCmdLine) F("LexExpression", LexExpression) F("LexExpressionI64", LexExpressionI64)
    F("LexExpressionF64", LexExpressionF64) F("LexExpression2Bin", LexExpression2Bin)
    F("LexStmt2Bin", LexStmt2Bin) F("CmpCtrlNew", CmpCtrlNew) F("CmpCtrlDel", CmpCtrlDel)
    F("CmpCtrlSize", CmpCtrlSize) F("Lex", Lex) F("LexGetChar", LexGetChar) F("LexPush", LexPush)
    F("LexPopRestore", LexPopRestore) F("LexPopNoRestore", LexPopNoRestore) F("LexSkipEol", LexSkipEol)
    F("LexFirstRem", LexFirstRem) F("LexIncludeStr", LexIncludeStr) F("LexAttachDoc", LexAttachDoc)
    F("LexExtStr", LexExtStr) F("LexExcept", LexExcept) F("LexWarn", LexWarn) F("LexPutPos", LexPutPos)
    F("LexPutToken", LexPutToken) F("PrsKeyWord", PrsKeyWord) F("MemberFind", MemberFind)
    F("MemberMetaFind", MemberMetaFind) F("MemberMetaData", MemberMetaData)
    /* tasks, jobs, keyboard, mouse, data types, debugger, misc */
    F("TaskValidate", x_TaskValidate) F("TaskQueIns", x_TaskQueIns) F("TaskQueRem", x_TaskQueRem)
    F("TaskQueInsChild", x_TaskQueInsChild) F("TaskStkNew", x_TaskStkNew) F("Spawn", x_Spawn)
    F("SpawnQue", x_SpawnQue) F("TaskEnd", x_TaskEnd) F("TaskKillDying", x_TaskKillDying) F("Exit", x_Exit)
    F("Kill", x_Kill) F("Suspend", x_Suspend) F("IsSuspended", x_IsSuspended) F("BirthWait", x_BirthWait)
    F("DeathWait", x_DeathWait) F("Break", x_Break) F("BreakLock", x_BreakLock) F("BreakUnlock", x_BreakUnlock)
    F("WinDerivedValsUpdate", x_WinDerivedValsUpdate) F("TaskDerivedValsUpdate", x_TaskDerivedValsUpdate)
    F("WinInside", x_WinInside) F("SrvTaskCont", x_SrvTaskCont) F("UserTaskCont", x_UserTaskCont)
    F("SrvCmdLine", x_SrvCmdLine) F("UserCmdLine", x_UserCmdLine) F("User", x_User_hc) F("MPInt", x_MPInt)
    F("MPIntAll", x_MPIntAll) F("MPNMInt", x_MPNMInt) F("MPHalt", x_MPHalt) F("Core0StartMP", x_core0_start_mp)
    F("TaskFocusNext", x_TaskFocusNext) F("JobDel", x_JobDel) F("JobQueDel", x_JobQueDel)
    F("JobCtrlInit", x_JobCtrlInit) F("TaskRstAwaitingMsg", x_TaskRstAwaitingMsg) F("TaskExe", x_TaskExe)
    F("InputFilterTask", x_InputFilterTask) F("TaskText", x_TaskText) F("TaskMsg", x_TaskMsg)
    F("JobResScan", x_JobResScan) F("JobResGet", x_JobResGet) F("TaskWait", x_TaskWait) F("PostMsg", x_PostMsg)
    F("PostMsgWait", x_PostMsgWait) F("Msg", x_Msg) F("JobRunOne", x_JobRunOne) F("JobsHndlr", x_JobsHndlr)
    F("PopUp", x_PopUp) F("PopUpPrint", x_PopUpPrint_hc) F("Adam", x_Adam_hc) F("AdamLog", x_AdamLog_hc)
    F("AdamErr", x_AdamErr_hc) F("XTalk", x_XTalk_hc) F("XTalkWait", x_XTalkWait_hc) F("InStr", x_InStr_hc)
    F("InFile", x_InFile) F("In", x_In_hc) F("XTalkStr", x_XTalkStr_hc) F("XTalkStrWait", x_XTalkStrWait_hc)
    F("JobQue", x_JobQue) F("ScanMsg", x_ScanMsg) F("FlushMsgs", x_FlushMsgs) F("GetMsg", x_GetMsg)
    F("ScanChar", x_ScanChar) F("ScanKey", x_ScanKey) F("GetKey", x_GetKey) F("GetChar", x_GetChar)
    F("GetStr", x_GetStr) F("GetS", x_GetS) F("PortNop", x_PortNop) F("EndianU16", x_EndianU16)
    F("EndianU32", x_EndianU32) F("EndianI64", x_EndianI64) F("BCnt", x_BCnt) F("HPET", x_HPET)
    F("SysTimerRead", x_SysTimerRead) F("TimeCal", x_TimeCal) F("Blink", x_Blink) F("Busy", x_Busy)
    F("SleepUntil", x_SleepUntil) F("Sleep", x_Sleep) F("Ona2Freq", x_Ona2Freq) F("Freq2Ona", x_Freq2Ona)
    F("IsDbgMode", x_IsDbgMode) F("Snd", x_Snd) F("ScrnCast", x_ScrnCast) F("SndRst", x_SndRst) F("Beep", x_Beep)
    F("Mute", x_Mute) F("IsMute", x_IsMute) F("Silent", x_Silent) F("IsSilent", x_IsSilent) F("SysDbg", x_SysDbg)
    F("IsSysDbg", x_IsSysDbg) F("Raw", x_Raw) F("IsRaw", x_IsRaw) F("SingleUser", x_SingleUser)
    F("IsSingleUser", x_IsSingleUser) F("DbgMode", x_DbgMode) F("ProgressBarsRst", x_ProgressBarsRst)
    F("SysGetStr2", x_SysGetStr2) F("Reboot", x_Reboot) F("Clamp", x_Clamp) F("Min", x_Min) F("Max", x_Max)
    F("FloorU64", x_FloorU64) F("CeilU64", x_CeilU64) F("RoundI64", x_RoundI64) F("CeilI64", x_CeilI64)
    F("RandI16", x_RandI16) F("RandU16", x_RandU16) F("RandI32", x_RandI32) F("RandU32", x_RandU32)
    F("RandI64", x_RandI64) F("RandU64", x_RandU64) F("Rand", x_Rand) F("Seed", x_Seed) F("QSortI64", x_QSortI64)
    F("QSort", x_QSort) F("Char2ScanCode", x_Char2ScanCode) F("ScanCode2Char", x_ScanCode2Char)
    F("Char2KeyName", x_Char2KeyName) F("ScanCode2KeyName", x_ScanCode2KeyName) F("KbdLEDsSet", x_KbdLEDsSet)
    F("KbdTypeMatic", x_KbdTypeMatic) F("KbdMsCmdAck", x_KbdMsCmdAck_hc) F("KbdInit", x_KbdInit)
    F("KbdHndlr", x_KbdHndlr) F("KbdMsgsQue", x_KbdMsgsQue) F("KbdMsEvtTime", x_KbdMsEvtTime)
    F("GridInit", x_GridInit) F("MsUpdate", x_MsUpdate) F("MsHardSet", x_MsHardSet) F("MsSet", x_MsSet)
    F("MsInit", x_MsInit) F("KbdMsRst", x_KbdMsRst) F("MsHardDrvrInstall", x_MsHardDrvrInstall)
    F("KbdMsInit", x_KbdMsInit) F("KbdMsHndlr", x_KbdMsHndlr) F("RawPutChar", x_RawPutChar)
    F("VGAFlush", x_VGAFlush) F("PutKey", x_PutKey) F("KeyDescSet", x_KeyDescSet_hc) F("KeyDevRem", x_KeyDevRem)
    F("KeyDevAdd", x_KeyDevAdd) F("CtrlAltDel", x_CtrlAltDel) F("CtrlAltCBSet", x_CtrlAltCBSet)
    F("KeyDevInit", x_KeyDevInit) F("LinkedLstDel", x_LinkedLstDel) F("LinkedLstCopy", x_LinkedLstCopy)
    F("LinkedLstCnt", x_LinkedLstCnt) F("LinkedLstSize", x_LinkedLstSize) F("QueDel", x_QueDel)
    F("QueCopy", x_QueCopy) F("QueCnt", x_QueCnt) F("QueSize", x_QueSize) F("QueVectU8New", x_QueVectU8New)
    F("QueVectU8Put", x_QueVectU8Put) F("QueVectU8Del", x_QueVectU8Del) F("QueVectU8Get", x_QueVectU8Get)
    F("FifoU8New", x_FifoU8New) F("FifoU8Del", x_FifoU8Del) F("FifoU8Ins", x_FifoU8Ins) F("FifoU8Rem", x_FifoU8Rem)
    F("FifoU8Peek", x_FifoU8Peek) F("FifoU8Flush", x_FifoU8Flush) F("FifoU8Cnt", x_FifoU8Cnt)
    F("FifoI64New", x_FifoI64New) F("FifoI64Del", x_FifoI64Del) F("FifoI64Ins", x_FifoI64Ins)
    F("FifoI64Rem", x_FifoI64Rem) F("FifoI64Peek", x_FifoI64Peek) F("FifoI64Flush", x_FifoI64Flush)
    F("FifoI64Cnt", x_FifoI64Cnt) F("ChkPtr", x_ChkPtr) F("ChkCodePtr", x_ChkCodePtr) F("ChkOnStk", x_ChkOnStk)
    F("UnusedStk", x_UnusedStk) F("TaskCaller", x_TaskCaller) F("CallerRep", x_CallerRep) F("StkRep", x_StkRep)
    F("D", x_D) F("Dm", x_Dm) F("Da", x_Da) F("RawPrint", x_RawPrint_hc) F("RawD", x_RawD) F("RawDm", x_RawDm)
    F("TaskRegAddr", x_TaskRegAddr) F("Dr", x_Dr) F("RawDr", x_RawDr) F("BptFind", x_BptFind) F("BptS", x_BptS)
    F("BptR", x_BptR) F("B", x_B) F("B2", x_B2) F("G", x_G) F("G2", x_G2) F("S", x_S) F("DbgHelp", x_DbgHelp)
    F("Fault2", x_Fault2) F("Panic", x_Panic_hc) F("Dbg", x_Dbg_hc) F("Let2Let", x_Let2Let)
    F("Let2BlkDevType", x_Let2BlkDevType) F("DrvTextAttrGet", x_DrvTextAttrGet) F("DrvsRelease", x_DrvsRelease)
    F("BlkDevsRelease", x_BlkDevsRelease) F("Tabs2Spaces", x_Tabs2Spaces) F("Spaces2Tabs", x_Spaces2Tabs)
    V("sys_macro_head", x_sys_macro_head) V("sys_macro_task", x_sys_macro_task) V("sys_clip_doc", x_sys_clip_doc)
    V("adam_task", &hc_adam_task) V("sys_num_spawned_tasks", x_sys_num_spawned_tasks)
    V("sys_winmgr_task", x_sys_winmgr_task) V("sys_task_being_scrn_updated", x_sys_task_being_scrn_updated)
    V("rev_bits_table", x_rev_bits_table) V("set_bits_table", x_set_bits_table)
    V("local_time_offset", x_local_time_offset) V("pow10_I64", x_pow10_I64) V("sys_os_version", x_sys_os_version)
    V("acd", x_acd) V("ac", x_ac) V("cnts", x_cnts) V("dbg", x_dbg) V("dev", x_dev) V("ms_grid", x_ms_grid)
    V("ms", x_ms) V("ms_last", x_ms_last) V("kbd", x_kbd) V("keydev", x_keydev) V("ms_hard", x_ms_hard)
    V("ms_hard_last", x_ms_hard_last) V("scrncast", x_scrncast) V("text", x_text) V("fp_getstr2", x_fp_getstr2)
    V("fp_update_ctrls", x_fp_update_ctrls) V("fp_doc_put", x_fp_doc_put)
    V("fp_set_std_palette", x_fp_set_std_palette) V("sys_font_std", x_sys_font_std)
    V("sys_font_cyrillic", x_sys_font_cyrillic) V("mon_start_days1", x_mon_start_days1)
    V("mon_start_days2", x_mon_start_days2) V("cmp", x_cmp) V("uasm", x_uasm) V("char_bmp_alpha", x_char_bmp_alpha)
    V("char_bmp_alpha_numeric", x_char_bmp_alpha_numeric)
    V("char_bmp_alpha_numeric_no_at", x_char_bmp_alpha_numeric_no_at) V("char_bmp_word", x_char_bmp_word)
    V("char_bmp_filename", x_char_bmp_filename) V("char_bmp_dec_numeric", x_char_bmp_dec_numeric)
    V("char_bmp_dec_numeric_dot", x_char_bmp_dec_numeric_dot) V("char_bmp_hex_numeric", x_char_bmp_hex_numeric)
    V("char_bmp_white_space", x_char_bmp_white_space)
    V("char_bmp_non_eol_white_space", x_char_bmp_non_eol_white_space)
    V("char_bmp_zero_cr_nl_cursor", x_char_bmp_zero_cr_nl_cursor)
    V("char_bmp_zero_tab_cr_nl_cursor", x_char_bmp_zero_tab_cr_nl_cursor)
    V("char_bmp_zero_tab_cr_nl_cursor_dollar", x_char_bmp_zero_tab_cr_nl_cursor_dollar)
    V("char_bmp_macro", x_char_bmp_macro) V("char_bmp_printable", x_char_bmp_printable)
    V("char_bmp_displayable", x_char_bmp_displayable) V("char_bmp_safe_dollar", x_char_bmp_safe_dollar)
    V("char_bmp_non_eol", x_char_bmp_non_eol)
    /* files */
    F("GetOutOfDollar", x_GetOutOfDollar) F("PrintErr", x_PrintErr_hc) F("PrintWarn", x_PrintWarn_hc)
    F("BlkDevChk", x_BlkDevChk) F("DrvChk", x_DrvChk) F("BlkDevLock", x_BlkDevLock)
    F("BlkDevUnlock", x_BlkDevUnlock) F("DrvLock", x_DrvLock) F("DrvUnlock", x_DrvUnlock)
    F("Let2BlkDev", x_Let2BlkDev) F("DrvIsWritable", x_DrvIsWritable) F("DrvMakeFreeSlot", x_DrvMakeFreeSlot)
    F("DrvNextFreeLet", x_DrvNextFreeLet) F("DrvDel", x_DrvDel) F("DrvBlkDevDel", x_DrvBlkDevDel)
    F("DrvMap", x_DrvMap) F("DskCacheInit", x_DskCacheInit) F("DskCacheInvalidate", x_DskCacheInvalidate)
    F("DskChg", x_DskChg) F("DrvSerialNum", x_DrvSerialNum) F("DrvModelNum", x_DrvModelNum)
    F("DrvEnable", x_DrvEnable) F("BlkDevNextFreeSlot", x_BlkDevNextFreeSlot) F("BlkDevDel", x_BlkDevDel)
    F("HostDrvMount", x_HostDrvMount) F("HostDrvUnused", x_HostDrvUnused) F("HostDrvChk", x_HostDrvChk) F("TosrunDocPutS", x_TosrunDocPutS) F("TosrunDocInsDoc", x_TosrunDocInsDoc) F("FilesFindMatch", x_FilesFindMatch) F("Cd2DirEntry", x_Cd2DirEntry)
    F("FileAttr", x_FileAttr) F("FileNameChk", x_FileNameChk) F("ToggleZorNotZ", x_ToggleZorNotZ)
    F("FileNameTmpTxt", x_FileNameTmpTxt) F("DirFile", x_DirFile) F("CFileNameTo", x_CFileNameTo)
    F("Name2DirClus", x_Name2DirClus) F("Name2ParentDirClus", x_Name2ParentDirClus)
    F("DirContextDel", x_DirContextDel) F("DirContextNew", x_DirContextNew) F("DirNew", x_DirNew)
    F("DirEntryDel", x_DirEntryDel) F("DirEntryDel2", x_DirEntryDel2) F("DirTreeDel", x_DirTreeDel)
    F("DirTreeDel2", x_DirTreeDel2) F("DirFilesSort", x_DirFilesSort) F("DirFilesFlatten", x_DirFilesFlatten)
    F("PutFileLink", x_PutFileLink) F("PutDirLink", x_PutDirLink) F("FilesFind", x_FilesFind)
    F("HomeSet", x_HomeSet) F("Dir", x_Dir) F("DirMk", x_DirMk) F("CopySingle", x_CopySingle) F("Del", x_Del)
    F("FSize", x_FSize) F("FOpen", x_FOpen) F("FClose", x_FClose) F("FBlkRead", x_FBlkRead)
    F("FBlkWrite", x_FBlkWrite) F("StreamDir", x_StreamDir) F("LexD2I32", x_LexD2I32) F("LexD3I32", x_LexD3I32)
    /* klabels.c: kernel asm labels */
    V("PUT_HEX_U64", tosrun_put_hex_u64) V("PUT_HEX_U32", tosrun_put_hex_u32) V("PUT_HEX_U16", tosrun_put_hex_u16)
    V("PUT_HEX_U8", tosrun_put_hex_u8) V("PUT_CHARS", tosrun_put_chars) V("PUT_STR", tosrun_put_str)
    V("SYS_RAM_REBOOT", tosrun_sys_ram_reboot) V("SYS_RAM_REBOOT_END", tosrun_sys_ram_reboot_end)
    V("SYS_IDLE_PT", tosrun_sys_idle_pt) V("MEM_E801", mem_e801) V("MEM_E820", mem_e820)
    V("MEM_PML2", &mem_pml2) V("MEM_PML3", &mem_pml3) V("MEM_PML4", &mem_pml4) V("MEM_2MEG_NUM", &mem_2meg_num)
    V("MEM_1GIG_NUM", &mem_1gig_num) V("MEM_512GIG_NUM", &mem_512gig_num)
    V("COREAP_16BIT_INIT", coreap_16bit_init) V("COREAP_16BIT_INIT_END", coreap_16bit_init + 16)
    /* kextra.c */
    F("StrPrintHex", x_StrPrintHex) F("PutHex", x_PutHex) F("ScaleIndent", x_ScaleIndent) F("YorN", x_YorN)
    F("PressAKey", x_PressAKey) F("AreYouSure", x_AreYouSure) F("ScanFlags", x_ScanFlags)
    F("StrPrintFlags", x_StrPrintFlags) F("Str2Date", x_Str2Date) F("Color2Str", x_Color2Str)
    F("Str2ColorU16", x_Str2ColorU16) F("Str2ColorU32", x_Str2ColorU32) F("HashEntrySize", x_HashEntrySize)
    F("HashEntrySize2", x_HashEntrySize2) F("HashTableSize2", x_HashTableSize2)
    F("HashSrcFileSet", x_HashSrcFileSet) F("SysSymImportsResolve", x_SysSymImportsResolve)
    F("MemberClassBaseFind", x_MemberClassBaseFind) F("MemberLstDel", x_MemberLstDel)
    F("ClassMemberLstDel", x_ClassMemberLstDel) F("IsLexExpression2Bin", x_IsLexExpression2Bin)
    F("LexPutLine", x_LexPutLine) F("SrcLineNum", x_SrcLineNum) F("SrcFileName", x_SrcFileName)
    F("SrcEdLink", x_SrcEdLink) F("PutSrcLink", x_PutSrcLink) F("ToFileLine", x_ToFileLine)
    F("EdLite", x_EdLite) F("EdLiteFileLine", x_EdLiteFileLine) F("E", x_E) F("FixSet", x_FixSet)
    F("Fix", x_Fix) F("Help", x_Help) F("HeapCtrlInit", x_HeapCtrlInit) F("HeapCtrlDel", x_HeapCtrlDel)
    F("MemPagAlloc", x_MemPagAlloc) F("MemPagFree", x_MemPagFree) F("MemPageTable", x_MemPageTable)
    F("Mem32DevAlloc", x_Mem32DevAlloc) F("Mem32DevFree", x_Mem32DevFree) F("Mem64DevAlloc", x_Mem64DevAlloc)
    F("Mem64DevFree", x_Mem64DevFree) F("Scale2Mem", x_Scale2Mem) V("SysTry", hc_SysTry)
    F("TSSBusy", x_TSSBusy) F("CoreAPSethTask", x_CoreAPSethTask) F("IntEntryGet", x_IntEntryGet)
    F("IntEntrySet", x_IntEntrySet) F("CInit", x_CInit) F("PCIClassFind", x_PCIClassFind)
    F("PCIReadU8", x_PCIReadU8) F("PCIReadU16", x_PCIReadU16) F("PCIReadU32", x_PCIReadU32)
    F("PCIWriteU8", x_PCIWriteU8) F("PCIWriteU16", x_PCIWriteU16) F("PCIWriteU32", x_PCIWriteU32)
    F("ATAIDDrvs", x_ATAIDDrvs) F("ATAMount", x_ATAMount) F("ATAProbe", x_ATAProbe)
    F("ATAPIStartStop", x_ATAPIStartStop) F("ATAReadBlks", x_ATAReadBlks) F("ATAWriteBlks", x_ATAWriteBlks)
    F("ATARep", x_ATARep) F("ATARepFind", x_ATARepFind) F("MountIDEAuto", x_MountIDEAuto)
    F("BlkDevAdd", x_BlkDevAdd) F("BlkPoolAdd", x_BlkPoolAdd) F("BlkPoolInit", x_BlkPoolInit)
    F("BlkRead", x_BlkRead) F("BlkWrite", x_BlkWrite) F("BlkWriteZero", x_BlkWriteZero)
    F("Clus2Blk", x_Clus2Blk) F("ClusAlloc", x_ClusAlloc) F("ClusBlkRead", x_ClusBlkRead)
    F("ClusBlkWrite", x_ClusBlkWrite) F("ClusNumNext", x_ClusNumNext) F("ClusRead", x_ClusRead)
    F("ClusWrite", x_ClusWrite) F("FAT32FreeClus", x_FAT32FreeClus) F("RedSeaFreeClus", x_RedSeaFreeClus)
    F("DVDImageRead", x_DVDImageRead) F("DVDImageWrite", x_DVDImageWrite) F("DrvRep", x_DrvRep)
    F("Fmt", x_Fmt) F("Cmp", x_Cmp) F("Load", x_Load) F("Un", x_Un) F("U", x_U) F("Ui", x_Ui)
    F("StrScan", x_StrScan_hc) F("CmdLinePmt", x_CmdLinePmt) V("CallStkGrow", tosrun_call_stk_grow) F("OptClassFwd", x_OptClassFwd)
};

/* hostsym.c: which host functions TempleOS knows, and by what name
 * (C functions, and assembly routines exported by address). */
void exports_each_fun(void (*cb)(const char *name, void *addr)) {
  for (size_t i = 0; i < ARRAY_LEN(exports); i++) cb(exports[i].name, exports[i].addr);
}

void exports_init(void) {
  for (size_t i = 0; i < ARRAY_LEN(exports); i++) native_export(exports[i].name, exports[i].addr, exports[i].fn);
}

/* The export table of a TempleOS binary (LoadPass1()): an entry worth 0
 * for each symbol it exports that TOSRUN has no entry for.  The kernel's own end
 * is where it is in TempleOS: behind that programs have low memory. */
static void sys_syms_from_bin(const char *filename) {
  I64 size = 0;
  U8 *d = FileRead((const U8 *)filename, &size, NULL);
  if (!d) return;
  CBinFile *bfh = (CBinFile *)d;
  if (size < (I64)sizeof(CBinFile) || bfh->bin_signature != BIN_SIGNATURE_VAL || bfh->patch_table_offset <= 0 ||
      bfh->patch_table_offset >= size) {
    Free(d);
    return;
  }
  U8 *src = d + bfh->patch_table_offset, *end = d + size;
  while (src + 5 < end && *src) {
    I64 etype = *src++;
    U32 i = *(U32 *)src;
    src += 4;
    U8 *st = src;
    while (src < end && *src) src++;
    if (src++ >= end) break;
    Bool named = FALSE;
    U8 *at = NULL;
    switch (etype) {
      case IET_REL32_EXPORT: case IET_IMM32_EXPORT: case IET_REL64_EXPORT: case IET_IMM64_EXPORT:
        named = TRUE;
        if (etype == IET_REL32_EXPORT && !strcmp((char *)st, "SYS_KERNEL_END")) {
          at = (U8 *)BOOT_RAM_BASE + sizeof *bfh + i;
          kernel_file(bfh);
        }
        break;
      case IET_ABS_ADDR:
        src += (I64)i * 4;
        break;
      case IET_CODE_HEAP: case IET_ZEROED_CODE_HEAP:
        src += 4 + (I64)i * 4;
        named = TRUE;
        break;
      case IET_DATA_HEAP: case IET_ZEROED_DATA_HEAP:
        src += 8 + (I64)i * 4;
        named = TRUE;
        break;
    }   /* an import is one entry; IET_MAIN has nothing more */
    if (named && *st && !HashFind(st, sys_hash_root, HTG_ALL, 1)) native_export((const char *)st, at, FALSE);
  }
  Free(d);
}

/* TempleOS's compiler exports every function, global and `::` label of
 * the kernel and of the compiler, public or not, so Adam's hash table
 * holds them all, and docs link to them by name (MN:KMain, MN:PrsStmt).
 * Those TOSRUN does not have, the hardware and the compiler's insides
 * among them, get an entry worth 0, so that their names are known, and
 * MapFileLoad() gives them their source links.  FunSegFind() passes over
 * an entry worth 0. */
void sys_syms_load(void) {
  sys_syms_from_bin("::/0000Boot/0000Kernel.BIN.C");
  sys_syms_from_bin("::/Compiler/Compiler.BIN.Z");
}
#endif /* TOSRUN_RT */
