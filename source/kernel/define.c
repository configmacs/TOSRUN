/* define.c --- string defines and define lists (Kernel/KDefine.HC). */
#include "../tosrun.h"
#include "kernel.h"

CHashDefineStr *DefineLoad(const U8 *dname, const U8 *st) {
  CHashDefineStr *h = (CHashDefineStr *)CAlloc(sizeof(CHashDefineStr), NULL);
  h->type = HTT_DEFINE_STR;
  h->str = StrNew(dname, NULL);
  h->data = StrNew(st, NULL);
  h->cnt = -1;
  h->src_link = MStrPrint((U8 *)"AD:0x%X", (I64)__builtin_return_address(0));
  HashAdd((CHash *)h, Fs->hash_table);
  return h;
}

CHashDefineStr *DefineLstLoad(const U8 *dname, const U8 *lst) {
  I64 cnt = 0;
  const U8 *ptr;
  CHashDefineStr *h = (CHashDefineStr *)CAlloc(sizeof(CHashDefineStr), NULL);
  h->type = HTT_DEFINE_STR;
  h->str = StrNew(dname, NULL);
  h->src_link = MStrPrint((U8 *)"AD:0x%X", (I64)__builtin_return_address(0));
  for (ptr = lst; *ptr;) {
    if (*ptr != '@') cnt++;
    while (*ptr++)
      ;
  }
  h->data = MAlloc(ptr + 1 - lst, NULL);
  memcpy(h->data, lst, ptr + 1 - lst);
  h->cnt = cnt;
  U8 **idx = (U8 **)MAlloc((cnt ? cnt : 1) * sizeof(U8 *), NULL);
  h->sub_idx = idx;
  for (U8 *p = h->data; *p;) {
    if (*p != '@') *idx++ = p;
    while (*p++)
      ;
  }
  HashAdd((CHash *)h, Fs->hash_table);
  return h;
}

static void undefined_define(const U8 *dname) {
  Print((U8 *)ST_ERR_ST "Undefined Define: '%s'.\n", dname);
  throw_(CH8("UndefDef"));
}

U8 *Define(const U8 *dname) {
  CHashDefineStr *h = (CHashDefineStr *)HashFind(dname, Fs->hash_table, HTT_DEFINE_STR, 1);
  if (h) return h->data;
  if (dname) undefined_define(dname);
  return NULL;
}

U8 *DefineSub(I64 sub, const U8 *dname) {
  CHashDefineStr *h = (CHashDefineStr *)HashFind(dname, Fs->hash_table, HTT_DEFINE_STR, 1);
  if (h) return 0 <= sub && sub < h->cnt ? h->sub_idx[sub] : NULL;
  if (dname) undefined_define(dname);
  return NULL;
}

I64 DefineCnt(const U8 *dname) {
  CHashDefineStr *h = (CHashDefineStr *)HashFind(dname, Fs->hash_table, HTT_DEFINE_STR, 1);
  if (h) return h->cnt;
  if (dname) undefined_define(dname);
  return -1;
}

I64 DefineMatch(const U8 *needle, const U8 *haystack_lst_dname, I64 flags) {
  return LstMatch(needle, Define(haystack_lst_dname), flags);
}

void DefinePrint_hc(U8 *dname, U8 *src, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, src, argc, argv);
  DefineLoad(dname, buf);
  Free(buf);
}

#define L(s) ((const U8 *)(s))
void SysDefinesLoad(void) {
  DefineLstLoad(L("ST_OFF_ON"), L("Off\0On\0"));
  DefineLstLoad(L("ST_HTT_TYPES"), L("ExportSysSym\0ImportSysSym\0DefineStr\0GlbVar\0"
                                     "Class\0IntType\0Funct\0Word\0DictWord\0KeyWord\0AsmKeyWord\0OpCode\0"
                                     "Reg\0File\0Module\0HelpFile\0Frame Ptr\0 \0 \0 \0 \0 \0 \0Private\0"
                                     "Public\0Export\0Import\0Imm\0Goto\0Res\0Unres\0Local\0"));
  DefineLstLoad(L("ST_DAYS_OF_WEEK"), L("Sunday\0Monday\0Tuesday\0Wednesday\0Thursday\0Friday\0Saturday\0"));
  DefineLstLoad(L("ST_MONTHS"), L("January\0February\0March\0April\0May\0"
                                  "June\0July\0August\0September\0October\0November\0December\0"));
  DefineLstLoad(L("ST_FILE_ATTRS"), L("R\0H\0S\0V\0D\0A\0 \0 \0X\0T\0Z\0C\0F\0"));
  DefineLstLoad(L("ST_FILE_UTIL_FLAGS"), L("r\0d\0i\0a\0c\0R\0p\0m\0x\0s\0"
                                           "D\0F\0T\0$\0S\0A\0J\0G\0Z\0O\0P\0f\0l\0lb\0la\0"));
  DefineLstLoad(L("ST_BLKDEV_TYPES"), L("NULL\0RAM\0ATA\0FILE_READ\0FILE_WRITE\0ATAPI\0"));
  DefineLstLoad(L("ST_DRV_TYPES"), L("NULL\0REDSEA\0FAT32\0ISO9660\0NTFS\0UNKNOWN\0"));
  DefineLstLoad(L("ST_COLORS"), L("BLACK\0BLUE\0GREEN\0CYAN\0"
                                  "RED\0PURPLE\0BROWN\0LTGRAY\0DKGRAY\0LTBLUE\0LTGREEN\0"
                                  "LTCYAN\0LTRED\0LTPURPLE\0YELLOW\0WHITE\0"));
  DefineLstLoad(L("ST_INT_NAMES"), L("Divide Error\0SingleStep\0NMI\0Breakpoint\0"
                                     "Overflow\0BOUND Range Exceeded\0Invalid Opcode\0No Math Coprocessor\0"
                                     "Double Fault\0Coprocessor Segment Fault\0Invalid TASK\0"
                                     "Segment Not Present\0Stk Segment Fault\0General Protection\0"
                                     "Page Fault\0 \0Math Fault\0Alignment Check\0Machine Check\0"
                                     "SIMD Exception\0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0"
                                     " \0 \0 \0 \0 \0 \0 \0 \0 \0 \0 \0MP Crash\0Wake\0Dbg\0"));
}
