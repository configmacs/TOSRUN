/* klabels.c --- kernel assembly labels that code outside the kernel uses.
 *
 * TempleOS's kernel exports its `::` asm labels by name.  Adam reads some
 * as data (MEM_E801, MEM_E820, the page-table counts, the boot header
 * before MEM_BOOT_BASE) and the asm demos call some as routines that take
 * their arguments in registers (PUT_STR, PUT_HEX_U64 ...).  TOSRUN gives
 * the data plausible values from the host and writes the routines below
 * in assembly: each keeps every register, as TempleOS's do, and calls
 * the C version with the System V convention.
 */
#include "../tosrun.h"
#include "kernel.h"
#include <unistd.h>

void PutHex(I64 num, I64 width);

/* Save every register a System V call may change, align the stack, and
 * restore them after.  RBP keeps the frame; a C callee preserves it. */
#define SAVE                                                                                        \
  "push %rbp\n mov %rsp,%rbp\n push %rax\n push %rcx\n push %rdx\n push %rsi\n push %rdi\n"        \
  " push %r8\n push %r9\n push %r10\n push %r11\n and $-16,%rsp\n cld\n"
#define RESTORE                                                                                     \
  " lea -72(%rbp),%rsp\n pop %r11\n pop %r10\n pop %r9\n pop %r8\n pop %rdi\n pop %rsi\n pop %rdx\n" \
  " pop %rcx\n pop %rax\n pop %rbp\n ret\n"
#define PUT_HEX(name, width) \
  ".globl " name "\n" name ":\n" SAVE " mov %rax,%rdi\n mov $" #width ",%esi\n call PutHex\n" RESTORE

__asm__(".pushsection .text\n"
        /* IN: RAX=num */
        PUT_HEX("tosrun_put_hex_u64", 16) PUT_HEX("tosrun_put_hex_u32", 8)
        PUT_HEX("tosrun_put_hex_u16", 4) PUT_HEX("tosrun_put_hex_u8", 2)
        /* IN: RAX=char(s) */
        ".globl tosrun_put_chars\ntosrun_put_chars:\n" SAVE " mov %rax,%rdi\n call PutChars\n" RESTORE
        /* IN: RSI=string */
        ".globl tosrun_put_str\ntosrun_put_str:\n" SAVE " mov %rsi,%rdi\n call PutS\n" RESTORE
        /* The profiler counts a sample in an idle task here. */
        ".globl tosrun_sys_idle_pt\ntosrun_sys_idle_pt:\n pause\n ret\n"
        /* What BootRAM() would copy high and run: TOSRUN cannot soft-boot a
         * kernel (Adam's BootRAM is patched to say so), so it returns. */
        ".globl tosrun_sys_ram_reboot\ntosrun_sys_ram_reboot:\n ret\n"
        ".globl tosrun_sys_ram_reboot_end\ntosrun_sys_ram_reboot_end:\n"
        ".popsection\n");

/* ------------------------------------------------------------ memory info */

U16 mem_e801[2];                                /* KiB 1M..16M, 64 KiB blocks above 16M */
CMemE820 mem_e820[MEM_E820_ENTRIES_NUM];        /* ends with type 0 */
U64 mem_pml2, mem_pml3, mem_pml4, mem_2meg_num, mem_1gig_num, mem_512gig_num;
U8 coreap_16bit_init[16];                       /* no AP start-up code: an empty range */

/* A kernel module header in front of MEM_BOOT_BASE, as the boot loader
 * leaves it.  Adam reads its size for DD_KERNEL_END, and a program that has its
 * data in low memory (Demo/AcctExample/TOS/TOSCfg.HC) for where that is free.
 * TempleOS's kernel begins at BOOT_RAM_BASE, where the host has nobody put
 * anything: so this one begins a bit higher, and ends where TempleOS's does. */
typedef struct { CBinFile hdr; U8 body[16]; } BootBin;
static BootBin *boot_bin;
I64 kernel_end;                                 /* by its .BIN file; in a program, that of the TOSRUN that made it */
extern U32 mem_boot_base;

/* The kernel's compile time: when this host program was built (local). */
static CDate build_date(void) {
  static const char *mons = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char *d = __DATE__, *t = __TIME__;     /* "Dec 15 2026", "16:42:28" */
  CDateStruct ds;
  memset(&ds, 0, sizeof ds);
  char mon[4] = {d[0], d[1], d[2], 0};
  const char *m = strstr(mons, mon);
  ds.mon = m ? (m - mons) / 3 + 1 : 1;
  ds.day_of_mon = atoi(d + 4);
  ds.year = atoi(d + 7);
  ds.hour = atoi(t);
  ds.min = atoi(t + 3);
  ds.sec = atoi(t + 6);
  return Struct2Date(&ds);
}
extern CDate sys_compile_time;

RT_INIT(50, sys_compile_time) { sys_compile_time = build_date(); }

RT_INIT_HC(50, mem_e801) {
  U64 ram = (U64)sysconf(_SC_PHYS_PAGES) * (U64)sysconf(_SC_PAGESIZE);
  if (!ram || ram > (1ULL << 48)) ram = 1ULL << 30;
  mem_e801[0] = 15 * 1024;
  mem_e801[1] = ram > (16 << 20) ? (U16)MinI64((I64)((ram - (16 << 20)) >> 16), 0xFFFF) : 0;
  mem_e820[0].base = 0;
  mem_e820[0].len = 0x9FC00;
  mem_e820[0].type = 1;                         /* usable */
  mem_e820[1].base = (U8 *)0x100000;
  mem_e820[1].len = (I64)ram - 0x100000;
  mem_e820[1].type = 1;
}
RT_INIT_HC(50, mem_e820) { init_hc_mem_e801(); }

/* Page counts as if all up to the end of TempleOS's memory were mapped with 2 MiB pages. */
RT_INIT_HC(50, mem_2meg_num) {
  const U64 end = mem_data.base ? mem_data.limit : mem_code.limit;
  mem_2meg_num = (end + (1 << 21) - 1) >> 21;
  mem_1gig_num = (end + (1 << 30) - 1) >> 30;
  mem_512gig_num = (end + (1ULL << 39) - 1) >> 39;
}

static void boot_bin_size(void) {
  const I64 size = kernel_end - (I64)boot_bin;
  boot_bin->hdr.file_size = size > (I64)sizeof *boot_bin ? size : (I64)sizeof *boot_bin;
}

RT_INIT_HC(50, mem_boot_base) {
  static BootBin own __attribute__((aligned(16)));
  boot_bin = low_mem_first();
  if (!boot_bin) boot_bin = &own;
  boot_bin->hdr.bin_signature = BIN_SIGNATURE_VAL;
  boot_bin_size();
  mem_boot_base = (U32)(U64)boot_bin->body;
}

#ifndef TOSRUN_RT
/* That is its .BIN file: exports.c. */
void kernel_file(const CBinFile *bfh) {
  kernel_end = BOOT_RAM_BASE + bfh->file_size;
  boot_bin_size();
}

void klabels_init(void) {
  init_sys_compile_time();
  init_hc_mem_e801();
  init_hc_mem_2meg_num();
  init_hc_mem_boot_base();
}
#endif
